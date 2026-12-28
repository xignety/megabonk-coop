#include "voice/voice_chat.h"
#include "core/config.h"
#include "core/coop_state.h"
#include "core/logger.h"
#include "net/net_manager.h"
#include "net/protocol.h"
#include "voice/voice_codec.h"

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

namespace mbcoop::voice {

namespace {

static constexpr uint32_t kVoiceSampleRate = 16000;
static constexpr uint16_t kFrameSamples = net::kVoiceSamplesPerFrame; // 320 samples (20 ms)

double NowSeconds() {
    using clock = std::chrono::steady_clock;
    static const auto start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}

bool IsFloatFormat(const WAVEFORMATEX* wf) {
    // Standard Microsoft KSDATAFORMAT_SUBTYPE_IEEE_FLOAT GUID
    static constexpr GUID kSubFormatIeeeFloat = {
        0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}
    };
    if (wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf->cbSize >= 22) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wf);
        return IsEqualGUID(ext->SubFormat, kSubFormatIeeeFloat) != 0;
    }
    return false;
}

template <typename T>
void SafeRelease(T*& ptr) {
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

} // namespace

VoiceChat& VoiceChat::Get() {
    static VoiceChat instance;
    return instance;
}

bool VoiceChat::Initialize() {
    m_running.store(true);
    m_captureThread = std::thread(&VoiceChat::CaptureLoop, this);
    m_playbackThread = std::thread(&VoiceChat::PlaybackLoop, this);
    log::Info("Native WASAPI VoiceChat threads started");
    return true;
}

void VoiceChat::Shutdown() {
    m_running.store(false);
    if (m_captureThread.joinable()) m_captureThread.join();
    if (m_playbackThread.joinable()) m_playbackThread.join();
}

void VoiceChat::PushIncomingVoiceFrame(uint8_t speakerSlot, const uint8_t* adpcmData, uint16_t bytes) {
    if (speakerSlot >= kMaxPlayers || !adpcmData || bytes <= 4) return;

    int16_t pcm[kFrameSamples]{};
    uint16_t count = ImaAdpcmCodec::DecodeFrame(adpcmData, bytes, pcm, kFrameSamples);
    if (count == 0) return;

    double sumSq = 0.0;
    for (uint16_t i = 0; i < count; ++i) {
        double s = static_cast<double>(pcm[i]) / 32768.0;
        sumSq += s * s;
    }
    float rms = static_cast<float>(std::sqrt(sumSq / count));

    auto& q = m_peerQueues[speakerSlot];
    {
        std::lock_guard<std::mutex> lock(q.mutex);
        // Cap jitter buffer to ~200 ms (3200 samples) to keep latency ultra-low
        while (q.samples16k.size() + count > 3200) {
            q.samples16k.pop_front();
        }
        for (uint16_t i = 0; i < count; ++i) {
            q.samples16k.push_back(pcm[i]);
        }
        q.lastLevel = rms;
        q.lastActiveTime = NowSeconds();
    }
}

