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

double NowSeconds() {
    using clock = std::chrono::steady_clock;
    static const auto start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}

ImU32 SlotColorU32(uint8_t slot) {
    static constexpr ImU32 kColors[kMaxPlayers] = {
        IM_COL32(85, 225, 255, 255),  // Slot 1: Cyan
        IM_COL32(105, 255, 135, 255), // Slot 2: Emerald
        IM_COL32(255, 205, 65, 255),  // Slot 3: Gold
        IM_COL32(255, 115, 220, 255)  // Slot 4: Magenta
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
// 1. PLAY -> CHARACTER LOBBY 3D OVERHEAD SLOT PLATES & TOP LOBBY STRIP
//    (Only shown while inside Megabonk's Play -> Character Select in Co-op!)
// =========================================================================

void RenderCharacterLobbyOverlay(const CoopState& snap) {
    if (!snap.inCharacterLobby || snap.mode == SessionMode::Offline) return;

    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* bg = ImGui::GetBackgroundDrawList();

    // A) Floating overhead nameplates directly over the 4 standing 3D character slots
    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        const auto& p = snap.players[i];
        float px = snap.lobbySlotVisible[i]
                     ? snap.lobbySlotScreenX[i]
                     : (io.DisplaySize.x * (0.28f + 0.145f * i));
        float py = snap.lobbySlotVisible[i]
                     ? (io.DisplaySize.y - snap.lobbySlotScreenY[i])
                     : (io.DisplaySize.y * 0.24f);

        char topLine[64];
        char subLine[64];
        ImU32 col = p.active ? SlotColorU32(i) : IM_COL32(165, 170, 185, 200);
        if (p.active) {
            std::snprintf(topLine, sizeof(topLine), "%s%s%s",
                          p.speaking ? "[MIC] " : "",
                          p.name.c_str(),
                          p.isHost ? " [HOST]" : "");
            std::snprintf(subLine, sizeof(subLine), "%s  |  Slot %u",
                          game::CharacterName(p.characterId), i + 1);
        } else {
            std::snprintf(topLine, sizeof(topLine), "SLOT %u - OPEN", i + 1);
            std::snprintf(subLine, sizeof(subLine), "Share Lobby Code");
        }

        ImVec2 sz1 = ImGui::CalcTextSize(topLine);
        ImVec2 sz2 = ImGui::CalcTextSize(subLine);
        float boxW = std::max(sz1.x, sz2.x) + 18.0f;
        float boxH = sz1.y + sz2.y + 12.0f;
        ImVec2 tl(px - boxW * 0.5f, py - boxH * 0.5f);
        ImVec2 br(px + boxW * 0.5f, py + boxH * 0.5f);

        bg->AddRectFilled(tl, br, IM_COL32(14, 14, 20, 205), 4.0f);
        bg->AddRect(tl, br, col, 4.0f, 0, 1.5f);
        bg->AddText(ImVec2(px - sz1.x * 0.5f, tl.y + 5.0f), col, topLine);
        bg->AddText(ImVec2(px - sz2.x * 0.5f, tl.y + 7.0f + sz1.y), IM_COL32(220, 224, 232, 220), subLine);
    }

    // B) Sleek inline Co-op Lobby Strip integrated cleanly at the top of the Character Select screen
    auto& st = CoopState::Get();
    auto& cfg = ModConfig::Get();
    auto& netMgr = net::NetManager::Get();
    bool isHost = (snap.mode == SessionMode::P2PHost);

    float barW = std::min(900.0f, io.DisplaySize.x - 40.0f);
    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - barW) * 0.5f, 14.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(barW, 0.0f), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar;
    if (ImGui::Begin("##PlayScreenLobbyStrip", nullptr, flags)) {
        int activeCount = 0;
        for (const auto& p : snap.players) if (p.active) ++activeCount;

        ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.24f, 1.0f), "CO-OP LOBBY (%d/4)", activeCount);
        ImGui::SameLine();

        const std::string& showCode = !snap.p2pInternetCode.empty() ? snap.p2pInternetCode : snap.p2pLanCode;
        if (isHost && !showCode.empty()) {
            ImGui::Text("|  CODE: %s", showCode.c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("Copy Code")) {
                ImGui::SetClipboardText(showCode.c_str());
            }
            if (!snap.p2pInternetCode.empty() && !snap.p2pLanCode.empty()) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Copy LAN Code")) {
                    ImGui::SetClipboardText(snap.p2pLanCode.c_str());
                }
            }
        } else {
            ImGui::TextDisabled("|  %s", snap.connectionStatus.c_str());
        }

        ImGui::SameLine(barW - 110.0f);
        if (ImGui::SmallButton("Leave Lobby")) {
            netMgr.Disconnect();
        }

        // Row 2: Inline Co-op Toggles (Shared XP, Shared Items, Co-op Challenges, Seed)
        bool changed = false;
        {
            std::lock_guard<std::mutex> lock(st.mutex);
            ImGui::BeginDisabled(!isHost);
            if (ImGui::Checkbox("Shared XP", &st.settings.sharedXp)) {
                cfg.sharedXp = st.settings.sharedXp;
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Checkbox("Shared Items", &st.settings.sharedItems)) {
                cfg.sharedItems = st.settings.sharedItems;
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Checkbox("Co-op Challenges", &st.settings.coopChallengesEnabled)) {
                cfg.coopChallengesEnabled = st.settings.coopChallengesEnabled;
                changed = true;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("Seed: %d", st.settings.sharedMapSeed);
            if (isHost) {
                ImGui::SameLine();
                if (ImGui::SmallButton("New Seed")) {
                    st.settings.sharedMapSeed = static_cast<int32_t>(GetTickCount64() & 0x7FFFFFFF);
                    changed = true;
                }
            }
            ImGui::EndDisabled();
        }
        if (changed && isHost) {
            netMgr.BroadcastSettings();
        }
    }
    ImGui::End();
}

