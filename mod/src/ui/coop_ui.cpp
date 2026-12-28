#include "ui/coop_ui.h"
#include "core/config.h"
#include "core/coop_state.h"
#include "game/coop_challenges.h"
#include "game/megabonk_enums.h"
#include "net/net_manager.h"
#include "voice/voice_chat.h"

#include <imgui.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace mbcoop::ui {

namespace {

static constexpr float kPi = 3.14159265359f;

double NowSeconds() {
    using clock = std::chrono::steady_clock;
    static const auto start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}

ImU32 SlotColorU32(uint8_t slot) {
    static constexpr ImU32 kColors[kMaxPlayers] = {
        IM_COL32(70, 220, 255, 255),  // Slot 0: Cyan
        IM_COL32(95, 255, 130, 255),  // Slot 1: Emerald
        IM_COL32(255, 200, 60, 255),  // Slot 2: Gold
        IM_COL32(255, 105, 220, 255)  // Slot 3: Magenta
    };
    return kColors[slot % kMaxPlayers];
}

ImVec4 SlotColorVec4(uint8_t slot) {
    return ImGui::ColorConvertU32ToFloat4(SlotColorU32(slot));
}

const char* PttKeyLabel(int vk) {
    switch (vk) {
        case 'V': return "V";
        case 'T': return "T";
        case VK_CAPITAL: return "Caps Lock";
        case VK_LMENU: return "Left Alt";
        case VK_XBUTTON1: return "Mouse 4";
        case VK_XBUTTON2: return "Mouse 5";
        default: return "V";
    }
}

void DrawDirectionalArrow(ImDrawList* dl, ImVec2 center, float yawDeg, float size, ImU32 col) {
    float rad = yawDeg * (kPi / 180.0f);
    float fx = std::sin(rad);
    float fy = -std::cos(rad);
    float rx = -fy;
    float ry = fx;

    ImVec2 tip(center.x + fx * size, center.y + fy * size);
    ImVec2 left(center.x - fx * size * 0.6f - rx * size * 0.65f,
                center.y - fy * size * 0.6f - ry * size * 0.65f);
    ImVec2 right(center.x - fx * size * 0.6f + rx * size * 0.65f,
                 center.y - fy * size * 0.6f + ry * size * 0.65f);
    dl->AddTriangleFilled(tip, left, right, col);
    dl->AddTriangle(tip, left, right, IM_COL32(10, 12, 18, 255), 1.5f);
}

// Persistent form buffers shared across the integrated Main Menu dock and in-game modals
struct UiFormBuffers {
    bool inited = false;
    char nameBuf[24] = {};
    char directIpBuf[64] = {};
    char lobbyNameBuf[32] = {};
    char joinCodeBuf[32] = {};
    char chatInputBuf[128] = {};

    void EnsureInit() {
        if (inited) return;
        const auto& cfg = ModConfig::Get();
        std::strncpy(nameBuf, cfg.playerName.c_str(), sizeof(nameBuf) - 1);
        std::strncpy(directIpBuf, cfg.directIp.c_str(), sizeof(directIpBuf) - 1);
        std::strncpy(lobbyNameBuf, cfg.defaultLobbyName.c_str(), sizeof(lobbyNameBuf) - 1);
        inited = true;
    }
};

UiFormBuffers& Forms() {
    static UiFormBuffers f;
    f.EnsureInit();
    return f;
}

// =========================================================================
// REUSABLE SECTION RENDERERS (used in both Main Menu Dock & In-Game Hub)
// =========================================================================

void RenderLobbySection(bool compact) {
    auto& cfg = ModConfig::Get();
    auto& st = CoopState::Get();
    auto& netMgr = net::NetManager::Get();
    auto& forms = Forms();

    SessionMode mode;
    std::string status, inetCode, lanCode, natStatus;
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        mode = st.mode;
        status = st.connectionStatus;
        inetCode = st.p2pInternetCode;
        lanCode = st.p2pLanCode;
        natStatus = st.natStatus;
    }
    bool isHost = (mode == SessionMode::P2PHost);
    bool isOnline = (mode != SessionMode::Offline);

