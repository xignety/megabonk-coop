#include "game/megabonk_hooks.h"
#include "core/config.h"
#include "core/coop_state.h"
#include "core/logger.h"
#include "game/coop_challenges.h"
#include "game/il2cpp_api.h"
#include "game/megabonk_enums.h"
#include "net/net_manager.h"

#include <MinHook.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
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

// --- Resolved Megabonk fields (exact names from global-metadata.dat) ---
Il2CppFieldInfo* f_MyPlayer_inventory          = nullptr;
Il2CppFieldInfo* f_MyPlayer_character          = nullptr;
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
Il2CppFieldInfo* f_MinimapCam_bossSpawner      = nullptr;

// --- Resolved Methods for invoking from main thread ---
const MethodInfo* m_Inv_AddXp                  = nullptr;
bool g_addXpIsFloat                            = false;
const MethodInfo* m_ItemInv_AddItem1           = nullptr;
const MethodInfo* m_ItemInv_AddItem2           = nullptr;
const MethodInfo* m_MinimapCam_AddArrow        = nullptr;
const MethodInfo* m_MinimapCam_RemoveArrow     = nullptr;

// --- Original trampolines ---
using FnVoidSelf          = void (*)(Il2CppObject*, const MethodInfo*);
using FnAddXpInt          = void (*)(Il2CppObject*, int32_t, const MethodInfo*);
using FnAddXpFloat        = void (*)(Il2CppObject*, float, const MethodInfo*);
using FnAddItem1          = void (*)(Il2CppObject*, int32_t, const MethodInfo*);
using FnAddItem2          = void (*)(Il2CppObject*, int32_t, int32_t, const MethodInfo*);
using FnEnemyDied1        = void (*)(Il2CppObject*, Il2CppObject*, const MethodInfo*);

FnVoidSelf   orig_MyPlayer_Update        = nullptr;
FnVoidSelf   orig_MyPlayer_OnDestroy     = nullptr;
FnVoidSelf   orig_MapGen_GenerateMap     = nullptr;
FnAddXpInt   orig_Inv_AddXpInt           = nullptr;
FnAddXpFloat orig_Inv_AddXpFloat         = nullptr;
FnAddItem1   orig_ItemInv_AddItem1       = nullptr;
FnAddItem2   orig_ItemInv_AddItem2       = nullptr;
FnVoidSelf   orig_Enemy_EnemyDied0       = nullptr;
FnEnemyDied1 orig_Enemy_EnemyDied1       = nullptr;
FnVoidSelf   orig_GameMgr_OnStageBossDied= nullptr;
FnVoidSelf   orig_GameMgr_StartPlaying   = nullptr;
FnVoidSelf   orig_PlayerHealth_Died      = nullptr;
FnVoidSelf   orig_MainMenu_Start         = nullptr;
FnVoidSelf   orig_MainMenu_OnDestroy     = nullptr;
FnVoidSelf   orig_PauseUi_Pause          = nullptr;
FnVoidSelf   orig_PauseUi_Resume         = nullptr;
FnVoidSelf   orig_PauseUi_GoToMap        = nullptr;
FnVoidSelf   orig_PauseUi_OnDisable      = nullptr;

// Anti-recursion guards (main thread only)
thread_local bool g_applyingRemoteXp   = false;
thread_local bool g_applyingRemoteItem = false;
thread_local int  g_itemHookDepth      = 0;
thread_local int  g_enemyDiedDepth     = 0;

// Active 3D teammate markers + native minimap arrows (managed strictly on Unity main thread)
std::array<Il2CppObject*, kMaxPlayers> g_remoteMarkers{};
std::array<Il2CppObject*, kMaxPlayers> g_remoteArrowTransforms{};
Il2CppObject* g_cachedMinimapCam = nullptr;

double g_lastUpdateTick = 0.0;
double g_lastStateSend  = 0.0;

