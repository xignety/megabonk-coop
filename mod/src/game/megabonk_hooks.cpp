#include "game/megabonk_hooks.h"
#include "core/config.h"
#include "core/coop_state.h"
#include "core/logger.h"
#include "game/coop_challenges.h"
#include "game/il2cpp_api.h"
#include "game/megabonk_enums.h"
#include "net/net_manager.h"
#include "ui/dx11_hook.h"

#include <MinHook.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace mbcoop::hooks {

namespace {

using il2cpp::Il2CppClass;
using il2cpp::Il2CppFieldInfo;
using il2cpp::Il2CppObject;
using il2cpp::MethodInfo;

double NowSeconds() {
    using clock = std::chrono::steady_clock;
    static const auto start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}

// Safely converts either a GameObject* or a Component* into its GameObject*.
Il2CppObject* AsGameObject(Il2CppObject* obj) {
    if (!obj) return nullptr;
    auto& api = il2cpp::GetApi();
    Il2CppClass* klass = api.object_get_class(obj);
    const char* cname = klass ? api.class_get_name(klass) : nullptr;
    if (cname && std::strcmp(cname, "GameObject") == 0) {
        return obj;
    }
    return il2cpp::GetComponentGameObject(obj);
}

// --- Cached Classes ---
Il2CppClass* c_UnityButton      = nullptr;
Il2CppClass* c_PlayerRenderer   = nullptr;
Il2CppClass* c_MainMenu         = nullptr;

// --- Resolved Megabonk fields ---
Il2CppFieldInfo* f_MyPlayer_inventory          = nullptr;
Il2CppFieldInfo* f_MyPlayer_character          = nullptr;
Il2CppFieldInfo* f_MyPlayer_playerRenderer     = nullptr;
Il2CppFieldInfo* f_MyPlayer_minimapCamScript   = nullptr;

Il2CppFieldInfo* f_Inv_itemInventory           = nullptr;
Il2CppFieldInfo* f_Inv_playerXp                = nullptr;
Il2CppFieldInfo* f_Inv_playerHealth            = nullptr;

Il2CppFieldInfo* f_PlayerXp_xp                 = nullptr;
Il2CppFieldInfo* f_PlayerXp_level              = nullptr;

Il2CppFieldInfo* f_PlayerHealth_hp             = nullptr;
Il2CppFieldInfo* f_PlayerHealth_maxHp          = nullptr;
Il2CppFieldInfo* f_PlayerHealth_shield         = nullptr;
Il2CppFieldInfo* f_PlayerHealth_maxShield      = nullptr;

Il2CppFieldInfo* f_MapGen_mapSeed              = nullptr;

Il2CppFieldInfo* f_MinimapCam_playerIcon       = nullptr;
Il2CppFieldInfo* f_MinimapCam_bossSpawner      = nullptr;

Il2CppFieldInfo* f_FullMap_mapCamera           = nullptr;
Il2CppFieldInfo* f_FullMap_mapsOpen            = nullptr;

Il2CppFieldInfo* f_MainMenu_btnQuests          = nullptr;
Il2CppFieldInfo* f_MainMenu_btnShop            = nullptr;
Il2CppFieldInfo* f_MainMenu_btnPlay            = nullptr;
Il2CppFieldInfo* f_MainMenu_menuCamera         = nullptr;

Il2CppFieldInfo* f_MenuCamera_camera           = nullptr;

Il2CppFieldInfo* f_PauseUi_main                = nullptr;

Il2CppFieldInfo* f_CharMenu_b_hats             = nullptr;
Il2CppFieldInfo* f_CharMenu_b_back             = nullptr;
Il2CppFieldInfo* f_CharMenu_b_confirm          = nullptr;
Il2CppFieldInfo* f_CharMenu_selectedCharacter  = nullptr;

Il2CppFieldInfo* f_CharDisplay_playerRenderer  = nullptr;
Il2CppFieldInfo* f_CharData_eCharacter         = nullptr;
Il2CppFieldInfo* f_MyBtnChar_characterData     = nullptr;

Il2CppFieldInfo* f_DataManager_Instance        = nullptr;

// --- Resolved Methods ---
const MethodInfo* m_Inv_AddXp                  = nullptr;
bool g_addXpIsFloat                            = false;
const MethodInfo* m_ItemInv_AddItem1           = nullptr;
const MethodInfo* m_ItemInv_AddItem2           = nullptr;
const MethodInfo* m_MinimapCam_AddArrow        = nullptr;
const MethodInfo* m_MinimapCam_RemoveArrow     = nullptr;
const MethodInfo* m_FullMap_QueueRevealFog     = nullptr;
const MethodInfo* m_DataMgr_GetCharacterData   = nullptr;
const MethodInfo* m_PlayerRenderer_SetChar     = nullptr;

// --- Original trampolines ---
using FnVoidSelf          = void (*)(Il2CppObject*, const MethodInfo*);
using FnVoidSelfObj       = void (*)(Il2CppObject*, Il2CppObject*, const MethodInfo*);
using FnAddXpInt          = void (*)(Il2CppObject*, int32_t, const MethodInfo*);
using FnAddXpFloat        = void (*)(Il2CppObject*, float, const MethodInfo*);
using FnAddItem1          = void (*)(Il2CppObject*, int32_t, const MethodInfo*);
using FnAddItem2          = void (*)(Il2CppObject*, int32_t, int32_t, const MethodInfo*);

FnVoidSelf    orig_MyPlayer_Update        = nullptr;
FnVoidSelf    orig_MyPlayer_OnDestroy     = nullptr;
FnVoidSelf    orig_MapGen_GenerateMap     = nullptr;
FnAddXpInt    orig_Inv_AddXpInt           = nullptr;
FnAddXpFloat  orig_Inv_AddXpFloat         = nullptr;
FnAddItem1    orig_ItemInv_AddItem1       = nullptr;
FnAddItem2    orig_ItemInv_AddItem2       = nullptr;
FnVoidSelf    orig_Enemy_EnemyDied0       = nullptr;
FnVoidSelfObj orig_Enemy_EnemyDied1       = nullptr;
FnVoidSelf    orig_GameMgr_OnStageBossDied= nullptr;
FnVoidSelf    orig_GameMgr_StartPlaying   = nullptr;
FnVoidSelf    orig_PlayerHealth_Died      = nullptr;

FnVoidSelf    orig_MainMenu_Start         = nullptr;
FnVoidSelf    orig_MainMenu_OnDestroy     = nullptr;
FnVoidSelf    orig_MenuCamera_Update      = nullptr;
FnVoidSelf    orig_PauseUi_OnEnable       = nullptr;
FnVoidSelf    orig_PauseUi_Update         = nullptr;
FnVoidSelf    orig_PauseUi_Pause          = nullptr;
FnVoidSelf    orig_PauseUi_Resume         = nullptr;
FnVoidSelf    orig_PauseUi_GoToMap        = nullptr;
FnVoidSelf    orig_PauseUi_OnDisable      = nullptr;

FnVoidSelf    orig_CharMenu_OnEnable      = nullptr;
FnVoidSelf    orig_CharMenu_OnDisable     = nullptr;
FnVoidSelf    orig_CharMenu_Update        = nullptr;
FnVoidSelfObj orig_CharMenu_OnSelectChar  = nullptr;

FnVoidSelf    orig_CharDisplay_Start      = nullptr;
FnVoidSelf    orig_CharDisplay_OnDestroy  = nullptr;

FnVoidSelf    orig_FullMap_Update         = nullptr;
FnVoidSelf    orig_FullMap_OnDestroy      = nullptr;

FnVoidSelf    orig_Button_Press           = nullptr;

// Anti-recursion guards (Unity main thread only)
thread_local bool g_applyingRemoteXp   = false;
thread_local bool g_applyingRemoteItem = false;
thread_local int  g_itemHookDepth      = 0;
thread_local int  g_enemyDiedDepth     = 0;

// --- In-Run 3D Friend Avatars & Native Minimap Icons (managed on Unity main thread) ---
std::array<Il2CppObject*, kMaxPlayers> g_remoteWorldAvatars{};
std::array<int32_t, kMaxPlayers>       g_remoteWorldCharIds{-1, -1, -1, -1};
std::array<Il2CppObject*, kMaxPlayers> g_remoteMinimapIcons{};
std::array<Il2CppObject*, kMaxPlayers> g_remoteArrowTransforms{};
Il2CppObject* g_cachedMinimapCam       = nullptr;
float g_minimapIconBaseY               = 5.0f;

// --- Native Cloned UI Button Tracking (per-scene instance, reset cleanly on scene transitions) ---
Il2CppObject* g_injectedMainMenuInst   = nullptr;
Il2CppObject* g_cachedMenuCameraObj    = nullptr;
Il2CppObject* g_injectedPauseUiInst    = nullptr;
Il2CppObject* g_injectedCharMenuInst   = nullptr;

// --- 4-Slot 3D Character Lobby Stage (prior to Map Selection) ---
Il2CppObject* g_charDisplayInst        = nullptr;
Il2CppObject* g_baseLobbyRenderer      = nullptr;
Vec3          g_baseLobbyPos{};
float         g_baseLobbyYaw           = 180.0f;
bool          g_baseLobbyPosCaptured   = false;
std::array<Il2CppObject*, kMaxPlayers> g_lobbyCloneGo{};
std::array<int32_t, kMaxPlayers>       g_lobbyCloneCharIds{-1, -1, -1, -1};

double g_lastUpdateTick   = 0.0;
double g_lastStateSend    = 0.0;
double g_lastLobbySend    = 0.0;
double g_lastFogReveal    = 0.0;

il2cpp::UnityColor SlotColor(uint8_t slot) {
    static constexpr il2cpp::UnityColor kColors[kMaxPlayers] = {
        {0.25f, 0.85f, 1.00f, 1.0f}, // Slot 0 (Cyan)
        {0.35f, 1.00f, 0.45f, 1.0f}, // Slot 1 (Emerald)
        {1.00f, 0.78f, 0.20f, 1.0f}, // Slot 2 (Gold)
        {1.00f, 0.40f, 0.85f, 1.0f}  // Slot 3 (Magenta)
    };
    return kColors[slot % kMaxPlayers];
}

// Helper: invokes DataManager.Instance.GetCharacterData(eCharacter) -> CharacterData*
Il2CppObject* GetCharacterDataObj(int32_t eCharacter) {
    if (!f_DataManager_Instance || !m_DataMgr_GetCharacterData || !m_DataMgr_GetCharacterData->methodPointer) {
        return nullptr;
    }
    void* dmPtr = nullptr;
    if (!il2cpp::ReadStaticPtrField(f_DataManager_Instance, &dmPtr) || !dmPtr) {
        return nullptr;
    }
    using FnGetCharData = Il2CppObject* (*)(Il2CppObject*, int32_t, const MethodInfo*);
    auto fn = reinterpret_cast<FnGetCharData>(m_DataMgr_GetCharacterData->methodPointer);
    return fn(static_cast<Il2CppObject*>(dmPtr), eCharacter, m_DataMgr_GetCharacterData);
}

// Helper: updates a PlayerRenderer component to display the requested ECharacter model
void ApplyCharacterToRenderer(Il2CppObject* rendererComp, int32_t eCharacter) {
    if (!rendererComp || !m_PlayerRenderer_SetChar || !m_PlayerRenderer_SetChar->methodPointer) return;
    Il2CppObject* charData = GetCharacterDataObj(eCharacter);
    if (!charData) return;

    using FnSetChar = void (*)(Il2CppObject*, Il2CppObject*, Il2CppObject*, Vec3, const MethodInfo*);
    auto fn = reinterpret_cast<FnSetChar>(m_PlayerRenderer_SetChar->methodPointer);
    fn(rendererComp, charData, nullptr, Vec3{0.0f, 0.0f, 1.0f}, m_PlayerRenderer_SetChar);
}

// =========================================================================
// 4-SLOT 3D CHARACTER LOBBY STAGE MANAGER (Play -> Character Selection)
// =========================================================================

void CleanupLobbyClonesOnMainThread() {
    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        if (g_lobbyCloneGo[i]) {
            il2cpp::DestroyUnityObject(g_lobbyCloneGo[i]);
            g_lobbyCloneGo[i] = nullptr;
        }
        g_lobbyCloneCharIds[i] = -1;
    }
    if (g_baseLobbyRenderer && g_baseLobbyPosCaptured) {
        Il2CppObject* baseTf = il2cpp::GetComponentTransform(g_baseLobbyRenderer);
        if (baseTf) {
            il2cpp::SetTransformWorldPosition(baseTf, g_baseLobbyPos, g_baseLobbyYaw);
        }
    }
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        st.lobbySlotVisible[i] = false;
    }
}