    // Status Banner
    ImGui::TextColored(isOnline ? ImVec4(0.32f, 0.96f, 0.60f, 1.0f) : ImVec4(0.75f, 0.82f, 0.92f, 1.0f),
                       "%s", status.c_str());
    if (isOnline) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.68f, 0.18f, 0.22f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.84f, 0.24f, 0.28f, 1.0f));
        if (ImGui::SmallButton("Leave Squad")) {
            netMgr.Disconnect();
        }
        ImGui::PopStyleColor(2);
    }

    if (isHost) {
        ImGui::TextDisabled("%s", natStatus.c_str());
        if (!inetCode.empty()) {
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "Internet Code: %s", inetCode.c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("Copy##Inet")) {
                ImGui::SetClipboardText(inetCode.c_str());
            }
        }
        if (!lanCode.empty()) {
            ImGui::TextColored(ImVec4(0.50f, 0.90f, 1.0f, 1.0f), "LAN/VPN Code:  %s", lanCode.c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("Copy##Lan")) {
                ImGui::SetClipboardText(lanCode.c_str());
            }
        }
        ImGui::Separator();
    }

    // Player Name & UPnP
    ImGui::SetNextItemWidth(compact ? 170.0f : 220.0f);
    if (ImGui::InputText("Player Name", forms.nameBuf, sizeof(forms.nameBuf))) {
        cfg.playerName = forms.nameBuf;
    }
    if (!compact) ImGui::SameLine();
    ImGui::Checkbox("Auto-UPnP Port Forward", &cfg.autoUpnp);

    ImGui::Separator();

    // 1. Host P2P Lobby
    ImGui::TextColored(ImVec4(0.45f, 0.86f, 1.0f, 1.0f), "HOST CO-OP LOBBY (Up to 4 Players)");
    ImGui::SetNextItemWidth(compact ? 160.0f : 200.0f);
    if (ImGui::InputText("Lobby Name", forms.lobbyNameBuf, sizeof(forms.lobbyNameBuf))) {
        cfg.defaultLobbyName = forms.lobbyNameBuf;
    }
    ImGui::SameLine();
    int hPort = cfg.hostPort;
    ImGui::SetNextItemWidth(76.0f);
    if (ImGui::InputInt("Port##Host", &hPort, 0, 0)) {
        cfg.hostPort = static_cast<uint16_t>(std::clamp(hPort, 1, 65535));
    }

    ImGui::Checkbox("Public (Visible in Lobby Browser)", &cfg.defaultLobbyPublic);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.56f, 0.36f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.72f, 0.46f, 1.0f));
    if (ImGui::Button("Start P2P Lobby", ImVec2(-1.0f, 30.0f))) {
        netMgr.HostP2PLobby(cfg.defaultLobbyName, cfg.hostPort, cfg.defaultLobbyPublic);
    }
    ImGui::PopStyleColor(2);

    ImGui::Spacing();
    ImGui::Separator();

    // 2. Join via Invite Code
    ImGui::TextColored(ImVec4(0.45f, 0.86f, 1.0f, 1.0f), "JOIN WITH P2P INVITE CODE");
    ImGui::SetNextItemWidth(compact ? 225.0f : 270.0f);
    ImGui::InputText("##InviteCode", forms.joinCodeBuf, sizeof(forms.joinCodeBuf), ImGuiInputTextFlags_CharsUppercase);
    ImGui::SameLine();
    if (ImGui::Button("Paste")) {
        const char* clip = ImGui::GetClipboardText();
        if (clip) {
            std::strncpy(forms.joinCodeBuf, clip, sizeof(forms.joinCodeBuf) - 1);
            forms.joinCodeBuf[sizeof(forms.joinCodeBuf) - 1] = '\0';
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Join Code")) {
        netMgr.JoinByP2PCode(forms.joinCodeBuf);
    }

    // 3. Built-In P2P Lobby Browser
    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.45f, 0.86f, 1.0f, 1.0f), "OPEN LOBBIES (LAN / Virtual LAN)");
    ImGui::SameLine();
    if (ImGui::SmallButton("Refresh Lobbies")) {
        netMgr.RefreshP2PLobbyBrowser();
    }

    std::vector<LobbySummary> lobbies;
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        lobbies = st.lobbyBrowser;
    }
    float tableHeight = compact ? 86.0f : 110.0f;
    if (ImGui::BeginTable("##IntegratedLobbyTable", 4,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0, tableHeight))) {
        ImGui::TableSetupColumn("Lobby");
        ImGui::TableSetupColumn("Host", ImGuiTableColumnFlags_WidthFixed, 90.0f);
        ImGui::TableSetupColumn("Squad", ImGuiTableColumnFlags_WidthFixed, 46.0f);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 52.0f);
        ImGui::TableHeadersRow();

        for (size_t idx = 0; idx < lobbies.size(); ++idx) {
            const auto& l = lobbies[idx];
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::Text("%s %s%s", l.name.c_str(),
                                                  l.sharedXp ? "[XP]" : "",
                                                  l.sharedItems ? "[Items]" : "");
            ImGui::TableNextColumn(); ImGui::TextUnformatted(l.hostName.c_str());
            ImGui::TableNextColumn(); ImGui::Text("%u/%u", l.playerCount, l.maxPlayers);
            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(idx));
            if (ImGui::SmallButton("Join")) {
                netMgr.ConnectDirect(l.hostIp, l.hostPort, 0);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    // 4. Direct IP:Port Connection
    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.45f, 0.86f, 1.0f, 1.0f), "DIRECT IP:PORT CONNECTION");
    ImGui::SetNextItemWidth(compact ? 155.0f : 195.0f);
    if (ImGui::InputText("##DirectIp", forms.directIpBuf, sizeof(forms.directIpBuf))) {
        cfg.directIp = forms.directIpBuf;
    }
    ImGui::SameLine();
    int dPort = cfg.directPort;
    ImGui::SetNextItemWidth(76.0f);
    if (ImGui::InputInt("##DirectPort", &dPort, 0, 0)) {
        cfg.directPort = static_cast<uint16_t>(std::clamp(dPort, 1, 65535));
    }
    ImGui::SameLine();
    if (ImGui::Button("Connect")) {
        netMgr.ConnectDirect(cfg.directIp, cfg.directPort, 0);
    }
}

