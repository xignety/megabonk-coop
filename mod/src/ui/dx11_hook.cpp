#include "ui/dx11_hook.h"
#include "core/logger.h"
#include "ui/coop_ui.h"

#include <MinHook.h>
#include <d3d11.h>
#include <dxgi.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <atomic>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace mbcoop::ui {

namespace {

using FnPresent       = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT);
using FnResizeBuffers = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

FnPresent       orig_Present       = nullptr;
FnResizeBuffers orig_ResizeBuffers = nullptr;

ID3D11Device*           g_device  = nullptr;
ID3D11DeviceContext*    g_context = nullptr;
ID3D11RenderTargetView* g_rtv     = nullptr;
HWND                    g_hwnd    = nullptr;
WNDPROC                 g_origWndProc = nullptr;

bool g_imguiReady = false;
std::atomic<bool> g_menuOpen{false};
std::atomic<bool> g_fullMapOpen{false};

void CreateRenderTarget(IDXGISwapChain* swapChain) {
    if (g_rtv) {
        g_rtv->Release();
        g_rtv = nullptr;
    }
    ID3D11Texture2D* backBuffer = nullptr;
    if (SUCCEEDED(swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backBuffer))) && backBuffer) {
        g_device->CreateRenderTargetView(backBuffer, nullptr, &g_rtv);
        backBuffer->Release();
    }
}

void ApplyCoopTheme() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 8.0f;
    style.FrameRounding = 5.0f;
    style.GrabRounding = 5.0f;
    style.TabRounding = 5.0f;
    style.WindowBorderSize = 1.0f;
    style.FramePadding = ImVec2(8, 5);
    style.ItemSpacing = ImVec2(8, 6);

    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg]         = ImVec4(0.07f, 0.09f, 0.13f, 0.94f);
    c[ImGuiCol_TitleBg]          = ImVec4(0.09f, 0.12f, 0.18f, 1.00f);
    c[ImGuiCol_TitleBgActive]    = ImVec4(0.11f, 0.22f, 0.34f, 1.00f);
    c[ImGuiCol_FrameBg]          = ImVec4(0.13f, 0.16f, 0.23f, 1.00f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.18f, 0.24f, 0.34f, 1.00f);
    c[ImGuiCol_FrameBgActive]    = ImVec4(0.22f, 0.32f, 0.45f, 1.00f);
    c[ImGuiCol_Button]           = ImVec4(0.16f, 0.42f, 0.62f, 1.00f);
    c[ImGuiCol_ButtonHovered]    = ImVec4(0.22f, 0.54f, 0.78f, 1.00f);
    c[ImGuiCol_ButtonActive]     = ImVec4(0.12f, 0.34f, 0.52f, 1.00f);
    c[ImGuiCol_CheckMark]        = ImVec4(0.32f, 0.92f, 0.62f, 1.00f);
    c[ImGuiCol_SliderGrab]       = ImVec4(0.28f, 0.75f, 0.95f, 1.00f);
    c[ImGuiCol_Tab]              = ImVec4(0.11f, 0.15f, 0.22f, 1.00f);
    c[ImGuiCol_TabHovered]       = ImVec4(0.20f, 0.46f, 0.68f, 1.00f);
    c[ImGuiCol_TabActive]        = ImVec4(0.17f, 0.38f, 0.58f, 1.00f);
    c[ImGuiCol_Header]           = ImVec4(0.15f, 0.30f, 0.45f, 0.85f);
    c[ImGuiCol_HeaderHovered]    = ImVec4(0.20f, 0.42f, 0.62f, 0.95f);
}

LRESULT CALLBACK Hook_WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_F1 || wParam == VK_INSERT) {
            bool next = !g_menuOpen.load();
            g_menuOpen.store(next);
            if (next) g_fullMapOpen.store(false);
            return 0;
        }
        if (wParam == 'M' && !g_menuOpen.load()) {
            g_fullMapOpen.store(!g_fullMapOpen.load());
            return 0;
        }
        if (wParam == VK_ESCAPE && (g_menuOpen.load() || g_fullMapOpen.load())) {
            g_menuOpen.store(false);
            g_fullMapOpen.store(false);
            return 0;
        }
    }

    if (g_imguiReady && (g_menuOpen.load() || g_fullMapOpen.load())) {
        ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);
        // Swallow mouse & keyboard events while interactive Co-op menu or Full Map is open
        if ((msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) ||
            (msg >= WM_KEYFIRST && msg <= WM_KEYLAST)) {
            return 1;
        }
    }

    return CallWindowProcW(g_origWndProc, hWnd, msg, wParam, lParam);
}

