#include "net/net_manager.h"
#include "core/config.h"
#include "core/logger.h"
#include "game/coop_challenges.h"
#include "game/megabonk_enums.h"
#include "voice/voice_chat.h"

#include <mswsock.h>
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

#include <algorithm>
#include <chrono>
#include <cstring>
#include <random>

namespace mbcoop::net {

namespace {

double NowSeconds() {
    using clock = std::chrono::steady_clock;
    static const auto start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}

uint64_t NowMillis() {
    using clock = std::chrono::steady_clock;
    static const auto start = clock::now();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - start).count()
    );
}

void CopyFixedStr(char* dst, size_t dstSize, const std::string& src) {
    if (dstSize == 0) return;
    std::memset(dst, 0, dstSize);
    size_t n = (std::min)(dstSize - 1, src.size());
    std::memcpy(dst, src.data(), n);
}

std::string ReadFixedStr(const char* src, size_t maxLen) {
    size_t len = 0;
    while (len < maxLen && src[len] != '\0') ++len;
    return std::string(src, len);
}

bool SameEndpoint(const sockaddr_in& a, const sockaddr_in& b) {
    return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
}

void ConfigureUdpSocket(SOCKET s) {
    BOOL newBehavior = FALSE;
    DWORD bytesReturned = 0;
    WSAIoctl(s, SIO_UDP_CONNRESET, &newBehavior, sizeof(newBehavior),
             nullptr, 0, &bytesReturned, nullptr, nullptr);

    u_long nonBlocking = 1;
    ioctlsocket(s, FIONBIO, &nonBlocking);
}

} // namespace

NetManager& NetManager::Get() {
    static NetManager instance;
    return instance;
}

bool NetManager::Initialize() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        log::Error("WSAStartup failed");
        return false;
    }
    m_wsaReady = true;
    EnsureDiscoverySocket();
    m_running.store(true);
    m_workerThread = std::thread(&NetManager::WorkerLoop, this);
    log::Info("NetManager initialized (100%% Built-In Peer-to-Peer Lobby & Direct UDP)");
    return true;
}

void NetManager::Shutdown() {
    Disconnect();
    m_running.store(false);
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
    CloseGameSocket();
    CloseDiscoverySocket();
    if (m_wsaReady) {
        WSACleanup();
        m_wsaReady = false;
    }
}

bool NetManager::OpenGameSocket(uint16_t bindPort) {
    CloseGameSocket();
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        log::Error("socket() failed: %d", WSAGetLastError());
        return false;
    }

    ConfigureUdpSocket(s);

    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    local.sin_port = htons(bindPort);

    if (bind(s, reinterpret_cast<sockaddr*>(&local), sizeof(local)) == SOCKET_ERROR) {
        log::Error("bind(port=%u) failed: %d", bindPort, WSAGetLastError());
        closesocket(s);
        return false;
    }

    m_sock = s;
    return true;
}

void NetManager::CloseGameSocket() {
    if (m_sock != INVALID_SOCKET) {
        closesocket(m_sock);
        m_sock = INVALID_SOCKET;
    }
}

bool NetManager::EnsureDiscoverySocket() {
    if (m_discoverySock != INVALID_SOCKET) return true;

    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;

    BOOL reuse = TRUE;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

    BOOL broadcast = TRUE;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&broadcast), sizeof(broadcast));

    ConfigureUdpSocket(s);

    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    local.sin_port = htons(ModConfig::Get().discoveryPort);

    if (bind(s, reinterpret_cast<sockaddr*>(&local), sizeof(local)) == SOCKET_ERROR) {
        // Fallback to ephemeral port if another app already bound discoveryPort exclusively
        local.sin_port = 0;
        if (bind(s, reinterpret_cast<sockaddr*>(&local), sizeof(local)) == SOCKET_ERROR) {
            closesocket(s);
            return false;
        }
    }

    m_discoverySock = s;
    return true;
}

void NetManager::CloseDiscoverySocket() {
    if (m_discoverySock != INVALID_SOCKET) {
        closesocket(m_discoverySock);
        m_discoverySock = INVALID_SOCKET;
    }
}

bool NetManager::ResolveAddress(const std::string& host, uint16_t port, sockaddr_in& outAddr) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    addrinfo* res = nullptr;
    std::string portStr = std::to_string(port);
    if (getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) != 0 || !res) {
        return false;
    }
    outAddr = *reinterpret_cast<sockaddr_in*>(res->ai_addr);
    freeaddrinfo(res);
    return true;
}