void UpdateLobby3DStageOnMainThread() {
    if (!g_baseLobbyRenderer) return;
    Il2CppObject* baseTf = il2cpp::GetComponentTransform(g_baseLobbyRenderer);
    if (!baseTf) return;

    if (!g_baseLobbyPosCaptured) {
        il2cpp::GetTransformWorldPosition(baseTf, g_baseLobbyPos, g_baseLobbyYaw);
        g_baseLobbyPosCaptured = true;
    }

    SessionMode mode = SessionMode::Offline;
    uint8_t localSlot = 0;
    std::array<bool, kMaxPlayers> active{};
    std::array<int32_t, kMaxPlayers> charIds{};
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        mode = st.mode;
        localSlot = st.localSlot;
        for (uint8_t i = 0; i < kMaxPlayers; ++i) {
            active[i] = st.players[i].active;
            charIds[i] = st.players[i].characterId;
        }
    }

    if (mode == SessionMode::Offline) {
        CleanupLobbyClonesOnMainThread();
        return;
    }

    // 4-slot curved stage lineup centered around Megabonk's character showcase pedestal
    static constexpr float kOffsetX[kMaxPlayers] = {-2.25f, -0.75f, 0.75f, 2.25f};
    static constexpr float kOffsetZ[kMaxPlayers] = {0.22f, 0.0f, 0.0f, 0.22f};

    // Resolve MenuCamera.camera for projecting overhead 3D nameplates
    Il2CppObject* camObj = nullptr;
    if (g_cachedMenuCameraObj && f_MenuCamera_camera) {
        void* p = nullptr;
        if (il2cpp::ReadPtrField(g_cachedMenuCameraObj, f_MenuCamera_camera, &p)) {
            camObj = static_cast<Il2CppObject*>(p);
        }
    }

    std::array<bool, kMaxPlayers> vis{};
    std::array<float, kMaxPlayers> sx{};
    std::array<float, kMaxPlayers> sy{};

    Il2CppObject* baseGo = AsGameObject(g_baseLobbyRenderer);

    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        Vec3 slotPos{
            g_baseLobbyPos.x + kOffsetX[i],
            g_baseLobbyPos.y,
            g_baseLobbyPos.z + kOffsetZ[i]
        };

        if (i == localSlot) {
            il2cpp::SetTransformWorldPosition(baseTf, slotPos, g_baseLobbyYaw);
            if (g_lobbyCloneGo[i]) {
                il2cpp::SetGameObjectActive(g_lobbyCloneGo[i], false);
            }
        } else if (active[i]) {
            if (!g_lobbyCloneGo[i] && baseGo) {
                g_lobbyCloneGo[i] = il2cpp::CloneUnityObject(baseGo);
                if (g_lobbyCloneGo[i]) {
                    char nm[48];
                    std::snprintf(nm, sizeof(nm), "MBCoop_LobbySlot_%u", i);
                    il2cpp::SetObjectName(g_lobbyCloneGo[i], nm);
                    g_lobbyCloneCharIds[i] = -1;
                }
            }
            if (g_lobbyCloneGo[i]) {
                il2cpp::SetGameObjectActive(g_lobbyCloneGo[i], true);
                il2cpp::SetObjectWorldPosition(g_lobbyCloneGo[i], slotPos, g_baseLobbyYaw);
                if (g_lobbyCloneCharIds[i] != charIds[i] && c_PlayerRenderer) {
                    Il2CppObject* pr = il2cpp::GetComponentInChildrenByClass(g_lobbyCloneGo[i], c_PlayerRenderer, true);
                    if (pr) {
                        ApplyCharacterToRenderer(pr, charIds[i]);
                        g_lobbyCloneCharIds[i] = charIds[i];
                    }
                }
            }
        } else if (g_lobbyCloneGo[i]) {
            il2cpp::SetGameObjectActive(g_lobbyCloneGo[i], false);
        }

        // Project overhead plate position into screen coordinates (ImGui top-left Y = screenH - unityY)
        if (camObj) {
            Vec3 screenPt{};
            if (il2cpp::CameraWorldToScreenPoint(camObj, Vec3{slotPos.x, slotPos.y + 2.35f, slotPos.z}, screenPt)) {
                vis[i] = true;
                sx[i] = screenPt.x;
                sy[i] = screenPt.y; // Converted to top-left origin in ImGui renderer using DisplaySize.y
            }
        }
    }

    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.lobbySlotVisible = vis;
    st.lobbySlotScreenX = sx;
    st.lobbySlotScreenY = sy;
}

