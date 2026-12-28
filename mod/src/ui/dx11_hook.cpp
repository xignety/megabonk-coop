#include "ui/dx11_hook.h"
#include "core/coop_state.h"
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
std::atomic<int>      g_activeModalTab{static_cast<int>(CoopModalTab::None)};
std::atomic<uint64_t> g_presentedFrames{0};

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

// Styled to match Megabonk's exact sharp-cornered, dark-outlined pixel-arcade UI
void ApplyMegabonkNativeTheme() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.ChildRounding = 0.0f;
    style.FrameRounding = 0.0f;
    style.PopupRounding = 0.0f;
    style.ScrollbarRounding = 0.0f;
    style.GrabRounding = 0.0f;
    style.TabRounding = 0.0f;
    style.WindowBorderSize = 2.0f;
    style.ChildBorderSize = 1.5f;
    style.FrameBorderSize = 1.5f;
    style.PopupBorderSize = 2.0f;
    style.WindowPadding = ImVec2(12, 10);
    style.FramePadding = ImVec2(9, 5);
    style.ItemSpacing = ImVec2(8, 6);

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text]              = ImVec4(0.96f, 0.95f, 0.92f, 1.00f);
    c[ImGuiCol_TextDisabled]      = ImVec4(0.62f, 0.61f, 0.67f, 1.00f);
    c[ImGuiCol_WindowBg]          = ImVec4(0.05f, 0.047f, 0.07f, 0.94f);
    c[ImGuiCol_ChildBg]           = ImVec4(0.08f, 0.075f, 0.11f, 0.92f);
    c[ImGuiCol_PopupBg]           = ImVec4(0.06f, 0.055f, 0.085f, 0.97f);
    c[ImGuiCol_Border]            = ImVec4(0.94f, 0.91f, 0.85f, 0.92f);
    c[ImGuiCol_BorderShadow]      = ImVec4(0.00f, 0.00f, 0.00f, 0.85f);
    c[ImGuiCol_TitleBg]           = ImVec4(0.09f, 0.085f, 0.12f, 1.00f);
    c[ImGuiCol_TitleBgActive]     = ImVec4(0.13f, 0.125f, 0.17f, 1.00f);
    c[ImGuiCol_FrameBg]           = ImVec4(0.12f, 0.115f, 0.16f, 1.00f);
    c[ImGuiCol_FrameBgHovered]    = ImVec4(0.20f, 0.19f, 0.26f, 1.00f);
    c[ImGuiCol_FrameBgActive]     = ImVec4(0.26f, 0.24f, 0.34f, 1.00f);
    c[ImGuiCol_Button]            = ImVec4(0.13f, 0.125f, 0.175f, 1.00f);
    c[ImGuiCol_ButtonHovered]     = ImVec4(0.96f, 0.77f, 0.15f, 1.00f);
    c[ImGuiCol_ButtonActive]      = ImVec4(0.82f, 0.62f, 0.10f, 1.00f);
    c[ImGuiCol_CheckMark]         = ImVec4(0.96f, 0.77f, 0.15f, 1.00f);
    c[ImGuiCol_SliderGrab]        = ImVec4(0.96f, 0.77f, 0.15f, 1.00f);
    c[ImGuiCol_SliderGrabActive]  = ImVec4(1.00f, 0.89f, 0.42f, 1.00f);
    c[ImGuiCol_Header]            = ImVec4(0.18f, 0.175f, 0.24f, 0.98f);
    c[ImGuiCol_HeaderHovered]     = ImVec4(0.96f, 0.77f, 0.15f, 0.90f);
    c[ImGuiCol_HeaderActive]      = ImVec4(0.82f, 0.62f, 0.10f, 1.00f);
    c[ImGuiCol_Separator]         = ImVec4(0.94f, 0.91f, 0.85f, 0.35f);
    c[ImGuiCol_ScrollbarBg]       = ImVec4(0.06f, 0.06f, 0.09f, 0.90f);
    c[ImGuiCol_ScrollbarGrab]     = ImVec4(0.32f, 0.31f, 0.38f, 1.00f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.96f, 0.77f, 0.15f, 1.00f);
    c[ImGuiCol_TableHeaderBg]     = ImVec4(0.15f, 0.145f, 0.20f, 1.00f);
    c[ImGuiCol_TableBorderStrong] = ImVec4(0.94f, 0.91f, 0.85f, 0.75f);
    c[ImGuiCol_TableBorderLight]  = ImVec4(0.94f, 0.91f, 0.85f, 0.25f);
}

LRESULT CALLBACK Hook_WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_imguiReady) {
        ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);

        const ImGuiIO& io = ImGui::GetIO();
        bool modalOpen = (g_activeModalTab.load() != static_cast<int>(CoopModalTab::None));

        if (msg == WM_KEYDOWN && wParam == VK_ESCAPE) {
            if (modalOpen) {
                g_activeModalTab.store(static_cast<int>(CoopModalTab::None));
                return 0;
            }
            // Escape inside the 3D Campfire Lobby cleanly returns to Megabonk's Main Menu
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> lock(st.mutex);
            if (st.in3DCampfireLobby) {
                st.requestExitCampfireLobby = true;
                return 0;
            }
        }

        // Only capture mouse when hovering our inline Lobby bar or an opened native sub-panel
        if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) {
            if (io.WantCaptureMouse || modalOpen) {
                return 1;
            }
        }
        if (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) {
            if (io.WantCaptureKeyboard) {
                return 1;
            }
        }
    }

    return CallWindowProcW(g_origWndProc, hWnd, msg, wParam, lParam);
}

HRESULT __stdcall Hook_Present(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags) {
    g_presentedFrames.fetch_add(1, std::memory_order_relaxed);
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
            if (GetFileAttributesA("C:\\Windows\\Fonts\\segoeuib.ttf") != INVALID_FILE_ATTRIBUTES) {
                io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 17.0f);
            } else if (GetFileAttributesA("C:\\Windows\\Fonts\\segoeui.ttf") != INVALID_FILE_ATTRIBUTES) {
                io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 17.0f);
            }
            ApplyMegabonkNativeTheme();

            ImGui_ImplWin32_Init(g_hwnd);
            ImGui_ImplDX11_Init(g_device, g_context);
            g_imguiReady = true;
            log::Info("Native-matched DX11 Co-op UI layer initialized on HWND %p", g_hwnd);
        }
    }

    if (g_imguiReady && g_rtv) {
        CoopModalTab modalTab = static_cast<CoopModalTab>(g_activeModalTab.load());
        // Megabonk already draws its own cursor on Main Menu, Character Menu, and Pause Menu.
        ImGui::GetIO().MouseDrawCursor = false;

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        RenderCoopOverlay(modalTab);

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

uint64_t GetPresentedFrameCount() {
    return g_presentedFrames.load(std::memory_order_relaxed);
}

CoopModalTab GetActiveModalTab() {
    return static_cast<CoopModalTab>(g_activeModalTab.load());
}

void OpenModalTab(CoopModalTab tab) {
    g_activeModalTab.store(static_cast<int>(tab));
}

void CloseModal() {
    g_activeModalTab.store(static_cast<int>(CoopModalTab::None));
}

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