HRESULT __stdcall Hook_Present(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags) {
    if (!g_imguiReady) {
        if (SUCCEEDED(swapChain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&g_device))) && g_device) {
            g_device->GetImmediateContext(&g_context);
            DXGI_SWAP_CHAIN_DESC sd{};
            swapChain->GetDesc(&sd);
            g_hwnd = sd.OutputWindow;
            CreateRenderTarget(swapChain);

            g_origWndProc = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(Hook_WndProc))
            );

            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
            ApplyCoopTheme();

            ImGui_ImplWin32_Init(g_hwnd);
            ImGui_ImplDX11_Init(g_device, g_context);
            g_imguiReady = true;
            log::Info("ImGui DX11 overlay initialized on HWND %p", g_hwnd);
        }
    }

    if (g_imguiReady && g_rtv) {
        ImGuiIO& io = ImGui::GetIO();
        bool interactive = g_menuOpen.load() || g_fullMapOpen.load();
        io.MouseDrawCursor = interactive;

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        RenderCoopOverlay(g_menuOpen.load(), g_fullMapOpen.load());

        ImGui::Render();
        g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }

    return orig_Present(swapChain, syncInterval, flags);
}

HRESULT __stdcall Hook_ResizeBuffers(IDXGISwapChain* swapChain, UINT bufferCount,
                                     UINT width, UINT height, DXGI_FORMAT newFormat, UINT swapChainFlags) {
    if (g_rtv) {
        g_rtv->Release();
        g_rtv = nullptr;
    }
    HRESULT hr = orig_ResizeBuffers(swapChain, bufferCount, width, height, newFormat, swapChainFlags);
    if (SUCCEEDED(hr) && g_device) {
        CreateRenderTarget(swapChain);
    }
    return hr;
}

} // namespace

bool IsMenuOpen() { return g_menuOpen.load(); }
void SetMenuOpen(bool open) { g_menuOpen.store(open); }
bool IsFullMapOpen() { return g_fullMapOpen.load(); }
void SetFullMapOpen(bool open) { g_fullMapOpen.store(open); }

bool InstallDx11Hook() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"MBCoopDummyDX11";
    RegisterClassExW(&wc);

    HWND dummyWnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW,
                                    0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
    if (!dummyWnd) {
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = dummyWnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    IDXGISwapChain* swapChain = nullptr;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    D3D_FEATURE_LEVEL featureLevel{};

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
        &sd, &swapChain, &device, &featureLevel, &context
    );

    if (FAILED(hr) || !swapChain) {
        DestroyWindow(dummyWnd);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        log::Warn("D3D11CreateDeviceAndSwapChain dummy probe failed: 0x%08X", static_cast<unsigned>(hr));
        return false;
    }

    void** vtable = *reinterpret_cast<void***>(swapChain);
    void* pPresent = vtable[8];
    void* pResize  = vtable[13];

    swapChain->Release();
    context->Release();
    device->Release();
    DestroyWindow(dummyWnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);

    if (MH_CreateHook(pPresent, reinterpret_cast<void*>(&Hook_Present),
                      reinterpret_cast<void**>(&orig_Present)) != MH_OK) {
        log::Error("Failed to hook IDXGISwapChain::Present");
        return false;
    }
    if (MH_CreateHook(pResize, reinterpret_cast<void*>(&Hook_ResizeBuffers),
                      reinterpret_cast<void**>(&orig_ResizeBuffers)) != MH_OK) {
        log::Error("Failed to hook IDXGISwapChain::ResizeBuffers");
        return false;
    }

    MH_EnableHook(pPresent);
    MH_EnableHook(pResize);
    log::Info("Hooked IDXGISwapChain::Present (%p) and ResizeBuffers (%p)", pPresent, pResize);
    return true;
}

void RemoveDx11Hook() {
    if (g_hwnd && g_origWndProc) {
        SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_origWndProc));
        g_origWndProc = nullptr;
    }
    if (g_imguiReady) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        g_imguiReady = false;
    }
    if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
    if (g_context) { g_context->Release(); g_context = nullptr; }
    if (g_device) { g_device->Release(); g_device = nullptr; }
}

} // namespace mbcoop::ui
