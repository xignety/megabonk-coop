#pragma once

#include <windows.h>

namespace mbcoop::proxy {

// Loads the genuine Windows System32\version.dll and resolves all 17 exports.
// Safe to call multiple times (thread-safe one-time init).
bool InitializeVersionProxy();
void ShutdownVersionProxy();

} // namespace mbcoop::proxy