void VoiceChat::CaptureLoop() {
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioClient* audioClient = nullptr;
    IAudioCaptureClient* captureClient = nullptr;
    WAVEFORMATEX* mixFmt = nullptr;

    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
    if (SUCCEEDED(hr) && enumerator) {
        hr = enumerator->GetDefaultAudioEndpoint(eCapture, eCommunications, &device);
        if (FAILED(hr)) {
            hr = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device);
        }
    }
    if (SUCCEEDED(hr) && device) {
        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&audioClient));
    }
    if (SUCCEEDED(hr) && audioClient) {
        hr = audioClient->GetMixFormat(&mixFmt);
    }
    if (SUCCEEDED(hr) && mixFmt) {
        // 100 ms shared-mode capture buffer
        REFERENCE_TIME hnsBuf = 1000000;
        hr = audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, hnsBuf, 0, mixFmt, nullptr);
    }
    if (SUCCEEDED(hr)) {
        hr = audioClient->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&captureClient));
    }
    if (SUCCEEDED(hr)) {
        hr = audioClient->Start();
    }

    if (FAILED(hr) || !captureClient || !mixFmt) {
        log::Warn("WASAPI mic capture unavailable (hr=0x%08X) - voice receive will still work", static_cast<unsigned>(hr));
        if (mixFmt) CoTaskMemFree(mixFmt);
        SafeRelease(captureClient);
        SafeRelease(audioClient);
        SafeRelease(device);
        SafeRelease(enumerator);
        if (SUCCEEDED(hrCom)) CoUninitialize();
        return;
    }

    m_captureReady.store(true);
    const uint32_t inRate = mixFmt->nSamplesPerSec;
    const uint16_t inChannels = mixFmt->nChannels;
    const bool inFloat = IsFloatFormat(mixFmt);
    const double step = static_cast<double>(inRate) / static_cast<double>(kVoiceSampleRate);

    std::vector<int16_t> accum16k;
    accum16k.reserve(kFrameSamples * 4);
    double resamplePos = 0.0;
    double vadHangoverUntil = 0.0;

    while (m_running.load()) {
        UINT32 packetFrames = 0;
        if (FAILED(captureClient->GetNextPacketSize(&packetFrames)) || packetFrames == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }

        BYTE* data = nullptr;
        UINT32 numFrames = 0;
        DWORD flags = 0;
        if (FAILED(captureClient->GetBuffer(&data, &numFrames, &flags, nullptr, nullptr))) {
            continue;
        }

        if (numFrames > 0) {
            // Convert interleaved input frames to mono float [-1, 1] and downsample to 16 kHz
            std::vector<float> mono(numFrames, 0.0f);
            if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT) && data) {
                if (inFloat) {
                    const float* f = reinterpret_cast<const float*>(data);
                    for (UINT32 i = 0; i < numFrames; ++i) {
                        float sum = 0.0f;
                        for (uint16_t ch = 0; ch < inChannels; ++ch) {
                            sum += f[i * inChannels + ch];
                        }
                        mono[i] = sum / static_cast<float>(inChannels);
                    }
                } else if (mixFmt->wBitsPerSample == 16) {
                    const int16_t* s = reinterpret_cast<const int16_t*>(data);
                    for (UINT32 i = 0; i < numFrames; ++i) {
                        float sum = 0.0f;
                        for (uint16_t ch = 0; ch < inChannels; ++ch) {
                            sum += static_cast<float>(s[i * inChannels + ch]) / 32768.0f;
                        }
                        mono[i] = sum / static_cast<float>(inChannels);
                    }
                }
            }

            while (resamplePos < static_cast<double>(numFrames)) {
                size_t idx0 = static_cast<size_t>(resamplePos);
                size_t idx1 = (std::min)(idx0 + 1, static_cast<size_t>(numFrames - 1));
                float frac = static_cast<float>(resamplePos - static_cast<double>(idx0));
                float sample = mono[idx0] * (1.0f - frac) + mono[idx1] * frac;
                sample = std::clamp(sample, -1.0f, 1.0f);
                accum16k.push_back(static_cast<int16_t>(sample * 32767.0f));
                resamplePos += step;
            }
            resamplePos -= static_cast<double>(numFrames);
        }

        captureClient->ReleaseBuffer(numFrames);

        while (accum16k.size() >= kFrameSamples) {
            // Compute RMS mic level
            double sumSq = 0.0;
            for (uint16_t i = 0; i < kFrameSamples; ++i) {
                double s = static_cast<double>(accum16k[i]) / 32768.0;
                sumSq += s * s;
            }
            float rms = static_cast<float>(std::sqrt(sumSq / kFrameSamples));
            m_localMicLevel.store(rms, std::memory_order_relaxed);

            const auto& cfg = ModConfig::Get();
            bool shouldSend = false;
            double now = NowSeconds();
            if (cfg.voiceEnabled && !cfg.voiceSelfMuted) {
                if (cfg.voicePushToTalk) {
                    shouldSend = (GetAsyncKeyState(cfg.voicePttVk) & 0x8000) != 0;
                } else {
                    if (rms >= cfg.voiceVadThreshold) {
                        vadHangoverUntil = now + 0.30; // 300 ms hangover to avoid choppy tails
                    }
                    shouldSend = (now <= vadHangoverUntil);
                }
            }

            m_localTransmitting.store(shouldSend, std::memory_order_relaxed);
            {
                auto& st = CoopState::Get();
                std::lock_guard<std::mutex> lock(st.mutex);
                st.players[st.localSlot].speaking = shouldSend;
                st.players[st.localSlot].voiceLevel = rms;
            }

            if (shouldSend) {
                uint8_t encoded[net::kVoiceAdpcmBytes]{};
                uint16_t encLen = ImaAdpcmCodec::EncodeFrame(accum16k.data(), kFrameSamples, encoded);
                net::NetManager::Get().SendVoiceFrame(encoded, encLen, m_voiceSeq++);
            }

            accum16k.erase(accum16k.begin(), accum16k.begin() + kFrameSamples);
        }
    }

    audioClient->Stop();
    m_captureReady.store(false);
    CoTaskMemFree(mixFmt);
    SafeRelease(captureClient);
    SafeRelease(audioClient);
    SafeRelease(device);
    SafeRelease(enumerator);
    if (SUCCEEDED(hrCom)) CoUninitialize();
}