void NetManager::SendRawTo(SOCKET sock, const void* data, int len, const sockaddr_in& to) {
    if (sock == INVALID_SOCKET || !data || len <= 0) return;
    sendto(sock, reinterpret_cast<const char*>(data), len, 0,
           reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

bool NetManager::HostP2PLobby(const std::string& lobbyName, uint16_t port, bool isPublic) {
    Disconnect();
    uint32_t gen = m_hostGeneration.fetch_add(1) + 1;

    uint16_t pin = 0;
    if (!isPublic) {
        std::random_device rd;
        pin = static_cast<uint16_t>(1000 + (rd() % 64000));
    }

    uint32_t localIpNet = DiscoverLocalIpv4();
    std::string lanCode = EncodeP2PCode(P2PEndpointInfo{localIpNet, port, pin});

    {
        std::lock_guard<std::mutex> netLock(m_netMutex);
        if (!OpenGameSocket(port)) {
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> stLock(st.mutex);
            st.connectionStatus = "Failed to bind UDP port " + std::to_string(port);
            return false;
        }
        EnsureDiscoverySocket();
    }

    auto& cfg = ModConfig::Get();
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> stLock(st.mutex);
        st.ResetSessionLocked();
        st.mode = SessionMode::P2PHost;
        st.localSlot = 0;
        st.activeLobbyName = lobbyName.empty() ? "Bonk Squad" : lobbyName;
        st.activeLobbyPublic = isPublic;
        st.activeLobbyPin = pin;
        st.activeHostPort = port;
        st.p2pLanCode = lanCode;
        st.p2pInternetCode.clear();
        st.natStatus = cfg.autoUpnp ? "Discovering Public IP & UPnP..." : "Discovering Public IP (UPnP off)...";

        st.settings.sharedXp = cfg.sharedXp;
        st.settings.sharedItems = cfg.sharedItems;
        st.settings.coopChallengesEnabled = cfg.coopChallengesEnabled;
        st.settings.sharedMapSeed = static_cast<int32_t>(NowMillis() & 0x7FFFFFFF);

        st.players[0].active = true;
        st.players[0].isHost = true;
        st.players[0].slot = 0;
        st.players[0].name = cfg.playerName;

        st.connectionStatus = "Hosting P2P Lobby on UDP :" + std::to_string(port) +
                              (isPublic ? " (Public)" : " (Private Code)");
        st.PushToastLocked("P2P Lobby started! Share your invite code with friends.", NowSeconds(), 0xFF66FF99);
    }

    // Run UPnP auto-port-forward + STUN public IP lookup asynchronously so UI never stalls
    StartAsyncNatDiscovery(port, pin);
    log::Info("Started Embedded P2P Lobby '%s' on UDP :%u (public=%d, lanCode=%s)",
              lobbyName.c_str(), port, isPublic ? 1 : 0, lanCode.c_str());
    return true;
}

void NetManager::StartAsyncNatDiscovery(uint16_t hostPort, uint16_t lobbyPin) {
    uint32_t expectedGen = m_hostGeneration.load();
    bool doUpnp = ModConfig::Get().autoUpnp;

    std::thread([this, hostPort, lobbyPin, expectedGen, doUpnp]() {
        P2PNatResult res{};
        res.localIpv4Net = DiscoverLocalIpv4();
        res.localIpStr = Ipv4ToString(res.localIpv4Net);

        if (doUpnp) {
            TryUpnpMapUdpPort(hostPort, res.localIpStr, res);
        } else {
            res.upnpStatus = "Auto-UPnP disabled";
        }

        // Use a temporary UDP socket for STUN public IP discovery so we don't contend
        // with the main session recvfrom loop; combine discovered public IP with hostPort.
        SOCKET stunSock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (stunSock != INVALID_SOCKET) {
            uint32_t pubIp = 0;
            uint16_t pubPort = 0;
            if (DiscoverPublicEndpointViaStun(stunSock, pubIp, pubPort)) {
                res.hasPublicIp = true;
                res.publicIpv4Net = pubIp;
                res.publicPort = hostPort;
                res.publicIpStr = Ipv4ToString(pubIp);
            }
            closesocket(stunSock);
        }

        if (m_hostGeneration.load() != expectedGen) {
            if (res.upnpMapped) {
                TryUpnpUnmapUdpPort(hostPort, res);
            }
            return;
        }

        std::string inetCode;
        if (res.hasPublicIp) {
            inetCode = EncodeP2PCode(P2PEndpointInfo{res.publicIpv4Net, hostPort, lobbyPin});
        }

        {
            std::lock_guard<std::mutex> netLock(m_netMutex);
            m_natResult = res;
            m_mappedPort = res.upnpMapped ? hostPort : 0;
        }

        {
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> stLock(st.mutex);
            if (st.mode == SessionMode::P2PHost) {
                st.p2pInternetCode = inetCode;
                if (res.hasPublicIp) {
                    st.natStatus = res.upnpStatus + " | Public: " + res.publicIpStr + ":" + std::to_string(hostPort);
                } else {
                    st.natStatus = res.upnpStatus + " | LAN IP: " + res.localIpStr + ":" + std::to_string(hostPort);
                }
            }
        }
        log::Info("P2P NAT discovery complete: upnp=%d public=%s inetCode=%s",
                  res.upnpMapped ? 1 : 0, res.publicIpStr.c_str(), inetCode.c_str());
    }).detach();
}

bool NetManager::JoinByP2PCode(const std::string& inviteCode) {
    P2PEndpointInfo info{};
    std::string err;
    if (!DecodeP2PCode(inviteCode, info, err)) {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.connectionStatus = err;
        return false;
    }

    std::string ipStr = Ipv4ToString(info.ipv4NetworkOrder);
    log::Info("Decoded P2P Invite Code -> %s:%u (pin=%u)", ipStr.c_str(), info.port, info.lobbyPin);
    return ConnectDirect(ipStr, info.port, info.lobbyPin);
}

bool NetManager::ConnectDirect(const std::string& hostIp, uint16_t port, uint16_t lobbyPin) {
    Disconnect();
    std::lock_guard<std::mutex> netLock(m_netMutex);
    if (!ResolveAddress(hostIp, port, m_hostAddr)) {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> stLock(st.mutex);
        st.connectionStatus = "Could not resolve peer: " + hostIp;
        return false;
    }
    if (!OpenGameSocket(0)) {
        return false;
    }

    auto& cfg = ModConfig::Get();
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> stLock(st.mutex);
        st.ResetSessionLocked();
        st.mode = SessionMode::P2PClient;
        st.connectionStatus = "Connecting P2P to " + hostIp + ":" + std::to_string(port) + "...";
    }

    PktJoinRequest req{};
    req.hdr.type = static_cast<uint8_t>(PacketType::JoinRequest);
    req.hdr.seq = NextSeq();
    req.lobbyPin = lobbyPin;
    CopyFixedStr(req.playerName, sizeof(req.playerName), cfg.playerName);
    req.characterId = 0;
    SendRawTo(m_sock, &req, sizeof(req), m_hostAddr);

    log::Info("Sent P2P JoinRequest to %s:%u", hostIp.c_str(), port);
    return true;
}

