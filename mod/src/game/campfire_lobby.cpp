#include "game/campfire_lobby.h"
#include "core/config.h"
#include "core/coop_state.h"
#include "core/logger.h"
#include "net/net_manager.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace mbcoop::lobby3d {

namespace {

static constexpr float kPi = 3.14159265359f;

using il2cpp::Il2CppObject;
using il2cpp::MethodInfo;
using il2cpp::UnityColor;

double NowSeconds() {
    using clock = std::chrono::steady_clock;
    static const auto start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}

Il2CppObject* AsGameObject(Il2CppObject* obj) {
    if (!obj) return nullptr;
    auto& api = il2cpp::GetApi();
    auto* klass = api.object_get_class(obj);
    const char* cname = klass ? api.class_get_name(klass) : nullptr;
    if (cname && std::strcmp(cname, "GameObject") == 0) return obj;
    return il2cpp::GetComponentGameObject(obj);
}

struct EmberProp {
    Il2CppObject* go = nullptr;
    float phase = 0.0f;
    float radius = 0.25f;
    float speed = 0.9f;
    float angle = 0.0f;
};

struct FlameProp {
    Il2CppObject* go = nullptr;
    Vec3 basePos{};
    Vec3 baseScale{};
    float phase = 0.0f;
    float speed = 6.0f;
};

struct CampfireSceneState {
    bool active = false;

    // Saved original scene values so leaving restores Megabonk's Main Menu cleanly
    Il2CppObject* sunLightComp = nullptr;
    UnityColor origSunColor{1.0f, 0.96f, 0.88f, 1.0f};
    float origSunIntensity = 1.0f;
    bool savedSun = false;

    Il2CppObject* baseRenderer = nullptr;
    Vec3 origBasePos{};
    float origBaseYaw = 180.0f;
    bool savedBasePos = false;

    // Stage coordinate basis
    Vec3 stageCenter{};
    Vec3 campfireCenter{};
    Vec3 forward{0.0f, 0.0f, 1.0f};
    Vec3 right{1.0f, 0.0f, 0.0f};
    float stageYaw = 180.0f;

    // Spawned 3D props & lights
    std::vector<Il2CppObject*> staticProps;
    std::vector<FlameProp> flames;
    std::vector<EmberProp> embers;
    Il2CppObject* fireLightComp = nullptr;