void RenderRulesAndChallengesSection() {
    auto& cfg = ModConfig::Get();
    auto& st = CoopState::Get();
    auto& netMgr = net::NetManager::Get();

    SessionMode mode;
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        mode = st.mode;
    }
    bool isHost = (mode == SessionMode::P2PHost);
    bool isOnline = (mode != SessionMode::Offline);
    bool canEdit = (!isOnline || isHost);

    if (!canEdit) {
        ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.35f, 1.0f),
                           "Host controls these toggles (synced to your squad automatically).");
    }

    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        ImGui::BeginDisabled(!canEdit);

        ImGui::TextColored(ImVec4(0.45f, 0.86f, 1.0f, 1.0f), "CO-OP GAMEPLAY TOGGLES");
        if (ImGui::Checkbox("Shared XP (Everyone gains XP together)", &st.settings.sharedXp)) {
            cfg.sharedXp = st.settings.sharedXp;
            changed = true;
        }
        if (ImGui::Checkbox("Shared Items (Item pickups go to all friends)", &st.settings.sharedItems)) {
            cfg.sharedItems = st.settings.sharedItems;
            changed = true;
        }
        if (ImGui::Checkbox("Enable Co-op Challenges", &st.settings.coopChallengesEnabled)) {
            cfg.coopChallengesEnabled = st.settings.coopChallengesEnabled;
            changed = true;
        }

        ImGui::SetNextItemWidth(140.0f);
        if (ImGui::InputInt("Shared Map Seed", &st.settings.sharedMapSeed)) {
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("New Seed")) {
            st.settings.sharedMapSeed = static_cast<int32_t>(GetTickCount64() & 0x7FFFFFFF);
            changed = true;
        }

        ImGui::Separator();
        ImGui::TextColored(ImVec4(1.0f, 0.84f, 0.35f, 1.0f), "CO-OP CHALLENGES");
        for (auto& ch : st.challenges) {
            bool en = ((st.settings.enabledChallengeMask & (1u << ch.id)) != 0);
            ImGui::PushID(ch.id);
            if (ImGui::Checkbox("##en", &en)) {
                if (en) st.settings.enabledChallengeMask |= (1u << ch.id);
                else st.settings.enabledChallengeMask &= ~(1u << ch.id);
                ch.enabled = en;
                changed = true;
            }
            ImGui::SameLine();
            ImVec4 col = ch.completed ? ImVec4(0.35f, 0.95f, 0.55f, 1.0f)
                       : (ch.failed ? ImVec4(1.0f, 0.40f, 0.40f, 1.0f)
                                    : ImVec4(0.95f, 0.95f, 0.95f, 1.0f));
            ImGui::TextColored(col, "%s", ch.title.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("[%u/%u]%s", ch.current, ch.target,
                                ch.completed ? " DONE" : (ch.failed ? " FAILED" : ""));
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", ch.description.c_str());
            }
            ImGui::PopID();
        }
        ImGui::EndDisabled();
    }

    if (changed && isHost) {
        netMgr.BroadcastSettings();
    }
    if (canEdit && ImGui::Button("Reset Challenge Progress")) {
        challenges::ResetForNewRun();
        if (isHost) netMgr.SendChallengeEvent(net::ChallengeEventKind::RunStarted);
    }
}

void RenderVoiceSection() {
    auto& cfg = ModConfig::Get();
    auto& st = CoopState::Get();
    auto& voiceMgr = voice::VoiceChat::Get();

    ImGui::TextColored(ImVec4(0.45f, 0.86f, 1.0f, 1.0f), "NATIVE IN-GAME VOICE CHAT (WASAPI)");
    ImGui::TextDisabled("Mic: %s  |  Speaker: %s",
                        voiceMgr.IsCaptureDeviceReady() ? "Ready" : "Unavailable",
                        voiceMgr.IsPlaybackDeviceReady() ? "Ready" : "Unavailable");
    ImGui::Separator();

    ImGui::Checkbox("Enable Voice Chat", &cfg.voiceEnabled);
    ImGui::SameLine();
    ImGui::Checkbox("Mute My Mic", &cfg.voiceSelfMuted);
    ImGui::SliderFloat("Master Volume", &cfg.voiceMasterVolume, 0.0f, 2.0f, "%.2f");

    int modeIdx = cfg.voicePushToTalk ? 0 : 1;
    if (ImGui::RadioButton("Push-to-Talk", modeIdx == 0)) cfg.voicePushToTalk = true;
    ImGui::SameLine();
    if (ImGui::RadioButton("Open Mic (Voice Activity)", modeIdx == 1)) cfg.voicePushToTalk = false;

    if (cfg.voicePushToTalk) {
        static constexpr int kPttKeys[] = {'V', 'T', VK_CAPITAL, VK_LMENU, VK_XBUTTON1, VK_XBUTTON2};
        ImGui::SetNextItemWidth(160.0f);
        if (ImGui::BeginCombo("Talk Key", PttKeyLabel(cfg.voicePttVk))) {
            for (int vk : kPttKeys) {
                if (ImGui::Selectable(PttKeyLabel(vk), cfg.voicePttVk == vk)) {
                    cfg.voicePttVk = vk;
                }
            }
            ImGui::EndCombo();
        }
    } else {
        ImGui::SliderFloat("Voice Sensitivity", &cfg.voiceVadThreshold, 0.005f, 0.15f, "%.3f");
    }

    float micLvl = std::clamp(voiceMgr.GetLocalMicLevel() * 4.0f, 0.0f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
                          voiceMgr.IsLocalTransmitting() ? ImVec4(0.25f, 0.90f, 0.45f, 1.0f)
                                                         : ImVec4(0.35f, 0.55f, 0.75f, 1.0f));
    ImGui::ProgressBar(micLvl, ImVec2(-1.0f, 18.0f),
                       voiceMgr.IsLocalTransmitting() ? "TRANSMITTING" : "Mic Level");
    ImGui::PopStyleColor();

    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.45f, 0.86f, 1.0f, 1.0f), "SQUAD AUDIO MIXER");
    bool anyRemote = false;
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        for (uint8_t i = 0; i < kMaxPlayers; ++i) {
            auto& p = st.players[i];
            if (!p.active || i == st.localSlot) continue;
            anyRemote = true;
            ImGui::PushID(200 + i);
            ImGui::TextColored(SlotColorVec4(i), "%s %s", p.name.c_str(), p.speaking ? "[TALKING]" : "");
            ImGui::Checkbox("Mute", &p.mutedLocally);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(150.0f);
            ImGui::SliderFloat("Volume", &p.localVolume, 0.0f, 2.0f, "%.2f");
            ImGui::PopID();
        }
    }
    if (!anyRemote) {
        ImGui::TextDisabled("Friends who join your squad will appear here for volume & mute controls.");
    }
}

