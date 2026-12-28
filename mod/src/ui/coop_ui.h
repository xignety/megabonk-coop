#pragma once

#include "ui/dx11_hook.h"

namespace mbcoop::ui {

// Renders seamless, native-matched Co-op elements ONLY when contextually active:
//   - Overhead 3D character plates & compact top Lobby bar inside Play -> Character Select
//   - Friend name/distance tags & pulsing pings directly on Megabonk's existing FullMap
//   - In-place Voice Chat / Join Lobby / Co-op Lobby panels opened by native Megabonk buttons
//   - Minimal frameless squad status & Co-op Challenge progress during active Co-op runs
void RenderCoopOverlay(CoopModalTab modalTab);

} // namespace mbcoop::ui