    // 4 Standing Character Slots
    std::array<Il2CppObject*, kMaxPlayers> slotClones{};
    std::array<int32_t, kMaxPlayers> slotAppliedChar{-1, -1, -1, -1};
    double lastLobbyBroadcast = 0.0;
};

CampfireSceneState g_scene;

Il2CppObject* GetCharacterData(const LobbyRuntimeRefs& refs, int32_t eCharacter) {
    if (!refs.fDataManagerInstance || !refs.mDataMgrGetCharacterData ||
        !refs.mDataMgrGetCharacterData->methodPointer) {
        return nullptr;
    }
    void* dmPtr = nullptr;
    if (!il2cpp::ReadStaticPtrField(refs.fDataManagerInstance, &dmPtr) || !dmPtr) return nullptr;
    using FnGetCD = Il2CppObject* (*)(Il2CppObject*, int32_t, const MethodInfo*);
    return reinterpret_cast<FnGetCD>(refs.mDataMgrGetCharacterData->methodPointer)(
        static_cast<Il2CppObject*>(dmPtr), eCharacter, refs.mDataMgrGetCharacterData);
}

void ApplyCharacter(const LobbyRuntimeRefs& refs, Il2CppObject* rendererComp, int32_t eCharacter) {
    if (!rendererComp || !refs.mPlayerRendererSetChar || !refs.mPlayerRendererSetChar->methodPointer) return;
    Il2CppObject* cd = GetCharacterData(refs, eCharacter);
    if (!cd) return;
    using FnSetChar = void (*)(Il2CppObject*, Il2CppObject*, Il2CppObject*, Vec3, const MethodInfo*);
    reinterpret_cast<FnSetChar>(refs.mPlayerRendererSetChar->methodPointer)(
        rendererComp, cd, nullptr, Vec3{0.0f, 0.0f, 1.0f}, refs.mPlayerRendererSetChar);
}

void BuildCampfireProps() {
    const Vec3 c = g_scene.campfireCenter;
    const Vec3 fwd = g_scene.forward;
    const Vec3 rgt = g_scene.right;

    // 1. Stone ring around the campfire pit (10 stylized low-poly boulders)
    const UnityColor rockDark{0.20f, 0.21f, 0.26f, 1.0f};
    const UnityColor rockMid{0.27f, 0.28f, 0.34f, 1.0f};
    for (int i = 0; i < 10; ++i) {
        float ang = (static_cast<float>(i) / 10.0f) * 2.0f * kPi;
        float rad = 0.56f + 0.06f * std::sin(ang * 3.0f);
        Vec3 pos{
            c.x + rgt.x * (std::cos(ang) * rad) + fwd.x * (std::sin(ang) * rad),
            c.y + 0.08f,
            c.z + rgt.z * (std::cos(ang) * rad) + fwd.z * (std::sin(ang) * rad)
        };
        Vec3 scl{0.25f + 0.05f * (i % 3), 0.14f + 0.03f * ((i + 1) % 2), 0.22f + 0.04f * (i % 2)};
        Vec3 rot{8.0f * (i % 3), ang * (180.0f / kPi), 5.0f * (i % 2)};
        if (auto* rock = il2cpp::CreateColoredPrimitive(0, "MBCoop_CampRock", pos, rot, scl,
                                                        (i % 2 == 0) ? rockDark : rockMid, false)) {
            g_scene.staticProps.push_back(rock);
        }
    }

    // Glowing coal bed in the center of the stone ring
    if (auto* coals = il2cpp::CreateColoredPrimitive(
            0, "MBCoop_CampCoals", Vec3{c.x, c.y + 0.05f, c.z}, Vec3{0, 0, 0},
            Vec3{0.78f, 0.12f, 0.78f}, UnityColor{0.95f, 0.24f, 0.04f, 1.0f}, true)) {
        g_scene.staticProps.push_back(coals);
    }

    // 2. Crossed charred firewood logs (5 angled Cylinder primitives)
    const UnityColor logColor{0.24f, 0.14f, 0.08f, 1.0f};
    for (int i = 0; i < 5; ++i) {
        float ang = (static_cast<float>(i) / 5.0f) * 2.0f * kPi + 0.3f;
        Vec3 pos{
            c.x + rgt.x * (std::cos(ang) * 0.18f) + fwd.x * (std::sin(ang) * 0.18f),
            c.y + 0.16f,
            c.z + rgt.z * (std::cos(ang) * 0.18f) + fwd.z * (std::sin(ang) * 0.18f)
        };
        Vec3 rot{58.0f, ang * (180.0f / kPi), 0.0f};
        Vec3 scl{0.10f, 0.34f, 0.10f};
        if (auto* logObj = il2cpp::CreateColoredPrimitive(2, "MBCoop_CampLog", pos, rot, scl, logColor, false)) {
            g_scene.staticProps.push_back(logObj);
        }
    }

    // 3. Multi-layered stylized glowing low-poly flames (animated every frame)
    struct FlameSpec { float ox, oy, oz, sx, sy, sz; UnityColor col; float phase, speed; };
    static constexpr FlameSpec kFlames[] = {
        { 0.00f, 0.34f,  0.00f, 0.28f, 0.52f, 0.28f, {1.00f, 0.92f, 0.45f, 1.0f}, 0.0f, 7.5f},
        { 0.12f, 0.30f,  0.08f, 0.22f, 0.44f, 0.22f, {1.00f, 0.52f, 0.12f, 1.0f}, 1.4f, 6.2f},
        {-0.13f, 0.28f, -0.06f, 0.24f, 0.46f, 0.24f, {1.00f, 0.35f, 0.08f, 1.0f}, 2.7f, 8.1f},
        { 0.03f, 0.46f, -0.04f, 0.16f, 0.34f, 0.16f, {1.00f, 0.75f, 0.22f, 1.0f}, 4.1f, 9.0f}
    };
    for (const auto& fs : kFlames) {
        Vec3 fp{c.x + fs.ox, c.y + fs.oy, c.z + fs.oz};
        if (auto* fgo = il2cpp::CreateColoredPrimitive(3, "MBCoop_CampFlame", fp, Vec3{20.0f, 45.0f, 15.0f},
                                                       Vec3{fs.sx, fs.sy, fs.sz}, fs.col, true)) {
            g_scene.flames.push_back(FlameProp{fgo, fp, Vec3{fs.sx, fs.sy, fs.sz}, fs.phase, fs.speed});
        }
    }

    // 4. Warm flickering dynamic Unity Point Light centered above the campfire
    if (auto* lightAnchor = il2cpp::CreateColoredPrimitive(
            0, "MBCoop_CampFireLight", Vec3{c.x, c.y + 0.95f, c.z}, Vec3{0, 0, 0},
            Vec3{0.01f, 0.01f, 0.01f}, UnityColor{1.0f, 0.55f, 0.15f, 1.0f}, true)) {
        g_scene.staticProps.push_back(lightAnchor);
        g_scene.fireLightComp = il2cpp::AddPointLightToObject(lightAnchor, UnityColor{1.0f, 0.50f, 0.16f, 1.0f}, 3.1f);
    }

    // 5. Rising floating embers (10 tiny glowing sparks)
    for (int i = 0; i < 10; ++i) {
        EmberProp e;
        e.phase = static_cast<float>(i) * 0.63f;
        e.radius = 0.14f + 0.04f * (i % 4);
        e.speed = 0.65f + 0.12f * (i % 3);
        e.angle = static_cast<float>(i) * 1.15f;
        e.go = il2cpp::CreateColoredPrimitive(3, "MBCoop_CampEmber", Vec3{c.x, c.y + 0.5f, c.z},
                                              Vec3{0, 0, 0}, Vec3{0.045f, 0.045f, 0.045f},
                                              UnityColor{1.0f, 0.72f, 0.25f, 1.0f}, true);
        if (e.go) g_scene.embers.push_back(e);
    }

    // 6. Glowing Twilight Blue Flora clusters flanking left & right (matching reference image!)
    const UnityColor floraBlue{0.34f, 0.78f, 1.00f, 1.0f};
    const UnityColor floraCyan{0.52f, 0.90f, 1.00f, 1.0f};
    const Vec3 sc = g_scene.stageCenter;
    for (int side = -1; side <= 1; side += 2) {
        for (int k = 0; k < 7; ++k) {
            float sx = static_cast<float>(side) * (2.65f + 0.35f * (k % 3) + 0.12f * k);
            float sz = -0.30f + 0.45f * (k - 2);
            float sy = 0.15f + 0.10f * (k % 3);
            Vec3 fp{
                sc.x + rgt.x * sx + fwd.x * sz,
                sc.y + sy,
                sc.z + rgt.z * sx + fwd.z * sz
            };
            Vec3 frot{12.0f * (k % 3), static_cast<float>(k * 47), 18.0f * side};
            Vec3 fscl{0.16f + 0.04f * (k % 2), 0.24f + 0.06f * (k % 3), 0.16f};
            if (auto* fl = il2cpp::CreateColoredPrimitive(3, "MBCoop_TwilightFlora", fp, frot, fscl,
                                                          (k % 2 == 0) ? floraBlue : floraCyan, true)) {
                g_scene.staticProps.push_back(fl);
            }
        }
        // Subtle cool-blue rim point light on each side of the clearing
        Vec3 lp{
            sc.x + rgt.x * (static_cast<float>(side) * 3.1f) + fwd.x * 0.4f,
            sc.y + 1.35f,
            sc.z + rgt.z * (static_cast<float>(side) * 3.1f) + fwd.z * 0.4f
        };
        if (auto* rimAnchor = il2cpp::CreateColoredPrimitive(0, "MBCoop_TwilightRimLight", lp, Vec3{0, 0, 0},
                                                             Vec3{0.01f, 0.01f, 0.01f}, floraBlue, true)) {
            g_scene.staticProps.push_back(rimAnchor);
            il2cpp::AddPointLightToObject(rimAnchor, UnityColor{0.25f, 0.65f, 1.00f, 1.0f}, 1.75f);
        }
    }

    // 7. Four subtle ground pedestal markers under the 4 character slots
    static constexpr float kSlotR[kMaxPlayers] = {-2.05f, -0.68f, 0.68f, 2.05f};
    static constexpr float kSlotF[kMaxPlayers] = {0.42f, -0.06f, -0.06f, 0.42f};
    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        Vec3 pp{
            sc.x + rgt.x * kSlotR[i] + fwd.x * kSlotF[i],
            sc.y + 0.02f,
            sc.z + rgt.z * kSlotR[i] + fwd.z * kSlotF[i]
        };
        if (auto* pad = il2cpp::CreateColoredPrimitive(2, "MBCoop_SlotPad", pp, Vec3{0, 0, 0},
                                                       Vec3{0.78f, 0.03f, 0.78f},
                                                       UnityColor{0.18f, 0.22f, 0.30f, 1.0f}, false)) {
            g_scene.staticProps.push_back(pad);
        }
    }
}

