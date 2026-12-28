#pragma once

#include <algorithm>
#include <cstdint>

namespace mbcoop::voice {

// Zero-dependency IMA-ADPCM 4:1 codec for low-latency native voice chat.
// 320 PCM16 samples (20 ms @ 16 kHz mono) -> 164 bytes (4-byte state header + 160 bytes nibbles).
class ImaAdpcmCodec {
public:
    static constexpr int kIndexTable[16] = {
        -1, -1, -1, -1, 2, 4, 6, 8,
        -1, -1, -1, -1, 2, 4, 6, 8
    };

    static constexpr int kStepTable[89] = {
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
        19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
        50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
        130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
        337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
        876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
        2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
        5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
        15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
    };

    // Encodes `sampleCount` (must be even, e.g. 320) PCM16 samples into 4 + sampleCount/2 bytes.
    // Self-contained per frame so dropped UDP voice packets never desync decoder state.
    static uint16_t EncodeFrame(const int16_t* pcm, uint16_t sampleCount, uint8_t* outBuf) {
        if (sampleCount < 2) return 0;

        int predictor = pcm[0];
        int index = 0;

        // 4-byte per-frame state header (predictor int16 + step index uint8 + reserved)
        outBuf[0] = static_cast<uint8_t>(predictor & 0xFF);
        outBuf[1] = static_cast<uint8_t>((predictor >> 8) & 0xFF);
        outBuf[2] = static_cast<uint8_t>(index);
        outBuf[3] = 0;

        uint16_t outPos = 4;
        uint8_t packed = 0;
        bool highNibble = false;

        for (uint16_t i = 0; i < sampleCount; ++i) {
            int step = kStepTable[index];
            int diff = pcm[i] - predictor;
            uint8_t nibble = 0;
            if (diff < 0) {
                nibble = 8;
                diff = -diff;
            }

            int vpdiff = step >> 3;
            if (diff >= step) {
                nibble |= 4;
                diff -= step;
                vpdiff += step;
            }
            step >>= 1;
            if (diff >= step) {
                nibble |= 2;
                diff -= step;
                vpdiff += step;
            }
            step >>= 1;
            if (diff >= step) {
                nibble |= 1;
                vpdiff += step;
            }

            if (nibble & 8) predictor -= vpdiff;
            else predictor += vpdiff;
            predictor = std::clamp(predictor, -32768, 32767);

            index = std::clamp(index + kIndexTable[nibble], 0, 88);

            if (!highNibble) {
                packed = nibble & 0x0F;
                highNibble = true;
            } else {
                packed |= static_cast<uint8_t>((nibble & 0x0F) << 4);
                outBuf[outPos++] = packed;
                highNibble = false;
            }
        }
        if (highNibble) {
            outBuf[outPos++] = packed;
        }
        return outPos;
    }

    static uint16_t DecodeFrame(const uint8_t* inBuf, uint16_t inBytes, int16_t* outPcm, uint16_t maxSamples) {
        if (inBytes <= 4) return 0;

        int predictor = static_cast<int16_t>(
            static_cast<uint16_t>(inBuf[0]) | (static_cast<uint16_t>(inBuf[1]) << 8)
        );
        int index = std::clamp<int>(inBuf[2], 0, 88);

        uint16_t produced = 0;
        for (uint16_t b = 4; b < inBytes && produced < maxSamples; ++b) {
            uint8_t byteVal = inBuf[b];
            for (int shift = 0; shift <= 4 && produced < maxSamples; shift += 4) {
                uint8_t nibble = (byteVal >> shift) & 0x0F;
                int step = kStepTable[index];
                int vpdiff = step >> 3;
                if (nibble & 4) vpdiff += step;
                if (nibble & 2) vpdiff += (step >> 1);
                if (nibble & 1) vpdiff += (step >> 2);

                if (nibble & 8) predictor -= vpdiff;
                else predictor += vpdiff;
                predictor = std::clamp(predictor, -32768, 32767);

                index = std::clamp(index + kIndexTable[nibble], 0, 88);
                outPcm[produced++] = static_cast<int16_t>(predictor);
            }
        }
        return produced;
    }
};

} // namespace mbcoop::voice
