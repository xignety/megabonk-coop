#pragma once

#include <cstdint>

namespace mbcoop::ui {

enum class CoopModalTab : int {
    None = -1,
    Lobby = 0,       // Opened by native Pause Menu "CO-OP LOBBY" button
    JoinLobby = 1,   // Opened by native Play / Character Menu "JOIN LOBBY" button
    Voice = 2        // Opened by native Main Menu / Pause Menu "VOICE CHAT" button
};

bool InstallDx11Hook();
void RemoveDx11Hook();
uint64_t GetPresentedFrameCount();

CoopModalTab GetActiveModalTab();
void OpenModalTab(CoopModalTab tab);
void CloseModal();

} // namespace mbcoop::ui