il2cpp::UnityColor SlotColor(uint8_t slot) {
    static constexpr il2cpp::UnityColor kColors[kMaxPlayers] = {
        {0.25f, 0.85f, 1.00f, 1.0f}, // Slot 0 (Cyan)
        {0.35f, 1.00f, 0.45f, 1.0f}, // Slot 1 (Emerald)
        {1.00f, 0.78f, 0.20f, 1.0f}, // Slot 2 (Gold)
        {1.00f, 0.40f, 0.85f, 1.0f}  // Slot 3 (Magenta)
    };
    return kColors[slot % kMaxPlayers];
}

void CleanupRemoteMarkersOnMainThread() {
    using FnRemoveArrow = void (*)(Il2CppObject*, Il2CppObject*, const MethodInfo*);
    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        if (g_remoteArrowTransforms[i] && g_cachedMinimapCam &&
            m_MinimapCam_RemoveArrow && m_MinimapCam_RemoveArrow->methodPointer) {
            auto rem = reinterpret_cast<FnRemoveArrow>(m_MinimapCam_RemoveArrow->methodPointer);
            rem(g_cachedMinimapCam, g_remoteArrowTransforms[i], m_MinimapCam_RemoveArrow);
        }
        g_remoteArrowTransforms[i] = nullptr;

        if (g_remoteMarkers[i]) {
            il2cpp::DestroyUnityObject(g_remoteMarkers[i]);
            g_remoteMarkers[i] = nullptr;
        }
    }
    g_cachedMinimapCam = nullptr;
}

void SyncRemoteMarkersOnMainThread(Il2CppObject* myPlayer) {
    void* minimapObj = nullptr;
    if (f_MyPlayer_minimapCamScript) {
        il2cpp::ReadPtrField(myPlayer, f_MyPlayer_minimapCamScript, &minimapObj);
    }
    auto* minimapCam = static_cast<Il2CppObject*>(minimapObj);
    g_cachedMinimapCam = minimapCam;

    // Also inspect bossSpawner position for the friend map if available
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
                st.ExpandMapBoundsLocked(bPos);
            }
        }
    }

    bool show3D = ModConfig::Get().show3DMarkers;

    // Snapshot remote player states quickly
    std::array<bool, kMaxPlayers> wantActive{};
    std::array<Vec3, kMaxPlayers> positions{};
    std::array<float, kMaxPlayers> yaws{};
    std::array<std::string, kMaxPlayers> names{};
    uint8_t localSlot = 0;
    bool online = false;

    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        localSlot = st.localSlot;
        online = (st.mode != SessionMode::Offline);
        for (uint8_t i = 0; i < kMaxPlayers; ++i) {
            if (online && i != localSlot && st.players[i].active && st.players[i].inRun && !st.players[i].isDead) {
                wantActive[i] = true;
                positions[i] = st.players[i].position;
                yaws[i] = st.players[i].yawDegrees;
                names[i] = st.players[i].name;
            }
        }
    }

    using FnAddArrow = void (*)(Il2CppObject*, Il2CppObject*, il2cpp::UnityColor, const MethodInfo*);
    using FnRemoveArrow = void (*)(Il2CppObject*, Il2CppObject*, const MethodInfo*);

    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        if (wantActive[i] && show3D) {
            if (!g_remoteMarkers[i]) {
                std::string markerName = "MBCoop_Friend_" + names[i];
                g_remoteMarkers[i] = il2cpp::CreateRemoteMarkerObject(markerName.c_str(), positions[i]);
                if (g_remoteMarkers[i] && minimapCam && m_MinimapCam_AddArrow && m_MinimapCam_AddArrow->methodPointer) {
                    Il2CppObject* tf = il2cpp::GetGameObjectTransform(g_remoteMarkers[i]);
                    if (tf) {
                        auto addArrow = reinterpret_cast<FnAddArrow>(m_MinimapCam_AddArrow->methodPointer);
                        addArrow(minimapCam, tf, SlotColor(i), m_MinimapCam_AddArrow);
                        g_remoteArrowTransforms[i] = tf;
                    }
                }
            } else {
                il2cpp::SetObjectWorldPosition(g_remoteMarkers[i], positions[i], yaws[i]);
            }
        } else if (g_remoteMarkers[i]) {
            if (g_remoteArrowTransforms[i] && minimapCam &&
                m_MinimapCam_RemoveArrow && m_MinimapCam_RemoveArrow->methodPointer) {
                auto remArrow = reinterpret_cast<FnRemoveArrow>(m_MinimapCam_RemoveArrow->methodPointer);
                remArrow(minimapCam, g_remoteArrowTransforms[i], m_MinimapCam_RemoveArrow);
            }
            g_remoteArrowTransforms[i] = nullptr;
            il2cpp::DestroyUnityObject(g_remoteMarkers[i]);
            g_remoteMarkers[i] = nullptr;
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
// DETOUR HOOKS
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

    // 1. Read live local player state from Unity & Megabonk classes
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
        st.ExpandMapBoundsLocked(pos);
    }

    // 2. Apply queued remote Shared XP & Shared Items safely on Unity's main thread
    DrainPendingRemoteGrantsOnMainThread(static_cast<Il2CppObject*>(invPtr),
                                         static_cast<Il2CppObject*>(itemInvPtr));

    // 3. Update 3D teammate markers & native minimap arrows
    SyncRemoteMarkersOnMainThread(self);

    // 4. Advance Co-op Challenges & broadcast state at 20 Hz
    challenges::Tick(dt, now);
    if (now - g_lastStateSend >= 0.05) {
        g_lastStateSend = now;
        net::NetManager::Get().BroadcastLocalPlayerState();
    }
}

