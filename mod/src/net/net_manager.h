#pragma once

#include "core/coop_state.h"
#include "net/p2p_discovery.h"
#include "net/protocol.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <winsock2.h>
#include <ws2tcpip.h>

namespace mbcoop::net {

// 100% Built-in Peer-to-Peer Networking & Lobby Engine (zero dedicated server).
// Supports:
//   1. Hosting an embedded 4-player P2P Lobby (with automatic UPnP + STUN P2P Invite Codes + LAN Discovery)
//   2. Joining by Self-Contained P2P Invite Code ("MB-XXXXX-XXXXX-XXXXX")
//   3. Discovering & 1-click joining open lobbies on LAN / Virtual LAN via built-in Lobby Browser
//   4. Direct IP:Port Peer-to-Peer connection
class NetManager {
public:
    static NetManager& Get();

    bool Initialize();
    void Shutdown();

    // Host an embedded P2P lobby directly inside the mod (up to 4 players)
    bool HostP2PLobby(const std::string& lobbyName, uint16_t port, bool isPublic);

    // Join a friend's lobby via self-contained P2P Invite Code (MB-XXXXX-XXXXX-XXXXX)
    bool JoinByP2PCode(const std::string& inviteCode);

    // Join a friend directly via IP:Port (optionally with a private lobby PIN)
    bool ConnectDirect(const std::string& hostIp, uint16_t port, uint16_t lobbyPin = 0);

    // Broadcast a P2P LAN discovery probe to refresh the built-in Lobby Browser
    bool RefreshP2PLobbyBrowser();

    void Disconnect();

    // Gameplay & Co-op actions
    void BroadcastLocalPlayerState();
    void BroadcastSettings();
    void SendSharedXp(int32_t amount);
    void SendSharedItem(int32_t itemId, int32_t count);
    void SendChallengeEvent(ChallengeEventKind kind);
    void SendMapPing(const Vec3& pos);
    void SendChatMessage(const std::string& text);
    void SendVoiceFrame(const uint8_t* adpcmData, uint16_t bytes, uint32_t voiceSeq);

private:
    struct RemotePeer {
        bool connected = false;
        uint8_t slot = 0;
        sockaddr_in addr{};
        double lastSeen = 0.0;
    };

    NetManager() = default;
    void WorkerLoop();
    void TickHousekeeping(double now);

    bool OpenGameSocket(uint16_t bindPort);
    void CloseGameSocket();
    bool EnsureDiscoverySocket();
    void CloseDiscoverySocket();
    bool ResolveAddress(const std::string& host, uint16_t port, sockaddr_in& outAddr);

    void StartAsyncNatDiscovery(uint16_t hostPort, uint16_t lobbyPin);
    void SendLanBeacon(const sockaddr_in& to);

    void SendRawTo(SOCKET sock, const void* data, int len, const sockaddr_in& to);
    void SendSessionPacketToSlot(uint8_t targetSlot, const void* data, uint16_t len);
    void BroadcastSessionPacket(const void* data, uint16_t len, uint8_t excludeSlot = 0xFF);
    void SendToHostOrBroadcast(const void* data, uint16_t len);

    void HandleSessionPacket(const uint8_t* buf, int len, const sockaddr_in& from, double now);
    void HandleDiscoveryPacket(const uint8_t* buf, int len, const sockaddr_in& from, double now);

    uint32_t NextSeq() { return m_seq.fetch_add(1, std::memory_order_relaxed); }

    bool m_wsaReady = false;
    std::atomic<bool> m_running{false};
    std::thread m_workerThread;

    std::mutex m_netMutex;
    SOCKET m_sock = INVALID_SOCKET;
    SOCKET m_discoverySock = INVALID_SOCKET;
    sockaddr_in m_hostAddr{};

    P2PNatResult m_natResult{};
    uint16_t m_mappedPort = 0;
    std::atomic<uint32_t> m_hostGeneration{0};

    RemotePeer m_peers[kMaxPlayers]{}; // Used by P2P Host for slots 1..3
    std::atomic<uint32_t> m_seq{1};

    double m_lastHeartbeat = 0.0;
    double m_lastLanBeacon = 0.0;
    double m_lastChallengeSync = 0.0;
};

} // namespace mbcoop::net