void RenderMapAndChatSection() {
    auto& cfg = ModConfig::Get();
    auto& st = CoopState::Get();
    auto& netMgr = net::NetManager::Get();
    auto& forms = Forms();

    ImGui::TextColored(ImVec4(0.45f, 0.86f, 1.0f, 1.0f), "FRIEND MAP & HUD");
    ImGui::Checkbox("Show Friend Radar Minimap", &cfg.showFriendMinimap);
    ImGui::SliderFloat("Radar Zoom", &cfg.minimapZoom, 0.4f, 2.5f, "%.2fx");
    ImGui::SliderFloat("Radar Size", &cfg.minimapSize, 150.0f, 320.0f, "%.0f px");
    ImGui::Checkbox("Show 3D World Teammate Markers", &cfg.show3DMarkers);
    ImGui::Checkbox("Show Squad Party HUD", &cfg.showPartyHud);

    if (ImGui::Button("Open Interactive Friend Map")) {
        SetFullMapOpen(true);
    }
    ImGui::SameLine();
    if (ImGui::Button("Save Settings")) {
        cfg.Save("megabonk_coop.ini");
    }

    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.45f, 0.86f, 1.0f, 1.0f), "SQUAD CHAT");
    ImGui::BeginChild("##IntegratedChatScroll", ImVec2(0, 120.0f), true);
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        for (const auto& m : st.chatLog) {
            ImGui::TextWrapped("[%s]: %s", m.sender.c_str(), m.text.c_str());
        }
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
            ImGui::SetScrollHereY(1.0f);
        }
    }
    ImGui::EndChild();

    ImGui::SetNextItemWidth(-70.0f);
    bool enterPressed = ImGui::InputText("##SquadChatInput", forms.chatInputBuf, sizeof(forms.chatInputBuf),
                                         ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    if ((enterPressed || ImGui::Button("Send")) && forms.chatInputBuf[0] != '\0') {
        netMgr.SendChatMessage(forms.chatInputBuf);
        forms.chatInputBuf[0] = '\0';
    }

    std::string hookSummary;
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        hookSummary = st.hookSummary;
    }
    ImGui::TextDisabled("%s", hookSummary.c_str());
}

void RenderSquadRosterStrip(const CoopState& snap) {
    ImGui::Separator();
    int activeCount = 0;
    for (const auto& p : snap.players) {
        if (p.active) ++activeCount;
    }
    ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.65f, 1.0f), "SQUAD (%d/4)", std::max(1, activeCount));

    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        const auto& p = snap.players[i];
        if (p.active) {
            ImGui::TextColored(SlotColorVec4(i), "  %u. %s%s%s",
                               i + 1,
                               p.speaking ? "[MIC] " : "",
                               p.name.c_str(),
                               p.isHost ? " [HOST]" : "");
            ImGui::SameLine();
            ImGui::TextDisabled("%s (%ums)", game::CharacterName(p.characterId), p.pingMs);
        } else {
            ImGui::TextDisabled("  %u. [Open Co-op Slot]", i + 1);
        }
    }
}

// =========================================================================
// 1. INTEGRATED MAIN MENU CO-OP PANEL (zero hotkeys!)
// =========================================================================

void RenderMainMenuIntegratedCoop(const CoopState& snap) {
    static bool expanded = true;
    static int activeTab = 0; // 0=Lobby, 1=Rules, 2=Voice, 3=Map/Chat

    const ImGuiIO& io = ImGui::GetIO();
    const float margin = 20.0f;

    if (!expanded) {
        // Compact clickable badge on top-right of Main Menu
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 220.0f - margin, margin), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(220.0f, 48.0f), ImGuiCond_Always);
        ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar;
        if (ImGui::Begin("##MainMenuCoopLauncher", nullptr, flags)) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.15f, 0.48f, 0.78f, 1.0f));
            if (ImGui::Button("CO-OP MULTIPLAYER", ImVec2(-1.0f, -1.0f))) {
                expanded = true;
                net::NetManager::Get().RefreshP2PLobbyBrowser();
            }
            ImGui::PopStyleColor();
        }
        ImGui::End();
        return;
    }

    float panelW = std::min(465.0f, io.DisplaySize.x * 0.36f);
    float panelH = std::min(690.0f, io.DisplaySize.y - margin * 2.0f);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - panelW - margin, margin), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(panelW, panelH), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse;
    if (ImGui::Begin("##MainMenuCoopDock", nullptr, flags)) {
        // Custom Header Bar
        ImGui::TextColored(ImVec4(0.38f, 0.88f, 1.0f, 1.0f), "MEGABONK CO-OP MULTIPLAYER");
        ImGui::SameLine(panelW - 76.0f);
        if (ImGui::SmallButton("Hide")) {
            expanded = false;
        }

        // Clickable Tab Buttons (looks & feels like an integrated game menu bar)
        const char* tabLabels[4] = {"Lobbies", "Rules & Goals", "Voice", "Map & Chat"};
        float btnW = (panelW - 24.0f - 24.0f) * 0.25f;
        for (int t = 0; t < 4; ++t) {
            if (t > 0) ImGui::SameLine();
            bool selected = (activeTab == t);
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  selected ? ImVec4(0.20f, 0.56f, 0.85f, 1.0f) : ImVec4(0.12f, 0.16f, 0.24f, 1.0f));
            if (ImGui::Button(tabLabels[t], ImVec2(btnW, 28.0f))) {
                activeTab = t;
                if (t == 0) net::NetManager::Get().RefreshP2PLobbyBrowser();
            }
            ImGui::PopStyleColor();
        }
        ImGui::Separator();

        // Scrollable Body Area
        float bodyHeight = ImGui::GetContentRegionAvail().y - 118.0f;
        if (bodyHeight < 120.0f) bodyHeight = 120.0f;
        if (ImGui::BeginChild("##MainMenuCoopBody", ImVec2(0, bodyHeight), false)) {
            if (activeTab == 0) RenderLobbySection(true);
            else if (activeTab == 1) RenderRulesAndChallengesSection();
            else if (activeTab == 2) RenderVoiceSection();
            else RenderMapAndChatSection();
        }
        ImGui::EndChild();

        // Always-visible 4-player Squad Strip
        RenderSquadRosterStrip(snap);
    }
    ImGui::End();
}