void AnimateCampfireProps(double now) {
    float t = static_cast<float>(now);
    for (const auto& fl : g_scene.flames) {
        if (!fl.go) continue;
        Il2CppObject* tf = il2cpp::GetGameObjectTransform(fl.go);
        if (!tf) continue;
        float bob = 0.05f * std::sin(t * fl.speed + fl.phase);
        float pulseY = 1.0f + 0.24f * std::sin(t * (fl.speed * 1.15f) + fl.phase);
        float pulseXZ = 1.0f + 0.12f * std::cos(t * fl.speed + fl.phase);
        il2cpp::SetTransformWorldPosition(tf, Vec3{fl.basePos.x, fl.basePos.y + bob, fl.basePos.z},
                                          t * 45.0f + fl.phase * 50.0f);
        il2cpp::SetTransformLocalScale(tf, Vec3{fl.baseScale.x * pulseXZ, fl.baseScale.y * pulseY, fl.baseScale.z * pulseXZ});
    }

    for (const auto& em : g_scene.embers) {
        if (!em.go) continue;
        Il2CppObject* tf = il2cpp::GetGameObjectTransform(em.go);
        if (!tf) continue;
        float cycle = std::fmod(t * em.speed + em.phase, 1.8f) / 1.8f; // 0..1 rise cycle
        float ang = em.angle + t * 1.4f;
        Vec3 pos{
            g_scene.campfireCenter.x + std::cos(ang) * (em.radius * (0.6f + cycle)),
            g_scene.campfireCenter.y + 0.35f + cycle * 1.75f,
            g_scene.campfireCenter.z + std::sin(ang) * (em.radius * (0.6f + cycle))
        };
        float shrink = 0.045f * (1.0f - cycle * 0.7f);
        il2cpp::SetTransformWorldPosition(tf, pos, t * 90.0f);
        il2cpp::SetTransformLocalScale(tf, Vec3{shrink, shrink, shrink});
    }

    if (g_scene.fireLightComp) {
        float flicker = 2.95f + 0.35f * std::sin(t * 11.3f) + 0.20f * std::sin(t * 17.7f);
        il2cpp::SetLightColorAndIntensity(g_scene.fireLightComp, UnityColor{1.0f, 0.49f, 0.15f, 1.0f}, flicker);
    }
}

