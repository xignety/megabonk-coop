#pragma once

#include "game/il2cpp_api.h"

namespace mbcoop::lobby3d {

struct LobbyRuntimeRefs {
    il2cpp::Il2CppObject* mainMenu = nullptr;
    il2cpp::Il2CppObject* menuCamera = nullptr;
    il2cpp::Il2CppObject* charDisplay = nullptr;
    il2cpp::Il2CppObject* basePlayerRenderer = nullptr;

    il2cpp::Il2CppClass* cMenuVisuals = nullptr;
    il2cpp::Il2CppClass* cPlayerRenderer = nullptr;
    il2cpp::Il2CppClass* cCharacterDisplay = nullptr;
    il2cpp::Il2CppFieldInfo* fMainMenuTabMenu = nullptr;
    il2cpp::Il2CppFieldInfo* fMenuCameraCamera = nullptr;
    il2cpp::Il2CppFieldInfo* fMenuVisualsSunLight = nullptr;
    il2cpp::Il2CppFieldInfo* fCharDisplayPlayerRenderer = nullptr;
    il2cpp::Il2CppFieldInfo* fDataManagerInstance = nullptr;

    const il2cpp::MethodInfo* mMainMenuGoToMapSelection = nullptr;
    const il2cpp::MethodInfo* mMainMenuGoToMenu = nullptr;
    const il2cpp::MethodInfo* mDataMgrGetCharacterData = nullptr;
    const il2cpp::MethodInfo* mPlayerRendererSetChar = nullptr;
    const il2cpp::MethodInfo* mCharDisplayOnCharSelectedData = nullptr;
};

// Called every frame on Unity's main thread from MenuCamera::Update.
void TickCampfireLobbyOnMainThread(const LobbyRuntimeRefs& refs);

// Immediately tears down the 3D campfire props, character clones, lighting & camera overrides.
void TeardownCampfireLobbyOnMainThread(const LobbyRuntimeRefs& refs, bool restoreMainMenuTab);

} // namespace mbcoop::lobby3d