// =========================================================================
// 2. INTEGRATED PAUSE MENU CO-OP COMMAND SIDEBAR (zero hotkeys!)
// =========================================================================

void RenderPauseMenuIntegratedCoop(const CoopState& snap) {
    auto& cfg = ModConfig::Get();
    const ImGuiIO& io = ImGui::GetIO();
    const float w = 290.0f;
    const float x = io.DisplaySize.x - w - 24.0f;
    const float y = std::max(80.0f, (io.DisplaySize.y - 380.0f) * 0.5f);

    ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(w, 0.0f), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse;
    if (ImGui::Begin("##PauseCoopSidebar", nullptr, flags)) {
        ImGui::TextColored(ImVec4(0.38f, 0.88f, 1.0f, 1.0f), "CO-OP MULTIPLAYER");
        ImGui::TextDisabled("%s", snap.connectionStatus.c_str());

        if (snap.mode == SessionMode::P2PHost && !snap.p2pInternetCode.empty()) {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "Code: %s", snap.p2pInternetCode.c_str());
            if (ImGui::Button("Copy Invite Code", ImVec2(-1.0f, 26.0f))) {
                ImGui::SetClipboardText(snap.p2pInternetCode.c_str());
            }
        }

        ImGui::Separator();
        if (ImGui::Button("Co-op Lobby & Friends", ImVec2(-1.0f, 34.0f))) {
            OpenModalTab(CoopModalTab::Lobby);
            net::NetManager::Get().RefreshP2PLobbyBrowser();
        }
        if (ImGui::Button("Friend Tactical Map", ImVec2(-1.0f, 34.0f))) {
            SetFullMapOpen(true);
        }
        if (ImGui::Button("Shared XP / Items & Challenges", ImVec2(-1.0f, 34.0f))) {
            OpenModalTab(CoopModalTab::RulesAndChallenges);
        }
        if (ImGui::Button("Voice Chat & Squad Mixer", ImVec2(-1.0f, 34.0f))) {
            OpenModalTab(CoopModalTab::Voice);
        }
        if (ImGui::Button("Squad Chat & Map Settings", ImVec2(-1.0f, 34.0f))) {
            OpenModalTab(CoopModalTab::MapAndChat);
        }

        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Button,
                              cfg.voiceSelfMuted ? ImVec4(0.65f, 0.20f, 0.22f, 1.0f) : ImVec4(0.16f, 0.52f, 0.34f, 1.0f));
        if (ImGui::Button(cfg.voiceSelfMuted ? "Microphone: MUTED (Click to Unmute)" : "Microphone: LIVE (Click to Mute)",
                          ImVec2(-1.0f, 28.0f))) {
            cfg.voiceSelfMuted = !cfg.voiceSelfMuted;
        }
        ImGui::PopStyleColor();

        RenderSquadRosterStrip(snap);
    }
    ImGui::End();
}

// =========================================================================
// 3. IN-GAME FRIEND RADAR MINIMAP (with clickable "Full Map" button)
// =========================================================================

