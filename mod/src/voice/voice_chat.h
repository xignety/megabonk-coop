#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>

namespace mbcoop::voice {

// Native Windows WASAPI microphone capture + multi-peer audio mixer/playback.
// Streams 16 kHz mono IMA-ADPCM voice frames (20 ms, 164 bytes) over the mod's UDP channel.
class VoiceChat {
public:
    static VoiceChat& Get();

    bool Initialize();
    void Shutdown();

    // Called from NetManager when a remote teammate's voice packet arrives.
    void PushIncomingVoiceFrame(uint8_t speakerSlot, const uint8_t* adpcmData, uint16_t bytes);

    float GetLocalMicLevel() const { return m_localMicLevel.load(std::memory_order_relaxed); }
    bool IsLocalTransmitting() const { return m_localTransmitting.load(std::memory_order_relaxed); }
    bool IsCaptureDeviceReady() const { return m_captureReady.load(std::memory_order_relaxed); }
    bool IsPlaybackDeviceReady() const { return m_playbackReady.load(std::memory_order_relaxed); }

private:
    VoiceChat() = default;
    void CaptureLoop();
    void PlaybackLoop();

    struct PeerAudioQueue {
        std::mutex mutex;
        std::deque<int16_t> samples16k;
        float lastLevel = 0.0f;
        double lastActiveTime = 0.0;
    };

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_captureReady{false};
    std::atomic<bool> m_playbackReady{false};
    std::atomic<float> m_localMicLevel{0.0f};
    std::atomic<bool> m_localTransmitting{false};

    std::thread m_captureThread;
    std::thread m_playbackThread;

    PeerAudioQueue m_peerQueues[4]{};
    uint32_t m_voiceSeq = 1;
};

} // namespace mbcoop::voice