// =========================================================================
// IN-RUN 3D AVATARS & NATIVE MINIMAP / FULLMAP ICON INTEGRATION
// =========================================================================

void CleanupInRunFriendObjectsOnMainThread() {
    using FnRemoveArrow = void (*)(Il2CppObject*, Il2CppObject*, const MethodInfo*);
    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        if (g_remoteArrowTransforms[i] && g_cachedMinimapCam &&
            m_MinimapCam_RemoveArrow && m_MinimapCam_RemoveArrow->methodPointer) {
            auto rem = reinterpret_cast<FnRemoveArrow>(m_MinimapCam_RemoveArrow->methodPointer);
            rem(g_cachedMinimapCam, g_remoteArrowTransforms[i], m_MinimapCam_RemoveArrow);
        }
        g_remoteArrowTransforms[i] = nullptr;

        if (g_remoteMinimapIcons[i]) {
            il2cpp::DestroyUnityObject(g_remoteMinimapIcons[i]);
            g_remoteMinimapIcons[i] = nullptr;
        }
        if (g_remoteWorldAvatars[i]) {
            il2cpp::DestroyUnityObject(g_remoteWorldAvatars[i]);
            g_remoteWorldAvatars[i] = nullptr;
        }
        g_remoteWorldCharIds[i] = -1;
    }
    g_cachedMinimapCam = nullptr;
}

void SyncInRunFriendsAndNativeMinimap(Il2CppObject* myPlayer) {
    void* minimapObj = nullptr;
    if (f_MyPlayer_minimapCamScript) {
        il2cpp::ReadPtrField(myPlayer, f_MyPlayer_minimapCamScript, &minimapObj);
    }
    auto* minimapCam = static_cast<Il2CppObject*>(minimapObj);
    g_cachedMinimapCam = minimapCam;

    // Fetch Megabonk's native playerIcon prefab on MinimapCamera so friends appear identically
    // on both the existing Minimap and FullMap!
    Il2CppObject* nativePlayerIconGo = nullptr;
    if (minimapCam && f_MinimapCam_playerIcon) {
        void* iconPtr = nullptr;
        if (il2cpp::ReadPtrField(minimapCam, f_MinimapCam_playerIcon, &iconPtr) && iconPtr) {
            nativePlayerIconGo = AsGameObject(static_cast<Il2CppObject*>(iconPtr));
            if (nativePlayerIconGo) {
                Vec3 iconPos{};
                float iconYaw = 0.0f;
                if (il2cpp::GetTransformWorldPosition(il2cpp::GetGameObjectTransform(nativePlayerIconGo), iconPos, iconYaw)) {
                    g_minimapIconBaseY = iconPos.y;
                }
            }
        }
    }

    // Track boss spawner position if available
    if (minimapCam && f_MinimapCam_bossSpawner) {
        void* bossObj = nullptr;
        if (il2cpp::ReadPtrField(minimapCam, f_MinimapCam_bossSpawner, &bossObj) && bossObj) {
            Vec3 bPos{};
            float bYaw = 0.0f;
            if (il2cpp::GetComponentWorldPosition(static_cast<Il2CppObject*>(bossObj), bPos, bYaw)) {
                auto& st = CoopState::Get();
                std::lock_guard<std::mutex> lock(st.mutex);
                st.hasBossPosition = true;
                st.bossPosition = bPos;
            }
        }
    }

    std::array<bool, kMaxPlayers> wantActive{};
    std::array<Vec3, kMaxPlayers> positions{};
    std::array<float, kMaxPlayers> yaws{};
    std::array<int32_t, kMaxPlayers> charIds{};
    std::array<std::string, kMaxPlayers> names{};
    uint8_t localSlot = 0;

    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        localSlot = st.localSlot;
        bool online = (st.mode != SessionMode::Offline);
        for (uint8_t i = 0; i < kMaxPlayers; ++i) {
            if (online && i != localSlot && st.players[i].active && st.players[i].inRun && !st.players[i].isDead) {
                wantActive[i] = true;
                positions[i] = st.players[i].position;
                yaws[i] = st.players[i].yawDegrees;
                charIds[i] = st.players[i].characterId;
                names[i] = st.players[i].name;
            }
        }
    }

    using FnAddArrow = void (*)(Il2CppObject*, Il2CppObject*, il2cpp::UnityColor, const MethodInfo*);
    using FnRemoveArrow = void (*)(Il2CppObject*, Il2CppObject*, const MethodInfo*);

    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        if (wantActive[i]) {
            // 1. 3D World Teammate Avatar
            if (!g_remoteWorldAvatars[i]) {
                std::string markerName = "MBCoop_Friend_" + names[i];
                g_remoteWorldAvatars[i] = il2cpp::CreateRemoteMarkerObject(markerName.c_str(), positions[i]);
                if (g_remoteWorldAvatars[i] && minimapCam && m_MinimapCam_AddArrow && m_MinimapCam_AddArrow->methodPointer) {
                    Il2CppObject* tf = il2cpp::GetGameObjectTransform(g_remoteWorldAvatars[i]);
                    if (tf) {
                        auto addArrow = reinterpret_cast<FnAddArrow>(m_MinimapCam_AddArrow->methodPointer);
                        addArrow(minimapCam, tf, SlotColor(i), m_MinimapCam_AddArrow);
                        g_remoteArrowTransforms[i] = tf;
                    }
                }
            } else {
                il2cpp::SetObjectWorldPosition(g_remoteWorldAvatars[i],
                                               Vec3{positions[i].x, positions[i].y + 1.0f, positions[i].z},
                                               yaws[i]);
            }

            // 2. Native Megabonk Minimap & FullMap Player Icon Clone (merged directly into existing map!)
            if (!g_remoteMinimapIcons[i] && nativePlayerIconGo) {
                g_remoteMinimapIcons[i] = il2cpp::CloneUnityObject(nativePlayerIconGo);
                if (g_remoteMinimapIcons[i]) {
                    char nm[48];
                    std::snprintf(nm, sizeof(nm), "MBCoop_MinimapFriend_%u", i);
                    il2cpp::SetObjectName(g_remoteMinimapIcons[i], nm);
                    il2cpp::SetGameObjectActive(g_remoteMinimapIcons[i], true);
                }
            }
            if (g_remoteMinimapIcons[i]) {
                il2cpp::SetObjectWorldPosition(g_remoteMinimapIcons[i],
                                               Vec3{positions[i].x, g_minimapIconBaseY, positions[i].z},
                                               yaws[i]);
            }
        } else {
            if (g_remoteArrowTransforms[i] && minimapCam &&
                m_MinimapCam_RemoveArrow && m_MinimapCam_RemoveArrow->methodPointer) {
                auto remArrow = reinterpret_cast<FnRemoveArrow>(m_MinimapCam_RemoveArrow->methodPointer);
                remArrow(minimapCam, g_remoteArrowTransforms[i], m_MinimapCam_RemoveArrow);
            }
            g_remoteArrowTransforms[i] = nullptr;

            if (g_remoteMinimapIcons[i]) {
                il2cpp::DestroyUnityObject(g_remoteMinimapIcons[i]);
                g_remoteMinimapIcons[i] = nullptr;
            }
            if (g_remoteWorldAvatars[i]) {
                il2cpp::DestroyUnityObject(g_remoteWorldAvatars[i]);
                g_remoteWorldAvatars[i] = nullptr;
            }
        }
    }
}

void DrainPendingRemoteGrantsOnMainThread(Il2CppObject* invObj, Il2CppObject* itemInvObj) {
    std::deque<PendingRemoteXp> xpBatch;
    std::deque<PendingRemoteItem> itemBatch;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        xpBatch.swap(st.pendingXpQueue);
        itemBatch.swap(st.pendingItemQueue);
    }

    if (invObj && !xpBatch.empty()) {
        g_applyingRemoteXp = true;
        for (const auto& grant : xpBatch) {
            if (grant.amount <= 0) continue;
            if (g_addXpIsFloat && orig_Inv_AddXpFloat) {
                orig_Inv_AddXpFloat(invObj, static_cast<float>(grant.amount), m_Inv_AddXp);
            } else if (!g_addXpIsFloat && orig_Inv_AddXpInt) {
                orig_Inv_AddXpInt(invObj, grant.amount, m_Inv_AddXp);
            }
        }
        g_applyingRemoteXp = false;
    }

    if (itemInvObj && !itemBatch.empty()) {
        g_applyingRemoteItem = true;
        for (const auto& grant : itemBatch) {
            if (grant.count <= 0) continue;
            if (orig_ItemInv_AddItem2 && m_ItemInv_AddItem2) {
                orig_ItemInv_AddItem2(itemInvObj, grant.itemId, grant.count, m_ItemInv_AddItem2);
            } else if (orig_ItemInv_AddItem1 && m_ItemInv_AddItem1) {
                for (int c = 0; c < grant.count; ++c) {
                    orig_ItemInv_AddItem1(itemInvObj, grant.itemId, m_ItemInv_AddItem1);
                }
            }
        }
        g_applyingRemoteItem = false;
    }
}