bool NetManager::RefreshP2PLobbyBrowser() {
    std::lock_guard<std::mutex> netLock(m_netMutex);
    if (!EnsureDiscoverySocket()) return false;

    PktLanDiscoveryReq req{};
    req.hdr.type = static_cast<uint8_t>(PacketType::LanDiscoveryReq);
    req.hdr.seq = NextSeq();

    uint16_t discPort = ModConfig::Get().discoveryPort;

    // Broadcast across LAN / Virtual LAN (ZeroTier, Radmin, Tailscale, Hamachi)
    sockaddr_in bcast{};
    bcast.sin_family = AF_INET;
    bcast.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    bcast.sin_port = htons(discPort);
    SendRawTo(m_discoverySock, &req, sizeof(req), bcast);

    // Also probe localhost so players can test multi-instance on one PC
    sockaddr_in loop{};
    loop.sin_family = AF_INET;
    loop.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    loop.sin_port = htons(discPort);
    SendRawTo(m_discoverySock, &req, sizeof(req), loop);
    return true;
}

void NetManager::SendLanBeacon(const sockaddr_in& to) {
    if (m_discoverySock == INVALID_SOCKET) return;

    PktLanLobbyBeacon beacon{};
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        if (st.mode != SessionMode::P2PHost || !st.activeLobbyPublic) return;

        uint8_t count = 0;
        for (const auto& p : st.players) {
            if (p.active) ++count;
        }
        beacon.hdr.type = static_cast<uint8_t>(PacketType::LanLobbyBeacon);
        beacon.hdr.seq = NextSeq();
        beacon.hostPort = st.activeHostPort;
        beacon.playerCount = count;
        beacon.maxPlayers = kMaxPlayers;
        beacon.flags = (st.settings.sharedXp ? 1 : 0) |
                       (st.settings.sharedItems ? 2 : 0) |
                       (st.settings.coopChallengesEnabled ? 4 : 0);
        CopyFixedStr(beacon.lobbyName, sizeof(beacon.lobbyName), st.activeLobbyName);
        CopyFixedStr(beacon.hostName, sizeof(beacon.hostName), st.players[0].name);
    }
    SendRawTo(m_discoverySock, &beacon, sizeof(beacon), to);
}

void NetManager::Disconnect() {
    m_hostGeneration.fetch_add(1);

    P2PNatResult natToClean{};
    uint16_t portToClean = 0;

    {
        std::lock_guard<std::mutex> netLock(m_netMutex);
        SessionMode prevMode = SessionMode::Offline;
        uint8_t mySlot = 0;
        {
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> stLock(st.mutex);
            prevMode = st.mode;
            mySlot = st.localSlot;
        }

        if (prevMode != SessionMode::Offline && m_sock != INVALID_SOCKET) {
            PacketHeader leave{};
            leave.type = static_cast<uint8_t>(PacketType::Leave);
            leave.senderSlot = mySlot;
            leave.seq = NextSeq();

            if (prevMode == SessionMode::P2PHost) {
                BroadcastSessionPacket(&leave, sizeof(leave));
            } else {
                SendSessionPacketToSlot(0, &leave, sizeof(leave));
            }
        }

        for (auto& peer : m_peers) {
            peer = RemotePeer{};
        }
        CloseGameSocket();

        natToClean = m_natResult;
        portToClean = m_mappedPort;
        m_natResult = P2PNatResult{};
        m_mappedPort = 0;
    }

    if (portToClean != 0 && natToClean.upnpMapped) {
        std::thread([portToClean, natToClean]() {
            TryUpnpUnmapUdpPort(portToClean, natToClean);
        }).detach();
    }

    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> stLock(st.mutex);
        st.ResetSessionLocked();
    }
}

void NetManager::SendSessionPacketToSlot(uint8_t targetSlot, const void* data, uint16_t len) {
    if (m_sock == INVALID_SOCKET || !data || len == 0) return;

    SessionMode mode = SessionMode::Offline;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> stLock(st.mutex);
        mode = st.mode;
    }

    if (mode == SessionMode::P2PClient) {
        SendRawTo(m_sock, data, len, m_hostAddr);
        return;
    }
    if (mode == SessionMode::P2PHost) {
        if (targetSlot > 0 && targetSlot < kMaxPlayers && m_peers[targetSlot].connected) {
            SendRawTo(m_sock, data, len, m_peers[targetSlot].addr);
        }
    }
}

void NetManager::BroadcastSessionPacket(const void* data, uint16_t len, uint8_t excludeSlot) {
    SessionMode mode = SessionMode::Offline;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> stLock(st.mutex);
        mode = st.mode;
    }

    if (mode == SessionMode::P2PHost) {
        for (uint8_t s = 1; s < kMaxPlayers; ++s) {
            if (s != excludeSlot && m_peers[s].connected) {
                SendSessionPacketToSlot(s, data, len);
            }
        }
    } else if (mode == SessionMode::P2PClient) {
        SendSessionPacketToSlot(0, data, len);
    }
}

void NetManager::SendToHostOrBroadcast(const void* data, uint16_t len) {
    std::lock_guard<std::mutex> netLock(m_netMutex);
    BroadcastSessionPacket(data, len);
}

