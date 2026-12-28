#pragma once

namespace mbcoop::ui {

bool InstallDx11Hook();
void RemoveDx11Hook();

bool IsMenuOpen();
void SetMenuOpen(bool open);
bool IsFullMapOpen();
void SetFullMapOpen(bool open);

} // namespace mbcoop::ui
