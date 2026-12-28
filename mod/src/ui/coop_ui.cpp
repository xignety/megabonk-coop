#include "ui/coop_ui.h"
#include "core/config.h"
#include "core/coop_state.h"
#include "game/coop_challenges.h"
#include "game/megabonk_enums.h"
#include "net/net_manager.h"
#include "ui/dx11_hook.h"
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

void RenderFriendMinimap(const CoopState& snap, double now) {
    const auto& cfg = ModConfig::Get();
    if (!cfg.showFriendMinimap) return;
    if (snap.mode == SessionMode::Offline) return;

    const ImGuiIO& io = ImGui::GetIO();
    const float sz = std::clamp(cfg.minimapSize, 140.0f, 340.0f);
    const float pad = 16.0f;

    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - sz - pad, pad), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(sz, sz + 26.0f), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoInputs;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 6));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.05f, 0.07f, 0.11f, 0.80f));

    if (ImGui::Begin("##MBCoopFriendMinimap", nullptr, flags)) {
        ImGui::TextColored(ImVec4(0.45f, 0.88f, 1.0f, 1.0f), "SQUAD RADAR");
        ImGui::SameLine();
        ImGui::TextDisabled("[M] Map");

        ImVec2 origin = ImGui::GetCursorScreenPos();
        float mapSide = sz - 12.0f;
        ImVec2 center(origin.x + mapSide * 0.5f, origin.y + mapSide * 0.5f);
        float radius = mapSide * 0.48f;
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

void RenderFullWorldMap(const CoopState& snap, double now) {
    const ImGuiIO& io = ImGui::GetIO();
    ImVec2 winSize(std::min(760.0f, io.DisplaySize.x * 0.78f),
                   std::min(620.0f, io.DisplaySize.y * 0.80f));
    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - winSize.x) * 0.5f,
                                   (io.DisplaySize.y - winSize.y) * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(winSize, ImGuiCond_Always);

    bool open = true;
    if (ImGui::Begin("Megabonk Co-op Tactical Map (Click anywhere to Ping | M or ESC to close)", &open,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize)) {
        ImVec2 canvasPos = ImGui::GetCursorScreenPos();
        ImVec2 canvasSize = ImGui::GetContentRegionAvail();
        canvasSize.y -= 28.0f;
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

        ImGui::TextDisabled("Left-click anywhere on the map to place a 12-second ping visible to all squad members.");
    }
    ImGui::End();
    if (!open) SetFullMapOpen(false);
}

void RenderPartyAndChallengeHud(const CoopState& snap) {
    const auto& cfg = ModConfig::Get();
    if (!cfg.showPartyHud) return;

    ImGui::SetNextWindowPos(ImVec2(14.0f, 14.0f), ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.05f, 0.07f, 0.11f, 0.72f));

    if (ImGui::Begin("##MBCoopPartyHud", nullptr, flags)) {
        if (snap.mode == SessionMode::Offline) {
            ImGui::TextColored(ImVec4(0.55f, 0.85f, 1.0f, 0.95f), "Megabonk P2P Co-op Ready");
            ImGui::SameLine();
            ImGui::TextDisabled("[F1] Co-op Menu");
        } else {
            ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.65f, 1.0f), "P2P SQUAD");
            if (!snap.activeLobbyName.empty()) {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "[%s]", snap.activeLobbyName.c_str());
            }
            ImGui::SameLine();
            ImGui::TextDisabled("[F1] Menu  [M] Map");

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
                ImGui::ProgressBar(hpFrac, ImVec2(210.0f, 13.0f), hpOverlay);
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
                    ImGui::ProgressBar(frac, ImVec2(210.0f, 14.0f), prog);
                    ImGui::PopStyleColor();
                    if (++shown >= 3) break;
                }
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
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