void NetManager::BroadcastLocalPlayerState() {
    PktPlayerState pkt{};
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        if (st.mode == SessionMode::Offline) return;

        const auto& lp = st.players[st.localSlot];
        pkt.hdr.type = static_cast<uint8_t>(PacketType::PlayerStateSync);
        pkt.hdr.senderSlot = st.localSlot;
        pkt.hdr.seq = NextSeq();
        pkt.slot = st.localSlot;
        pkt.flags = (lp.isDead ? 1 : 0) | (lp.inRun ? 2 : 0) | (lp.isHost ? 4 : 0);
        pkt.characterId = static_cast<int16_t>(lp.characterId);
        pkt.posX = lp.position.x;
        pkt.posY = lp.position.y;
        pkt.posZ = lp.position.z;
        pkt.yawDeg = lp.yawDegrees;
        pkt.hp = lp.hp;
        pkt.maxHp = lp.maxHp;
        pkt.shield = lp.shield;
        pkt.maxShield = lp.maxShield;
        pkt.level = lp.level;
        pkt.xp = lp.xp;
        pkt.kills = lp.kills;
        CopyFixedStr(pkt.playerName, sizeof(pkt.playerName), lp.name);
    }
    SendToHostOrBroadcast(&pkt, sizeof(pkt));
}

void NetManager::BroadcastSettings() {
    PktSettingsSync pkt{};
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        if (st.mode != SessionMode::P2PHost) return;
        pkt.hdr.type = static_cast<uint8_t>(PacketType::SettingsSync);
        pkt.hdr.senderSlot = 0;
        pkt.hdr.seq = NextSeq();
        pkt.sharedXp = st.settings.sharedXp ? 1 : 0;
        pkt.sharedItems = st.settings.sharedItems ? 1 : 0;
        pkt.challengesEnabled = st.settings.coopChallengesEnabled ? 1 : 0;
        pkt.challengeMask = st.settings.enabledChallengeMask;
        pkt.mapSeed = st.settings.sharedMapSeed;
    }
    SendToHostOrBroadcast(&pkt, sizeof(pkt));
}

void NetManager::SendSharedXp(int32_t amount) {
    if (amount <= 0) return;
    PktSharedXp pkt{};
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        if (st.mode == SessionMode::Offline || !st.settings.sharedXp) return;
        pkt.hdr.type = static_cast<uint8_t>(PacketType::SharedXpGrant);
        pkt.hdr.senderSlot = st.localSlot;
        pkt.hdr.seq = NextSeq();
        pkt.amount = amount;
        pkt.sourceSlot = st.localSlot;
    }
    SendToHostOrBroadcast(&pkt, sizeof(pkt));
}

void NetManager::SendSharedItem(int32_t itemId, int32_t count) {
    if (count <= 0) return;
    double now = NowSeconds();
    PktSharedItem pkt{};
    bool isHost = false;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        if (st.mode == SessionMode::Offline || !st.settings.sharedItems) return;
        isHost = (st.mode == SessionMode::P2PHost);
        pkt.hdr.type = static_cast<uint8_t>(PacketType::SharedItemGrant);
        pkt.hdr.senderSlot = st.localSlot;
        pkt.hdr.seq = NextSeq();
        pkt.itemId = itemId;
        pkt.count = count;
        pkt.sourceSlot = st.localSlot;
    }
    if (isHost) {
        challenges::OnSharedItemGranted(now);
    }
    SendToHostOrBroadcast(&pkt, sizeof(pkt));
}

void NetManager::SendChallengeEvent(ChallengeEventKind kind) {
    double now = NowSeconds();
    bool isHost = false;
    uint8_t localSlot = 0;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        if (st.mode == SessionMode::Offline) return;
        isHost = (st.mode == SessionMode::P2PHost);
        localSlot = st.localSlot;
    }

    if (isHost) {
        if (kind == ChallengeEventKind::EnemyKilled) challenges::OnEnemyKilled(now);
        else if (kind == ChallengeEventKind::BossKilled) challenges::OnBossKilled(now);
        else if (kind == ChallengeEventKind::PlayerDied) challenges::OnPlayerDied(localSlot, now);
    }

    PktChallengeEvent pkt{};
    pkt.hdr.type = static_cast<uint8_t>(PacketType::ChallengeEvent);
    pkt.hdr.senderSlot = localSlot;
    pkt.hdr.seq = NextSeq();
    pkt.kind = static_cast<uint8_t>(kind);
    if (isHost) {
        pkt.kind = static_cast<uint8_t>(ChallengeEventKind::FullProgressSync);
        pkt.completedMask = challenges::GetCompletedMask();
        pkt.failedMask = challenges::GetFailedMask();
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        pkt.teamKills = st.teamKills;
        pkt.teamBossKills = st.teamBossKills;
        pkt.teamSharedItems = st.teamSharedItems;
        pkt.runAliveSeconds = st.runAliveSeconds;
        pkt.squadCloseSeconds = st.squadCloseSeconds;
    }
    SendToHostOrBroadcast(&pkt, sizeof(pkt));
}

void NetManager::SendMapPing(const Vec3& pos) {
    double now = NowSeconds();
    PktMapPing pkt{};
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        auto& lp = st.players[st.localSlot];
        lp.hasPing = true;
        lp.pingPos = pos;
        lp.pingExpireTime = now + 12.0;
        if (st.mode == SessionMode::Offline) return;

        pkt.hdr.type = static_cast<uint8_t>(PacketType::MapPing);
        pkt.hdr.senderSlot = st.localSlot;
        pkt.hdr.seq = NextSeq();
        pkt.slot = st.localSlot;
        pkt.posX = pos.x;
        pkt.posY = pos.y;
        pkt.posZ = pos.z;
    }
    SendToHostOrBroadcast(&pkt, sizeof(pkt));
}

void NetManager::SendChatMessage(const std::string& text) {
    if (text.empty()) return;
    double now = NowSeconds();
    PktChatMessage pkt{};
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        std::string sender = ModConfig::Get().playerName;
        st.PushChatLocked(sender, text, now);
        if (st.mode == SessionMode::Offline) return;

        pkt.hdr.type = static_cast<uint8_t>(PacketType::ChatMessage);
        pkt.hdr.senderSlot = st.localSlot;
        pkt.hdr.seq = NextSeq();
        CopyFixedStr(pkt.sender, sizeof(pkt.sender), sender);
        CopyFixedStr(pkt.text, sizeof(pkt.text), text);
    }
    SendToHostOrBroadcast(&pkt, sizeof(pkt));
}

