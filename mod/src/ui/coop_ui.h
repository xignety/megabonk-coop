#pragma once

#include "ui/dx11_hook.h"

namespace mbcoop::ui {

// Renders the fully integrated clickable Multiplayer UI across Main Menu,
// Pause Menu, In-Game Squad HUD, Friend Radar Minimap, Full Tactical Map,
// and Multiplayer Hub panels (zero keyboard shortcuts required).
void RenderCoopOverlay(CoopModalTab modalTab, bool fullMapOpen);

} // namespace mbcoop::ui
