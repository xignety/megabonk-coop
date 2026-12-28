#include "core/coop_state.h"
#include "game/coop_challenges.h"
#include "net/p2p_discovery.h"
#include "voice/voice_codec.h"

#include <ws2tcpip.h>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>

static void TestP2PInviteCodeRoundTrip() {
    mbcoop::net::P2PEndpointInfo in{};
    inet_pton(AF_INET, "203.0.113.42", &in.ipv4NetworkOrder);
    in.port = 27770;
    in.lobbyPin = 49152;

    std::string code = mbcoop::net::EncodeP2PCode(in);
    std::cout << "  Encoded P2P Code: " << code << "\n";
    assert(code.size() == 20); // "MB-XXXXX-XXXXX-XXXXX"
    assert(code.rfind("MB-", 0) == 0);

    mbcoop::net::P2PEndpointInfo out{};
    std::string err;
    assert(mbcoop::net::DecodeP2PCode(code, out, err));
    assert(err.empty());
    assert(out.ipv4NetworkOrder == in.ipv4NetworkOrder);
    assert(out.port == in.port);
    assert(out.lobbyPin == in.lobbyPin);
    assert(mbcoop::net::Ipv4ToString(out.ipv4NetworkOrder) == "203.0.113.42");

    // Verify typo detection via CRC8
    std::string corrupted = code;
    corrupted.back() = (corrupted.back() == 'A') ? 'B' : 'A';
    assert(!mbcoop::net::DecodeP2PCode(corrupted, out, err));
    assert(!err.empty());
}

static void TestVoiceAdpcmRoundTrip() {
    int16_t src[320]{};
    for (int i = 0; i < 320; ++i) {
        src[i] = static_cast<int16_t>(12000.0 * std::sin(2.0 * 3.14159265 * 440.0 * i / 16000.0));
    }
    uint8_t encoded[164]{};
    uint16_t encBytes = mbcoop::voice::ImaAdpcmCodec::EncodeFrame(src, 320, encoded);
    assert(encBytes == 164);

    int16_t decoded[320]{};
    uint16_t decSamples = mbcoop::voice::ImaAdpcmCodec::DecodeFrame(encoded, encBytes, decoded, 320);
    assert(decSamples == 320);

    double errSum = 0.0;
    for (int i = 0; i < 320; ++i) {
        errSum += std::abs(static_cast<int>(src[i]) - static_cast<int>(decoded[i]));
    }
    double mae = errSum / 320.0;
    std::cout << "  ADPCM 440Hz sine MAE: " << mae << "\n";
    assert(mae < 2000.0);
}

static void TestCoopChallengesTracking() {
    mbcoop::challenges::InitDefaults();
    mbcoop::challenges::ResetForNewRun();

    for (int i = 0; i < 250; ++i) {
        mbcoop::challenges::OnEnemyKilled(1.0);
    }
    uint8_t completed = mbcoop::challenges::GetCompletedMask();
    assert((completed & 1u) != 0); // Squad Slaughter (250 kills)

    mbcoop::challenges::OnBossKilled(2.0);
    completed = mbcoop::challenges::GetCompletedMask();
    assert((completed & (1u << 2)) != 0); // Boss Busters
}

int main() {
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    std::cout << "Running Megabonk Co-op P2P Unit Tests...\n";
    TestP2PInviteCodeRoundTrip();
    TestVoiceAdpcmRoundTrip();
    TestCoopChallengesTracking();
    std::cout << "ALL P2P UNIT TESTS PASSED!\n";

    WSACleanup();
    return 0;
}