void EnterCampfireLobby(const LobbyRuntimeRefs& refs) {
    if (g_scene.active) return;

    // 1. Hide Megabonk's Main Menu buttons panel cleanly
    if (refs.mainMenu && refs.fMainMenuTabMenu) {
        void* tabPtr = nullptr;
        if (il2cpp::ReadPtrField(refs.mainMenu, refs.fMainMenuTabMenu, &tabPtr) && tabPtr) {
            il2cpp::SetGameObjectActive(AsGameObject(static_cast<Il2CppObject*>(tabPtr)), false);
        }
    }

    // 2. Dim MenuVisuals.sunLight to moody twilight ambiance (like reference image)
    if (refs.cMenuVisuals && refs.fMenuVisualsSunLight) {
        Il2CppObject* mv = il2cpp::FindObjectOfTypeByClass(refs.cMenuVisuals);
        if (mv) {
            void* sunPtr = nullptr;
            if (il2cpp::ReadPtrField(mv, refs.fMenuVisualsSunLight, &sunPtr) && sunPtr) {
                g_scene.sunLightComp = static_cast<Il2CppObject*>(sunPtr);
                g_scene.savedSun = il2cpp::GetLightColorAndIntensity(
                    g_scene.sunLightComp, g_scene.origSunColor, g_scene.origSunIntensity);
                il2cpp::SetLightColorAndIntensity(g_scene.sunLightComp, UnityColor{0.18f, 0.28f, 0.56f, 1.0f}, 0.28f);
            }
        }
    }

    // 3. Locate Megabonk's 3D CharacterDisplay.playerRenderer to anchor the clearing on real terrain
    Il2CppObject* baseRenderer = refs.basePlayerRenderer;
    if (!baseRenderer && refs.cCharacterDisplay && refs.fCharDisplayPlayerRenderer) {
        Il2CppObject* cd = refs.charDisplay ? refs.charDisplay : il2cpp::FindObjectOfTypeByClass(refs.cCharacterDisplay);
        if (cd) {
            void* prPtr = nullptr;
            if (il2cpp::ReadPtrField(cd, refs.fCharDisplayPlayerRenderer, &prPtr) && prPtr) {
                baseRenderer = static_cast<Il2CppObject*>(prPtr);
            }
        }
    }
    g_scene.baseRenderer = baseRenderer;

    if (baseRenderer) {
        Il2CppObject* baseGo = AsGameObject(baseRenderer);
        if (baseGo) il2cpp::SetGameObjectActive(baseGo, true);
        Il2CppObject* baseTf = il2cpp::GetComponentTransform(baseRenderer);
        if (baseTf && il2cpp::GetTransformWorldPosition(baseTf, g_scene.origBasePos, g_scene.origBaseYaw)) {
            g_scene.savedBasePos = true;
            g_scene.stageCenter = g_scene.origBasePos;
            g_scene.stageYaw = g_scene.origBaseYaw;
        }
    } else if (refs.menuCamera && refs.fMenuCameraCamera) {
        // Fallback if CharacterDisplay isn't spawned yet: place clearing 6m ahead of MenuCamera
        void* camPtr = nullptr;
        if (il2cpp::ReadPtrField(refs.menuCamera, refs.fMenuCameraCamera, &camPtr) && camPtr) {
            Vec3 cPos{};
            float cYaw = 0.0f;
            if (il2cpp::GetComponentWorldPosition(static_cast<Il2CppObject*>(camPtr), cPos, cYaw)) {
                float rad = cYaw * (kPi / 180.0f);
                g_scene.stageCenter = Vec3{cPos.x + std::sin(rad) * 6.0f, cPos.y - 1.3f, cPos.z + std::cos(rad) * 6.0f};
                g_scene.stageYaw = cYaw + 180.0f;
            }
        }
    }

    float rad = g_scene.stageYaw * (kPi / 180.0f);
    g_scene.forward = Vec3{std::sin(rad), 0.0f, std::cos(rad)};
    g_scene.right   = Vec3{std::cos(rad), 0.0f, -std::sin(rad)};
    g_scene.campfireCenter = Vec3{
        g_scene.stageCenter.x + g_scene.forward.x * 1.95f,
        g_scene.stageCenter.y,
        g_scene.stageCenter.z + g_scene.forward.z * 1.95f
    };

    BuildCampfireProps();
    g_scene.active = true;

    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.in3DCampfireLobby = true;
        st.players[st.localSlot].active = true;
        st.players[st.localSlot].name = ModConfig::Get().playerName;
    }

    log::Info("Entered 3D Megabonk Campfire Lobby @ (%.2f, %.2f, %.2f)",
              g_scene.stageCenter.x, g_scene.stageCenter.y, g_scene.stageCenter.z);
}

