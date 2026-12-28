#include "core/config.h"

#include <algorithm>
#include <fstream>

namespace mbcoop {

ModConfig& ModConfig::Get() {
    static ModConfig instance;
    return instance;
}

static std::string Trim(std::string s) {
    auto notSpace = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
    s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
    return s;
}

void ModConfig::Load(const std::string& path) {
    std::ifstream in(path);
    if (!in.is_open()) {
        Save(path);
        return;
    }

    std::string line;
    while (std::getline(in, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') {
            continue;
        }
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key = Trim(line.substr(0, eq));
        std::string val = Trim(line.substr(eq + 1));

        auto asBool = [&](const std::string& v) {
            return v == "1" || v == "true" || v == "True" || v == "TRUE";
        };

        try {
            if (key == "player_name") playerName = val.substr(0, 23);
            else if (key == "direct_ip") directIp = val;
            else if (key == "direct_port") directPort = static_cast<uint16_t>(std::stoi(val));
            else if (key == "host_port") hostPort = static_cast<uint16_t>(std::stoi(val));
            else if (key == "discovery_port") discoveryPort = static_cast<uint16_t>(std::stoi(val));
            else if (key == "auto_upnp") autoUpnp = asBool(val);
            else if (key == "default_lobby_name") defaultLobbyName = val.substr(0, 31);
            else if (key == "default_lobby_public") defaultLobbyPublic = asBool(val);
            else if (key == "shared_xp") sharedXp = asBool(val);
            else if (key == "shared_items") sharedItems = asBool(val);
            else if (key == "coop_challenges_enabled") coopChallengesEnabled = asBool(val);
            else if (key == "show_friend_minimap") showFriendMinimap = asBool(val);
            else if (key == "minimap_zoom") minimapZoom = std::stof(val);
            else if (key == "minimap_size") minimapSize = std::stof(val);
            else if (key == "show_party_hud") showPartyHud = asBool(val);
            else if (key == "show_3d_markers") show3DMarkers = asBool(val);
            else if (key == "voice_enabled") voiceEnabled = asBool(val);
            else if (key == "voice_push_to_talk") voicePushToTalk = asBool(val);
            else if (key == "voice_ptt_vk") voicePttVk = std::stoi(val);
            else if (key == "voice_vad_threshold") voiceVadThreshold = std::stof(val);
            else if (key == "voice_master_volume") voiceMasterVolume = std::stof(val);
            else if (key == "voice_self_muted") voiceSelfMuted = asBool(val);
        } catch (...) {
            // Ignore malformed individual config entries.
        }
    }
}

void ModConfig::Save(const std::string& path) const {
    std::ofstream out(path, std::ios::out | std::ios::trunc);
    if (!out.is_open()) return;

    out << "# Megabonk Co-op Mod Configuration (Peer-to-Peer Edition)\n";
    out << "player_name=" << playerName << "\n\n";

    out << "[P2PNetwork]\n";
    out << "direct_ip=" << directIp << "\n";
    out << "direct_port=" << directPort << "\n";
    out << "host_port=" << hostPort << "\n";
    out << "discovery_port=" << discoveryPort << "\n";
    out << "auto_upnp=" << (autoUpnp ? 1 : 0) << "\n";
    out << "default_lobby_name=" << defaultLobbyName << "\n";
    out << "default_lobby_public=" << (defaultLobbyPublic ? 1 : 0) << "\n\n";

    out << "[Gameplay]\n";
    out << "shared_xp=" << (sharedXp ? 1 : 0) << "\n";
    out << "shared_items=" << (sharedItems ? 1 : 0) << "\n";
    out << "coop_challenges_enabled=" << (coopChallengesEnabled ? 1 : 0) << "\n\n";

    out << "[HUD]\n";
    out << "show_friend_minimap=" << (showFriendMinimap ? 1 : 0) << "\n";
    out << "minimap_zoom=" << minimapZoom << "\n";
    out << "minimap_size=" << minimapSize << "\n";
    out << "show_party_hud=" << (showPartyHud ? 1 : 0) << "\n";
    out << "show_3d_markers=" << (show3DMarkers ? 1 : 0) << "\n\n";

    out << "[Voice]\n";
    out << "voice_enabled=" << (voiceEnabled ? 1 : 0) << "\n";
    out << "voice_push_to_talk=" << (voicePushToTalk ? 1 : 0) << "\n";
    out << "voice_ptt_vk=" << voicePttVk << "\n";
    out << "voice_vad_threshold=" << voiceVadThreshold << "\n";
    out << "voice_master_volume=" << voiceMasterVolume << "\n";
    out << "voice_self_muted=" << (voiceSelfMuted ? 1 : 0) << "\n";
}

} // namespace mbcoop