void Hook_MyPlayer_OnDestroy(Il2CppObject* self, const MethodInfo* method) {
    CleanupRemoteMarkersOnMainThread();
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.players[st.localSlot].inRun = false;
        st.hasBossPosition = false;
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
    if (orig_Inv_AddXpInt) {
        orig_Inv_AddXpInt(self, amount, method);
    }
    BroadcastSharedXpIfEnabled(amount);
}

void Hook_Inv_AddXpFloat(Il2CppObject* self, float amount, const MethodInfo* method) {
    if (orig_Inv_AddXpFloat) {
        orig_Inv_AddXpFloat(self, amount, method);
    }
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
    if (orig_ItemInv_AddItem1) {
        orig_ItemInv_AddItem1(self, eItem, method);
    }
    if (g_itemHookDepth == 1) {
        BroadcastSharedItemIfEnabled(eItem, 1);
    }
    --g_itemHookDepth;
}

void Hook_ItemInv_AddItem2(Il2CppObject* self, int32_t eItem, int32_t count, const MethodInfo* method) {
    ++g_itemHookDepth;
    if (orig_ItemInv_AddItem2) {
        orig_ItemInv_AddItem2(self, eItem, count, method);
    }
    if (g_itemHookDepth == 1) {
        BroadcastSharedItemIfEnabled(eItem, count);
    }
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
    if (orig_Enemy_EnemyDied0) {
        orig_Enemy_EnemyDied0(self, method);
    }
    if (g_enemyDiedDepth == 1) {
        NotifyLocalEnemyKill();
    }
    --g_enemyDiedDepth;
}

void Hook_Enemy_EnemyDied1(Il2CppObject* self, Il2CppObject* dc, const MethodInfo* method) {
    ++g_enemyDiedDepth;
    if (orig_Enemy_EnemyDied1) {
        orig_Enemy_EnemyDied1(self, dc, method);
    }
    if (g_enemyDiedDepth == 1) {
        NotifyLocalEnemyKill();
    }
    --g_enemyDiedDepth;
}

void Hook_GameMgr_OnStageBossDied(Il2CppObject* self, const MethodInfo* method) {
    if (orig_GameMgr_OnStageBossDied) {
        orig_GameMgr_OnStageBossDied(self, method);
    }
    net::NetManager::Get().SendChallengeEvent(net::ChallengeEventKind::BossKilled);
}

void Hook_GameMgr_StartPlaying(Il2CppObject* self, const MethodInfo* method) {
    if (orig_GameMgr_StartPlaying) {
        orig_GameMgr_StartPlaying(self, method);
    }
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.inMainMenu = false;
        st.isGamePaused = false;
        st.pauseMapActive = false;
    }
    challenges::ResetForNewRun();
    net::NetManager::Get().SendChallengeEvent(net::ChallengeEventKind::RunStarted);
}

