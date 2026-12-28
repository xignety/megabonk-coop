#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace mbcoop {

static constexpr uint8_t kMaxPlayers = 4;

enum class SessionMode : uint8_t {
    Offline = 0,
    P2PHost = 1,
    P2PClient = 2
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct CoopSettings {
    bool sharedXp = true;
    bool sharedItems = true;
    bool coopChallengesEnabled = true;
    uint32_t enabledChallengeMask = 0xFF; // Bitmask of 8 co-op challenges
    int32_t sharedMapSeed = 133742;
};

struct PlayerState {
    bool active = false;
    bool isHost = false;
    uint8_t slot = 0; // 0..3
    std::string name = "Player";

    // Transform & gameplay state
    Vec3 position{};
    float yawDegrees = 0.0f;
    int32_t characterId = 0;
    float hp = 100.0f;
    float maxHp = 100.0f;
    float shield = 0.0f;
    float maxShield = 0.0f;
    int32_t level = 1;
    int32_t xp = 0;
    int32_t kills = 0;
    bool isDead = false;
    bool inRun = false;

    // Map ping (optional marker dropped by player on map)
    bool hasPing = false;
    Vec3 pingPos{};
    double pingExpireTime = 0.0;

    // Voice chat state (local per-peer controls)
    bool speaking = false;
    bool mutedLocally = false;
    float localVolume = 1.0f;
    float voiceLevel = 0.0f;

    // Connection telemetry
    uint32_t pingMs = 0;
    double lastPacketTime = 0.0;
};

struct LobbySummary {
    std::string hostIp;
    uint16_t hostPort = 27770;
    std::string name;
    std::string hostName;
    uint8_t playerCount = 1;
    uint8_t maxPlayers = kMaxPlayers;
    bool sharedXp = true;
    bool sharedItems = true;
    bool challenges = true;
    double lastSeen = 0.0;
};

struct CoopChallengeProgress {
    uint8_t id = 0;
    std::string title;
    std::string description;
    uint32_t current = 0;
    uint32_t target = 1;
    bool enabled = true;
    bool completed = false;
    bool failed = false;
};

struct ToastNotification {
    std::string text;
    double expireTime = 0.0;
    uint32_t rgbaColor = 0xFFFFFFFF;
};

struct ChatMessage {
    std::string sender;
    std::string text;
    double timestamp = 0.0;
};

struct PendingRemoteXp {
    int32_t amount = 0;
    uint8_t sourceSlot = 0;
};

struct PendingRemoteItem {
    int32_t itemId = 0;
    int32_t count = 1;
    uint8_t sourceSlot = 0;
};

class CoopState {
public:
    static CoopState& Get() {
        static CoopState instance;
        return instance;
    }

    std::mutex mutex;

    SessionMode mode = SessionMode::Offline;
    uint8_t localSlot = 0;
    std::string connectionStatus = "Offline";

    // Built-in P2P Lobby info (zero dedicated server)
    std::string activeLobbyName;
    bool activeLobbyPublic = true;
    uint16_t activeLobbyPin = 0;
    uint16_t activeHostPort = 27770;
    std::string p2pInternetCode;   // Shareable code with public IP:Port + PIN
    std::string p2pLanCode;        // Shareable code with LAN/VPN IP:Port + PIN
    std::string natStatus = "Idle";

    CoopSettings settings{};
    std::array<PlayerState, kMaxPlayers> players{};

    // World bounds observed from players/map for auto-scaling the full map
    float mapMinX = -150.0f;
    float mapMaxX = 150.0f;
    float mapMinZ = -150.0f;
    float mapMaxZ = 150.0f;
    bool hasBossPosition = false;
    Vec3 bossPosition{};

    // Built-in P2P LAN / Virtual-LAN Lobby Browser
    std::vector<LobbySummary> lobbyBrowser;
    double lastLobbyListTime = 0.0;

    // Co-op challenges
    std::vector<CoopChallengeProgress> challenges;
    uint32_t teamKills = 0;
    uint32_t teamBossKills = 0;
    uint32_t teamSharedItems = 0;
    float runAliveSeconds = 0.0f;
    float squadCloseSeconds = 0.0f;
    bool anyPlayerDiedThisRun = false;

