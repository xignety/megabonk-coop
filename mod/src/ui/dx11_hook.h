#pragma once

#include <cstdint>

namespace mbcoop::ui {

enum class CoopModalTab : int {
    None = -1,
    Lobby = 0,
    RulesAndChallenges = 1,
    Voice = 2,
    MapAndChat = 3
};

bool InstallDx11Hook();
void RemoveDx11Hook();
uint64_t GetPresentedFrameCount();

CoopModalTab GetActiveModalTab();
void OpenModalTab(CoopModalTab tab);
void CloseModal();

bool IsFullMapOpen();
void SetFullMapOpen(bool open);

} // namespace mbcoop::ui
