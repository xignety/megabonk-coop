#pragma once

#include <cstdint>
#include <string>

namespace mbcoop {

struct ModConfig {
    // Player identity
    std::string playerName = "Bonker";

    // Built-in Peer-to-Peer Networking defaults (zero dedicated server)
    std::string directIp = "127.0.0.1";
    uint16_t directPort = 27770;
    uint16_t hostPort = 27770;
    uint16_t discoveryPort = 27775;
    bool autoUpnp = true;

    std::string defaultLobbyName = "Bonk Squad";
    bool defaultLobbyPublic = true;

    // Default Host Gameplay Toggles
    bool sharedXp = true;
    bool sharedItems = true;
    bool coopChallengesEnabled = true;

    // Map & UI preferences
    bool showFriendMinimap = true;
    float minimapZoom = 1.0f;
    float minimapSize = 210.0f;
    bool showPartyHud = true;
    bool show3DMarkers = true;

    // Native Voice Chat preferences
    bool voiceEnabled = true;
    bool voicePushToTalk = true;
    int voicePttVk = 'V';           // Default Push-to-Talk key: V
    float voiceVadThreshold = 0.025f;
    float voiceMasterVolume = 1.0f;
    bool voiceSelfMuted = false;

    static ModConfig& Get();
    void Load(const std::string& path);
    void Save(const std::string& path) const;
};

} // namespace mbcoop
