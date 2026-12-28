#include "core/config.h"
#include "core/coop_state.h"
#include "core/logger.h"
#include "game/coop_challenges.h"
#include "game/megabonk_hooks.h"
#include "net/net_manager.h"
#include "proxy/version_proxy.h"
#include "ui/dx11_hook.h"
#include "voice/voice_chat.h"

#include <MinHook.h>
#include <windows.h>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>

namespace {

HMODULE g_selfModule = nullptr;
std::atomic<bool> g_shutdownRequested{false};

std::string GetModuleDirectory(HMODULE mod) {
    char path[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(mod, path, MAX_PATH);
    if (len == 0) return ".";
    std::string s(path, len);
    auto slash = s.find_last_of("\\/");
    return (slash != std::string::npos) ? s.substr(0, slash) : ".";
}

void BootstrapMain() {
    std::string dir = GetModuleDirectory(g_selfModule);
    mbcoop::log::Init(dir + "\\megabonk_coop.log");
    mbcoop::log::Info("=== Megabonk Co-op Mod (Native Drop-In version.dll) Starting ===");

    mbcoop::ModConfig::Get().Load(dir + "\\megabonk_coop.ini");
    mbcoop::challenges::InitDefaults();

    if (MH_Initialize() != MH_OK) {
        mbcoop::log::Error("MH_Initialize failed!");
        return;
    }

    mbcoop::net::NetManager::Get().Initialize();
    mbcoop::voice::VoiceChat::Get().Initialize();

    // Wait for DirectX 11 to become ready and install ImGui overlay hook
    bool dx11Hooked = false;
    for (int attempt = 0; attempt < 120 && !g_shutdownRequested.load(); ++attempt) {
        if (GetModuleHandleA("d3d11.dll") && GetModuleHandleA("dxgi.dll")) {
            if (mbcoop::ui::InstallDx11Hook()) {
                dx11Hooked = true;
                break;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    if (!dx11Hooked) {
        mbcoop::log::Warn("DX11 hook did not install within timeout.");
    }

    // Wait for Unity IL2CPP runtime (GameAssembly.dll) and install Megabonk game hooks
    for (int attempt = 0; attempt < 240 && !g_shutdownRequested.load(); ++attempt) {
        if (GetModuleHandleA("GameAssembly.dll")) {
            if (mbcoop::hooks::InstallGameHooks()) {
                break;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }

    mbcoop::log::Info("Bootstrap finished. Integrated Co-op Multiplayer UI is active on Main Menu, Pause Menu, and HUD.");
}

DWORD WINAPI BootstrapThreadProc(LPVOID /*param*/) {
    BootstrapMain();
    return 0;
}

} // namespace

BOOL WINAPI DllMain(HMODULE hModule, DWORD ulReasonForCall, LPVOID /*lpReserved*/) {
    if (ulReasonForCall == DLL_PROCESS_ATTACH) {
        g_selfModule = hModule;
        DisableThreadLibraryCalls(hModule);

        // Immediately load System32\version.dll so Unity's version queries work seamlessly
        mbcoop::proxy::InitializeVersionProxy();

        // Use Win32 CreateThread to avoid C++ CRT lock contention inside DllMain
        HANDLE hThread = CreateThread(nullptr, 0, BootstrapThreadProc, nullptr, 0, nullptr);
        if (hThread) {
            CloseHandle(hThread);
        }
    } else if (ulReasonForCall == DLL_PROCESS_DETACH) {
        g_shutdownRequested.store(true);
        mbcoop::voice::VoiceChat::Get().Shutdown();
        mbcoop::net::NetManager::Get().Shutdown();
        mbcoop::ui::RemoveDx11Hook();
        mbcoop::hooks::RemoveGameHooks();
        MH_Uninitialize();
        mbcoop::log::Shutdown();
        mbcoop::proxy::ShutdownVersionProxy();
    }
    return TRUE;
}