void RenderFriendMinimap(const CoopState& snap, double now) {
    const auto& cfg = ModConfig::Get();
    if (!cfg.showFriendMinimap) return;
    if (snap.mode == SessionMode::Offline) return;

    const ImGuiIO& io = ImGui::GetIO();
    const float sz = std::clamp(cfg.minimapSize, 150.0f, 340.0f);
    const float pad = 16.0f;

    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - sz - pad, pad), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(sz, sz + 32.0f), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 6));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.05f, 0.07f, 0.11f, 0.80f));

    if (ImGui::Begin("##MBCoopFriendMinimap", nullptr, flags)) {
        ImGui::TextColored(ImVec4(0.45f, 0.88f, 1.0f, 1.0f), "SQUAD RADAR");
        ImGui::SameLine(sz - 76.0f);
        if (ImGui::SmallButton("Full Map")) {
            SetFullMapOpen(true);
        }

        ImVec2 origin = ImGui::GetCursorScreenPos();
        float mapSide = sz - 12.0f;
        ImVec2 center(origin.x + mapSide * 0.5f, origin.y + mapSide * 0.5f);
        float radius = mapSide * 0.47f;
        ImDrawList* dl = ImGui::GetWindowDrawList();

        dl->AddCircleFilled(center, radius, IM_COL32(14, 19, 28, 230), 48);
        dl->AddCircle(center, radius, IM_COL32(75, 130, 180, 180), 48, 1.5f);
        dl->AddCircle(center, radius * 0.66f, IM_COL32(60, 95, 130, 90), 36, 1.0f);
        dl->AddCircle(center, radius * 0.33f, IM_COL32(60, 95, 130, 90), 24, 1.0f);
        dl->AddLine(ImVec2(center.x - radius, center.y), ImVec2(center.x + radius, center.y), IM_COL32(60, 95, 130, 70));
        dl->AddLine(ImVec2(center.x, center.y - radius), ImVec2(center.x, center.y + radius), IM_COL32(60, 95, 130, 70));
        dl->AddText(ImVec2(center.x - 4.0f, center.y - radius + 2.0f), IM_COL32(180, 210, 240, 180), "N");

        const auto& me = snap.players[snap.localSlot];
        float metersVisible = 90.0f / std::clamp(cfg.minimapZoom, 0.35f, 3.0f);
        float pxPerMeter = radius / metersVisible;

        auto worldToRadar = [&](const Vec3& world, bool& clampedOut) -> ImVec2 {
            float dx = (world.x - me.position.x) * pxPerMeter;
            float dy = -(world.z - me.position.z) * pxPerMeter;
            float dist = std::sqrt(dx * dx + dy * dy);
            clampedOut = false;
            if (dist > radius - 8.0f && dist > 0.001f) {
                float scale = (radius - 8.0f) / dist;
                dx *= scale;
                dy *= scale;
                clampedOut = true;
            }
            return ImVec2(center.x + dx, center.y + dy);
        };

        if (snap.hasBossPosition) {
            bool clamped = false;
            ImVec2 bp = worldToRadar(snap.bossPosition, clamped);
            dl->AddCircleFilled(bp, 5.5f, IM_COL32(255, 70, 70, 255));
            dl->AddText(ImVec2(bp.x + 7.0f, bp.y - 6.0f), IM_COL32(255, 120, 120, 255), "BOSS");
        }

        for (uint8_t i = 0; i < kMaxPlayers; ++i) {
            const auto& p = snap.players[i];
            if (!p.active) continue;

            if (p.hasPing && now < p.pingExpireTime) {
                bool pClamped = false;
                ImVec2 pp = worldToRadar(p.pingPos, pClamped);
                float pulse = 5.0f + 5.0f * std::fabs(std::sin(static_cast<float>(now) * 4.5f));
                dl->AddCircle(pp, pulse, SlotColorU32(i), 20, 2.0f);
                dl->AddCircleFilled(pp, 3.0f, SlotColorU32(i));
            }

            if (i == snap.localSlot) continue;

            bool clamped = false;
            ImVec2 pt = worldToRadar(p.position, clamped);
            ImU32 col = p.isDead ? IM_COL32(180, 60, 60, 220) : SlotColorU32(i);

            if (clamped) {
                float angleTo = std::atan2(pt.x - center.x, -(pt.y - center.y)) * (180.0f / kPi);
                DrawDirectionalArrow(dl, pt, angleTo, 7.0f, col);
            } else {
                DrawDirectionalArrow(dl, pt, p.yawDegrees, 6.5f, col);
            }

            float distMeters = std::sqrt(
                (p.position.x - me.position.x) * (p.position.x - me.position.x) +
                (p.position.z - me.position.z) * (p.position.z - me.position.z)
            );
            char lbl[48];
            std::snprintf(lbl, sizeof(lbl), "%s (%.0fm)", p.name.c_str(), distMeters);
            dl->AddText(ImVec2(pt.x + 8.0f, pt.y - 6.0f), col, lbl);
        }

        DrawDirectionalArrow(dl, center, me.yawDegrees, 7.5f, IM_COL32(255, 255, 255, 255));
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

// =========================================================================
// 4. INTERACTIVE FULL TACTICAL FRIEND MAP
// =========================================================================

void RenderFullWorldMap(const CoopState& snap, double now) {
    const ImGuiIO& io = ImGui::GetIO();
    ImVec2 winSize(std::min(760.0f, io.DisplaySize.x * 0.74f),
                   std::min(620.0f, io.DisplaySize.y * 0.78f));
    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - winSize.x) * 0.5f,
                                   (io.DisplaySize.y - winSize.y) * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(winSize, ImGuiCond_Always);

    bool open = true;
    if (ImGui::Begin("Megabonk Co-op Friend Map (Left-Click anywhere to Ping)", &open,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize)) {
        ImVec2 canvasPos = ImGui::GetCursorScreenPos();
        ImVec2 canvasSize = ImGui::GetContentRegionAvail();
        canvasSize.y -= 34.0f;
        if (canvasSize.x < 100.0f) canvasSize.x = 100.0f;
        if (canvasSize.y < 100.0f) canvasSize.y = 100.0f;

        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y),
                          IM_COL32(12, 16, 24, 245), 6.0f);
        dl->AddRect(canvasPos, ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y),
                    IM_COL32(80, 140, 200, 200), 6.0f, 0, 1.5f);

        for (int g = 1; g < 8; ++g) {
            float gx = canvasPos.x + canvasSize.x * (g / 8.0f);
            float gy = canvasPos.y + canvasSize.y * (g / 8.0f);
            dl->AddLine(ImVec2(gx, canvasPos.y), ImVec2(gx, canvasPos.y + canvasSize.y), IM_COL32(45, 65, 95, 70));
            dl->AddLine(ImVec2(canvasPos.x, gy), ImVec2(canvasPos.x + canvasSize.x, gy), IM_COL32(45, 65, 95, 70));
        }

        float spanX = std::max(100.0f, snap.mapMaxX - snap.mapMinX);
        float spanZ = std::max(100.0f, snap.mapMaxZ - snap.mapMinZ);
        float span = std::max(spanX, spanZ);
        float midX = (snap.mapMinX + snap.mapMaxX) * 0.5f;
        float midZ = (snap.mapMinZ + snap.mapMaxZ) * 0.5f;
        float mapMinX = midX - span * 0.5f;
        float mapMinZ = midZ - span * 0.5f;

        auto worldToCanvas = [&](const Vec3& w) -> ImVec2 {
            float u = (w.x - mapMinX) / span;
            float v = 1.0f - (w.z - mapMinZ) / span;
            return ImVec2(canvasPos.x + u * canvasSize.x, canvasPos.y + v * canvasSize.y);
        };

        ImGui::InvisibleButton("##FullMapCanvas", canvasSize);
        if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            ImVec2 mp = ImGui::GetMousePos();
            float u = (mp.x - canvasPos.x) / canvasSize.x;
            float v = 1.0f - (mp.y - canvasPos.y) / canvasSize.y;
            Vec3 worldPing{mapMinX + u * span, snap.players[snap.localSlot].position.y, mapMinZ + v * span};
            net::NetManager::Get().SendMapPing(worldPing);
        }

        if (snap.hasBossPosition) {
            ImVec2 bp = worldToCanvas(snap.bossPosition);
            dl->AddCircleFilled(bp, 8.0f, IM_COL32(255, 65, 65, 255));
            dl->AddText(ImVec2(bp.x + 11.0f, bp.y - 7.0f), IM_COL32(255, 130, 130, 255), "STAGE BOSS");
        }

        const auto& me = snap.players[snap.localSlot];
        for (uint8_t i = 0; i < kMaxPlayers; ++i) {
            const auto& p = snap.players[i];
            if (!p.active) continue;

            if (p.hasPing && now < p.pingExpireTime) {
                ImVec2 pp = worldToCanvas(p.pingPos);
                float pulse = 7.0f + 7.0f * std::fabs(std::sin(static_cast<float>(now) * 4.5f));
                dl->AddCircle(pp, pulse, SlotColorU32(i), 24, 2.5f);
                dl->AddText(ImVec2(pp.x + 10.0f, pp.y - 7.0f), SlotColorU32(i), ("PING: " + p.name).c_str());
            }

            ImVec2 pt = worldToCanvas(p.position);
            ImU32 col = (i == snap.localSlot) ? IM_COL32(255, 255, 255, 255) : SlotColorU32(i);
            if (p.isDead) col = IM_COL32(200, 60, 60, 255);

            DrawDirectionalArrow(dl, pt, p.yawDegrees, 9.5f, col);

            float dist = std::sqrt(
                (p.position.x - me.position.x) * (p.position.x - me.position.x) +
                (p.position.z - me.position.z) * (p.position.z - me.position.z)
            );
            char tag[96];
            if (i == snap.localSlot) {
                std::snprintf(tag, sizeof(tag), "%s (YOU) Lv.%d", p.name.c_str(), p.level);
            } else {
                std::snprintf(tag, sizeof(tag), "%s [%s] Lv.%d | %.0fm%s",
                              p.name.c_str(), game::CharacterName(p.characterId), p.level, dist,
                              p.isDead ? " [DOWN]" : "");
            }
            dl->AddText(ImVec2(pt.x + 12.0f, pt.y - 8.0f), col, tag);
        }

        ImGui::TextDisabled("Left-click anywhere on the map to ping your squad.");
        ImGui::SameLine(winSize.x - 110.0f);
        if (ImGui::Button("Close Map", ImVec2(92.0f, 24.0f))) {
            open = false;
        }
    }
    ImGui::End();
    if (!open) SetFullMapOpen(false);
}