void UpdateLobbyCharactersAndCamera(const LobbyRuntimeRefs& refs, double now) {
    // 1. Frame MenuCamera onto the 4-hero campfire semicircle (exact reference image framing)
    Il2CppObject* camObj = nullptr;
    if (refs.menuCamera && refs.fMenuCameraCamera) {
        void* camPtr = nullptr;
        if (il2cpp::ReadPtrField(refs.menuCamera, refs.fMenuCameraCamera, &camPtr) && camPtr) {
            camObj = static_cast<Il2CppObject*>(camPtr);
            Il2CppObject* camTf = il2cpp::GetComponentTransform(camObj);
            if (camTf) {
                Vec3 camPos{
                    g_scene.stageCenter.x + g_scene.forward.x * 5.65f,
                    g_scene.stageCenter.y + 1.55f,
                    g_scene.stageCenter.z + g_scene.forward.z * 5.65f
                };
                Vec3 lookTarget{
                    g_scene.stageCenter.x + g_scene.forward.x * 0.65f,
                    g_scene.stageCenter.y + 0.95f,
                    g_scene.stageCenter.z + g_scene.forward.z * 0.65f
                };
                il2cpp::SetTransformWorldPosition(camTf, camPos, g_scene.stageYaw + 180.0f);
                il2cpp::TransformLookAt(camTf, lookTarget);
            }
        }
    }

    // 2. Snapshot 4 squad slots
    uint8_t localSlot = 0;
    std::array<bool, kMaxPlayers> active{};
    std::array<int32_t, kMaxPlayers> charIds{};
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        localSlot = st.localSlot;
        for (uint8_t i = 0; i < kMaxPlayers; ++i) {
            active[i] = st.players[i].active;
            charIds[i] = st.players[i].characterId;
        }
        active[localSlot] = true; // Local player always stands in their slot around the fire
    }

    // Semicircle behind campfire matching reference photo's 4 standing heroes
    static constexpr float kSlotR[kMaxPlayers]   = {-2.05f, -0.68f,  0.68f,  2.05f};
    static constexpr float kSlotF[kMaxPlayers]   = { 0.42f, -0.06f, -0.06f,  0.42f};
    static constexpr float kSlotYaw[kMaxPlayers] = { 24.0f,   8.0f,  -8.0f, -24.0f};

    std::array<bool, kMaxPlayers> vis{};
    std::array<float, kMaxPlayers> sx{};
    std::array<float, kMaxPlayers> sy{};

    Il2CppObject* baseGo = AsGameObject(g_scene.baseRenderer);

    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        Vec3 slotPos{
            g_scene.stageCenter.x + g_scene.right.x * kSlotR[i] + g_scene.forward.x * kSlotF[i],
            g_scene.stageCenter.y,
            g_scene.stageCenter.z + g_scene.right.z * kSlotR[i] + g_scene.forward.z * kSlotF[i]
        };
        float slotYaw = g_scene.stageYaw + kSlotYaw[i];

        if (i == localSlot && g_scene.baseRenderer) {
            Il2CppObject* baseTf = il2cpp::GetComponentTransform(g_scene.baseRenderer);
            if (baseTf) il2cpp::SetTransformWorldPosition(baseTf, slotPos, slotYaw);
            if (g_scene.slotAppliedChar[i] != charIds[i]) {
                ApplyCharacter(refs, g_scene.baseRenderer, charIds[i]);
                g_scene.slotAppliedChar[i] = charIds[i];
            }
            if (g_scene.slotClones[i]) {
                il2cpp::SetGameObjectActive(g_scene.slotClones[i], false);
            }
        } else if (active[i]) {
            if (!g_scene.slotClones[i] && baseGo) {
                g_scene.slotClones[i] = il2cpp::CloneUnityObject(baseGo);
                if (g_scene.slotClones[i]) {
                    char nm[48];
                    std::snprintf(nm, sizeof(nm), "MBCoop_CampfireHero_%u", i);
                    il2cpp::SetObjectName(g_scene.slotClones[i], nm);
                    g_scene.slotAppliedChar[i] = -1;
                }
            }
            if (g_scene.slotClones[i]) {
                il2cpp::SetGameObjectActive(g_scene.slotClones[i], true);
                il2cpp::SetObjectWorldPosition(g_scene.slotClones[i], slotPos, slotYaw);
                if (g_scene.slotAppliedChar[i] != charIds[i] && refs.cPlayerRenderer) {
                    Il2CppObject* pr = il2cpp::GetComponentInChildrenByClass(g_scene.slotClones[i], refs.cPlayerRenderer, true);
                    if (pr) {
                        ApplyCharacter(refs, pr, charIds[i]);
                        g_scene.slotAppliedChar[i] = charIds[i];
                    }
                }
            }
        } else if (g_scene.slotClones[i]) {
            il2cpp::SetGameObjectActive(g_scene.slotClones[i], false);
        }

        if (camObj) {
            Vec3 scr{};
            if (il2cpp::CameraWorldToScreenPoint(camObj, Vec3{slotPos.x, slotPos.y + 2.25f, slotPos.z}, scr)) {
                vis[i] = true;
                sx[i] = scr.x;
                sy[i] = scr.y;
            }
        }
    }

    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.lobbySlotVisible = vis;
        st.lobbySlotScreenX = sx;
        st.lobbySlotScreenY = sy;
    }

    AnimateCampfireProps(now);

    if (now - g_scene.lastLobbyBroadcast >= 0.20) {
        g_scene.lastLobbyBroadcast = now;
        net::NetManager::Get().BroadcastLocalPlayerState();
    }
}

} // namespace