// =========================================================================
// 2. MERGED FULLMAP FRIEND TAGS & PULSING PINGS (on Megabonk's existing FullMap)
// =========================================================================

void RenderMergedFullMapOverlays(const CoopState& snap, double now) {
    if (!snap.fullMapOpen || snap.mode == SessionMode::Offline) return;

    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const auto& me = snap.players[snap.localSlot];

    // Megabonk renders FullMap centered in a square area (~72% of screen height)
    float mapSize = std::min(io.DisplaySize.x, io.DisplaySize.y) * 0.72f;
    float mapLeft = (io.DisplaySize.x - mapSize) * 0.5f;
    float mapTop  = (io.DisplaySize.y - mapSize) * 0.5f;

    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        const auto& p = snap.players[i];
        if (!p.active || !p.inRun) continue;

        if (snap.fullMapPingVisible[i] && p.hasPing && now < p.pingExpireTime) {
            float px = mapLeft + std::clamp(snap.fullMapPingVpX[i], 0.0f, 1.0f) * mapSize;
            float py = mapTop  + (1.0f - std::clamp(snap.fullMapPingVpY[i], 0.0f, 1.0f)) * mapSize;
            float pulse = 7.0f + 7.0f * std::fabs(std::sin(static_cast<float>(now) * 4.5f));
            fg->AddCircle(ImVec2(px, py), pulse, SlotColorU32(i), 24, 2.5f);
            fg->AddText(ImVec2(px + 10.0f, py - 7.0f), SlotColorU32(i), ("PING: " + p.name).c_str());
        }

        if (i == snap.localSlot || !snap.fullMapFriendVisible[i]) continue;

        float fx = mapLeft + std::clamp(snap.fullMapFriendVpX[i], 0.0f, 1.0f) * mapSize;
        float fy = mapTop  + (1.0f - std::clamp(snap.fullMapFriendVpY[i], 0.0f, 1.0f)) * mapSize;

        float dist = std::sqrt(
            (p.position.x - me.position.x) * (p.position.x - me.position.x) +
            (p.position.z - me.position.z) * (p.position.z - me.position.z)
        );

        ImU32 col = p.isDead ? IM_COL32(220, 70, 70, 255) : SlotColorU32(i);
        fg->AddCircleFilled(ImVec2(fx, fy), 6.0f, col);
        fg->AddCircle(ImVec2(fx, fy), 7.5f, IM_COL32(10, 10, 14, 255), 16, 2.0f);

        char tag[72];
        std::snprintf(tag, sizeof(tag), "%s (%.0fm)%s", p.name.c_str(), dist, p.isDead ? " [DOWN]" : "");
        ImVec2 sz = ImGui::CalcTextSize(tag);
        fg->AddRectFilled(ImVec2(fx + 9.0f, fy - sz.y * 0.5f - 2.0f),
                          ImVec2(fx + 15.0f + sz.x, fy + sz.y * 0.5f + 2.0f),
                          IM_COL32(12, 12, 18, 195), 3.0f);
        fg->AddText(ImVec2(fx + 12.0f, fy - sz.y * 0.5f), col, tag);
    }
}