// =========================================================================
// 5. IN-GAME PARTY HUD & CLICKABLE QUICK DOCK
// =========================================================================

void RenderPartyAndChallengeHud(const CoopState& snap) {
    auto& cfg = ModConfig::Get();
    if (!cfg.showPartyHud) return;

    ImGui::SetNextWindowPos(ImVec2(14.0f, 14.0f), ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoMove;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.05f, 0.07f, 0.11f, 0.74f));

    if (ImGui::Begin("##MBCoopPartyHud", nullptr, flags)) {
        // Clickable Quick Action Pill Bar (works whenever cursor is unlocked: Pause, Level-Up, Chests, etc.)
        if (ImGui::SmallButton("Co-op")) {
            OpenModalTab(CoopModalTab::Lobby);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Map")) {
            SetFullMapOpen(true);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(cfg.voiceSelfMuted ? "Mic: OFF" : "Mic: ON")) {
            cfg.voiceSelfMuted = !cfg.voiceSelfMuted;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Voice")) {
            OpenModalTab(CoopModalTab::Voice);
        }

        if (snap.mode != SessionMode::Offline) {
            ImGui::Separator();
            for (uint8_t i = 0; i < kMaxPlayers; ++i) {
                const auto& p = snap.players[i];
                if (!p.active) continue;

                ImGui::TextColored(SlotColorVec4(i), "%s%s%s",
                                   p.speaking ? "[MIC] " : "",
                                   p.name.c_str(),
                                   p.isHost ? " (Host)" : "");
                ImGui::SameLine();
                ImGui::TextDisabled("Lv.%d %s %ums",
                                    p.level, game::CharacterName(p.characterId), p.pingMs);

                float hpFrac = (p.maxHp > 0.0f) ? std::clamp(p.hp / p.maxHp, 0.0f, 1.0f) : 0.0f;
                char hpOverlay[48];
                std::snprintf(hpOverlay, sizeof(hpOverlay), p.isDead ? "DOWN" : "HP %.0f/%.0f", p.hp, p.maxHp);
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
                                      p.isDead ? ImVec4(0.6f, 0.15f, 0.15f, 1.0f) : ImVec4(0.20f, 0.75f, 0.38f, 1.0f));
                ImGui::ProgressBar(hpFrac, ImVec2(215.0f, 13.0f), hpOverlay);
                ImGui::PopStyleColor();
            }

            if (snap.settings.coopChallengesEnabled) {
                int shown = 0;
                for (const auto& ch : snap.challenges) {
                    if (!ch.enabled || ch.completed || ch.failed) continue;
                    if (shown == 0) {
                        ImGui::Spacing();
                        ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.35f, 1.0f), "CO-OP CHALLENGES");
                    }
                    float frac = (ch.target > 0) ? std::clamp(static_cast<float>(ch.current) / ch.target, 0.0f, 1.0f) : 0.0f;
                    char prog[48];
                    std::snprintf(prog, sizeof(prog), "%s (%u/%u)", ch.title.c_str(), ch.current, ch.target);
                    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.90f, 0.65f, 0.18f, 1.0f));
                    ImGui::ProgressBar(frac, ImVec2(215.0f, 14.0f), prog);
                    ImGui::PopStyleColor();
                    if (++shown >= 3) break;
                }
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
}