void RenderMainControlPanel() {
    auto& cfg = ModConfig::Get();
    auto& st = CoopState::Get();
    auto& netMgr = net::NetManager::Get();
    auto& voiceMgr = voice::VoiceChat::Get();

    static char nameBuf[24] = {};
    static char directIpBuf[64] = {};
    static char lobbyNameBuf[32] = {};
    static char joinCodeBuf[32] = {};
    static char chatInputBuf[128] = {};
    static bool buffersInited = false;

    if (!buffersInited) {
        std::strncpy(nameBuf, cfg.playerName.c_str(), sizeof(nameBuf) - 1);
        std::strncpy(directIpBuf, cfg.directIp.c_str(), sizeof(directIpBuf) - 1);
        std::strncpy(lobbyNameBuf, cfg.defaultLobbyName.c_str(), sizeof(lobbyNameBuf) - 1);
        buffersInited = true;
    }

    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowSize(ImVec2(690.0f, 570.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - 690.0f) * 0.5f,
                                   (io.DisplaySize.y - 570.0f) * 0.5f), ImGuiCond_FirstUseEver);

    bool open = true;
    if (ImGui::Begin("Megabonk Co-op Mod (4-Player Peer-to-Peer)  |  Press F1 / Insert to toggle", &open)) {
        SessionMode mode;
        std::string status;
        std::string inetCode;
        std::string lanCode;
        std::string natStatus;
        std::string hookSummary;
        {
            std::lock_guard<std::mutex> lock(st.mutex);
            mode = st.mode;
            status = st.connectionStatus;
            inetCode = st.p2pInternetCode;
            lanCode = st.p2pLanCode;
            natStatus = st.natStatus;
            hookSummary = st.hookSummary;
        }
        bool isHost = (mode == SessionMode::P2PHost);
        bool isOnline = (mode != SessionMode::Offline);

        ImGui::TextColored(isOnline ? ImVec4(0.35f, 0.95f, 0.60f, 1.0f) : ImVec4(0.75f, 0.80f, 0.88f, 1.0f),
                           "Status: %s", status.c_str());
        if (isOnline) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Disconnect")) {
                netMgr.Disconnect();
            }
        }
        if (isHost) {
            ImGui::TextDisabled("NAT / UPnP: %s", natStatus.c_str());
            if (!inetCode.empty()) {
                ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "Internet P2P Code: %s", inetCode.c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton("Copy Internet Code")) {
                    ImGui::SetClipboardText(inetCode.c_str());
                }
            }
            if (!lanCode.empty()) {
                ImGui::TextColored(ImVec4(0.55f, 0.90f, 1.0f, 1.0f), "LAN/VPN P2P Code:  %s", lanCode.c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton("Copy LAN Code")) {
                    ImGui::SetClipboardText(lanCode.c_str());
                }
            }
        }

        if (ImGui::BeginTabBar("##MBCoopTabs")) {
            // =================================================================
            // TAB 1: BUILT-IN P2P LOBBIES & DIRECT CONNECT
            // =================================================================
            if (ImGui::BeginTabItem("P2P Lobbies & Direct")) {
                ImGui::SetNextItemWidth(220.0f);
                if (ImGui::InputText("Your Name", nameBuf, sizeof(nameBuf))) {
                    cfg.playerName = nameBuf;
                }
                ImGui::SameLine();
                ImGui::Checkbox("Auto-UPnP Port Forward", &cfg.autoUpnp);
                ImGui::Separator();

                // 1. Host Built-In P2P Lobby
                ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Host Peer-to-Peer Lobby (Built-In, Zero Server Required)");
                ImGui::SetNextItemWidth(190.0f);
                if (ImGui::InputText("Lobby Name", lobbyNameBuf, sizeof(lobbyNameBuf))) {
                    cfg.defaultLobbyName = lobbyNameBuf;
                }
                ImGui::SameLine();
                int hPort = cfg.hostPort;
                ImGui::SetNextItemWidth(85.0f);
                if (ImGui::InputInt("UDP Port", &hPort, 0, 0)) {
                    cfg.hostPort = static_cast<uint16_t>(std::clamp(hPort, 1, 65535));
                }
                ImGui::SameLine();
                ImGui::Checkbox("Public (LAN Browser)", &cfg.defaultLobbyPublic);
                ImGui::SameLine();
                if (ImGui::Button("Host P2P Lobby")) {
                    netMgr.HostP2PLobby(cfg.defaultLobbyName, cfg.hostPort, cfg.defaultLobbyPublic);
                }

                ImGui::Separator();

                // 2. Join via Self-Contained P2P Invite Code
                ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Join via P2P Invite Code (MB-XXXXX-XXXXX-XXXXX)");
                ImGui::SetNextItemWidth(260.0f);
                ImGui::InputText("Invite Code", joinCodeBuf, sizeof(joinCodeBuf), ImGuiInputTextFlags_CharsUppercase);
                ImGui::SameLine();
                if (ImGui::Button("Join P2P Code")) {
                    netMgr.JoinByP2PCode(joinCodeBuf);
                }
                ImGui::SameLine();
                if (ImGui::Button("Paste")) {
                    const char* clip = ImGui::GetClipboardText();
                    if (clip) {
                        std::strncpy(joinCodeBuf, clip, sizeof(joinCodeBuf) - 1);
                        joinCodeBuf[sizeof(joinCodeBuf) - 1] = '\0';
                    }
                }

                // 3. Built-In P2P LAN / Virtual-LAN Lobby Browser
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Built-In P2P Lobby Browser (LAN / ZeroTier / Tailscale / Radmin)");
                ImGui::SameLine();
                if (ImGui::SmallButton("Refresh")) {
                    netMgr.RefreshP2PLobbyBrowser();
                }

                std::vector<LobbySummary> lobbies;
                {
                    std::lock_guard<std::mutex> lock(st.mutex);
                    lobbies = st.lobbyBrowser;
                }
                if (ImGui::BeginTable("##P2PLobbyTable", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 95.0f))) {
                    ImGui::TableSetupColumn("Lobby Name");
                    ImGui::TableSetupColumn("Host", ImGuiTableColumnFlags_WidthFixed, 100.0f);
                    ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthFixed, 130.0f);
                    ImGui::TableSetupColumn("Players", ImGuiTableColumnFlags_WidthFixed, 58.0f);
                    ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 58.0f);
                    ImGui::TableHeadersRow();

                    for (size_t idx = 0; idx < lobbies.size(); ++idx) {
                        const auto& l = lobbies[idx];
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn(); ImGui::Text("%s %s%s", l.name.c_str(),
                                                              l.sharedXp ? "[XP]" : "",
                                                              l.sharedItems ? "[Items]" : "");
                        ImGui::TableNextColumn(); ImGui::TextUnformatted(l.hostName.c_str());
                        ImGui::TableNextColumn(); ImGui::Text("%s:%u", l.hostIp.c_str(), l.hostPort);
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

                ImGui::Separator();

                // 4. Direct IP:Port Connection
                ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Direct IP:Port Peer-to-Peer Connection");
                ImGui::SetNextItemWidth(180.0f);
                if (ImGui::InputText("Friend IP", directIpBuf, sizeof(directIpBuf))) {
                    cfg.directIp = directIpBuf;
                }
                ImGui::SameLine();
                int dPort = cfg.directPort;
                ImGui::SetNextItemWidth(85.0f);
                if (ImGui::InputInt("Port##Direct", &dPort, 0, 0)) {
                    cfg.directPort = static_cast<uint16_t>(std::clamp(dPort, 1, 65535));
                }
                ImGui::SameLine();
                if (ImGui::Button("Connect Direct")) {
                    netMgr.ConnectDirect(cfg.directIp, cfg.directPort, 0);
                }

                // Connected Squad Roster
                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.65f, 1.0f), "Current Squad (Max 4 Players)");
                {
                    std::lock_guard<std::mutex> lock(st.mutex);
                    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
                        const auto& p = st.players[i];
                        if (!p.active) continue;
                        ImGui::TextColored(SlotColorVec4(i), "Slot %u: %s%s",
                                           i + 1, p.name.c_str(), p.isHost ? " [HOST]" : "");
                        ImGui::SameLine();
                        ImGui::TextDisabled("| %s | Lv.%d | HP %.0f/%.0f | Ping %ums",
                                            game::CharacterName(p.characterId), p.level, p.hp, p.maxHp, p.pingMs);
                    }
                }
                ImGui::EndTabItem();
            }

            // =================================================================
            // TAB 2: TOGGLES & CO-OP CHALLENGES
            // =================================================================
            if (ImGui::BeginTabItem("Co-op Toggles & Challenges")) {
                bool canEdit = (!isOnline || isHost);
                if (!canEdit) {
                    ImGui::TextColored(ImVec4(1.0f, 0.80f, 0.35f, 1.0f),
                                       "Settings are controlled by the Host and synced automatically.");
                }

                bool changed = false;
                {
                    std::lock_guard<std::mutex> lock(st.mutex);
                    ImGui::BeginDisabled(!canEdit);

                    if (ImGui::Checkbox("Shared XP (All friends receive XP when anyone picks up XP)", &st.settings.sharedXp)) {
                        cfg.sharedXp = st.settings.sharedXp;
                        changed = true;
                    }
                    if (ImGui::Checkbox("Shared Items (Items picked up are granted to every friend)", &st.settings.sharedItems)) {
                        cfg.sharedItems = st.settings.sharedItems;
                        changed = true;
                    }
                    if (ImGui::Checkbox("Enable Co-op Challenges (Team objectives & HUD tracker)", &st.settings.coopChallengesEnabled)) {
                        cfg.coopChallengesEnabled = st.settings.coopChallengesEnabled;
                        changed = true;
                    }

                    ImGui::SetNextItemWidth(150.0f);
                    if (ImGui::InputInt("Shared Map Seed", &st.settings.sharedMapSeed)) {
                        changed = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Randomize Seed")) {
                        st.settings.sharedMapSeed = static_cast<int32_t>(GetTickCount64() & 0x7FFFFFFF);
                        changed = true;
                    }

                    ImGui::Separator();
                    ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.35f, 1.0f), "Co-op Challenges Selection & Progress");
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
                        ImGui::TextDisabled("- %s [%u/%u]%s",
                                            ch.description.c_str(), ch.current, ch.target,
                                            ch.completed ? " DONE!" : (ch.failed ? " FAILED" : ""));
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

                ImGui::EndTabItem();
            }

            // =================================================================
            // TAB 3: NATIVE VOICE CHAT
            // =================================================================
            if (ImGui::BeginTabItem("Voice Chat")) {
                ImGui::Text("Mic Capture: %s  |  Audio Output: %s",
                            voiceMgr.IsCaptureDeviceReady() ? "WASAPI Ready" : "Unavailable",
                            voiceMgr.IsPlaybackDeviceReady() ? "WASAPI Ready" : "Unavailable");
                ImGui::Separator();

                ImGui::Checkbox("Enable Native In-Game Voice Chat", &cfg.voiceEnabled);
                ImGui::Checkbox("Mute My Microphone", &cfg.voiceSelfMuted);
                ImGui::SliderFloat("Master Voice Volume", &cfg.voiceMasterVolume, 0.0f, 2.0f, "%.2f");

                ImGui::Separator();
                int modeIdx = cfg.voicePushToTalk ? 0 : 1;
                if (ImGui::RadioButton("Push-to-Talk", modeIdx == 0)) cfg.voicePushToTalk = true;
                ImGui::SameLine();
                if (ImGui::RadioButton("Voice Activity (Open Mic)", modeIdx == 1)) cfg.voicePushToTalk = false;

                if (cfg.voicePushToTalk) {
                    static constexpr int kPttKeys[] = {'V', 'T', VK_CAPITAL, VK_LMENU, VK_XBUTTON1, VK_XBUTTON2};
                    if (ImGui::BeginCombo("Push-to-Talk Key", PttKeyLabel(cfg.voicePttVk))) {
                        for (int vk : kPttKeys) {
                            bool sel = (cfg.voicePttVk == vk);
                            if (ImGui::Selectable(PttKeyLabel(vk), sel)) {
                                cfg.voicePttVk = vk;
                            }
                        }
                        ImGui::EndCombo();
                    }
                } else {
                    ImGui::SliderFloat("Mic Activation Threshold", &cfg.voiceVadThreshold, 0.005f, 0.15f, "%.3f");
                }

                float micLvl = std::clamp(voiceMgr.GetLocalMicLevel() * 4.0f, 0.0f, 1.0f);
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
                                      voiceMgr.IsLocalTransmitting() ? ImVec4(0.25f, 0.90f, 0.45f, 1.0f)
                                                                     : ImVec4(0.35f, 0.55f, 0.75f, 1.0f));
                ImGui::ProgressBar(micLvl, ImVec2(-1.0f, 18.0f),
                                   voiceMgr.IsLocalTransmitting() ? "TRANSMITTING VOICE" : "Mic Level (Idle)");
                ImGui::PopStyleColor();

                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Per-Friend Audio Mixer");
                {
                    std::lock_guard<std::mutex> lock(st.mutex);
                    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
                        auto& p = st.players[i];
                        if (!p.active || i == st.localSlot) continue;
                        ImGui::PushID(100 + i);
                        ImGui::TextColored(SlotColorVec4(i), "%s %s",
                                           p.name.c_str(), p.speaking ? "(Speaking)" : "");
                        ImGui::SameLine();
                        ImGui::Checkbox("Mute", &p.mutedLocally);
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(160.0f);
                        ImGui::SliderFloat("Vol", &p.localVolume, 0.0f, 2.0f, "%.2f");
                        ImGui::PopID();
                    }
                }
                ImGui::EndTabItem();
            }

            // =================================================================
            // TAB 4: MAP, CHAT & SETTINGS
            // =================================================================
            if (ImGui::BeginTabItem("Map, Chat & Settings")) {
                ImGui::Checkbox("Show Friend Radar Minimap", &cfg.showFriendMinimap);
                ImGui::SliderFloat("Minimap Zoom", &cfg.minimapZoom, 0.4f, 2.5f, "%.2fx");
                ImGui::SliderFloat("Minimap Size (px)", &cfg.minimapSize, 150.0f, 320.0f, "%.0f");
                ImGui::Checkbox("Show 3D World Teammate Markers & Native Arrows", &cfg.show3DMarkers);
                ImGui::Checkbox("Show Top-Left Party & Challenge HUD", &cfg.showPartyHud);
                if (ImGui::Button("Open Tactical Full Map (M)")) {
                    SetMenuOpen(false);
                    SetFullMapOpen(true);
                }
                ImGui::SameLine();
                if (ImGui::Button("Save Config")) {
                    cfg.Save("megabonk_coop.ini");
                }

                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "Squad Chat");
                ImGui::BeginChild("##ChatScroll", ImVec2(0, 140.0f), true);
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

                ImGui::SetNextItemWidth(-80.0f);
                bool enterPressed = ImGui::InputText("##ChatInput", chatInputBuf, sizeof(chatInputBuf),
                                                     ImGuiInputTextFlags_EnterReturnsTrue);
                ImGui::SameLine();
                if ((enterPressed || ImGui::Button("Send")) && chatInputBuf[0] != '\0') {
                    netMgr.SendChatMessage(chatInputBuf);
                    chatInputBuf[0] = '\0';
                }

                ImGui::Separator();
                ImGui::TextDisabled("Engine Hook Status: %s", hookSummary.c_str());
                ImGui::EndTabItem();
            }

            ImGui::EndTabBar();
        }
    }
    ImGui::End();
    if (!open) SetMenuOpen(false);
}

} // namespace

void RenderCoopOverlay(bool menuOpen, bool fullMapOpen) {
    double now = NowSeconds();

    CoopState snap;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        snap.mode = st.mode;
        snap.localSlot = st.localSlot;
        snap.activeLobbyName = st.activeLobbyName;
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

    RenderPartyAndChallengeHud(snap);
    RenderFriendMinimap(snap, now);
    RenderToasts(snap, now);

    if (fullMapOpen) {
        RenderFullWorldMap(snap, now);
    }
    if (menuOpen) {
        RenderMainControlPanel();
    }
}

} // namespace mbcoop::ui
