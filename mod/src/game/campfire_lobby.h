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
    il2cpp::Il2CppClass* cCharacterMenu = nullptr;

    il2cpp::Il2CppFieldInfo* fMainMenuTabMenu = nullptr;
    il2cpp::Il2CppFieldInfo* fMainMenuTabCharacters = nullptr;
    il2cpp::Il2CppFieldInfo* fMainMenuBtnPlay = nullptr;
    il2cpp::Il2CppFieldInfo* fMainMenuBtnQuests = nullptr;
    il2cpp::Il2CppFieldInfo* fMainMenuBtnShop = nullptr;
    il2cpp::Il2CppFieldInfo* fMainMenuBlockRaycast = nullptr;
    il2cpp::Il2CppFieldInfo* fMenuCameraCamera = nullptr;
    il2cpp::Il2CppFieldInfo* fMenuCameraCharSelectTf = nullptr;
    il2cpp::Il2CppFieldInfo* fMenuVisualsSunLight = nullptr;
    il2cpp::Il2CppFieldInfo* fCharDisplayPlayerRenderer = nullptr;
    il2cpp::Il2CppFieldInfo* fCharMenuGridParent = nullptr;
    il2cpp::Il2CppFieldInfo* fPlayerRendererTorso = nullptr;
    il2cpp::Il2CppFieldInfo* fDataManagerInstance = nullptr;

    const il2cpp::MethodInfo* mMainMenuGoToMapSelection = nullptr;
    const il2cpp::MethodInfo* mMainMenuGoToMenu = nullptr;
    const il2cpp::MethodInfo* mMenuCameraGoToMain = nullptr;
    const il2cpp::MethodInfo* mCharMenuTryInit = nullptr;
    const il2cpp::MethodInfo* mDataMgrGetCharacterData = nullptr;
    const il2cpp::MethodInfo* mPlayerRendererSetChar = nullptr;
    const il2cpp::MethodInfo* mPlayerRendererSetRim = nullptr;
    const il2cpp::MethodInfo* mCharDisplayOnCharSelectedData = nullptr;
};

void TickCampfireLobbyOnMainThread(const LobbyRuntimeRefs& refs);
void TeardownCampfireLobbyOnMainThread(const LobbyRuntimeRefs& refs, bool restoreMainMenuTab);
const char* GetCharacterCampfirePoseLabel(int32_t characterId);

} // namespace mbcoop::lobby3d