// =========================================================================
// 6. FULL MULTIPLAYER HUB MODAL (opened from Pause Menu or Quick Buttons)
// =========================================================================

void RenderMultiplayerHubModal(const CoopState& snap, CoopModalTab activeTab) {
    const ImGuiIO& io = ImGui::GetIO();
    ImVec2 winSize(std::min(680.0f, io.DisplaySize.x * 0.82f),
                   std::min(560.0f, io.DisplaySize.y * 0.84f));
    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - winSize.x) * 0.5f,
                                   (io.DisplaySize.y - winSize.y) * 0.5f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(winSize, ImGuiCond_FirstUseEver);

    bool open = true;
    if (ImGui::Begin("Megabonk Co-op Multiplayer Hub", &open, ImGuiWindowFlags_NoCollapse)) {
        const char* tabNames[4] = {"P2P Lobbies & Direct", "Toggles & Challenges", "Voice Chat", "Map & Squad Chat"};
        int current = static_cast<int>(activeTab);
        float btnW = (ImGui::GetContentRegionAvail().x - 24.0f) * 0.25f;
        for (int t = 0; t < 4; ++t) {
            if (t > 0) ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  (current == t) ? ImVec4(0.20f, 0.56f, 0.85f, 1.0f) : ImVec4(0.12f, 0.16f, 0.24f, 1.0f));
            if (ImGui::Button(tabNames[t], ImVec2(btnW, 30.0f))) {
                OpenModalTab(static_cast<CoopModalTab>(t));
                current = t;
                if (t == 0) net::NetManager::Get().RefreshP2PLobbyBrowser();
            }
            ImGui::PopStyleColor();
        }
        ImGui::Separator();

        float bodyH = ImGui::GetContentRegionAvail().y - 126.0f;
        if (bodyH < 140.0f) bodyH = 140.0f;
        if (ImGui::BeginChild("##ModalHubBody", ImVec2(0, bodyH), false)) {
            if (current == 0) RenderLobbySection(false);
            else if (current == 1) RenderRulesAndChallengesSection();
            else if (current == 2) RenderVoiceSection();
            else RenderMapAndChatSection();
        }
        ImGui::EndChild();

        RenderSquadRosterStrip(snap);
    }
    ImGui::End();
    if (!open) CloseModal();
}

void RenderToasts(const CoopState& snap, double now) {
    const ImGuiIO& io = ImGui::GetIO();
    float y = io.DisplaySize.y - 42.0f;
    ImDrawList* dl = ImGui::GetForegroundDrawList();

    for (auto it = snap.toasts.rbegin(); it != snap.toasts.rend(); ++it) {
        if (now > it->expireTime) continue;
        ImVec2 sz = ImGui::CalcTextSize(it->text.c_str());
        ImVec2 pos((io.DisplaySize.x - sz.x) * 0.5f, y);
        dl->AddRectFilled(ImVec2(pos.x - 10.0f, pos.y - 4.0f),
                          ImVec2(pos.x + sz.x + 10.0f, pos.y + sz.y + 4.0f),
                          IM_COL32(10, 14, 22, 200), 5.0f);
        dl->AddText(pos, it->rgbaColor, it->text.c_str());
        y -= (sz.y + 14.0f);
    }
}

} // namespace

void RenderCoopOverlay(CoopModalTab modalTab, bool fullMapOpen) {
    double now = NowSeconds();

    CoopState snap;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        snap.mode = st.mode;
        snap.localSlot = st.localSlot;
        snap.connectionStatus = st.connectionStatus;
        snap.activeLobbyName = st.activeLobbyName;
        snap.p2pInternetCode = st.p2pInternetCode;
        snap.p2pLanCode = st.p2pLanCode;
        snap.natStatus = st.natStatus;
        snap.inMainMenu = st.inMainMenu;
        snap.isGamePaused = st.isGamePaused;
        snap.pauseMapActive = st.pauseMapActive;
        snap.settings = st.settings;
        snap.players = st.players;
        snap.mapMinX = st.mapMinX;
        snap.mapMaxX = st.mapMaxX;
        snap.mapMinZ = st.mapMinZ;
        snap.mapMaxZ = st.mapMaxZ;
        snap.hasBossPosition = st.hasBossPosition;
        snap.bossPosition = st.bossPosition;
        snap.challenges = st.challenges;
        snap.toasts = st.toasts;
    }

    if (snap.inMainMenu) {
        // Integrated Main Menu Co-op Hub (always accessible directly on the Main Menu!)
        RenderMainMenuIntegratedCoop(snap);
    } else {
        // Active Run HUD + Friend Radar Minimap
        RenderPartyAndChallengeHud(snap);
        RenderFriendMinimap(snap, now);

        // Integrated Pause Menu Co-op Command Sidebar whenever paused
        if (snap.isGamePaused) {
            RenderPauseMenuIntegratedCoop(snap);
        }
    }

    // Show Tactical Friend Map either when clicked via UI OR when viewing Megabonk's Pause Map
    if (fullMapOpen || (snap.isGamePaused && snap.pauseMapActive && snap.mode != SessionMode::Offline)) {
        RenderFullWorldMap(snap, now);
    }

    // Show full Multiplayer Hub Modal when opened from Pause Menu or HUD quick buttons
    if (modalTab != CoopModalTab::None) {
        RenderMultiplayerHubModal(snap, modalTab);
    }

    RenderToasts(snap, now);
}

} // namespace mbcoop::ui
