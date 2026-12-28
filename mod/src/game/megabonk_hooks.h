#pragma once

namespace mbcoop::hooks {

// Resolves Megabonk IL2CPP classes/methods and installs MinHook detours.
bool InstallGameHooks();
void RemoveGameHooks();

} // namespace mbcoop::hooks