// =========================================================================
// NATIVE BUTTON CLICK INTERCEPTOR (UnityEngine.UI.Button::Press)
// =========================================================================

void Hook_Button_Press(Il2CppObject* self, const MethodInfo* method) {
    if (self) {
        Il2CppObject* go = il2cpp::GetComponentGameObject(self);
        std::string name = il2cpp::GetObjectName(go);
        if (name.rfind("MBCoop_", 0) == 0) {
            log::Info("Native Megabonk button clicked: %s", name.c_str());
            if (name == "MBCoop_MainMenu_Voice" || name == "MBCoop_Pause_Voice") {
                ui::OpenModalTab(ui::CoopModalTab::Voice);
            } else if (name == "MBCoop_Pause_Coop") {
                ui::OpenModalTab(ui::CoopModalTab::Lobby);
                net::NetManager::Get().RefreshP2PLobbyBrowser();
            } else if (name == "MBCoop_Char_Host") {
                const auto& cfg = ModConfig::Get();
                net::NetManager::Get().HostP2PLobby(cfg.defaultLobbyName, cfg.hostPort, cfg.defaultLobbyPublic);
            } else if (name == "MBCoop_Char_Join") {
                ui::OpenModalTab(ui::CoopModalTab::JoinLobby);
                net::NetManager::Get().RefreshP2PLobbyBrowser();
            }
            // Do NOT invoke orig_Button_Press so the cloned button's original action never runs.
            return;
        }
    }
    if (orig_Button_Press) {
        orig_Button_Press(self, method);
    }
}

// =========================================================================
// MAIN MENU, PAUSE MENU & PLAY/CHARACTER LOBBY NATIVE UI HOOKS
// =========================================================================

void TryInjectMainMenuButtons(Il2CppObject* mainMenuObj) {
    if (!mainMenuObj || g_injectedMainMenuInst == mainMenuObj) return;
    g_injectedMainMenuInst = mainMenuObj;

    void* camPtr = nullptr;
    if (f_MainMenu_menuCamera && il2cpp::ReadPtrField(mainMenuObj, f_MainMenu_menuCamera, &camPtr) && camPtr) {
        g_cachedMenuCameraObj = static_cast<Il2CppObject*>(camPtr);
    }

    void* btnPtr = nullptr;
    if (!il2cpp::ReadPtrField(mainMenuObj, f_MainMenu_btnQuests, &btnPtr) || !btnPtr) {
        if (!il2cpp::ReadPtrField(mainMenuObj, f_MainMenu_btnShop, &btnPtr) || !btnPtr) {
            il2cpp::ReadPtrField(mainMenuObj, f_MainMenu_btnPlay, &btnPtr);
        }
    }
    Il2CppObject* templateGo = AsGameObject(static_cast<Il2CppObject*>(btnPtr));
    if (templateGo) {
        il2cpp::CloneNativeMegabonkButton(templateGo, "MBCoop_MainMenu_Voice", "VOICE CHAT");
    }
}

void Hook_MenuCamera_Update(Il2CppObject* self, const MethodInfo* method) {
    if (orig_MenuCamera_Update) {
        orig_MenuCamera_Update(self, method);
    }
    if (self) {
        g_cachedMenuCameraObj = self;
    }
    // Handles the case where MainMenu::Start ran before our 15-frame hook install finished!
    if (!g_injectedMainMenuInst && c_MainMenu) {
        Il2CppObject* mm = il2cpp::FindObjectOfTypeByClass(c_MainMenu);
        if (mm) {
            TryInjectMainMenuButtons(mm);
        }
    }
}

void Hook_MainMenu_Start(Il2CppObject* self, const MethodInfo* method) {
    if (orig_MainMenu_Start) {
        orig_MainMenu_Start(self, method);
    }
    if (!self) return;

    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.inMainMenu = true;
        st.inCharacterLobby = false;
        st.isGamePaused = false;
        st.fullMapOpen = false;
    }

    TryInjectMainMenuButtons(self);
}

void Hook_MainMenu_OnDestroy(Il2CppObject* self, const MethodInfo* method) {
    if (g_injectedMainMenuInst == self) {
        g_injectedMainMenuInst = nullptr;
        g_cachedMenuCameraObj = nullptr;
    }
    CleanupLobbyClonesOnMainThread();
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.inMainMenu = false;
        st.inCharacterLobby = false;
    }
    if (orig_MainMenu_OnDestroy) {
        orig_MainMenu_OnDestroy(self, method);
    }
}

Il2CppObject* FindFirstNativeButtonChild(Il2CppObject* containerObj) {
    Il2CppObject* go = AsGameObject(containerObj);
    if (!go || !c_UnityButton) return nullptr;
    Il2CppObject* tf = il2cpp::GetGameObjectTransform(go);
    if (!tf) return nullptr;

    // First look at direct children, then one level deeper (typical VerticalLayoutGroup container)
    int32_t count = il2cpp::GetTransformChildCount(tf);
    for (int32_t i = 0; i < count; ++i) {
        Il2CppObject* childTf = il2cpp::GetTransformChild(tf, i);
        Il2CppObject* childGo = il2cpp::GetComponentGameObject(childTf);
        if (!childGo) continue;
        Il2CppObject* btn = il2cpp::GetComponentInChildrenByClass(childGo, c_UnityButton, true);
        if (btn) {
            return il2cpp::GetComponentGameObject(btn);
        }
    }
    return nullptr;
}

void TryInjectPauseButtons(Il2CppObject* pauseUiObj) {
    if (!pauseUiObj || g_injectedPauseUiInst == pauseUiObj || !f_PauseUi_main) return;
    void* mainPtr = nullptr;
    if (il2cpp::ReadPtrField(pauseUiObj, f_PauseUi_main, &mainPtr) && mainPtr) {
        Il2CppObject* templateBtn = FindFirstNativeButtonChild(static_cast<Il2CppObject*>(mainPtr));
        if (templateBtn) {
            g_injectedPauseUiInst = pauseUiObj;
            il2cpp::CloneNativeMegabonkButton(templateBtn, "MBCoop_Pause_Voice", "VOICE CHAT");
            il2cpp::CloneNativeMegabonkButton(templateBtn, "MBCoop_Pause_Coop", "CO-OP LOBBY");
        }
    }
}

void Hook_PauseUi_OnEnable(Il2CppObject* self, const MethodInfo* method) {
    if (orig_PauseUi_OnEnable) {
        orig_PauseUi_OnEnable(self, method);
    }
    TryInjectPauseButtons(self);
}

void Hook_PauseUi_Update(Il2CppObject* self, const MethodInfo* method) {
    if (orig_PauseUi_Update) {
        orig_PauseUi_Update(self, method);
    }
    TryInjectPauseButtons(self);
}

void Hook_PauseUi_Pause(Il2CppObject* self, const MethodInfo* method) {
    if (orig_PauseUi_Pause) {
        orig_PauseUi_Pause(self, method);
    }
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.isGamePaused = true;
    st.pauseMapActive = false;
}

void Hook_PauseUi_Resume(Il2CppObject* self, const MethodInfo* method) {
    ui::CloseModal();
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.isGamePaused = false;
        st.pauseMapActive = false;
    }
    if (orig_PauseUi_Resume) {
        orig_PauseUi_Resume(self, method);
    }
}

void Hook_PauseUi_GoToMap(Il2CppObject* self, const MethodInfo* method) {
    if (orig_PauseUi_GoToMap) {
        orig_PauseUi_GoToMap(self, method);
    }
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.isGamePaused = true;
    st.pauseMapActive = true;
}

void Hook_PauseUi_OnDisable(Il2CppObject* self, const MethodInfo* method) {
    ui::CloseModal();
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.isGamePaused = false;
        st.pauseMapActive = false;
    }
    if (orig_PauseUi_OnDisable) {
        orig_PauseUi_OnDisable(self, method);
    }
}