    // Pending actions to execute safely on Unity's main thread inside MyPlayer::Update
    std::deque<PendingRemoteXp> pendingXpQueue;
    std::deque<PendingRemoteItem> pendingItemQueue;

    // UI notifications & chat
    std::deque<ToastNotification> toasts;
    std::deque<ChatMessage> chatLog;

    // Hook telemetry & live game UI screen state (drives native integrated UI)
    bool il2cppReady = false;
    bool hooksInstalled = false;
    bool inMainMenu = true;          // True while on MainMenu
    bool in3DCampfireLobby = false;  // True while inside our 3D Megabonk Campfire Multiplayer Lobby
    bool nativeCharRowDocked = false;// True when Megabonk's real CharacterMenu portraits are docked at bottom
    bool nativeLobbyUiActive = false;// True when real cloned Megabonk native lobby buttons are active
    bool isGamePaused = false;       // True while PauseUi is open during a run
    bool pauseMapActive = false;     // True when player opens Pause Menu's Map tab
    bool fullMapOpen = false;        // True when Megabonk's existing FullMap is open
    std::string hookSummary = "Waiting for GameAssembly.dll...";

    // Pending actions requested from UI (executed safely on Unity main thread in MenuCamera::Update)
    bool requestEnterCampfireLobby = false;
    bool requestExitCampfireLobby = false;
    bool requestLaunchMapSelect = false;
    int32_t requestedLocalCharacter = -1;

    // Projected screen coordinates for the 4 standing 3D characters in the Play Lobby
    std::array<bool, kMaxPlayers> lobbySlotVisible{};
    std::array<float, kMaxPlayers> lobbySlotScreenX{};
    std::array<float, kMaxPlayers> lobbySlotScreenY{};

    // Projected viewport coordinates (0..1) of teammates & pings on Megabonk's existing FullMap
    std::array<bool, kMaxPlayers> fullMapFriendVisible{};
    std::array<float, kMaxPlayers> fullMapFriendVpX{};
    std::array<float, kMaxPlayers> fullMapFriendVpY{};
    std::array<bool, kMaxPlayers> fullMapPingVisible{};
    std::array<float, kMaxPlayers> fullMapPingVpX{};
    std::array<float, kMaxPlayers> fullMapPingVpY{};

    void ResetSessionLocked() {
        mode = SessionMode::Offline;
        localSlot = 0;
        connectionStatus = "Offline";
        activeLobbyName.clear();
        activeLobbyPublic = true;
        activeLobbyPin = 0;
        p2pInternetCode.clear();
        p2pLanCode.clear();
        natStatus = "Idle";
        for (uint8_t i = 0; i < kMaxPlayers; ++i) {
            players[i] = PlayerState{};
            players[i].slot = i;
        }
        pendingXpQueue.clear();
        pendingItemQueue.clear();
        teamKills = 0;
        teamBossKills = 0;
        teamSharedItems = 0;
        runAliveSeconds = 0.0f;
        squadCloseSeconds = 0.0f;
        anyPlayerDiedThisRun = false;
    }

    void PushToastLocked(const std::string& msg, double nowSec, uint32_t color = 0xFF7CE8FF) {
        toasts.push_back(ToastNotification{msg, nowSec + 5.0, color});
        if (toasts.size() > 8) {
            toasts.pop_front();
        }
    }

    void PushChatLocked(const std::string& sender, const std::string& text, double nowSec) {
        chatLog.push_back(ChatMessage{sender, text, nowSec});
        if (chatLog.size() > 40) {
            chatLog.pop_front();
        }
    }

    void ExpandMapBoundsLocked(const Vec3& p) {
        if (p.x - 40.0f < mapMinX) mapMinX = p.x - 40.0f;
        if (p.x + 40.0f > mapMaxX) mapMaxX = p.x + 40.0f;
        if (p.z - 40.0f < mapMinZ) mapMinZ = p.z - 40.0f;
        if (p.z + 40.0f > mapMaxZ) mapMaxZ = p.z + 40.0f;
    }
};

} // namespace mbcoop