void TeardownCampfireLobbyOnMainThread(const LobbyRuntimeRefs& refs, bool restoreMainMenuTab) {
    for (auto* go : g_scene.staticProps) {
        if (go) il2cpp::DestroyUnityObject(go);
    }
    g_scene.staticProps.clear();

    for (auto& fl : g_scene.flames) {
        if (fl.go) il2cpp::DestroyUnityObject(fl.go);
    }
    g_scene.flames.clear();

    for (auto& em : g_scene.embers) {
        if (em.go) il2cpp::DestroyUnityObject(em.go);
    }
    g_scene.embers.clear();
    g_scene.fireLightComp = nullptr;

    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        if (g_scene.slotClones[i]) {
            il2cpp::DestroyUnityObject(g_scene.slotClones[i]);
            g_scene.slotClones[i] = nullptr;
        }
        g_scene.slotAppliedChar[i] = -1;
    }

    if (g_scene.baseRenderer && g_scene.savedBasePos) {
        Il2CppObject* tf = il2cpp::GetComponentTransform(g_scene.baseRenderer);
        if (tf) il2cpp::SetTransformWorldPosition(tf, g_scene.origBasePos, g_scene.origBaseYaw);
    }
    g_scene.savedBasePos = false;

    if (g_scene.sunLightComp && g_scene.savedSun) {
        il2cpp::SetLightColorAndIntensity(g_scene.sunLightComp, g_scene.origSunColor, g_scene.origSunIntensity);
    }
    g_scene.sunLightComp = nullptr;
    g_scene.savedSun = false;

    if (restoreMainMenuTab && refs.mainMenu) {
        if (refs.mMainMenuGoToMenu && refs.mMainMenuGoToMenu->methodPointer) {
            using FnVoid = void (*)(Il2CppObject*, const MethodInfo*);
            reinterpret_cast<FnVoid>(refs.mMainMenuGoToMenu->methodPointer)(refs.mainMenu, refs.mMainMenuGoToMenu);
        } else if (refs.fMainMenuTabMenu) {
            void* tabPtr = nullptr;
            if (il2cpp::ReadPtrField(refs.mainMenu, refs.fMainMenuTabMenu, &tabPtr) && tabPtr) {
                il2cpp::SetGameObjectActive(AsGameObject(static_cast<Il2CppObject*>(tabPtr)), true);
            }
        }
    }

    g_scene.active = false;
    auto& st = CoopState::Get();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.in3DCampfireLobby = false;
    for (uint8_t i = 0; i < kMaxPlayers; ++i) st.lobbySlotVisible[i] = false;
}

