#pragma once

namespace mbcoop::ui {

// Renders the always-on HUD (friend minimap, party bar, active challenges, toasts),
// the interactive Full World Map (M), and the Co-op Control Panel (F1 / Insert).
void RenderCoopOverlay(bool menuOpen, bool fullMapOpen);

} // namespace mbcoop::ui