void Hook_CharDisplay_Start(Il2CppObject* self, const MethodInfo* method) {
    if (orig_CharDisplay_Start) {
        orig_CharDisplay_Start(self, method);
    }
    if (!self) return;
    g_charDisplayInst = self;
    void* prPtr = nullptr;
    if (f_CharDisplay_playerRenderer && il2cpp::ReadPtrField(self, f_CharDisplay_playerRenderer, &prPtr) && prPtr) {
        g_baseLobbyRenderer = static_cast<Il2CppObject*>(prPtr);
        g_baseLobbyPosCaptured = false;
    }
}

void Hook_CharDisplay_OnDestroy(Il2CppObject* self, const MethodInfo* method) {
    if (g_charDisplayInst == self) {
        CleanupLobbyClonesOnMainThread();
        g_charDisplayInst = nullptr;
        g_baseLobbyRenderer = nullptr;
        g_baseLobbyPosCaptured = false;
    }
    if (orig_CharDisplay_OnDestroy) {
        orig_CharDisplay_OnDestroy(self, method);
    }
}

void TryInjectCharMenuButtons(Il2CppObject* charMenuObj) {
    if (!charMenuObj || g_injectedCharMenuInst == charMenuObj) return;
    void* btnPtr = nullptr;
    if (!il2cpp::ReadPtrField(charMenuObj, f_CharMenu_b_hats, &btnPtr) || !btnPtr) {
        if (!il2cpp::ReadPtrField(charMenuObj, f_CharMenu_b_back, &btnPtr) || !btnPtr) {
            il2cpp::ReadPtrField(charMenuObj, f_CharMenu_b_confirm, &btnPtr);
        }
    }
    Il2CppObject* templateGo = AsGameObject(static_cast<Il2CppObject*>(btnPtr));
    if (templateGo) {
        g_injectedCharMenuInst = charMenuObj;
        il2cpp::CloneNativeMegabonkButton(templateGo, "MBCoop_Char_Host", "HOST CO-OP");
        il2cpp::CloneNativeMegabonkButton(templateGo, "MBCoop_Char_Join", "JOIN LOBBY");
    }
}

void Hook_CharMenu_OnEnable(Il2CppObject* self, const MethodInfo* method) {
    if (orig_CharMenu_OnEnable) {
        orig_CharMenu_OnEnable(self, method);
    }
    if (!self) return;

    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.inCharacterLobby = true;
    }

    TryInjectCharMenuButtons(self);
}

void Hook_CharMenu_OnDisable(Il2CppObject* self, const MethodInfo* method) {
    CleanupLobbyClonesOnMainThread();
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.inCharacterLobby = false;
    }
    if (orig_CharMenu_OnDisable) {
        orig_CharMenu_OnDisable(self, method);
    }
}

void Hook_CharMenu_OnSelectChar(Il2CppObject* self, Il2CppObject* charBtn, const MethodInfo* method) {
    if (orig_CharMenu_OnSelectChar) {
        orig_CharMenu_OnSelectChar(self, charBtn, method);
    }
    if (!charBtn || !f_MyBtnChar_characterData || !f_CharData_eCharacter) return;

    void* cdPtr = nullptr;
    if (il2cpp::ReadPtrField(charBtn, f_MyBtnChar_characterData, &cdPtr) && cdPtr) {
        int32_t eChar = il2cpp::ReadIntField(static_cast<Il2CppObject*>(cdPtr), f_CharData_eCharacter, 0);
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.players[st.localSlot].characterId = eChar;
        st.players[st.localSlot].name = ModConfig::Get().playerName;
    }
}

void Hook_CharMenu_Update(Il2CppObject* self, const MethodInfo* method) {
    if (orig_CharMenu_Update) {
        orig_CharMenu_Update(self, method);
    }
    TryInjectCharMenuButtons(self);

    // Keep 4-slot 3D character showcase synced and broadcast selected character to lobby friends
    UpdateLobby3DStageOnMainThread();

    double now = NowSeconds();
    if (now - g_lastLobbySend >= 0.20) {
        g_lastLobbySend = now;
        net::NetManager::Get().BroadcastLocalPlayerState();
    }
}

// =========================================================================
// EXISTING FULLMAP INTEGRATION (Shared Fog Reveal + Friend Overlays)
// =========================================================================

void Hook_FullMap_Update(Il2CppObject* self, const MethodInfo* method) {
    if (orig_FullMap_Update) {
        orig_FullMap_Update(self, method);
    }
    if (!self) return;

    bool mapOpen = il2cpp::ReadBoolField(self, f_FullMap_mapsOpen, false);
    double now = NowSeconds();

    // Reveal fog-of-war on your existing Megabonk FullMap wherever friends walk!
    bool doFog = (now - g_lastFogReveal >= 0.50);
    if (doFog) g_lastFogReveal = now;

    std::array<bool, kMaxPlayers> active{};
    std::array<Vec3, kMaxPlayers> pos{};
    std::array<bool, kMaxPlayers> hasPing{};
    std::array<Vec3, kMaxPlayers> pingPos{};
    uint8_t localSlot = 0;
    bool online = false;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.fullMapOpen = mapOpen;
        online = (st.mode != SessionMode::Offline);
        localSlot = st.localSlot;
        for (uint8_t i = 0; i < kMaxPlayers; ++i) {
            active[i] = st.players[i].active && st.players[i].inRun;
            pos[i] = st.players[i].position;
            hasPing[i] = st.players[i].hasPing && (now < st.players[i].pingExpireTime);
            pingPos[i] = st.players[i].pingPos;
        }
    }

    if (!online) return;

    if (doFog && m_FullMap_QueueRevealFog && m_FullMap_QueueRevealFog->methodPointer) {
        using FnReveal = void (*)(Il2CppObject*, Vec3, const MethodInfo*);
        auto revealFn = reinterpret_cast<FnReveal>(m_FullMap_QueueRevealFog->methodPointer);
        for (uint8_t i = 0; i < kMaxPlayers; ++i) {
            if (i != localSlot && active[i]) {
                revealFn(self, pos[i], m_FullMap_QueueRevealFog);
            }
        }
    }

    if (mapOpen && f_FullMap_mapCamera) {
        void* camPtr = nullptr;
        if (il2cpp::ReadPtrField(self, f_FullMap_mapCamera, &camPtr) && camPtr) {
            auto* camObj = static_cast<Il2CppObject*>(camPtr);
            std::array<bool, kMaxPlayers> fVis{};
            std::array<float, kMaxPlayers> fVx{}, fVy{};
            std::array<bool, kMaxPlayers> pVis{};
            std::array<float, kMaxPlayers> pVx{}, pVy{};

            for (uint8_t i = 0; i < kMaxPlayers; ++i) {
                if (active[i]) {
                    Vec3 vp{};
                    if (il2cpp::CameraWorldToViewportPoint(camObj, pos[i], vp)) {
                        fVis[i] = true;
                        fVx[i] = vp.x;
                        fVy[i] = vp.y;
                    }
                }
                if (hasPing[i]) {
                    Vec3 vp{};
                    if (il2cpp::CameraWorldToViewportPoint(camObj, pingPos[i], vp)) {
                        pVis[i] = true;
                        pVx[i] = vp.x;
                        pVy[i] = vp.y;
                    }
                }
            }

            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> lock(st.mutex);
            st.fullMapFriendVisible = fVis;
            st.fullMapFriendVpX = fVx;
            st.fullMapFriendVpY = fVy;
            st.fullMapPingVisible = pVis;
            st.fullMapPingVpX = pVx;
            st.fullMapPingVpY = pVy;
        }
    }
}

void Hook_FullMap_OnDestroy(Il2CppObject* self, const MethodInfo* method) {
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.fullMapOpen = false;
    }
    if (orig_FullMap_OnDestroy) {
        orig_FullMap_OnDestroy(self, method);
    }
}

// =========================================================================
// CORE GAMEPLAY HOOKS (MyPlayer, MapSeed, Shared XP, Shared Items, Challenges)
// =========================================================================