void VoiceChat::PlaybackLoop() {
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioClient* audioClient = nullptr;
    IAudioRenderClient* renderClient = nullptr;
    WAVEFORMATEX* mixFmt = nullptr;
    UINT32 bufferFrameCount = 0;

    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
    if (SUCCEEDED(hr) && enumerator) {
        hr = enumerator->GetDefaultAudioEndpoint(eRender, eCommunications, &device);
        if (FAILED(hr)) {
            hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
        }
    }
    if (SUCCEEDED(hr) && device) {
        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&audioClient));
    }
    if (SUCCEEDED(hr) && audioClient) {
        hr = audioClient->GetMixFormat(&mixFmt);
    }
    if (SUCCEEDED(hr) && mixFmt) {
        REFERENCE_TIME hnsBuf = 1000000; // 100 ms
        hr = audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, hnsBuf, 0, mixFmt, nullptr);
    }
    if (SUCCEEDED(hr)) {
        hr = audioClient->GetBufferSize(&bufferFrameCount);
    }
    if (SUCCEEDED(hr)) {
        hr = audioClient->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&renderClient));
    }
    if (SUCCEEDED(hr)) {
        hr = audioClient->Start();
    }

    if (FAILED(hr) || !renderClient || !mixFmt) {
        log::Warn("WASAPI voice playback unavailable (hr=0x%08X)", static_cast<unsigned>(hr));
        if (mixFmt) CoTaskMemFree(mixFmt);
        SafeRelease(renderClient);
        SafeRelease(audioClient);
        SafeRelease(device);
        SafeRelease(enumerator);
        if (SUCCEEDED(hrCom)) CoUninitialize();
        return;
    }

    m_playbackReady.store(true);
    const uint32_t outRate = mixFmt->nSamplesPerSec;
    const uint16_t outChannels = mixFmt->nChannels;
    const bool outFloat = IsFloatFormat(mixFmt);
    const double srcStep = static_cast<double>(kVoiceSampleRate) / static_cast<double>(outRate);

    double srcFrac[kMaxPlayers] = {};
    float prevSample[kMaxPlayers] = {};
    float currSample[kMaxPlayers] = {};

    while (m_running.load()) {
        UINT32 padding = 0;
        if (FAILED(audioClient->GetCurrentPadding(&padding))) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        UINT32 available = bufferFrameCount - padding;
        if (available == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        UINT32 framesToWrite = (std::min)<UINT32>(available, outRate / 50); // <= 20 ms chunk

        BYTE* outBuf = nullptr;
        if (FAILED(renderClient->GetBuffer(framesToWrite, &outBuf)) || !outBuf) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }

        // Snapshot per-peer volume & mute settings
        float peerVol[kMaxPlayers] = {1.0f, 1.0f, 1.0f, 1.0f};
        bool peerMute[kMaxPlayers] = {};
        uint8_t localSlot = 0;
        bool voiceOn = ModConfig::Get().voiceEnabled;
        float masterVol = ModConfig::Get().voiceMasterVolume;
        double now = NowSeconds();

        {
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> lock(st.mutex);
            localSlot = st.localSlot;
            for (uint8_t i = 0; i < kMaxPlayers; ++i) {
                peerVol[i] = st.players[i].localVolume;
                peerMute[i] = st.players[i].mutedLocally;
                if (i != localSlot) {
                    bool active = (now - m_peerQueues[i].lastActiveTime) < 0.25;
                    st.players[i].speaking = active;
                    st.players[i].voiceLevel = active ? m_peerQueues[i].lastLevel : 0.0f;
                }
            }
        }

        std::vector<float> mixMono(framesToWrite, 0.0f);
        if (voiceOn) {
            for (uint8_t p = 0; p < kMaxPlayers; ++p) {
                if (p == localSlot || peerMute[p]) continue;
                auto& q = m_peerQueues[p];
                std::lock_guard<std::mutex> lock(q.mutex);
                if (q.samples16k.empty()) continue;

                float gain = peerVol[p] * masterVol;
                for (UINT32 i = 0; i < framesToWrite; ++i) {
                    srcFrac[p] += srcStep;
                    while (srcFrac[p] >= 1.0) {
                        srcFrac[p] -= 1.0;
                        prevSample[p] = currSample[p];
                        if (!q.samples16k.empty()) {
                            currSample[p] = static_cast<float>(q.samples16k.front()) / 32768.0f;
                            q.samples16k.pop_front();
                        } else {
                            currSample[p] *= 0.92f; // Smooth fade on underrun
                        }
                    }
                    float t = static_cast<float>(srcFrac[p]);
                    float interp = prevSample[p] * (1.0f - t) + currSample[p] * t;
                    mixMono[i] += interp * gain;
                }
            }
        }

        if (outFloat) {
            float* dst = reinterpret_cast<float*>(outBuf);
            for (UINT32 i = 0; i < framesToWrite; ++i) {
                float s = std::tanh(mixMono[i]); // Soft limiter
                for (uint16_t ch = 0; ch < outChannels; ++ch) {
                    dst[i * outChannels + ch] = s;
                }
            }
        } else if (mixFmt->wBitsPerSample == 16) {
            int16_t* dst = reinterpret_cast<int16_t*>(outBuf);
            for (UINT32 i = 0; i < framesToWrite; ++i) {
                int16_t s = static_cast<int16_t>(std::clamp(std::tanh(mixMono[i]), -1.0f, 1.0f) * 32767.0f);
                for (uint16_t ch = 0; ch < outChannels; ++ch) {
                    dst[i * outChannels + ch] = s;
                }
            }
        }

        renderClient->ReleaseBuffer(framesToWrite, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(6));
    }

    audioClient->Stop();
    m_playbackReady.store(false);
    CoTaskMemFree(mixFmt);
    SafeRelease(renderClient);
    SafeRelease(audioClient);
    SafeRelease(device);
    SafeRelease(enumerator);
    if (SUCCEEDED(hrCom)) CoUninitialize();
}

} // namespace mbcoop::voice