void NetManager::SendVoiceFrame(const uint8_t* adpcmData, uint16_t bytes, uint32_t voiceSeq) {
    if (!adpcmData || bytes == 0 || bytes > kVoiceAdpcmBytes) return;
    PktVoiceFrame pkt{};
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        if (st.mode == SessionMode::Offline) return;
        pkt.hdr.type = static_cast<uint8_t>(PacketType::VoiceFrame);
        pkt.hdr.senderSlot = st.localSlot;
        pkt.hdr.seq = NextSeq();
        pkt.speakerSlot = st.localSlot;
        pkt.codec = 1;
        pkt.payloadBytes = bytes;
        pkt.voiceSeq = voiceSeq;
    }
    std::memcpy(pkt.payload, adpcmData, bytes);
    SendToHostOrBroadcast(&pkt, sizeof(pkt));
}

void NetManager::WorkerLoop() {
    uint8_t buf[2048];
    while (m_running.load()) {
        double now = NowSeconds();
        {
            std::lock_guard<std::mutex> netLock(m_netMutex);
            // 1. Drain game session UDP socket
            if (m_sock != INVALID_SOCKET) {
                for (int i = 0; i < 64; ++i) {
                    sockaddr_in from{};
                    int fromLen = sizeof(from);
                    int n = recvfrom(m_sock, reinterpret_cast<char*>(buf), sizeof(buf), 0,
                                     reinterpret_cast<sockaddr*>(&from), &fromLen);
                    if (n <= 0) break;
                    HandleSessionPacket(buf, n, from, now);
                }
            }
            // 2. Drain built-in P2P LAN discovery socket
            if (m_discoverySock != INVALID_SOCKET) {
                for (int i = 0; i < 16; ++i) {
                    sockaddr_in from{};
                    int fromLen = sizeof(from);
                    int n = recvfrom(m_discoverySock, reinterpret_cast<char*>(buf), sizeof(buf), 0,
                                     reinterpret_cast<sockaddr*>(&from), &fromLen);
                    if (n <= 0) break;
                    HandleDiscoveryPacket(buf, n, from, now);
                }
            }
            TickHousekeeping(now);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
}

void NetManager::TickHousekeeping(double now) {
    SessionMode mode = SessionMode::Offline;
    uint8_t mySlot = 0;
    bool isPublic = false;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        mode = st.mode;
        mySlot = st.localSlot;
        isPublic = st.activeLobbyPublic;

        for (auto& p : st.players) {
            if (p.hasPing && now > p.pingExpireTime) {
                p.hasPing = false;
            }
        }
        // Expire stale P2P LAN browser entries after 12 seconds
        st.lobbyBrowser.erase(
            std::remove_if(st.lobbyBrowser.begin(), st.lobbyBrowser.end(),
                           [now](const LobbySummary& l) { return (now - l.lastSeen) > 12.0; }),
            st.lobbyBrowser.end()
        );
    }

    if (mode == SessionMode::Offline) return;

    // 1. Session Heartbeats (1 Hz) & peer timeout check
    if (now - m_lastHeartbeat >= 1.0) {
        m_lastHeartbeat = now;
        PktHeartbeat hb{};
        hb.hdr.type = static_cast<uint8_t>(PacketType::Heartbeat);
        hb.hdr.senderSlot = mySlot;
        hb.hdr.seq = NextSeq();
        hb.timestampMs = NowMillis();
        BroadcastSessionPacket(&hb, sizeof(hb));

        if (mode == SessionMode::P2PHost) {
            for (uint8_t s = 1; s < kMaxPlayers; ++s) {
                if (m_peers[s].connected && (now - m_peers[s].lastSeen > 10.0)) {
                    m_peers[s] = RemotePeer{};
                    auto& st = CoopState::Get();
                    std::lock_guard<std::mutex> lock(st.mutex);
                    std::string leftName = st.players[s].name;
                    st.players[s].active = false;
                    st.PushToastLocked(leftName + " timed out", now, 0xFF88AAFF);
                }
            }
        }
    }

    // 2. Periodic public P2P LAN lobby beacon (every 2.5 seconds)
    if (mode == SessionMode::P2PHost && isPublic && (now - m_lastLanBeacon >= 2.5)) {
        m_lastLanBeacon = now;
        sockaddr_in bcast{};
        bcast.sin_family = AF_INET;
        bcast.sin_addr.s_addr = htonl(INADDR_BROADCAST);
        bcast.sin_port = htons(ModConfig::Get().discoveryPort);
        SendLanBeacon(bcast);
    }

    // 3. Host authoritative Co-op Challenge progress sync (1 Hz)
    if (mode == SessionMode::P2PHost && (now - m_lastChallengeSync >= 1.0)) {
        m_lastChallengeSync = now;
        PktChallengeEvent sync{};
        sync.hdr.type = static_cast<uint8_t>(PacketType::ChallengeEvent);
        sync.hdr.senderSlot = 0;
        sync.hdr.seq = NextSeq();
        sync.kind = static_cast<uint8_t>(ChallengeEventKind::FullProgressSync);
        sync.completedMask = challenges::GetCompletedMask();
        sync.failedMask = challenges::GetFailedMask();
        {
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> lock(st.mutex);
            sync.teamKills = st.teamKills;
            sync.teamBossKills = st.teamBossKills;
            sync.teamSharedItems = st.teamSharedItems;
            sync.runAliveSeconds = st.runAliveSeconds;
            sync.squadCloseSeconds = st.squadCloseSeconds;
        }
        BroadcastSessionPacket(&sync, sizeof(sync));
    }
}

void NetManager::HandleDiscoveryPacket(const uint8_t* buf, int len, const sockaddr_in& from, double now) {
    if (len < static_cast<int>(sizeof(PacketHeader))) return;
    const auto* hdr = reinterpret_cast<const PacketHeader*>(buf);
    if (hdr->magic != kProtocolMagic || hdr->version != kProtocolVersion) return;

    auto pType = static_cast<PacketType>(hdr->type);
    if (pType == PacketType::LanDiscoveryReq) {
        // Reply directly to the discovering peer with our active public lobby info
        SendLanBeacon(from);
    } else if (pType == PacketType::LanLobbyBeacon && len >= static_cast<int>(sizeof(PktLanLobbyBeacon))) {
        const auto* b = reinterpret_cast<const PktLanLobbyBeacon*>(buf);
        std::string hostIp = Ipv4ToString(from.sin_addr.s_addr);

        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);

        // Update existing entry or insert new discovered P2P lobby
        for (auto& existing : st.lobbyBrowser) {
            if (existing.hostIp == hostIp && existing.hostPort == b->hostPort) {
                existing.name = ReadFixedStr(b->lobbyName, sizeof(b->lobbyName));
                existing.hostName = ReadFixedStr(b->hostName, sizeof(b->hostName));
                existing.playerCount = b->playerCount;
                existing.maxPlayers = b->maxPlayers;
                existing.sharedXp = (b->flags & 1) != 0;
                existing.sharedItems = (b->flags & 2) != 0;
                existing.challenges = (b->flags & 4) != 0;
                existing.lastSeen = now;
                st.lastLobbyListTime = now;
                return;
            }
        }

        LobbySummary summary;
        summary.hostIp = hostIp;
        summary.hostPort = b->hostPort;
        summary.name = ReadFixedStr(b->lobbyName, sizeof(b->lobbyName));
        summary.hostName = ReadFixedStr(b->hostName, sizeof(b->hostName));
        summary.playerCount = b->playerCount;
        summary.maxPlayers = b->maxPlayers;
        summary.sharedXp = (b->flags & 1) != 0;
        summary.sharedItems = (b->flags & 2) != 0;
        summary.challenges = (b->flags & 4) != 0;
        summary.lastSeen = now;
        st.lobbyBrowser.push_back(std::move(summary));
        st.lastLobbyListTime = now;
    }
}