void Hook_MyPlayer_Update(Il2CppObject* self, const MethodInfo* method) {
    if (orig_MyPlayer_Update) {
        orig_MyPlayer_Update(self, method);
    }
    if (!self) return;

    double now = NowSeconds();
    float dt = (g_lastUpdateTick > 0.0) ? static_cast<float>(now - g_lastUpdateTick) : 0.016f;
    if (dt < 0.0f || dt > 0.5f) dt = 0.016f;
    g_lastUpdateTick = now;

    Vec3 pos{};
    float yawDeg = 0.0f;
    il2cpp::GetComponentWorldPosition(self, pos, yawDeg);
    int32_t charId = il2cpp::ReadIntField(self, f_MyPlayer_character, 0);

    void* invPtr = nullptr;
    void* xpPtr = nullptr;
    void* hpPtr = nullptr;
    void* itemInvPtr = nullptr;
    if (il2cpp::ReadPtrField(self, f_MyPlayer_inventory, &invPtr) && invPtr) {
        auto* invObj = static_cast<Il2CppObject*>(invPtr);
        il2cpp::ReadPtrField(invObj, f_Inv_playerXp, &xpPtr);
        il2cpp::ReadPtrField(invObj, f_Inv_playerHealth, &hpPtr);
        il2cpp::ReadPtrField(invObj, f_Inv_itemInventory, &itemInvPtr);
    }

    float hp = 100.0f, maxHp = 100.0f, shield = 0.0f, maxShield = 0.0f;
    if (hpPtr) {
        auto* hpObj = static_cast<Il2CppObject*>(hpPtr);
        hp        = il2cpp::ReadNumericField(hpObj, f_PlayerHealth_hp, 100.0f);
        maxHp     = il2cpp::ReadNumericField(hpObj, f_PlayerHealth_maxHp, 100.0f);
        shield    = il2cpp::ReadNumericField(hpObj, f_PlayerHealth_shield, 0.0f);
        maxShield = il2cpp::ReadNumericField(hpObj, f_PlayerHealth_maxShield, 0.0f);
    }

    int32_t xp = 0, level = 1;
    if (xpPtr) {
        auto* xpObj = static_cast<Il2CppObject*>(xpPtr);
        xp    = il2cpp::ReadIntField(xpObj, f_PlayerXp_xp, 0);
        level = il2cpp::ReadIntField(xpObj, f_PlayerXp_level, 1);
    }

    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        auto& lp = st.players[st.localSlot];
        lp.active = true;
        lp.slot = st.localSlot;
        lp.name = ModConfig::Get().playerName;
        lp.position = pos;
        lp.yawDegrees = yawDeg;
        lp.characterId = charId;
        lp.hp = hp;
        lp.maxHp = (maxHp > 0.0f ? maxHp : 100.0f);
        lp.shield = shield;
        lp.maxShield = maxShield;
        lp.xp = xp;
        lp.level = (level > 0 ? level : 1);
        lp.isDead = (hp <= 0.0f);
        lp.inRun = true;
    }

    DrainPendingRemoteGrantsOnMainThread(static_cast<Il2CppObject*>(invPtr),
                                         static_cast<Il2CppObject*>(itemInvPtr));
    SyncInRunFriendsAndNativeMinimap(self);

    challenges::Tick(dt, now);
    if (now - g_lastStateSend >= 0.05) {
        g_lastStateSend = now;
        net::NetManager::Get().BroadcastLocalPlayerState();
    }
}

void Hook_MyPlayer_OnDestroy(Il2CppObject* self, const MethodInfo* method) {
    CleanupInRunFriendObjectsOnMainThread();
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.players[st.localSlot].inRun = false;
        st.hasBossPosition = false;
        st.fullMapOpen = false;
    }
    if (orig_MyPlayer_OnDestroy) {
        orig_MyPlayer_OnDestroy(self, method);
    }
}

void Hook_MapGen_GenerateMap(Il2CppObject* self, const MethodInfo* method) {
    if (self && f_MapGen_mapSeed) {
        bool inCoop = false;
        int32_t seed = 0;
        {
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> lock(st.mutex);
            inCoop = (st.mode != SessionMode::Offline);
            seed = st.settings.sharedMapSeed;
        }
        if (inCoop && seed != 0) {
            il2cpp::WriteIntField(self, f_MapGen_mapSeed, seed);
            log::Info("Injected synchronized co-op mapSeed=%d into MapGenerationController", seed);
        }
    }
    if (orig_MapGen_GenerateMap) {
        orig_MapGen_GenerateMap(self, method);
    }
}

void BroadcastSharedXpIfEnabled(int32_t amount) {
    if (g_applyingRemoteXp || amount <= 0) return;
    bool shouldShare = false;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        shouldShare = (st.mode != SessionMode::Offline && st.settings.sharedXp);
    }
    if (shouldShare) {
        net::NetManager::Get().SendSharedXp(amount);
    }
}

void Hook_Inv_AddXpInt(Il2CppObject* self, int32_t amount, const MethodInfo* method) {
    if (orig_Inv_AddXpInt) orig_Inv_AddXpInt(self, amount, method);
    BroadcastSharedXpIfEnabled(amount);
}

void Hook_Inv_AddXpFloat(Il2CppObject* self, float amount, const MethodInfo* method) {
    if (orig_Inv_AddXpFloat) orig_Inv_AddXpFloat(self, amount, method);
    BroadcastSharedXpIfEnabled(static_cast<int32_t>(std::lround(amount)));
}

void BroadcastSharedItemIfEnabled(int32_t itemId, int32_t count) {
    if (g_applyingRemoteItem || count <= 0) return;
    bool shouldShare = false;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        shouldShare = (st.mode != SessionMode::Offline && st.settings.sharedItems);
    }
    if (shouldShare) {
        net::NetManager::Get().SendSharedItem(itemId, count);
    }
}

void Hook_ItemInv_AddItem1(Il2CppObject* self, int32_t eItem, const MethodInfo* method) {
    ++g_itemHookDepth;
    if (orig_ItemInv_AddItem1) orig_ItemInv_AddItem1(self, eItem, method);
    if (g_itemHookDepth == 1) BroadcastSharedItemIfEnabled(eItem, 1);
    --g_itemHookDepth;
}

void Hook_ItemInv_AddItem2(Il2CppObject* self, int32_t eItem, int32_t count, const MethodInfo* method) {
    ++g_itemHookDepth;
    if (orig_ItemInv_AddItem2) orig_ItemInv_AddItem2(self, eItem, count, method);
    if (g_itemHookDepth == 1) BroadcastSharedItemIfEnabled(eItem, count);
    --g_itemHookDepth;
}

void NotifyLocalEnemyKill() {
    auto& st = CoopState::Get();
    bool online = false;
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        st.players[st.localSlot].kills += 1;
        online = (st.mode != SessionMode::Offline);
    }
    if (online) {
        net::NetManager::Get().SendChallengeEvent(net::ChallengeEventKind::EnemyKilled);
    }
}

void Hook_Enemy_EnemyDied0(Il2CppObject* self, const MethodInfo* method) {
    ++g_enemyDiedDepth;
    if (orig_Enemy_EnemyDied0) orig_Enemy_EnemyDied0(self, method);
    if (g_enemyDiedDepth == 1) NotifyLocalEnemyKill();
    --g_enemyDiedDepth;
}

void Hook_Enemy_EnemyDied1(Il2CppObject* self, Il2CppObject* dc, const MethodInfo* method) {
    ++g_enemyDiedDepth;
    if (orig_Enemy_EnemyDied1) orig_Enemy_EnemyDied1(self, dc, method);
    if (g_enemyDiedDepth == 1) NotifyLocalEnemyKill();
    --g_enemyDiedDepth;
}

void Hook_GameMgr_OnStageBossDied(Il2CppObject* self, const MethodInfo* method) {
    if (orig_GameMgr_OnStageBossDied) orig_GameMgr_OnStageBossDied(self, method);
    net::NetManager::Get().SendChallengeEvent(net::ChallengeEventKind::BossKilled);
}

void Hook_GameMgr_StartPlaying(Il2CppObject* self, const MethodInfo* method) {
    if (orig_GameMgr_StartPlaying) orig_GameMgr_StartPlaying(self, method);
    ui::CloseModal();
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.inMainMenu = false;
        st.inCharacterLobby = false;
        st.isGamePaused = false;
        st.pauseMapActive = false;
        st.fullMapOpen = false;
    }
    challenges::ResetForNewRun();
    net::NetManager::Get().SendChallengeEvent(net::ChallengeEventKind::RunStarted);
}

void Hook_PlayerHealth_Died(Il2CppObject* self, const MethodInfo* method) {
    if (orig_PlayerHealth_Died) orig_PlayerHealth_Died(self, method);
    net::NetManager::Get().SendChallengeEvent(net::ChallengeEventKind::PlayerDied);
}

template <typename Fn>
bool HookMethod(const MethodInfo* m, void* detour, Fn& origOut, const char* label) {
    if (!m || !m->methodPointer) {
        log::Warn("Skipping hook %s (method not found)", label);
        return false;
    }
    MH_STATUS s = MH_CreateHook(m->methodPointer, detour, reinterpret_cast<void**>(&origOut));
    if (s != MH_OK) {
        log::Error("MH_CreateHook failed for %s: %d", label, static_cast<int>(s));
        return false;
    }
    s = MH_EnableHook(m->methodPointer);
    if (s != MH_OK) {
        log::Error("MH_EnableHook failed for %s: %d", label, static_cast<int>(s));
        return false;
    }
    log::Info("Hooked %s @ %p", label, m->methodPointer);
    return true;
}

