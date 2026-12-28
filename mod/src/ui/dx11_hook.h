#pragma once

#include <cstdint>

namespace mbcoop::ui {

enum class CoopModalTab : int {
    None = -1,
    JoinLobby = 0,   // Opened inside 3D Campfire Lobby via "Join Lobby" button
    Challenges = 1,  // Opened inside 3D Campfire Lobby via "Challenges" button
    Voice = 2        // Opened by native Main Menu / Pause Menu / Lobby "VOICE CHAT" button
};

bool InstallDx11Hook();
void RemoveDx11Hook();
uint64_t GetPresentedFrameCount();

CoopModalTab GetActiveModalTab();
void OpenModalTab(CoopModalTab tab);
void CloseModal();

} // namespace mbcoop::ui
