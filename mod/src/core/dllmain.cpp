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

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <string>
#include <thread>

namespace {

HMODULE g_selfModule = nullptr;
bool g_isTargetGameProcess = false;
std::atomic<bool> g_shutdownRequested{false};

std::string GetModuleDirectory(HMODULE mod) {
    char path[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(mod, path, MAX_PATH);
    if (len == 0) return ".";
    std::string s(path, len);
    auto slash = s.find_last_of("\\/");
    return (slash != std::string::npos) ? s.substr(0, slash) : ".";
}

bool IsMegabonkExecutable() {
    char path[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (len == 0) return false;
    std::string exe(path, len);
    auto slash = exe.find_last_of("\\/");
    std::string fileName = (slash != std::string::npos) ? exe.substr(slash + 1) : exe;
    std::transform(fileName.begin(), fileName.end(), fileName.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    // Skip UnityCrashHandler64.exe or any helper process that also loads version.dll
    return fileName == "megabonk.exe";
}

bool HasOwnProcessWindow() {
    struct Ctx {
        DWORD pid;
        bool found;
    } ctx{GetCurrentProcessId(), false};

    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == c->pid && IsWindowVisible(hwnd)) {
            char cls[64] = {};
            if (GetClassNameA(hwnd, cls, sizeof(cls)) > 0 && std::string(cls) == "UnityWndClass") {
                c->found = true;
                return FALSE;
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    return ctx.found;
}

void BootstrapMain() {
    std::string dir = GetModuleDirectory(g_selfModule);
    mbcoop::log::Init(dir + "\\megabonk_coop.log");
    mbcoop::log::Info("=== Megabonk Co-op Mod (Native Drop-In version.dll) Starting ===");

    mbcoop::ModConfig::Get().Load(dir + "\\megabonk_coop.ini");
    mbcoop::challenges::InitDefaults();

    // 1. Wait until THIS Megabonk.exe process creates its visible Unity window so we
    // never race with early process boot, Steam restart, or GPU device creation.
    mbcoop::log::Info("Waiting for Megabonk Unity window...");
    for (int i = 0; i < 240 && !g_shutdownRequested.load(); ++i) {
        if (HasOwnProcessWindow()) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    if (g_shutdownRequested.load()) return;

    if (MH_Initialize() != MH_OK) {
        mbcoop::log::Error("MH_Initialize failed!");
        return;
    }

    mbcoop::net::NetManager::Get().Initialize();
    mbcoop::voice::VoiceChat::Get().Initialize();

    // 2. Hook DirectX 11 SwapChain::Present for the integrated Co-op UI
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

    // 3. Wait until Unity has rendered at least 15 real frames so il2cpp_init()
    // and Boehm GC are 100% initialized before attaching our thread to IL2CPP.
    mbcoop::log::Info("Waiting for Unity render loop & IL2CPP runtime...");
    for (int i = 0; i < 240 && !g_shutdownRequested.load(); ++i) {
        if (mbcoop::ui::GetPresentedFrameCount() >= 15 && GetModuleHandleA("GameAssembly.dll") != nullptr) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (g_shutdownRequested.load()) return;

    // 4. Attach thread to IL2CPP domain, install Megabonk hooks, and detach cleanly
    for (int attempt = 0; attempt < 120 && !g_shutdownRequested.load(); ++attempt) {
        if (mbcoop::hooks::InstallGameHooks()) {
            break;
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

        // Immediately load System32\version.dll so version queries work seamlessly in every process
        mbcoop::proxy::InitializeVersionProxy();

        // Only initialize the Co-op mod inside Megabonk.exe (pass-through proxy for UnityCrashHandler64.exe)
        g_isTargetGameProcess = IsMegabonkExecutable();
        if (g_isTargetGameProcess) {
            HANDLE hThread = CreateThread(nullptr, 0, BootstrapThreadProc, nullptr, 0, nullptr);
            if (hThread) {
                CloseHandle(hThread);
            }
        }
    } else if (ulReasonForCall == DLL_PROCESS_DETACH) {
        if (g_isTargetGameProcess) {
            g_shutdownRequested.store(true);
            mbcoop::voice::VoiceChat::Get().Shutdown();
            mbcoop::net::NetManager::Get().Shutdown();
            mbcoop::ui::RemoveDx11Hook();
            mbcoop::hooks::RemoveGameHooks();
            MH_Uninitialize();
            mbcoop::log::Shutdown();
        }
        mbcoop::proxy::ShutdownVersionProxy();
    }
    return TRUE;
}