// =========================================================================
// 3. FRAMELESS IN-RUN SQUAD STATUS & CO-OP CHALLENGES (ONLY IN CO-OP!)
// =========================================================================

void RenderInRunCoopHud(const CoopState& snap) {
    if (snap.inMainMenu || snap.inCharacterLobby || snap.mode == SessionMode::Offline) return;

    ImDrawList* fg = ImGui::GetForegroundDrawList();
    float x = 18.0f;
    float y = 18.0f;

    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        const auto& p = snap.players[i];
        if (!p.active || i == snap.localSlot) continue;

        char hdr[80];
        std::snprintf(hdr, sizeof(hdr), "%s%s  Lv.%d  %s  (%ums)",
                      p.speaking ? "[MIC] " : "",
                      p.name.c_str(), p.level, game::CharacterName(p.characterId), p.pingMs);

        ImU32 col = SlotColorU32(i);
        fg->AddRectFilled(ImVec2(x, y), ImVec2(x + 215.0f, y + 34.0f), IM_COL32(12, 12, 18, 170), 3.0f);
        fg->AddRect(ImVec2(x, y), ImVec2(x + 215.0f, y + 34.0f), col, 3.0f, 0, 1.0f);
        fg->AddText(ImVec2(x + 7.0f, y + 3.0f), col, hdr);

        float hpFrac = (p.maxHp > 0.0f) ? std::clamp(p.hp / p.maxHp, 0.0f, 1.0f) : 0.0f;
        fg->AddRectFilled(ImVec2(x + 7.0f, y + 21.0f), ImVec2(x + 208.0f, y + 29.0f), IM_COL32(35, 35, 45, 220), 2.0f);
        fg->AddRectFilled(ImVec2(x + 7.0f, y + 21.0f), ImVec2(x + 7.0f + 201.0f * hpFrac, y + 29.0f),
                          p.isDead ? IM_COL32(180, 45, 45, 255) : IM_COL32(65, 215, 105, 255), 2.0f);
        y += 40.0f;
    }

    // Compact Co-op Challenge Progress (up to 3 active challenges)
    if (snap.settings.coopChallengesEnabled) {
        int shown = 0;
        for (const auto& ch : snap.challenges) {
            if (!ch.enabled || ch.completed || ch.failed) continue;
            if (shown == 0) {
                y += 4.0f;
                fg->AddText(ImVec2(x + 4.0f, y), IM_COL32(250, 210, 75, 240), "CO-OP CHALLENGES");
                y += 18.0f;
            }
            float frac = (ch.target > 0) ? std::clamp(static_cast<float>(ch.current) / ch.target, 0.0f, 1.0f) : 0.0f;
            char lbl[64];
            std::snprintf(lbl, sizeof(lbl), "%s (%u/%u)", ch.title.c_str(), ch.current, ch.target);
            fg->AddRectFilled(ImVec2(x, y), ImVec2(x + 215.0f, y + 18.0f), IM_COL32(12, 12, 18, 175), 3.0f);
            fg->AddRectFilled(ImVec2(x + 1.0f, y + 1.0f), ImVec2(x + 1.0f + 213.0f * frac, y + 17.0f),
                              IM_COL32(225, 165, 40, 150), 2.0f);
            fg->AddText(ImVec2(x + 6.0f, y + 2.0f), IM_COL32(245, 245, 245, 255), lbl);
            y += 22.0f;
            if (++shown >= 3) break;
        }
    }
}