void Hook_PlayerHealth_Died(Il2CppObject* self, const MethodInfo* method) {
    if (orig_PlayerHealth_Died) {
        orig_PlayerHealth_Died(self, method);
    }
    net::NetManager::Get().SendChallengeEvent(net::ChallengeEventKind::PlayerDied);
}

void Hook_MainMenu_Start(Il2CppObject* self, const MethodInfo* method) {
    if (orig_MainMenu_Start) {
        orig_MainMenu_Start(self, method);
    }
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.inMainMenu = true;
    st.isGamePaused = false;
    st.pauseMapActive = false;
}

void Hook_MainMenu_OnDestroy(Il2CppObject* self, const MethodInfo* method) {
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.inMainMenu = false;
    }
    if (orig_MainMenu_OnDestroy) {
        orig_MainMenu_OnDestroy(self, method);
    }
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
    if (!il2cpp::Initialize()) {
        return false;
    }

    // Register this native thread with Unity's Boehm GC before calling any IL2CPP
    // metadata/class APIs, and detach cleanly before returning so GC never aborts.
    ScopedIl2CppThread gcGuard;
    if (!gcGuard.thread) {
        log::Warn("il2cpp_thread_attach returned null; waiting for IL2CPP runtime to finish booting...");
        return false;
    }

    auto& api = il2cpp::GetApi();
    const char* asmName = "Assembly-CSharp.dll";

    Il2CppClass* cMyPlayer   = il2cpp::FindClass(asmName, "Assets.Scripts.Actors.Player", "MyPlayer");
    Il2CppClass* cPlayerInv  = il2cpp::FindClass(asmName, "", "PlayerInventory");
    Il2CppClass* cItemInv    = il2cpp::FindClass(asmName, "Assets.Scripts.Inventory__Items__Pickups.Items", "ItemInventory");
    Il2CppClass* cPlayerXp   = il2cpp::FindClass(asmName, "Inventory__Items__Pickups.Xp_and_Levels", "PlayerXp");
    Il2CppClass* cPlayerHp   = il2cpp::FindClass(asmName, "Assets.Scripts.Inventory__Items__Pickups", "PlayerHealth");
    Il2CppClass* cMapGen     = il2cpp::FindClass(asmName, "", "MapGenerationController");
    Il2CppClass* cGameMgr    = il2cpp::FindClass(asmName, "", "GameManager");
    Il2CppClass* cEnemy      = il2cpp::FindClass(asmName, "Assets.Scripts.Actors.Enemies", "Enemy");
    Il2CppClass* cMinimapCam = il2cpp::FindClass(asmName, "Assets.Scripts.Camera", "MinimapCamera");
    Il2CppClass* cMainMenu   = il2cpp::FindClass(asmName, "", "MainMenu");
    Il2CppClass* cPauseUi    = il2cpp::FindClass(asmName, "", "PauseUi");

    if (!cMyPlayer) {
        log::Warn("Assembly-CSharp classes not loaded yet; waiting...");
        return false;
    }

    // Resolve fields
    f_MyPlayer_inventory        = il2cpp::FindField(cMyPlayer, "inventory");
    f_MyPlayer_character        = il2cpp::FindField(cMyPlayer, "character");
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
        f_MinimapCam_bossSpawner = il2cpp::FindField(cMinimapCam, "bossSpawner");
        m_MinimapCam_AddArrow    = il2cpp::FindMethod(cMinimapCam, "AddArrow", 2);
        m_MinimapCam_RemoveArrow = il2cpp::FindMethod(cMinimapCam, "RemoveArrow", 1);
    }

    int installed = 0;

    // 1. MyPlayer::Update & OnDestroy
    installed += HookMethod(il2cpp::FindMethod(cMyPlayer, "Update", 0),
                            reinterpret_cast<void*>(&Hook_MyPlayer_Update),
                            orig_MyPlayer_Update, "MyPlayer::Update") ? 1 : 0;
    installed += HookMethod(il2cpp::FindMethod(cMyPlayer, "OnDestroy", 0),
                            reinterpret_cast<void*>(&Hook_MyPlayer_OnDestroy),
                            orig_MyPlayer_OnDestroy, "MyPlayer::OnDestroy") ? 1 : 0;

    // 2. MapGenerationController::GenerateMap (shared seed sync)
    if (cMapGen) {
        installed += HookMethod(il2cpp::FindMethod(cMapGen, "GenerateMap", 0),
                                reinterpret_cast<void*>(&Hook_MapGen_GenerateMap),
                                orig_MapGen_GenerateMap, "MapGenerationController::GenerateMap") ? 1 : 0;
    }

    // 3. PlayerInventory::AddXp (runtime-detect int vs float parameter ABI!)
    if (cPlayerInv) {
        m_Inv_AddXp = il2cpp::FindMethod(cPlayerInv, "AddXp", 1);
        if (m_Inv_AddXp) {
            const il2cpp::Il2CppType* p0 = api.method_get_param(m_Inv_AddXp, 0);
            int pType = p0 ? api.type_get_type(p0) : il2cpp::IL2CPP_TYPE_I4;
            g_addXpIsFloat = (pType == il2cpp::IL2CPP_TYPE_R4);
            log::Info("PlayerInventory::AddXp parameter type detected as %s",
                      g_addXpIsFloat ? "float" : "int32");
            if (g_addXpIsFloat) {
                installed += HookMethod(m_Inv_AddXp, reinterpret_cast<void*>(&Hook_Inv_AddXpFloat),
                                        orig_Inv_AddXpFloat, "PlayerInventory::AddXp(float)") ? 1 : 0;
            } else {
                installed += HookMethod(m_Inv_AddXp, reinterpret_cast<void*>(&Hook_Inv_AddXpInt),
                                        orig_Inv_AddXpInt, "PlayerInventory::AddXp(int)") ? 1 : 0;
            }
        }
    }

    // 4. ItemInventory::AddItem (both 1-arg and 2-arg overloads)
    if (cItemInv) {
        m_ItemInv_AddItem1 = il2cpp::FindMethod(cItemInv, "AddItem", 1);
        m_ItemInv_AddItem2 = il2cpp::FindMethod(cItemInv, "AddItem", 2);
        installed += HookMethod(m_ItemInv_AddItem1, reinterpret_cast<void*>(&Hook_ItemInv_AddItem1),
                                orig_ItemInv_AddItem1, "ItemInventory::AddItem(EItem)") ? 1 : 0;
        installed += HookMethod(m_ItemInv_AddItem2, reinterpret_cast<void*>(&Hook_ItemInv_AddItem2),
                                orig_ItemInv_AddItem2, "ItemInventory::AddItem(EItem,int)") ? 1 : 0;
    }

    // 5. Enemy::EnemyDied + GameManager::OnStageBossDied + GameManager::StartPlaying + PlayerHealth::PlayerDied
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

    // 6. MainMenu & PauseUi lifecycle hooks (drives integrated on-screen Co-op UI seamlessly)
    if (cMainMenu) {
        installed += HookMethod(il2cpp::FindMethod(cMainMenu, "Start", 0),
                                reinterpret_cast<void*>(&Hook_MainMenu_Start),
                                orig_MainMenu_Start, "MainMenu::Start") ? 1 : 0;
        installed += HookMethod(il2cpp::FindMethod(cMainMenu, "OnDestroy", 0),
                                reinterpret_cast<void*>(&Hook_MainMenu_OnDestroy),
                                orig_MainMenu_OnDestroy, "MainMenu::OnDestroy") ? 1 : 0;
    }
    if (cPauseUi) {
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

    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.il2cppReady = true;
        st.hooksInstalled = (installed > 0);
        char buf[128];
        std::snprintf(buf, sizeof(buf), "IL2CPP Ready (%d game hooks active)", installed);
        st.hookSummary = buf;
    }

    log::Info("Megabonk IL2CPP hook installation complete (%d hooks active)", installed);
    return installed > 0;
}

void RemoveGameHooks() {
    MH_DisableHook(MH_ALL_HOOKS);
}

} // namespace mbcoop::hooks