void TickCampfireLobbyOnMainThread(const LobbyRuntimeRefs& refs) {
    bool reqEnter = false;
    bool reqExit = false;
    bool reqMap = false;
    int32_t reqChar = -1;

    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        reqEnter = st.requestEnterCampfireLobby;
        reqExit = st.requestExitCampfireLobby;
        reqMap = st.requestLaunchMapSelect;
        reqChar = st.requestedLocalCharacter;
        st.requestEnterCampfireLobby = false;
        st.requestExitCampfireLobby = false;
        st.requestLaunchMapSelect = false;
        st.requestedLocalCharacter = -1;
    }

    if (reqEnter) {
        EnterCampfireLobby(refs);
    }

    if (reqChar >= 0) {
        {
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> lock(st.mutex);
            st.players[st.localSlot].characterId = reqChar;
        }
        // Sync selected character into Megabonk's CharacterDisplay so Map Selection & Run use it!
        if (refs.mCharDisplayOnCharSelectedData && refs.mCharDisplayOnCharSelectedData->methodPointer) {
            Il2CppObject* cdObj = refs.charDisplay ? refs.charDisplay
                                                   : (refs.cCharacterDisplay ? il2cpp::FindObjectOfTypeByClass(refs.cCharacterDisplay) : nullptr);
            Il2CppObject* charData = GetCharacterData(refs, reqChar);
            if (cdObj && charData) {
                using FnSel = void (*)(Il2CppObject*, Il2CppObject*, const MethodInfo*);
                reinterpret_cast<FnSel>(refs.mCharDisplayOnCharSelectedData->methodPointer)(
                    cdObj, charData, refs.mCharDisplayOnCharSelectedData);
            }
        }
    }

    if (reqMap) {
        TeardownCampfireLobbyOnMainThread(refs, false);
        if (refs.mainMenu && refs.mMainMenuGoToMapSelection && refs.mMainMenuGoToMapSelection->methodPointer) {
            using FnVoid = void (*)(Il2CppObject*, const MethodInfo*);
            reinterpret_cast<FnVoid>(refs.mMainMenuGoToMapSelection->methodPointer)(
                refs.mainMenu, refs.mMainMenuGoToMapSelection);
        }
        return;
    }

    if (reqExit) {
        TeardownCampfireLobbyOnMainThread(refs, true);
        return;
    }

    if (g_scene.active) {
        UpdateLobbyCharactersAndCamera(refs, NowSeconds());
    }
}

} // namespace mbcoop::lobby3d