struct ScopedIl2CppThread {
    il2cpp::Il2CppThread* thread = nullptr;
    ScopedIl2CppThread() {
        auto& api = il2cpp::GetApi();
        if (api.initialized && api.domain_get && api.thread_attach) {
            if (auto* dom = api.domain_get()) {
                thread = api.thread_attach(dom);
            }
        }
    }
    ~ScopedIl2CppThread() {
        auto& api = il2cpp::GetApi();
        if (thread && api.thread_detach) {
            api.thread_detach(thread);
        }
    }
};

} // namespace

bool InstallGameHooks() {
    if (!il2cpp::Initialize()) return false;

    ScopedIl2CppThread gcGuard;
    if (!gcGuard.thread) {
        log::Warn("il2cpp_thread_attach returned null; waiting for IL2CPP runtime...");
        return false;
    }

    auto& api = il2cpp::GetApi();
    const char* asmName = "Assembly-CSharp.dll";

    c_UnityButton    = il2cpp::FindClass("UnityEngine.UI.dll", "UnityEngine.UI", "Button");
    c_PlayerRenderer = il2cpp::FindClass(asmName, "", "PlayerRenderer");

    Il2CppClass* cMyPlayer    = il2cpp::FindClass(asmName, "Assets.Scripts.Actors.Player", "MyPlayer");
    Il2CppClass* cPlayerInv   = il2cpp::FindClass(asmName, "", "PlayerInventory");
    Il2CppClass* cItemInv     = il2cpp::FindClass(asmName, "Assets.Scripts.Inventory__Items__Pickups.Items", "ItemInventory");
    Il2CppClass* cPlayerXp    = il2cpp::FindClass(asmName, "Inventory__Items__Pickups.Xp_and_Levels", "PlayerXp");
    Il2CppClass* cPlayerHp    = il2cpp::FindClass(asmName, "Assets.Scripts.Inventory__Items__Pickups", "PlayerHealth");
    Il2CppClass* cMapGen      = il2cpp::FindClass(asmName, "", "MapGenerationController");
    Il2CppClass* cGameMgr     = il2cpp::FindClass(asmName, "", "GameManager");
    Il2CppClass* cEnemy       = il2cpp::FindClass(asmName, "Assets.Scripts.Actors.Enemies", "Enemy");
    Il2CppClass* cMinimapCam  = il2cpp::FindClass(asmName, "Assets.Scripts.Camera", "MinimapCamera");
    Il2CppClass* cFullMap     = il2cpp::FindClass(asmName, "", "FullMap");
    c_MainMenu                = il2cpp::FindClass(asmName, "", "MainMenu");
    Il2CppClass* cMainMenu    = c_MainMenu;
    Il2CppClass* cMenuCam     = il2cpp::FindClass(asmName, "", "MenuCamera");
    Il2CppClass* cPauseUi     = il2cpp::FindClass(asmName, "", "PauseUi");
    Il2CppClass* cCharMenu    = il2cpp::FindClass(asmName, "", "CharacterMenu");
    Il2CppClass* cCharDisplay = il2cpp::FindClass(asmName, "", "CharacterDisplay");
    Il2CppClass* cCharData    = il2cpp::FindClass(asmName, "", "CharacterData");
    Il2CppClass* cMyBtnChar   = il2cpp::FindClass(asmName, "", "MyButtonCharacter");
    Il2CppClass* cDataMgr     = il2cpp::FindClass(asmName, "", "DataManager");

    if (!cMyPlayer) {
        log::Warn("Assembly-CSharp classes not loaded yet; waiting...");
        return false;
    }

    // Resolve fields
    f_MyPlayer_inventory        = il2cpp::FindField(cMyPlayer, "inventory");
    f_MyPlayer_character        = il2cpp::FindField(cMyPlayer, "character");
    f_MyPlayer_playerRenderer   = il2cpp::FindField(cMyPlayer, "playerRenderer");
    f_MyPlayer_minimapCamScript = il2cpp::FindField(cMyPlayer, "minimapCameraScript");

    if (cPlayerInv) {
        f_Inv_itemInventory = il2cpp::FindField(cPlayerInv, "itemInventory");
        f_Inv_playerXp      = il2cpp::FindField(cPlayerInv, "playerXp");
        f_Inv_playerHealth  = il2cpp::FindField(cPlayerInv, "playerHealth");
    }
    if (cPlayerXp) {
        f_PlayerXp_xp    = il2cpp::FindField(cPlayerXp, "xp");
        f_PlayerXp_level = il2cpp::FindField(cPlayerXp, "level");
    }
    if (cPlayerHp) {
        f_PlayerHealth_hp        = il2cpp::FindField(cPlayerHp, "hp");
        f_PlayerHealth_maxHp     = il2cpp::FindField(cPlayerHp, "maxHp");
        f_PlayerHealth_shield    = il2cpp::FindField(cPlayerHp, "shield");
        f_PlayerHealth_maxShield = il2cpp::FindField(cPlayerHp, "maxShield");
    }
    if (cMapGen) {
        f_MapGen_mapSeed = il2cpp::FindField(cMapGen, "mapSeed");
    }
    if (cMinimapCam) {
        f_MinimapCam_playerIcon  = il2cpp::FindField(cMinimapCam, "playerIcon");
        f_MinimapCam_bossSpawner = il2cpp::FindField(cMinimapCam, "bossSpawner");
        m_MinimapCam_AddArrow    = il2cpp::FindMethod(cMinimapCam, "AddArrow", 2);
        m_MinimapCam_RemoveArrow = il2cpp::FindMethod(cMinimapCam, "RemoveArrow", 1);
    }
    if (cFullMap) {
        f_FullMap_mapCamera      = il2cpp::FindField(cFullMap, "mapCamera");
        f_FullMap_mapsOpen       = il2cpp::FindField(cFullMap, "mapsOpen");
        m_FullMap_QueueRevealFog = il2cpp::FindMethod(cFullMap, "QueueRevealFog", 1);
    }
    if (cMainMenu) {
        f_MainMenu_btnQuests  = il2cpp::FindField(cMainMenu, "btnQuests");
        f_MainMenu_btnShop    = il2cpp::FindField(cMainMenu, "btnShop");
        f_MainMenu_btnPlay    = il2cpp::FindField(cMainMenu, "btnPlay");
        f_MainMenu_menuCamera = il2cpp::FindField(cMainMenu, "menuCamera");
    }
    if (cMenuCam) {
        f_MenuCamera_camera = il2cpp::FindField(cMenuCam, "camera");
    }
    if (cPauseUi) {
        f_PauseUi_main = il2cpp::FindField(cPauseUi, "main");
    }
    if (cCharMenu) {
        f_CharMenu_b_hats            = il2cpp::FindField(cCharMenu, "b_hats");
        f_CharMenu_b_back            = il2cpp::FindField(cCharMenu, "b_back");
        f_CharMenu_b_confirm         = il2cpp::FindField(cCharMenu, "b_confirm");
        f_CharMenu_selectedCharacter = il2cpp::FindField(cCharMenu, "selectedCharacter");
    }
    if (cCharDisplay) {
        f_CharDisplay_playerRenderer = il2cpp::FindField(cCharDisplay, "playerRenderer");
    }
    if (cCharData) {
        f_CharData_eCharacter = il2cpp::FindField(cCharData, "eCharacter");
    }
    if (cMyBtnChar) {
        f_MyBtnChar_characterData = il2cpp::FindField(cMyBtnChar, "characterData");
    }
    if (cDataMgr) {
        f_DataManager_Instance     = il2cpp::FindField(cDataMgr, "Instance");
        m_DataMgr_GetCharacterData = il2cpp::FindMethod(cDataMgr, "GetCharacterData", 1);
    }
    if (c_PlayerRenderer) {
        m_PlayerRenderer_SetChar = il2cpp::FindMethod(c_PlayerRenderer, "SetCharacter", 3);
    }

    int installed = 0;

    // 1. Native UI Button click interceptor
    if (c_UnityButton) {
        installed += HookMethod(il2cpp::FindNonGenericMethod(c_UnityButton, "Press", 0),
                                reinterpret_cast<void*>(&Hook_Button_Press),
                                orig_Button_Press, "UnityEngine.UI.Button::Press") ? 1 : 0;
    }

    // 2. Gameplay hooks
    installed += HookMethod(il2cpp::FindMethod(cMyPlayer, "Update", 0),
                            reinterpret_cast<void*>(&Hook_MyPlayer_Update),
                            orig_MyPlayer_Update, "MyPlayer::Update") ? 1 : 0;
    installed += HookMethod(il2cpp::FindMethod(cMyPlayer, "OnDestroy", 0),
                            reinterpret_cast<void*>(&Hook_MyPlayer_OnDestroy),
                            orig_MyPlayer_OnDestroy, "MyPlayer::OnDestroy") ? 1 : 0;

    if (cMapGen) {
        installed += HookMethod(il2cpp::FindMethod(cMapGen, "GenerateMap", 0),
                                reinterpret_cast<void*>(&Hook_MapGen_GenerateMap),
                                orig_MapGen_GenerateMap, "MapGenerationController::GenerateMap") ? 1 : 0;
    }
    if (cPlayerInv) {
        m_Inv_AddXp = il2cpp::FindMethod(cPlayerInv, "AddXp", 1);
        if (m_Inv_AddXp) {
            const il2cpp::Il2CppType* p0 = api.method_get_param(m_Inv_AddXp, 0);
            int pType = p0 ? api.type_get_type(p0) : il2cpp::IL2CPP_TYPE_I4;
            g_addXpIsFloat = (pType == il2cpp::IL2CPP_TYPE_R4);
            if (g_addXpIsFloat) {
                installed += HookMethod(m_Inv_AddXp, reinterpret_cast<void*>(&Hook_Inv_AddXpFloat),
                                        orig_Inv_AddXpFloat, "PlayerInventory::AddXp(float)") ? 1 : 0;
            } else {
                installed += HookMethod(m_Inv_AddXp, reinterpret_cast<void*>(&Hook_Inv_AddXpInt),
                                        orig_Inv_AddXpInt, "PlayerInventory::AddXp(int)") ? 1 : 0;
            }
        }
    }
    if (cItemInv) {
        m_ItemInv_AddItem1 = il2cpp::FindMethod(cItemInv, "AddItem", 1);
        m_ItemInv_AddItem2 = il2cpp::FindMethod(cItemInv, "AddItem", 2);
        installed += HookMethod(m_ItemInv_AddItem1, reinterpret_cast<void*>(&Hook_ItemInv_AddItem1),
                                orig_ItemInv_AddItem1, "ItemInventory::AddItem(EItem)") ? 1 : 0;
        installed += HookMethod(m_ItemInv_AddItem2, reinterpret_cast<void*>(&Hook_ItemInv_AddItem2),
                                orig_ItemInv_AddItem2, "ItemInventory::AddItem(EItem,int)") ? 1 : 0;
    }
    if (cEnemy) {
        installed += HookMethod(il2cpp::FindMethod(cEnemy, "EnemyDied", 0),
                                reinterpret_cast<void*>(&Hook_Enemy_EnemyDied0),
                                orig_Enemy_EnemyDied0, "Enemy::EnemyDied()") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cEnemy, "EnemyDied", 1),
                                reinterpret_cast<void*>(&Hook_Enemy_EnemyDied1),
                                orig_Enemy_EnemyDied1, "Enemy::EnemyDied(DamageContainer)") ? 1 : 0;
    }
    if (cGameMgr) {
        installed += HookMethod(il2cpp::FindMethod(cGameMgr, "OnStageBossDied", 0),
                                reinterpret_cast<void*>(&Hook_GameMgr_OnStageBossDied),
                                orig_GameMgr_OnStageBossDied, "GameManager::OnStageBossDied") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cGameMgr, "StartPlaying", 0),
                                reinterpret_cast<void*>(&Hook_GameMgr_StartPlaying),
                                orig_GameMgr_StartPlaying, "GameManager::StartPlaying") ? 1 : 0;
    }
    if (cPlayerHp) {
        installed += HookMethod(il2cpp::FindMethod(cPlayerHp, "PlayerDied", 0),
                                reinterpret_cast<void*>(&Hook_PlayerHealth_Died),
                                orig_PlayerHealth_Died, "PlayerHealth::PlayerDied") ? 1 : 0;
    }

    // 3. Native Main Menu, Pause Menu, Character Lobby & FullMap integration hooks
    if (cMainMenu) {
        installed += HookMethod(il2cpp::FindMethod(cMainMenu, "Start", 0),
                                reinterpret_cast<void*>(&Hook_MainMenu_Start),
                                orig_MainMenu_Start, "MainMenu::Start") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cMainMenu, "OnDestroy", 0),
                                reinterpret_cast<void*>(&Hook_MainMenu_OnDestroy),
                                orig_MainMenu_OnDestroy, "MainMenu::OnDestroy") ? 1 : 0;
    }
    if (cMenuCam) {
        installed += HookMethod(il2cpp::FindMethod(cMenuCam, "Update", 0),
                                reinterpret_cast<void*>(&Hook_MenuCamera_Update),
                                orig_MenuCamera_Update, "MenuCamera::Update") ? 1 : 0;
    }
    if (cPauseUi) {
        installed += HookMethod(il2cpp::FindMethod(cPauseUi, "OnEnable", 0),
                                reinterpret_cast<void*>(&Hook_PauseUi_OnEnable),
                                orig_PauseUi_OnEnable, "PauseUi::OnEnable") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cPauseUi, "Update", 0),
                                reinterpret_cast<void*>(&Hook_PauseUi_Update),
                                orig_PauseUi_Update, "PauseUi::Update") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cPauseUi, "Pause", 0),
                                reinterpret_cast<void*>(&Hook_PauseUi_Pause),
                                orig_PauseUi_Pause, "PauseUi::Pause") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cPauseUi, "Resume", 0),
                                reinterpret_cast<void*>(&Hook_PauseUi_Resume),
                                orig_PauseUi_Resume, "PauseUi::Resume") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cPauseUi, "GoToMap", 0),
                                reinterpret_cast<void*>(&Hook_PauseUi_GoToMap),
                                orig_PauseUi_GoToMap, "PauseUi::GoToMap") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cPauseUi, "OnDisable", 0),
                                reinterpret_cast<void*>(&Hook_PauseUi_OnDisable),
                                orig_PauseUi_OnDisable, "PauseUi::OnDisable") ? 1 : 0;
    }
    if (cCharMenu) {
        installed += HookMethod(il2cpp::FindMethod(cCharMenu, "OnEnable", 0),
                                reinterpret_cast<void*>(&Hook_CharMenu_OnEnable),
                                orig_CharMenu_OnEnable, "CharacterMenu::OnEnable") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cCharMenu, "OnDisable", 0),
                                reinterpret_cast<void*>(&Hook_CharMenu_OnDisable),
                                orig_CharMenu_OnDisable, "CharacterMenu::OnDisable") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cCharMenu, "Update", 0),
                                reinterpret_cast<void*>(&Hook_CharMenu_Update),
                                orig_CharMenu_Update, "CharacterMenu::Update") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cCharMenu, "OnSelectCharacter", 1),
                                reinterpret_cast<void*>(&Hook_CharMenu_OnSelectChar),
                                orig_CharMenu_OnSelectChar, "CharacterMenu::OnSelectCharacter") ? 1 : 0;
    }
    if (cCharDisplay) {
        installed += HookMethod(il2cpp::FindMethod(cCharDisplay, "Start", 0),
                                reinterpret_cast<void*>(&Hook_CharDisplay_Start),
                                orig_CharDisplay_Start, "CharacterDisplay::Start") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cCharDisplay, "OnDestroy", 0),
                                reinterpret_cast<void*>(&Hook_CharDisplay_OnDestroy),
                                orig_CharDisplay_OnDestroy, "CharacterDisplay::OnDestroy") ? 1 : 0;
    }
    if (cFullMap) {
        installed += HookMethod(il2cpp::FindMethod(cFullMap, "Update", 0),
                                reinterpret_cast<void*>(&Hook_FullMap_Update),
                                orig_FullMap_Update, "FullMap::Update") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cFullMap, "OnDestroy", 0),
                                reinterpret_cast<void*>(&Hook_FullMap_OnDestroy),
                                orig_FullMap_OnDestroy, "FullMap::OnDestroy") ? 1 : 0;
    }

    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.il2cppReady = true;
        st.hooksInstalled = (installed > 0);
        char buf[128];
        std::snprintf(buf, sizeof(buf), "Native Megabonk Integration Active (%d hooks)", installed);
        st.hookSummary = buf;
    }

    log::Info("Native Megabonk IL2CPP hook installation complete (%d hooks active)", installed);
    return installed > 0;
}

void RemoveGameHooks() {
    MH_DisableHook(MH_ALL_HOOKS);
}

} // namespace mbcoop::hooks