void RenderToasts(const CoopState& snap, double now) {
    const ImGuiIO& io = ImGui::GetIO();
    float y = io.DisplaySize.y - 44.0f;
    ImDrawList* fg = ImGui::GetForegroundDrawList();

    for (auto it = snap.toasts.rbegin(); it != snap.toasts.rend(); ++it) {
        if (now > it->expireTime) continue;
        ImVec2 sz = ImGui::CalcTextSize(it->text.c_str());
        ImVec2 pos((io.DisplaySize.x - sz.x) * 0.5f, y);
        fg->AddRectFilled(ImVec2(pos.x - 10.0f, pos.y - 4.0f),
                          ImVec2(pos.x + sz.x + 10.0f, pos.y + sz.y + 4.0f),
                          IM_COL32(12, 12, 18, 210), 4.0f);
        fg->AddText(pos, it->rgbaColor, it->text.c_str());
        y -= (sz.y + 14.0f);
    }
}

// =========================================================================
// 4. IN-PLACE SUB-PANELS (Opened ONLY when clicking native cloned buttons!)
// =========================================================================

void RenderVoiceChatPanel() {
    auto& cfg = ModConfig::Get();
    auto& st = CoopState::Get();
    auto& voiceMgr = voice::VoiceChat::Get();
    const ImGuiIO& io = ImGui::GetIO();

    ImVec2 sz(520.0f, 430.0f);
    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - sz.x) * 0.5f, (io.DisplaySize.y - sz.y) * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(sz, ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("##NativeVoiceChatPanel", nullptr, flags)) {
        ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.24f, 1.0f), "VOICE CHAT");
        ImGui::SameLine();
        ImGui::TextDisabled("  Mic: %s  |  Speaker: %s",
                            voiceMgr.IsCaptureDeviceReady() ? "Ready" : "Unavailable",
                            voiceMgr.IsPlaybackDeviceReady() ? "Ready" : "Unavailable");
        ImGui::Separator();

        ImGui::Checkbox("Enable In-Game Voice Chat", &cfg.voiceEnabled);
        ImGui::SameLine();
        ImGui::Checkbox("Mute Microphone", &cfg.voiceSelfMuted);
        ImGui::SliderFloat("Master Voice Volume", &cfg.voiceMasterVolume, 0.0f, 2.0f, "%.2f");

        ImGui::Separator();
        int modeIdx = cfg.voicePushToTalk ? 0 : 1;
        if (ImGui::RadioButton("Push-to-Talk", modeIdx == 0)) cfg.voicePushToTalk = true;
        ImGui::SameLine();
        if (ImGui::RadioButton("Open Mic (Voice Activity)", modeIdx == 1)) cfg.voicePushToTalk = false;

        if (cfg.voicePushToTalk) {
            static constexpr int kPttKeys[] = {'V', 'T', VK_CAPITAL, VK_LMENU, VK_XBUTTON1, VK_XBUTTON2};
            ImGui::SetNextItemWidth(170.0f);
            if (ImGui::BeginCombo("Push-to-Talk Key", PttKeyLabel(cfg.voicePttVk))) {
                for (int vk : kPttKeys) {
                    if (ImGui::Selectable(PttKeyLabel(vk), cfg.voicePttVk == vk)) cfg.voicePttVk = vk;
                }
                ImGui::EndCombo();
            }
        } else {
            ImGui::SliderFloat("Mic Threshold", &cfg.voiceVadThreshold, 0.005f, 0.15f, "%.3f");
        }

        float micLvl = std::clamp(voiceMgr.GetLocalMicLevel() * 4.0f, 0.0f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
                              voiceMgr.IsLocalTransmitting() ? ImVec4(0.30f, 0.92f, 0.45f, 1.0f)
                                                             : ImVec4(0.65f, 0.55f, 0.22f, 1.0f));
        ImGui::ProgressBar(micLvl, ImVec2(-1.0f, 18.0f),
                           voiceMgr.IsLocalTransmitting() ? "TRANSMITTING" : "Mic Input Level");
        ImGui::PopStyleColor();

        ImGui::Separator();
        ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.24f, 1.0f), "SQUAD MIXER");
        bool anyRemote = false;
        {
            std::lock_guard<std::mutex> lock(st.mutex);
            for (uint8_t i = 0; i < kMaxPlayers; ++i) {
                auto& p = st.players[i];
                if (!p.active || i == st.localSlot) continue;
                anyRemote = true;
                ImGui::PushID(300 + i);
                ImGui::TextColored(SlotColorVec4(i), "%s %s", p.name.c_str(), p.speaking ? "[TALKING]" : "");
                ImGui::SameLine();
                ImGui::Checkbox("Mute", &p.mutedLocally);
                ImGui::SameLine();
                ImGui::SetNextItemWidth(160.0f);
                ImGui::SliderFloat("Vol", &p.localVolume, 0.0f, 2.0f, "%.2f");
                ImGui::PopID();
            }
        }
        if (!anyRemote) {
            ImGui::TextDisabled("Squad members appear here when you are in a Co-op lobby.");
        }

        ImGui::SetCursorPosY(sz.y - 44.0f);
        if (ImGui::Button("SAVE & BACK", ImVec2(-1.0f, 32.0f))) {
            cfg.Save("megabonk_coop.ini");
            CloseModal();
        }
    }
    ImGui::End();
}

