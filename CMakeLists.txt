cmake_minimum_required(VERSION 3.22)
project(MegabonkCoop LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
    message(FATAL_ERROR "MegabonkCoop targets Windows x64 (version.dll proxy for Megabonk).")
endif()

# Static CRT (/MT) so players can drop version.dll straight into the Megabonk
# folder with zero external runtime, mod loader, or dedicated server required.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
enable_testing()

# 1. MinHook (x64 inline function hooking for IL2CPP and DXGI)
FetchContent_Declare(
    minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG        v1.3.3
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(minhook)

add_library(minhook_static STATIC
    ${minhook_SOURCE_DIR}/src/buffer.c
    ${minhook_SOURCE_DIR}/src/hook.c
    ${minhook_SOURCE_DIR}/src/trampoline.c
    ${minhook_SOURCE_DIR}/src/hde/hde64.c
)
target_include_directories(minhook_static
    PUBLIC  ${minhook_SOURCE_DIR}/include
    PRIVATE ${minhook_SOURCE_DIR}/src ${minhook_SOURCE_DIR}/src/hde
)
target_compile_definitions(minhook_static PRIVATE WIN32_LEAN_AND_MEAN)

# 2. Dear ImGui (in-game P2P lobby menu, party HUD, live friend map, challenges UI)
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.5
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(imgui)

add_library(imgui_static STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
)
target_include_directories(imgui_static PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_compile_definitions(imgui_static PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

# 3. Main drop-in version.dll Peer-to-Peer Co-op mod
add_library(megabonk_coop SHARED
    mod/version.def
    mod/src/proxy/version_proxy.cpp
    mod/src/core/dllmain.cpp
    mod/src/core/logger.cpp
    mod/src/core/config.cpp
    mod/src/game/il2cpp_api.cpp
    mod/src/game/campfire_lobby.cpp
    mod/src/game/megabonk_hooks.cpp
    mod/src/game/coop_challenges.cpp
    mod/src/net/p2p_discovery.cpp
    mod/src/net/net_manager.cpp
    mod/src/voice/voice_chat.cpp
    mod/src/ui/dx11_hook.cpp
    mod/src/ui/coop_ui.cpp
)

set_target_properties(megabonk_coop PROPERTIES
    OUTPUT_NAME "version"
    PREFIX ""
    SUFFIX ".dll"
)

target_include_directories(megabonk_coop PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/mod/src
    ${minhook_SOURCE_DIR}/include
)

target_compile_definitions(megabonk_coop PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    _WINSOCK_DEPRECATED_NO_WARNINGS
)

if(MSVC)
    target_compile_options(megabonk_coop PRIVATE /W3 /MP /utf-8)
    target_compile_options(imgui_static PRIVATE /MP /utf-8)
endif()

target_link_libraries(megabonk_coop PRIVATE
    minhook_static
    imgui_static
    ws2_32
    d3d11
    dxgi
    ole32
    uuid
    avrt
)

# 4. Native C++ unit tests (P2P Invite Code codec, CRC8 validation, ADPCM voice codec, Co-op Challenges)
add_executable(megabonk_coop_tests
    tests/p2p_unit_tests.cpp
    mod/src/core/logger.cpp
    mod/src/net/p2p_discovery.cpp
    mod/src/game/coop_challenges.cpp
)
target_include_directories(megabonk_coop_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/mod/src
)
target_compile_definitions(megabonk_coop_tests PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
target_link_libraries(megabonk_coop_tests PRIVATE ws2_32)
add_test(NAME MegabonkCoopP2PTests COMMAND megabonk_coop_tests)