void NetManager::HandleSessionPacket(const uint8_t* buf, int len, const sockaddr_in& from, double now) {
    if (len < static_cast<int>(sizeof(PacketHeader))) return;
    const auto* hdr = reinterpret_cast<const PacketHeader*>(buf);
    if (hdr->magic != kProtocolMagic || hdr->version != kProtocolVersion) return;

    auto pType = static_cast<PacketType>(hdr->type);

    SessionMode mode = SessionMode::Offline;
    uint8_t localSlot = 0;
    uint16_t requiredPin = 0;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        mode = st.mode;
        localSlot = st.localSlot;
        requiredPin = st.activeLobbyPin;
    }
    bool isHost = (mode == SessionMode::P2PHost);

    if (isHost && hdr->senderSlot > 0 && hdr->senderSlot < kMaxPlayers && m_peers[hdr->senderSlot].connected) {
        m_peers[hdr->senderSlot].lastSeen = now;
    }

    switch (pType) {
        case PacketType::JoinRequest: {
            if (!isHost || len < static_cast<int>(sizeof(PktJoinRequest))) return;
            const auto* req = reinterpret_cast<const PktJoinRequest*>(buf);

            // Enforce private lobby PIN when lobby is private
            if (requiredPin != 0 && req->lobbyPin != requiredPin) {
                PktJoinReject rej{};
                rej.hdr.type = static_cast<uint8_t>(PacketType::JoinReject);
                rej.hdr.seq = NextSeq();
                CopyFixedStr(rej.reason, sizeof(rej.reason), "Private lobby: valid P2P Invite Code required");
                SendRawTo(m_sock, &rej, sizeof(rej), from);
                return;
            }

            uint8_t assigned = 0;
            for (uint8_t s = 1; s < kMaxPlayers; ++s) {
                if (m_peers[s].connected && SameEndpoint(m_peers[s].addr, from)) {
                    assigned = s;
                    break;
                }
            }
            if (assigned == 0) {
                for (uint8_t s = 1; s < kMaxPlayers; ++s) {
                    if (!m_peers[s].connected) {
                        assigned = s;
                        break;
                    }
                }
            }

            if (assigned == 0) {
                PktJoinReject rej{};
                rej.hdr.type = static_cast<uint8_t>(PacketType::JoinReject);
                rej.hdr.seq = NextSeq();
                CopyFixedStr(rej.reason, sizeof(rej.reason), "Lobby is full (max 4 players)");
                SendRawTo(m_sock, &rej, sizeof(rej), from);
                return;
            }

            m_peers[assigned].connected = true;
            m_peers[assigned].slot = assigned;
            m_peers[assigned].addr = from;
            m_peers[assigned].lastSeen = now;

            std::string joinName = ReadFixedStr(req->playerName, sizeof(req->playerName));
            PktJoinAccept acc{};
            acc.hdr.type = static_cast<uint8_t>(PacketType::JoinAccept);
            acc.hdr.senderSlot = 0;
            acc.hdr.seq = NextSeq();
            acc.assignedSlot = assigned;
            {
                auto& st = CoopState::Get();
                std::lock_guard<std::mutex> lock(st.mutex);
                st.players[assigned] = PlayerState{};
                st.players[assigned].active = true;
                st.players[assigned].slot = assigned;
                st.players[assigned].name = joinName;
                st.players[assigned].characterId = req->characterId;
                st.players[assigned].lastPacketTime = now;

                acc.sharedXp = st.settings.sharedXp ? 1 : 0;
                acc.sharedItems = st.settings.sharedItems ? 1 : 0;
                acc.challengesEnabled = st.settings.coopChallengesEnabled ? 1 : 0;
                acc.challengeMask = st.settings.enabledChallengeMask;
                acc.mapSeed = st.settings.sharedMapSeed;
                CopyFixedStr(acc.hostName, sizeof(acc.hostName), st.players[0].name);
                CopyFixedStr(acc.lobbyName, sizeof(acc.lobbyName), st.activeLobbyName);
                st.PushToastLocked(joinName + " joined the P2P squad!", now, 0xFF66FF99);
            }
            SendSessionPacketToSlot(assigned, &acc, sizeof(acc));
            log::Info("Accepted P2P player '%s' into slot %u", joinName.c_str(), assigned);
            break;
        }

        case PacketType::JoinAccept: {
            if (isHost || len < static_cast<int>(sizeof(PktJoinAccept))) return;
            const auto* acc = reinterpret_cast<const PktJoinAccept*>(buf);
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> lock(st.mutex);
            st.localSlot = acc->assignedSlot;
            st.settings.sharedXp = acc->sharedXp != 0;
            st.settings.sharedItems = acc->sharedItems != 0;
            st.settings.coopChallengesEnabled = acc->challengesEnabled != 0;
            st.settings.enabledChallengeMask = acc->challengeMask;
            st.settings.sharedMapSeed = acc->mapSeed;
            st.activeLobbyName = ReadFixedStr(acc->lobbyName, sizeof(acc->lobbyName));

            st.players[0].active = true;
            st.players[0].isHost = true;
            st.players[0].slot = 0;
            st.players[0].name = ReadFixedStr(acc->hostName, sizeof(acc->hostName));

            st.players[st.localSlot].active = true;
            st.players[st.localSlot].slot = st.localSlot;
            st.players[st.localSlot].name = ModConfig::Get().playerName;

            st.connectionStatus = "Connected P2P to '" + st.activeLobbyName +
                                  "' (Slot " + std::to_string(st.localSlot + 1) + "/4)";
            st.PushToastLocked("Joined " + st.players[0].name + "'s co-op squad!", now, 0xFF66FF99);
            break;
        }

        case PacketType::JoinReject: {
            if (isHost || len < static_cast<int>(sizeof(PktJoinReject))) return;
            const auto* rej = reinterpret_cast<const PktJoinReject*>(buf);
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> lock(st.mutex);
            st.ResetSessionLocked();
            st.connectionStatus = "Join rejected: " + ReadFixedStr(rej->reason, sizeof(rej->reason));
            break;
        }

        case PacketType::Leave: {
            uint8_t slot = hdr->senderSlot;
            if (slot >= kMaxPlayers) return;
            if (isHost && slot > 0) {
                m_peers[slot] = RemotePeer{};
                BroadcastSessionPacket(buf, static_cast<uint16_t>(len), slot);
            }
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> lock(st.mutex);
            if (!isHost && slot == 0) {
                st.ResetSessionLocked();
                st.connectionStatus = "Host ended the P2P session";
                st.PushToastLocked("Host disconnected", now, 0xFF6688FF);
            } else if (slot != st.localSlot) {
                std::string leftName = st.players[slot].name;
                st.players[slot].active = false;
                st.PushToastLocked(leftName + " left the squad", now, 0xFF88AAFF);
            }
            break;
        }

        case PacketType::Heartbeat: {
            if (len < static_cast<int>(sizeof(PktHeartbeat))) return;
            const auto* hb = reinterpret_cast<const PktHeartbeat*>(buf);
            PktHeartbeat ack = *hb;
            ack.hdr.type = static_cast<uint8_t>(PacketType::HeartbeatAck);
            ack.hdr.senderSlot = localSlot;
            if (isHost) SendSessionPacketToSlot(hdr->senderSlot, &ack, sizeof(ack));
            else SendSessionPacketToSlot(0, &ack, sizeof(ack));
            break;
        }

        case PacketType::HeartbeatAck: {
            if (len < static_cast<int>(sizeof(PktHeartbeat))) return;
            const auto* ack = reinterpret_cast<const PktHeartbeat*>(buf);
            uint64_t rtt = NowMillis() - ack->timestampMs;
            uint8_t s = hdr->senderSlot;
            if (s < kMaxPlayers) {
                auto& st = CoopState::Get();
                std::lock_guard<std::mutex> lock(st.mutex);
                st.players[s].pingMs = static_cast<uint32_t>(rtt);
            }
            break;
        }

        case PacketType::PlayerStateSync: {
            if (len < static_cast<int>(sizeof(PktPlayerState))) return;
            const auto* ps = reinterpret_cast<const PktPlayerState*>(buf);
            if (ps->slot >= kMaxPlayers || ps->slot == localSlot) return;

            {
                auto& st = CoopState::Get();
                std::lock_guard<std::mutex> lock(st.mutex);
                auto& p = st.players[ps->slot];
                p.active = true;
                p.slot = ps->slot;
                p.isDead = (ps->flags & 1) != 0;
                p.inRun = (ps->flags & 2) != 0;
                p.isHost = (ps->flags & 4) != 0;
                p.characterId = ps->characterId;
                p.position = Vec3{ps->posX, ps->posY, ps->posZ};
                p.yawDegrees = ps->yawDeg;
                p.hp = ps->hp;
                p.maxHp = ps->maxHp;
                p.shield = ps->shield;
                p.maxShield = ps->maxShield;
                p.level = ps->level;
                p.xp = ps->xp;
                p.kills = ps->kills;
                p.name = ReadFixedStr(ps->playerName, sizeof(ps->playerName));
                p.lastPacketTime = now;
                st.ExpandMapBoundsLocked(p.position);
            }
            if (isHost) {
                BroadcastSessionPacket(buf, static_cast<uint16_t>(len), ps->slot);
            }
            break;
        }

        case PacketType::SettingsSync: {
            if (isHost || len < static_cast<int>(sizeof(PktSettingsSync))) return;
            const auto* s = reinterpret_cast<const PktSettingsSync*>(buf);
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> lock(st.mutex);
            st.settings.sharedXp = s->sharedXp != 0;
            st.settings.sharedItems = s->sharedItems != 0;
            st.settings.coopChallengesEnabled = s->challengesEnabled != 0;
            st.settings.enabledChallengeMask = s->challengeMask;
            st.settings.sharedMapSeed = s->mapSeed;
            st.PushToastLocked("Host updated co-op settings", now, 0xFFFFDD66);
            break;
        }

        case PacketType::SharedXpGrant: {
            if (len < static_cast<int>(sizeof(PktSharedXp))) return;
            const auto* xp = reinterpret_cast<const PktSharedXp*>(buf);
            if (xp->sourceSlot == localSlot) return;

            {
                auto& st = CoopState::Get();
                std::lock_guard<std::mutex> lock(st.mutex);
                if (st.settings.sharedXp && xp->amount > 0) {
                    st.pendingXpQueue.push_back(PendingRemoteXp{xp->amount, xp->sourceSlot});
                }
            }
            if (isHost) {
                BroadcastSessionPacket(buf, static_cast<uint16_t>(len), xp->sourceSlot);
            }
            break;
        }

        case PacketType::SharedItemGrant: {
            if (len < static_cast<int>(sizeof(PktSharedItem))) return;
            const auto* it = reinterpret_cast<const PktSharedItem*>(buf);
            if (it->sourceSlot == localSlot) return;

            {
                auto& st = CoopState::Get();
                std::lock_guard<std::mutex> lock(st.mutex);
                if (st.settings.sharedItems && it->count > 0) {
                    st.pendingItemQueue.push_back(PendingRemoteItem{it->itemId, it->count, it->sourceSlot});
                    std::string fromName = (it->sourceSlot < kMaxPlayers) ? st.players[it->sourceSlot].name : "Friend";
                    st.PushToastLocked(fromName + " shared: " + std::string(game::ItemName(it->itemId)),
                                       now, 0xFFFFCC44);
                }
            }
            if (isHost) {
                challenges::OnSharedItemGranted(now);
                BroadcastSessionPacket(buf, static_cast<uint16_t>(len), it->sourceSlot);
            }
            break;
        }

        case PacketType::ChallengeEvent: {
            if (len < static_cast<int>(sizeof(PktChallengeEvent))) return;
            const auto* ev = reinterpret_cast<const PktChallengeEvent*>(buf);
            auto kind = static_cast<ChallengeEventKind>(ev->kind);
            if (isHost) {
                if (kind == ChallengeEventKind::EnemyKilled) challenges::OnEnemyKilled(now);
                else if (kind == ChallengeEventKind::BossKilled) challenges::OnBossKilled(now);
                else if (kind == ChallengeEventKind::PlayerDied) challenges::OnPlayerDied(hdr->senderSlot, now);
            } else if (kind == ChallengeEventKind::FullProgressSync) {
                challenges::ApplyNetworkSync(ev->completedMask, ev->failedMask,
                                             ev->teamKills, ev->teamBossKills,
                                             ev->teamSharedItems, ev->runAliveSeconds,
                                             ev->squadCloseSeconds, now);
            } else if (kind == ChallengeEventKind::RunStarted) {
                challenges::ResetForNewRun();
            }
            break;
        }

        case PacketType::MapPing: {
            if (len < static_cast<int>(sizeof(PktMapPing))) return;
            const auto* mp = reinterpret_cast<const PktMapPing*>(buf);
            if (mp->slot >= kMaxPlayers || mp->slot == localSlot) return;

            {
                auto& st = CoopState::Get();
                std::lock_guard<std::mutex> lock(st.mutex);
                auto& p = st.players[mp->slot];
                p.hasPing = true;
                p.pingPos = Vec3{mp->posX, mp->posY, mp->posZ};
                p.pingExpireTime = now + 12.0;
                st.PushToastLocked(p.name + " pinged the map!", now, 0xFF66EEFF);
            }
            if (isHost) {
                BroadcastSessionPacket(buf, static_cast<uint16_t>(len), mp->slot);
            }
            break;
        }

        case PacketType::ChatMessage: {
            if (len < static_cast<int>(sizeof(PktChatMessage))) return;
            const auto* cm = reinterpret_cast<const PktChatMessage*>(buf);
            if (hdr->senderSlot == localSlot) return;

            std::string sender = ReadFixedStr(cm->sender, sizeof(cm->sender));
            std::string text = ReadFixedStr(cm->text, sizeof(cm->text));
            {
                auto& st = CoopState::Get();
                std::lock_guard<std::mutex> lock(st.mutex);
                st.PushChatLocked(sender, text, now);
                st.PushToastLocked(sender + ": " + text, now, 0xFFFFFFFF);
            }
            if (isHost) {
                BroadcastSessionPacket(buf, static_cast<uint16_t>(len), hdr->senderSlot);
            }
            break;
        }

        case PacketType::VoiceFrame: {
            if (len < static_cast<int>(sizeof(PktVoiceFrame))) return;
            const auto* vf = reinterpret_cast<const PktVoiceFrame*>(buf);
            if (vf->speakerSlot >= kMaxPlayers || vf->speakerSlot == localSlot) return;

            voice::VoiceChat::Get().PushIncomingVoiceFrame(vf->speakerSlot, vf->payload, vf->payloadBytes);
            if (isHost) {
                BroadcastSessionPacket(buf, static_cast<uint16_t>(len), vf->speakerSlot);
            }
            break;
        }

        default:
            break;
    }
}

} // namespace mbcoop::net