void RenderJoinLobbyPanel() {
    auto& cfg = ModConfig::Get();
    auto& st = CoopState::Get();
    auto& netMgr = net::NetManager::Get();
    auto& forms = Forms();
    const ImGuiIO& io = ImGui::GetIO();

    ImVec2 sz(560.0f, 440.0f);
    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - sz.x) * 0.5f, (io.DisplaySize.y - sz.y) * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(sz, ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("##NativeJoinLobbyPanel", nullptr, flags)) {
        ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.24f, 1.0f), "JOIN CO-OP LOBBY (PEER-TO-PEER)");
        ImGui::Separator();

        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::InputText("Your Name", forms.nameBuf, sizeof(forms.nameBuf))) {
            cfg.playerName = forms.nameBuf;
        }
        ImGui::Spacing();

        ImGui::Text("JOIN BY P2P LOBBY CODE (MB-XXXXX-XXXXX-XXXXX)");
        ImGui::SetNextItemWidth(300.0f);
        ImGui::InputText("##JoinCode", forms.joinCodeBuf, sizeof(forms.joinCodeBuf), ImGuiInputTextFlags_CharsUppercase);
        ImGui::SameLine();
        if (ImGui::Button("Paste")) {
            const char* clip = ImGui::GetClipboardText();
            if (clip) {
                std::strncpy(forms.joinCodeBuf, clip, sizeof(forms.joinCodeBuf) - 1);
                forms.joinCodeBuf[sizeof(forms.joinCodeBuf) - 1] = '\0';
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Join")) {
            if (netMgr.JoinByP2PCode(forms.joinCodeBuf)) {
                CloseModal();
            }
        }

        ImGui::Separator();
        ImGui::Text("OPEN LAN / VIRTUAL-LAN LOBBIES");
        ImGui::SameLine();
        if (ImGui::SmallButton("Refresh")) {
            netMgr.RefreshP2PLobbyBrowser();
        }

        std::vector<LobbySummary> lobbies;
        std::string status;
        {
            std::lock_guard<std::mutex> lock(st.mutex);
            lobbies = st.lobbyBrowser;
            status = st.connectionStatus;
        }

        if (ImGui::BeginTable("##JoinLobbyBrowser", 4,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                              ImVec2(0, 115.0f))) {
            ImGui::TableSetupColumn("Lobby");
            ImGui::TableSetupColumn("Host", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("Squad", ImGuiTableColumnFlags_WidthFixed, 50.0f);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 56.0f);
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < lobbies.size(); ++i) {
                const auto& l = lobbies[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::Text("%s %s%s", l.name.c_str(),
                                                      l.sharedXp ? "[XP]" : "",
                                                      l.sharedItems ? "[Items]" : "");
                ImGui::TableNextColumn(); ImGui::TextUnformatted(l.hostName.c_str());
                ImGui::TableNextColumn(); ImGui::Text("%u/%u", l.playerCount, l.maxPlayers);
                ImGui::TableNextColumn();
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::SmallButton("Join")) {
                    netMgr.ConnectDirect(l.hostIp, l.hostPort, 0);
                    CloseModal();
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        ImGui::Separator();
        ImGui::Text("DIRECT IP:PORT");
        ImGui::SetNextItemWidth(200.0f);
        if (ImGui::InputText("##DirIp", forms.directIpBuf, sizeof(forms.directIpBuf))) {
            cfg.directIp = forms.directIpBuf;
        }
        ImGui::SameLine();
        int dPort = cfg.directPort;
        ImGui::SetNextItemWidth(85.0f);
        if (ImGui::InputInt("##DirPort", &dPort, 0, 0)) {
            cfg.directPort = static_cast<uint16_t>(std::clamp(dPort, 1, 65535));
        }
        ImGui::SameLine();
        if (ImGui::Button("Connect Direct")) {
            netMgr.ConnectDirect(cfg.directIp, cfg.directPort, 0);
            CloseModal();
        }

        ImGui::TextDisabled("Status: %s", status.c_str());
        ImGui::SetCursorPosY(sz.y - 44.0f);
        if (ImGui::Button("BACK", ImVec2(-1.0f, 32.0f))) {
            CloseModal();
        }
    }
    ImGui::End();
}

void RenderPauseCoopLobbyPanel(const CoopState& snap) {
    auto& cfg = ModConfig::Get();
    auto& st = CoopState::Get();
    auto& netMgr = net::NetManager::Get();
    auto& forms = Forms();
    const ImGuiIO& io = ImGui::GetIO();

    ImVec2 sz(600.0f, 520.0f);
    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - sz.x) * 0.5f, (io.DisplaySize.y - sz.y) * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(sz, ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("##NativePauseCoopPanel", nullptr, flags)) {
        bool isHost = (snap.mode == SessionMode::P2PHost);
        bool isOnline = (snap.mode != SessionMode::Offline);

        ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.24f, 1.0f), "CO-OP LOBBY & CHALLENGES");
        ImGui::SameLine();
        ImGui::TextDisabled("  %s", snap.connectionStatus.c_str());
        ImGui::Separator();

        if (!isOnline) {
            if (ImGui::Button("Host P2P Lobby", ImVec2(170.0f, 30.0f))) {
                netMgr.HostP2PLobby(cfg.defaultLobbyName, cfg.hostPort, cfg.defaultLobbyPublic);
            }
            ImGui::SameLine();
            if (ImGui::Button("Join with Code / IP", ImVec2(180.0f, 30.0f))) {
                OpenModalTab(CoopModalTab::JoinLobby);
            }
        } else {
            const std::string& code = !snap.p2pInternetCode.empty() ? snap.p2pInternetCode : snap.p2pLanCode;
            if (isHost && !code.empty()) {
                ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.35f, 1.0f), "P2P Invite Code: %s", code.c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton("Copy")) ImGui::SetClipboardText(code.c_str());
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("Leave Squad")) netMgr.Disconnect();
        }

        ImGui::Separator();
        bool changed = false;
        {
            std::lock_guard<std::mutex> lock(st.mutex);
            ImGui::BeginDisabled(isOnline && !isHost);
            if (ImGui::Checkbox("Shared XP", &st.settings.sharedXp)) { cfg.sharedXp = st.settings.sharedXp; changed = true; }
            ImGui::SameLine();
            if (ImGui::Checkbox("Shared Items", &st.settings.sharedItems)) { cfg.sharedItems = st.settings.sharedItems; changed = true; }
            ImGui::SameLine();
            if (ImGui::Checkbox("Co-op Challenges", &st.settings.coopChallengesEnabled)) { cfg.coopChallengesEnabled = st.settings.coopChallengesEnabled; changed = true; }

            ImGui::BeginChild("##PauseChallengeList", ImVec2(0, 155.0f), true);
            for (auto& ch : st.challenges) {
                bool en = ((st.settings.enabledChallengeMask & (1u << ch.id)) != 0);
                ImGui::PushID(ch.id);
                if (ImGui::Checkbox("##ch", &en)) {
                    if (en) st.settings.enabledChallengeMask |= (1u << ch.id);
                    else st.settings.enabledChallengeMask &= ~(1u << ch.id);
                    ch.enabled = en;
                    changed = true;
                }
                ImGui::SameLine();
                ImVec4 col = ch.completed ? ImVec4(0.35f, 0.95f, 0.55f, 1.0f)
                           : (ch.failed ? ImVec4(1.0f, 0.40f, 0.40f, 1.0f) : ImVec4(0.95f, 0.95f, 0.95f, 1.0f));
                ImGui::TextColored(col, "%s", ch.title.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("- %s [%u/%u]", ch.description.c_str(), ch.current, ch.target);
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::EndDisabled();
        }
        if (changed && isHost) netMgr.BroadcastSettings();

        ImGui::Separator();
        ImGui::Text("SQUAD CHAT");
        ImGui::BeginChild("##PauseChatScroll", ImVec2(0, 95.0f), true);
        {
            std::lock_guard<std::mutex> lock(st.mutex);
            for (const auto& m : st.chatLog) {
                ImGui::TextWrapped("[%s]: %s", m.sender.c_str(), m.text.c_str());
            }
        }
        ImGui::EndChild();

        ImGui::SetNextItemWidth(-74.0f);
        bool sendNow = ImGui::InputText("##PauseChatIn", forms.chatInputBuf, sizeof(forms.chatInputBuf),
                                        ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if ((sendNow || ImGui::Button("Send")) && forms.chatInputBuf[0] != '\0') {
            netMgr.SendChatMessage(forms.chatInputBuf);
            forms.chatInputBuf[0] = '\0';
        }

        ImGui::SetCursorPosY(sz.y - 44.0f);
        if (ImGui::Button("BACK", ImVec2(-1.0f, 32.0f))) {
            CloseModal();
        }
    }
    ImGui::End();
}

} // namespace

