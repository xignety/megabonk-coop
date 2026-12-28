#pragma once

#include <cstdint>

namespace mbcoop::net {

static constexpr uint32_t kProtocolMagic = 0x4D424350; // "MBCP" (MegaBonk Co-op Protocol)
static constexpr uint16_t kProtocolVersion = 2;        // Pure Peer-to-Peer v2
static constexpr uint8_t kMaxCoopPlayers = 4;
static constexpr uint16_t kMaxPacketBytes = 1200;

enum class PacketType : uint8_t {
    // --- Peer-to-Peer Session Packets ---
    JoinRequest      = 1,   // Client -> Host: join session (with optional private lobby PIN)
    JoinAccept       = 2,   // Host -> Client: assigns slot, sends CoopSettings, map seed & lobby name
    JoinReject       = 3,   // Host -> Client: lobby full, invalid PIN, or version mismatch
    Leave            = 4,   // Peer -> Host/All: graceful disconnect
    Heartbeat        = 5,   // Keepalive + RTT measurement
    HeartbeatAck     = 6,   // Echoes timestamp for RTT
    PlayerStateSync  = 7,   // 20 Hz transform, HP, shield, level, XP, character, alive/run flags
    SettingsSync     = 8,   // Host -> Clients: toggles (Shared XP, Shared Items, Co-op Challenges, seed)
    SharedXpGrant    = 9,   // Peer -> Host -> Squad: XP gained to share
    SharedItemGrant  = 10,  // Peer -> Host -> Squad: EItem + count gained to share
    ChallengeEvent   = 11,  // Enemy kill / boss kill / challenge state sync
    MapPing          = 12,  // Player drops a ping waypoint on the map
    ChatMessage      = 13,  // In-game text chat
    VoiceFrame       = 14,  // IMA-ADPCM encoded 20 ms mono 16 kHz voice frame

    // --- Built-in Peer-to-Peer LAN / Virtual-LAN Lobby Discovery (UDP Broadcast) ---
    LanDiscoveryReq  = 30,  // Broadcast by any player refreshing the P2P Lobby Browser
    LanLobbyBeacon   = 31   // Replied by active public P2P Hosts (no dedicated server!)
};

#pragma pack(push, 1)

struct PacketHeader {
    uint32_t magic = kProtocolMagic;
    uint16_t version = kProtocolVersion;
    uint8_t type = 0;
    uint8_t senderSlot = 0;
    uint32_t seq = 0;
};

struct PktJoinRequest {
    PacketHeader hdr;
    uint16_t lobbyPin;      // 0 for public/direct, or decoded PIN from private P2P Invite Code
    uint16_t reserved;
    char playerName[24];
    int32_t characterId;
};

struct PktJoinAccept {
    PacketHeader hdr;
    uint8_t assignedSlot;
    uint8_t sharedXp;
    uint8_t sharedItems;
    uint8_t challengesEnabled;
    uint32_t challengeMask;
    int32_t mapSeed;
    char hostName[24];
    char lobbyName[32];
};

struct PktJoinReject {
    PacketHeader hdr;
    char reason[48];
};

struct PktHeartbeat {
    PacketHeader hdr;
    uint64_t timestampMs;
};

struct PktPlayerState {
    PacketHeader hdr;
    uint8_t slot;
    uint8_t flags; // bit0=isDead, bit1=inRun, bit2=isHost
    int16_t characterId;
    float posX;
    float posY;
    float posZ;
    float yawDeg;
    float hp;
    float maxHp;
    float shield;
    float maxShield;
    int32_t level;
    int32_t xp;
    int32_t kills;
    char playerName[24];
};

struct PktSettingsSync {
    PacketHeader hdr;
    uint8_t sharedXp;
    uint8_t sharedItems;
    uint8_t challengesEnabled;
    uint8_t reserved;
    uint32_t challengeMask;
    int32_t mapSeed;
};

struct PktSharedXp {
    PacketHeader hdr;
    int32_t amount;
    uint8_t sourceSlot;
};

struct PktSharedItem {
    PacketHeader hdr;
    int32_t itemId;
    int32_t count;
    uint8_t sourceSlot;
};

enum class ChallengeEventKind : uint8_t {
    EnemyKilled = 1,
    BossKilled = 2,
    RunStarted = 3,
    PlayerDied = 4,
    FullProgressSync = 5
};

struct PktChallengeEvent {
    PacketHeader hdr;
    uint8_t kind;
    uint8_t completedMask;
    uint8_t failedMask;
    uint8_t reserved;
    uint32_t teamKills;
    uint32_t teamBossKills;
    uint32_t teamSharedItems;
    float runAliveSeconds;
    float squadCloseSeconds;
};

struct PktMapPing {
    PacketHeader hdr;
    uint8_t slot;
    float posX;
    float posY;
    float posZ;
};

struct PktChatMessage {
    PacketHeader hdr;
    char sender[24];
    char text[128];
};

// 20 ms @ 16 kHz mono = 320 samples -> 160 bytes ADPCM + 4 byte predictor header
static constexpr uint16_t kVoiceSamplesPerFrame = 320;
static constexpr uint16_t kVoiceAdpcmBytes = 164;

struct PktVoiceFrame {
    PacketHeader hdr;
    uint8_t speakerSlot;
    uint8_t codec; // 1 = IMA-ADPCM 16kHz mono
    uint16_t payloadBytes;
    uint32_t voiceSeq;
    uint8_t payload[kVoiceAdpcmBytes];
};

// --- Built-in P2P Discovery Wire Packets ---

struct PktLanDiscoveryReq {
    PacketHeader hdr;
};

struct PktLanLobbyBeacon {
    PacketHeader hdr;
    uint16_t hostPort;
    uint8_t playerCount;
    uint8_t maxPlayers;
    uint8_t flags; // bit0=sharedXp, bit1=sharedItems, bit2=challenges
    char lobbyName[32];
    char hostName[24];
};

#pragma pack(pop)

} // namespace mbcoop::net