void RenderCoopOverlay(CoopModalTab modalTab) {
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
        snap.inMainMenu = st.inMainMenu;
        snap.inCharacterLobby = st.inCharacterLobby;
        snap.isGamePaused = st.isGamePaused;
        snap.fullMapOpen = st.fullMapOpen;
        snap.settings = st.settings;
        snap.players = st.players;
        snap.lobbySlotVisible = st.lobbySlotVisible;
        snap.lobbySlotScreenX = st.lobbySlotScreenX;
        snap.lobbySlotScreenY = st.lobbySlotScreenY;
        snap.fullMapFriendVisible = st.fullMapFriendVisible;
        snap.fullMapFriendVpX = st.fullMapFriendVpX;
        snap.fullMapFriendVpY = st.fullMapFriendVpY;
        snap.fullMapPingVisible = st.fullMapPingVisible;
        snap.fullMapPingVpX = st.fullMapPingVpX;
        snap.fullMapPingVpY = st.fullMapPingVpY;
        snap.challenges = st.challenges;
        snap.toasts = st.toasts;
    }

    // 1. Inside Play -> Character Select: 4-slot 3D character plates + compact top lobby strip
    RenderCharacterLobbyOverlay(snap);

    // 2. Merged directly onto Megabonk's existing FullMap (no separate map window!)
    RenderMergedFullMapOverlays(snap, now);

    // 3. Minimal frameless in-run Co-op squad HP & challenges (hidden in solo play!)
    RenderInRunCoopHud(snap);

    // 4. Native-triggered sub-panels (opened ONLY when clicking cloned Megabonk buttons)
    if (modalTab == CoopModalTab::Voice) {
        RenderVoiceChatPanel();
    } else if (modalTab == CoopModalTab::JoinLobby) {
        RenderJoinLobbyPanel();
    } else if (modalTab == CoopModalTab::Lobby) {
        RenderPauseCoopLobbyPanel(snap);
    }

    // 5. Event toasts
    RenderToasts(snap, now);
}

} // namespace mbcoop::ui
