#include "game/campfire_lobby.h"
#include "core/config.h"
#include "core/coop_state.h"
#include "core/logger.h"
#include "game/megabonk_enums.h"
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

enum class CampfirePose : uint8_t {
    Sitting = 0,       // Sitting on a campfire log, leaning warmly toward the fire
    Eating = 1,        // Roasting & eating golden campfire food on a skewer
    HeroGuard = 2,     // Standing tall beside a planted giant warhammer/blade (like reference knight!)
    WarmingHands = 3   // Crouched slightly, leaning close to warm hands by the flames
};

CampfirePose GetPoseForCharacter(int32_t charId) {
    using game::ECharacter;
    switch (static_cast<ECharacter>(charId)) {
        case ECharacter::Fox:
        case ECharacter::Monke:
        case ECharacter::Bush:
        case ECharacter::Noelle:
        case ECharacter::Birdo:
            return CampfirePose::Sitting;

        case ECharacter::Ogre:
        case ECharacter::Amog:
        case ECharacter::SirOofie:
        case ECharacter::Bandit:
        case ECharacter::Roberto:
            return CampfirePose::Eating;

        case ECharacter::Megachad:
        case ECharacter::SirChadwell:
        case ECharacter::Athena:
        case ECharacter::Calcium:
        case ECharacter::Vlad:
            return CampfirePose::HeroGuard;

        default:
            return CampfirePose::WarmingHands;
    }
}

const char* PoseLabel(CampfirePose p) {
    switch (p) {
        case CampfirePose::Sitting:      return "Sitting by fire";
        case CampfirePose::Eating:       return "Roasting food";
        case CampfirePose::HeroGuard:    return "At the ready";
        case CampfirePose::WarmingHands: return "Warming up";
        default: return "";
    }
}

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

struct SlotPoseProps {
    CampfirePose builtPose = CampfirePose::HeroGuard;
    bool built = false;
    std::vector<Il2CppObject*> objects;
    Il2CppObject* animatedProp = nullptr; // e.g. roasting skewer + food
    Vec3 animPropBasePos{};
    Vec3 animPropBaseEuler{};
};

struct NativeLobbyButtons {
    Il2CppObject* btnBack = nullptr;
    Il2CppObject* btnHost = nullptr;
    Il2CppObject* btnJoin = nullptr;
    Il2CppObject* btnSharedXp = nullptr;
    Il2CppObject* btnSharedItems = nullptr;
    Il2CppObject* btnChallenges = nullptr;
    Il2CppObject* btnVoice = nullptr;
    Il2CppObject* btnPlay = nullptr;

    std::string lastHostLabel;
    std::string lastJoinLabel;
    std::string lastXpLabel;
    std::string lastItemsLabel;
    std::string lastChallLabel;
};

struct CampfireSceneState {
    bool active = false;

    // Saved original scene values
    Il2CppObject* sunLightComp = nullptr;
    UnityColor origSunColor{1.0f, 0.96f, 0.88f, 1.0f};
    float origSunIntensity = 1.0f;
    bool savedSun = false;

    Il2CppObject* baseRenderer = nullptr;
    Vec3 origBasePos{};
    float origBaseYaw = 180.0f;
    bool savedBasePos = false;

    Il2CppObject* savedCamObj = nullptr;
    float origCamFov = 60.0f;
    bool savedCamFov = false;

    // Native CharacterMenu grid docked into single bottom row + native cloned Megabonk lobby buttons
    Il2CppObject* dockedGridGo = nullptr;
    il2cpp::SavedRectLayout savedGridLayout{};
    NativeLobbyButtons nativeBtns{};

    // Stage coordinate basis
    Vec3 stageCenter{};
    Vec3 campfireCenter{};
    Vec3 forward{0.0f, 0.0f, 1.0f};
    Vec3 right{1.0f, 0.0f, 0.0f};
    float stageYaw = 180.0f;

    // Spawned 3D campfire & flora props
    std::vector<Il2CppObject*> staticProps;
    std::vector<FlameProp> flames;
    std::vector<EmberProp> embers;
    Il2CppObject* fireLightComp = nullptr;

    // 4 Standing/Posing Character Slots
    std::array<Il2CppObject*, kMaxPlayers> slotClones{};
    std::array<int32_t, kMaxPlayers> slotAppliedChar{-1, -1, -1, -1};
    std::array<SlotPoseProps, kMaxPlayers> slotProps{};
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

void ApplyCharacterAndRim(const LobbyRuntimeRefs& refs, Il2CppObject* rendererComp, int32_t eCharacter, uint8_t slot) {
    if (!rendererComp) return;
    if (refs.mPlayerRendererSetChar && refs.mPlayerRendererSetChar->methodPointer) {
        Il2CppObject* cd = GetCharacterData(refs, eCharacter);
        if (cd) {
            using FnSetChar = void (*)(Il2CppObject*, Il2CppObject*, Il2CppObject*, Vec3, const MethodInfo*);
            reinterpret_cast<FnSetChar>(refs.mPlayerRendererSetChar->methodPointer)(
                rendererComp, cd, nullptr, Vec3{0.0f, 0.0f, 1.0f}, refs.mPlayerRendererSetChar);
        }
    }
    // Warm firelight rim on inner heroes, cool twilight-blue rim on outer heroes (matches reference photo!)
    if (refs.mPlayerRendererSetRim && refs.mPlayerRendererSetRim->methodPointer) {
        UnityColor rimCol = (slot == 1 || slot == 2)
                              ? UnityColor{1.00f, 0.56f, 0.16f, 1.0f}
                              : UnityColor{0.34f, 0.80f, 1.00f, 1.0f};
        using FnSetRim = void (*)(Il2CppObject*, UnityColor, float, const MethodInfo*);
        reinterpret_cast<FnSetRim>(refs.mPlayerRendererSetRim->methodPointer)(
            rendererComp, rimCol, 0.75f, refs.mPlayerRendererSetRim);
    }
}

void ClearSlotPoseProps(uint8_t slot) {
    auto& sp = g_scene.slotProps[slot];
    for (auto* go : sp.objects) {
        if (go) il2cpp::DestroyUnityObject(go);
    }
    sp.objects.clear();
    sp.animatedProp = nullptr;
    sp.built = false;
}

void BuildSlotPoseProps(uint8_t slot, CampfirePose pose, const Vec3& slotPos, float slotYaw) {
    ClearSlotPoseProps(slot);
    auto& sp = g_scene.slotProps[slot];
    sp.builtPose = pose;
    sp.built = true;

    float rad = slotYaw * (kPi / 180.0f);
    Vec3 charFwd{std::sin(rad), 0.0f, std::cos(rad)};
    Vec3 charRgt{std::cos(rad), 0.0f, -std::sin(rad)};

    if (pose == CampfirePose::Sitting) {
        // Stylized Megabonk sitting log right beneath the character
        Vec3 logPos{slotPos.x, slotPos.y + 0.17f, slotPos.z};
        Vec3 logRot{0.0f, slotYaw, 90.0f};
        if (auto* logGo = il2cpp::CreateColoredPrimitive(
                2, "MBCoop_SitLog", logPos, logRot, Vec3{0.30f, 0.55f, 0.30f},
                UnityColor{0.28f, 0.17f, 0.10f, 1.0f}, false)) {
            sp.objects.push_back(logGo);
        }
    } else if (pose == CampfirePose::Eating) {
        // Roasting skewer + glowing golden campfire food angled toward the flames
        Vec3 stickPos{
            slotPos.x + charFwd.x * 0.52f + charRgt.x * 0.18f,
            slotPos.y + 0.72f,
            slotPos.z + charFwd.z * 0.52f + charRgt.z * 0.18f
        };
        Vec3 stickEuler{68.0f, slotYaw, 0.0f};
        if (auto* stick = il2cpp::CreateColoredPrimitive(
                2, "MBCoop_RoastStick", stickPos, stickEuler, Vec3{0.035f, 0.42f, 0.035f},
                UnityColor{0.35f, 0.22f, 0.12f, 1.0f}, false)) {
            sp.objects.push_back(stick);
            sp.animatedProp = stick;
            sp.animPropBasePos = stickPos;
            sp.animPropBaseEuler = stickEuler;
        }
        Vec3 foodPos{
            slotPos.x + charFwd.x * 0.85f + charRgt.x * 0.18f,
            slotPos.y + 0.58f,
            slotPos.z + charFwd.z * 0.85f + charRgt.z * 0.18f
        };
        if (auto* food = il2cpp::CreateColoredPrimitive(
                0, "MBCoop_RoastFood", foodPos, Vec3{0, 0, 0}, Vec3{0.17f, 0.14f, 0.17f},
                UnityColor{0.96f, 0.62f, 0.20f, 1.0f}, true)) {
            sp.objects.push_back(food);
        }
    } else if (pose == CampfirePose::HeroGuard) {
        // Stylized giant golden-trimmed warhammer planted beside the hero (inspired by reference knight!)
        Vec3 handlePos{
            slotPos.x + charRgt.x * 0.42f + charFwd.x * 0.22f,
            slotPos.y + 0.58f,
            slotPos.z + charRgt.z * 0.42f + charFwd.z * 0.22f
        };
        if (auto* shaft = il2cpp::CreateColoredPrimitive(
                2, "MBCoop_HammerShaft", handlePos, Vec3{8.0f, slotYaw, -10.0f}, Vec3{0.055f, 0.58f, 0.055f},
                UnityColor{0.25f, 0.22f, 0.28f, 1.0f}, false)) {
            sp.objects.push_back(shaft);
        }
        Vec3 headPos{
            slotPos.x + charRgt.x * 0.48f + charFwd.x * 0.28f,
            slotPos.y + 0.17f,
            slotPos.z + charRgt.z * 0.48f + charFwd.z * 0.28f
        };
        if (auto* head = il2cpp::CreateColoredPrimitive(
                3, "MBCoop_HammerHead", headPos, Vec3{0.0f, slotYaw + 15.0f, 0.0f}, Vec3{0.34f, 0.28f, 0.44f},
                UnityColor{0.82f, 0.62f, 0.18f, 1.0f}, false)) {
            sp.objects.push_back(head);
        }
    }
}

void BuildCampfireProps() {
    const Vec3 c = g_scene.campfireCenter;
    const Vec3 fwd = g_scene.forward;
    const Vec3 rgt = g_scene.right;

    // 1. Bold low-poly stone ring (12 dark boulders framing the focal-point fire pit)
    const UnityColor rockDark{0.19f, 0.20f, 0.25f, 1.0f};
    const UnityColor rockMid{0.27f, 0.28f, 0.34f, 1.0f};
    for (int i = 0; i < 12; ++i) {
        float ang = (static_cast<float>(i) / 12.0f) * 2.0f * kPi;
        float rad = 0.68f + 0.06f * std::sin(ang * 3.0f);
        Vec3 pos{
            c.x + rgt.x * (std::cos(ang) * rad) + fwd.x * (std::sin(ang) * rad),
            c.y + 0.10f,
            c.z + rgt.z * (std::cos(ang) * rad) + fwd.z * (std::sin(ang) * rad)
        };
        Vec3 scl{0.28f + 0.05f * (i % 3), 0.17f + 0.04f * ((i + 1) % 2), 0.25f + 0.04f * (i % 2)};
        Vec3 rot{8.0f * (i % 3), ang * (180.0f / kPi), 6.0f * (i % 2)};
        if (auto* rock = il2cpp::CreateColoredPrimitive(0, "MBCoop_CampRock", pos, rot, scl,
                                                        (i % 2 == 0) ? rockDark : rockMid, false)) {
            g_scene.staticProps.push_back(rock);
        }
    }

    // Glowing ember coal bed inside the stone ring
    if (auto* coals = il2cpp::CreateColoredPrimitive(
            0, "MBCoop_CampCoals", Vec3{c.x, c.y + 0.07f, c.z}, Vec3{0, 0, 0},
            Vec3{0.96f, 0.14f, 0.96f}, UnityColor{0.98f, 0.28f, 0.05f, 1.0f}, true)) {
        g_scene.staticProps.push_back(coals);
    }

    // 2. Crossed charred firewood logs (6 angled logs)
    const UnityColor logColor{0.24f, 0.14f, 0.08f, 1.0f};
    for (int i = 0; i < 6; ++i) {
        float ang = (static_cast<float>(i) / 6.0f) * 2.0f * kPi + 0.25f;
        Vec3 pos{
            c.x + rgt.x * (std::cos(ang) * 0.22f) + fwd.x * (std::sin(ang) * 0.22f),
            c.y + 0.20f,
            c.z + rgt.z * (std::cos(ang) * 0.22f) + fwd.z * (std::sin(ang) * 0.22f)
        };
        Vec3 rot{56.0f, ang * (180.0f / kPi), 0.0f};
        Vec3 scl{0.12f, 0.42f, 0.12f};
        if (auto* logObj = il2cpp::CreateColoredPrimitive(2, "MBCoop_CampLog", pos, rot, scl, logColor, false)) {
            g_scene.staticProps.push_back(logObj);
        }
    }

    // 3. Big roaring layered stylized low-poly flames (hero focal centerpiece!)
    struct FlameSpec { float ox, oy, oz, sx, sy, sz; UnityColor col; float phase, speed; };
    static constexpr FlameSpec kFlames[] = {
        { 0.00f, 0.48f,  0.00f, 0.42f, 0.84f, 0.42f, {1.00f, 0.96f, 0.56f, 1.0f}, 0.0f, 7.6f},
        { 0.18f, 0.40f,  0.12f, 0.34f, 0.68f, 0.34f, {1.00f, 0.56f, 0.14f, 1.0f}, 1.3f, 6.4f},
        {-0.18f, 0.38f, -0.10f, 0.35f, 0.70f, 0.35f, {1.00f, 0.36f, 0.08f, 1.0f}, 2.6f, 8.2f},
        { 0.05f, 0.68f, -0.06f, 0.26f, 0.56f, 0.26f, {1.00f, 0.80f, 0.26f, 1.0f}, 3.9f, 9.1f},
        {-0.09f, 0.60f,  0.12f, 0.22f, 0.48f, 0.22f, {1.00f, 0.64f, 0.18f, 1.0f}, 5.1f, 7.1f},
        { 0.12f, 0.54f, -0.14f, 0.20f, 0.46f, 0.20f, {1.00f, 0.46f, 0.10f, 1.0f}, 2.1f, 8.8f},
        {-0.14f, 0.44f,  0.14f, 0.24f, 0.52f, 0.24f, {1.00f, 0.72f, 0.22f, 1.0f}, 4.4f, 6.9f}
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
            0, "MBCoop_CampFireLight", Vec3{c.x, c.y + 1.05f, c.z}, Vec3{0, 0, 0},
            Vec3{0.01f, 0.01f, 0.01f}, UnityColor{1.0f, 0.55f, 0.15f, 1.0f}, true)) {
        g_scene.staticProps.push_back(lightAnchor);
        g_scene.fireLightComp = il2cpp::AddPointLightToObject(lightAnchor, UnityColor{1.0f, 0.50f, 0.16f, 1.0f}, 4.2f);
    }

    // 5. Rising floating embers (16 sparks drifting up past the heroes)
    for (int i = 0; i < 16; ++i) {
        EmberProp e;
        e.phase = static_cast<float>(i) * 0.42f;
        e.radius = 0.20f + 0.05f * (i % 4);
        e.speed = 0.62f + 0.14f * (i % 3);
        e.angle = static_cast<float>(i) * 0.95f;
        e.go = il2cpp::CreateColoredPrimitive(3, "MBCoop_CampEmber", Vec3{c.x, c.y + 0.58f, c.z},
                                              Vec3{0, 0, 0}, Vec3{0.052f, 0.052f, 0.052f},
                                              UnityColor{1.0f, 0.76f, 0.28f, 1.0f}, true);
        if (e.go) g_scene.embers.push_back(e);
    }

    // 6. Glowing Twilight Blue Flora clusters framing the left & right clearing edges
    const UnityColor floraBlue{0.34f, 0.78f, 1.00f, 1.0f};
    const UnityColor floraCyan{0.56f, 0.92f, 1.00f, 1.0f};
    const Vec3 sc = g_scene.stageCenter;
    for (int side = -1; side <= 1; side += 2) {
        for (int k = 0; k < 8; ++k) {
            float sx = static_cast<float>(side) * (2.05f + 0.28f * (k % 3) + 0.12f * k);
            float sz = -0.35f + 0.42f * (k - 2);
            float sy = 0.14f + 0.09f * (k % 3);
            Vec3 fp{
                sc.x + rgt.x * sx + fwd.x * sz,
                sc.y + sy,
                sc.z + rgt.z * sx + fwd.z * sz
            };
            Vec3 frot{12.0f * (k % 3), static_cast<float>(k * 47), 18.0f * side};
            Vec3 fscl{0.15f + 0.04f * (k % 2), 0.23f + 0.06f * (k % 3), 0.15f};
            if (auto* fl = il2cpp::CreateColoredPrimitive(3, "MBCoop_TwilightFlora", fp, frot, fscl,
                                                          (k % 2 == 0) ? floraBlue : floraCyan, true)) {
                g_scene.staticProps.push_back(fl);
            }
        }
        Vec3 lp{
            sc.x + rgt.x * (static_cast<float>(side) * 2.45f) + fwd.x * 0.25f,
            sc.y + 1.25f,
            sc.z + rgt.z * (static_cast<float>(side) * 2.45f) + fwd.z * 0.25f
        };
        if (auto* rimAnchor = il2cpp::CreateColoredPrimitive(0, "MBCoop_TwilightRimLight", lp, Vec3{0, 0, 0},
                                                             Vec3{0.01f, 0.01f, 0.01f}, floraBlue, true)) {
            g_scene.staticProps.push_back(rimAnchor);
            il2cpp::AddPointLightToObject(rimAnchor, UnityColor{0.25f, 0.68f, 1.00f, 1.0f}, 1.95f);
        }
    }
}

void AnimateCampfireProps(double now) {
    float t = static_cast<float>(now);
    for (const auto& fl : g_scene.flames) {
        if (!fl.go) continue;
        Il2CppObject* tf = il2cpp::GetGameObjectTransform(fl.go);
        if (!tf) continue;
        float bob = 0.06f * std::sin(t * fl.speed + fl.phase);
        float pulseY = 1.0f + 0.26f * std::sin(t * (fl.speed * 1.15f) + fl.phase);
        float pulseXZ = 1.0f + 0.14f * std::cos(t * fl.speed + fl.phase);
        il2cpp::SetTransformWorldPosition(tf, Vec3{fl.basePos.x, fl.basePos.y + bob, fl.basePos.z},
                                          t * 48.0f + fl.phase * 50.0f);
        il2cpp::SetTransformLocalScale(tf, Vec3{fl.baseScale.x * pulseXZ, fl.baseScale.y * pulseY, fl.baseScale.z * pulseXZ});
    }

    for (const auto& em : g_scene.embers) {
        if (!em.go) continue;
        Il2CppObject* tf = il2cpp::GetGameObjectTransform(em.go);
        if (!tf) continue;
        float cycle = std::fmod(t * em.speed + em.phase, 1.9f) / 1.9f;
        float ang = em.angle + t * 1.45f;
        Vec3 pos{
            g_scene.campfireCenter.x + std::cos(ang) * (em.radius * (0.55f + cycle * 1.2f)),
            g_scene.campfireCenter.y + 0.40f + cycle * 1.95f,
            g_scene.campfireCenter.z + std::sin(ang) * (em.radius * (0.55f + cycle * 1.2f))
        };
        float shrink = 0.05f * (1.0f - cycle * 0.72f);
        il2cpp::SetTransformWorldPosition(tf, pos, t * 90.0f);
        il2cpp::SetTransformLocalScale(tf, Vec3{shrink, shrink, shrink});
    }

    if (g_scene.fireLightComp) {
        float flicker = 3.45f + 0.42f * std::sin(t * 11.3f) + 0.24f * std::sin(t * 17.7f);
        il2cpp::SetLightColorAndIntensity(g_scene.fireLightComp, UnityColor{1.0f, 0.49f, 0.15f, 1.0f}, flicker);
    }
}

void ApplyLivePoseAnimation(const LobbyRuntimeRefs& refs, Il2CppObject* rendererComp,
                            uint8_t slot, CampfirePose pose, const Vec3& baseSlotPos, float slotYaw, double now) {
    if (!rendererComp) return;
    float t = static_cast<float>(now) + static_cast<float>(slot) * 1.37f;

    float yOffset = 0.0f;
    float pitchLean = 0.0f;
    float yawSway = 0.0f;

    switch (pose) {
        case CampfirePose::Sitting:
            yOffset = -0.30f;
            pitchLean = 14.0f + 2.5f * std::sin(t * 1.8f);
            yawSway = 3.0f * std::sin(t * 0.9f);
            break;
        case CampfirePose::Eating:
            yOffset = 0.0f;
            pitchLean = 9.0f + 6.5f * std::sin(t * 3.2f); // Nodding toward roasting food
            yawSway = 2.5f * std::cos(t * 1.6f);
            break;
        case CampfirePose::HeroGuard:
            yOffset = 0.0f;
            pitchLean = -6.0f + 1.8f * std::sin(t * 1.5f); // Proud heroic stance
            yawSway = 1.5f * std::sin(t * 0.7f);
            break;
        case CampfirePose::WarmingHands:
            yOffset = -0.14f;
            pitchLean = 19.0f + 3.0f * std::sin(t * 2.2f); // Leaning warmly toward flames
            yawSway = 5.0f * std::sin(t * 1.2f);
            break;
    }

    Il2CppObject* rootTf = il2cpp::GetComponentTransform(rendererComp);
    if (rootTf) {
        il2cpp::SetTransformWorldPosition(rootTf,
                                          Vec3{baseSlotPos.x, baseSlotPos.y + yOffset, baseSlotPos.z},
                                          slotYaw + yawSway);
    }

    // Tilt torso bone smoothly for authentic campfire posture
    if (refs.fPlayerRendererTorso) {
        void* torsoPtr = nullptr;
        if (il2cpp::ReadPtrField(rendererComp, refs.fPlayerRendererTorso, &torsoPtr) && torsoPtr) {
            if (Il2CppObject* torsoTf = il2cpp::GetComponentTransform(static_cast<Il2CppObject*>(torsoPtr))) {
                il2cpp::SetTransformWorldEuler(torsoTf, Vec3{pitchLean, slotYaw + yawSway, 0.0f});
            }
        }
    }

    // Animate roasting skewer prop for Eating pose
    auto& sp = g_scene.slotProps[slot];
    if (pose == CampfirePose::Eating && sp.animatedProp) {
        Il2CppObject* ptf = il2cpp::GetGameObjectTransform(sp.animatedProp);
        if (ptf) {
            float bob = 0.05f * std::sin(t * 3.2f);
            il2cpp::SetTransformWorldPosition(ptf,
                                              Vec3{sp.animPropBasePos.x, sp.animPropBasePos.y + bob, sp.animPropBasePos.z},
                                              sp.animPropBaseEuler.y);
            il2cpp::SetTransformWorldEuler(ptf, Vec3{sp.animPropBaseEuler.x + 4.0f * std::sin(t * 3.2f),
                                                     sp.animPropBaseEuler.y, 0.0f});
        }
    }
}

void TryDockNativeCharacterRow(const LobbyRuntimeRefs& refs) {
    g_scene.dockedGridGo = nullptr;
    g_scene.savedGridLayout = il2cpp::SavedRectLayout{};

    if (!refs.mainMenu || !refs.fMainMenuTabMenu || !refs.fMainMenuTabCharacters ||
        !refs.cCharacterMenu || !refs.fCharMenuGridParent) {
        return;
    }

    void* tabMenuPtr = nullptr;
    void* tabCharsPtr = nullptr;
    if (!il2cpp::ReadPtrField(refs.mainMenu, refs.fMainMenuTabMenu, &tabMenuPtr) || !tabMenuPtr) return;
    if (!il2cpp::ReadPtrField(refs.mainMenu, refs.fMainMenuTabCharacters, &tabCharsPtr) || !tabCharsPtr) return;

    Il2CppObject* tabMenuGo = AsGameObject(static_cast<Il2CppObject*>(tabMenuPtr));
    Il2CppObject* tabCharsGo = AsGameObject(static_cast<Il2CppObject*>(tabCharsPtr));
    Il2CppObject* canvasTf = il2cpp::GetTransformParent(il2cpp::GetGameObjectTransform(tabMenuGo));
    if (!tabCharsGo || !canvasTf) return;

    Il2CppObject* charMenuComp = il2cpp::GetComponentInChildrenByClass(tabCharsGo, refs.cCharacterMenu, true);
    if (!charMenuComp) return;

    // Ensure Megabonk's CharacterMenu has spawned its native MyButtonCharacter tiles
    if (refs.mCharMenuTryInit && refs.mCharMenuTryInit->methodPointer) {
        using FnTryInit = void (*)(Il2CppObject*, const MethodInfo*);
        reinterpret_cast<FnTryInit>(refs.mCharMenuTryInit->methodPointer)(charMenuComp, refs.mCharMenuTryInit);
    }

    void* gridPtr = nullptr;
    if (!il2cpp::ReadPtrField(charMenuComp, refs.fCharMenuGridParent, &gridPtr) || !gridPtr) return;
    Il2CppObject* gridGo = AsGameObject(static_cast<Il2CppObject*>(gridPtr));
    if (!gridGo) return;

    if (il2cpp::DockGridAsBottomSingleRow(gridGo, canvasTf, g_scene.savedGridLayout)) {
        g_scene.dockedGridGo = gridGo;
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.nativeCharRowDocked = true;
    }
}

void DestroyNativeLobbyButtons() {
    auto killBtn = [](Il2CppObject*& btn) {
        if (btn) {
            il2cpp::DestroyUnityObject(btn);
            btn = nullptr;
        }
    };
    killBtn(g_scene.nativeBtns.btnBack);
    killBtn(g_scene.nativeBtns.btnHost);
    killBtn(g_scene.nativeBtns.btnJoin);
    killBtn(g_scene.nativeBtns.btnSharedXp);
    killBtn(g_scene.nativeBtns.btnSharedItems);
    killBtn(g_scene.nativeBtns.btnChallenges);
    killBtn(g_scene.nativeBtns.btnVoice);
    killBtn(g_scene.nativeBtns.btnPlay);
    g_scene.nativeBtns.lastHostLabel.clear();
    g_scene.nativeBtns.lastJoinLabel.clear();
    g_scene.nativeBtns.lastXpLabel.clear();
    g_scene.nativeBtns.lastItemsLabel.clear();
    g_scene.nativeBtns.lastChallLabel.clear();
}

void SpawnNativeLobbyButtons(const LobbyRuntimeRefs& refs, Il2CppObject* canvasTf) {
    DestroyNativeLobbyButtons();
    if (!refs.mainMenu || !canvasTf) return;

    auto readBtnGo = [&](il2cpp::Il2CppFieldInfo* fld) -> Il2CppObject* {
        if (!fld) return nullptr;
        void* p = nullptr;
        if (!il2cpp::ReadPtrField(refs.mainMenu, fld, &p) || !p) return nullptr;
        return AsGameObject(static_cast<Il2CppObject*>(p));
    };

    Il2CppObject* playTpl  = readBtnGo(refs.fMainMenuBtnPlay);
    Il2CppObject* smallTpl = readBtnGo(refs.fMainMenuBtnQuests);
    if (!smallTpl) smallTpl = readBtnGo(refs.fMainMenuBtnShop);
    if (!smallTpl) smallTpl = playTpl;
    if (!playTpl)  playTpl  = smallTpl;
    if (!smallTpl) return;

    auto makeBtn = [&](Il2CppObject* tpl, const char* name, const char* label,
                       il2cpp::Vec2 aMin, il2cpp::Vec2 aMax, float minFont, float maxFont) -> Il2CppObject* {
        Il2CppObject* b = il2cpp::CloneNativeMegabonkButton(tpl, name, label, canvasTf);
        if (b) {
            il2cpp::SetRectTransformNormalizedBox(b, aMin, aMax);
            il2cpp::SetNativeButtonFontSize(b, minFont, maxFont);
        }
        return b;
    };

    // Neatly sorted, compact, zero-overlap native Megabonk buttons (localScale stays 1.0 so
    // MyButton::Update hover animations never fight our exact non-overlapping boxes!)
    g_scene.nativeBtns.btnBack        = makeBtn(smallTpl, "MBCoop_Lobby_Back",        "BACK",       {0.015f, 0.938f}, {0.088f, 0.980f}, 11.0f, 18.0f);
    g_scene.nativeBtns.btnHost        = makeBtn(smallTpl, "MBCoop_Lobby_Host",        "HOST LOBBY", {0.098f, 0.938f}, {0.205f, 0.980f}, 11.0f, 18.0f);
    g_scene.nativeBtns.btnJoin        = makeBtn(smallTpl, "MBCoop_Lobby_Join",        "JOIN LOBBY", {0.215f, 0.938f}, {0.315f, 0.980f}, 11.0f, 18.0f);

    g_scene.nativeBtns.btnSharedXp    = makeBtn(smallTpl, "MBCoop_Lobby_SharedXp",    "XP: ON",     {0.540f, 0.938f}, {0.625f, 0.980f}, 11.0f, 18.0f);
    g_scene.nativeBtns.btnSharedItems = makeBtn(smallTpl, "MBCoop_Lobby_SharedItems", "ITEMS: ON",  {0.635f, 0.938f}, {0.728f, 0.980f}, 11.0f, 18.0f);
    g_scene.nativeBtns.btnChallenges  = makeBtn(smallTpl, "MBCoop_Lobby_Challenges",  "CHALLENGES", {0.738f, 0.938f}, {0.858f, 0.980f}, 11.0f, 18.0f);
    g_scene.nativeBtns.btnVoice       = makeBtn(smallTpl, "MBCoop_Lobby_Voice",       "VOICE CHAT", {0.868f, 0.938f}, {0.985f, 0.980f}, 11.0f, 18.0f);

    // Primary native Megabonk SELECT MAP button sitting cleanly above the right end of the bottom character row!
    g_scene.nativeBtns.btnPlay        = makeBtn(playTpl,  "MBCoop_Lobby_Play",        "SELECT MAP", {0.835f, 0.188f}, {0.985f, 0.242f}, 14.0f, 24.0f);

    if (g_scene.nativeBtns.btnBack && g_scene.nativeBtns.btnPlay) {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.nativeLobbyUiActive = true;
    }
}

void SyncNativeLobbyButtonLabels() {
    if (!g_scene.nativeBtns.btnHost) return;

    SessionMode mode = SessionMode::Offline;
    bool sharedXp = true;
    bool sharedItems = true;
    bool challOn = true;
    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        mode = st.mode;
        sharedXp = st.settings.sharedXp;
        sharedItems = st.settings.sharedItems;
        challOn = st.settings.coopChallengesEnabled;
    }

    std::string hostLbl = (mode == SessionMode::P2PHost) ? "COPY CODE"
                        : (mode == SessionMode::P2PClient ? "IN LOBBY" : "HOST LOBBY");
    std::string joinLbl = (mode == SessionMode::Offline) ? "JOIN LOBBY" : "LEAVE";
    std::string xpLbl   = sharedXp ? "XP: ON" : "XP: OFF";
    std::string itmLbl  = sharedItems ? "ITEMS: ON" : "ITEMS: OFF";
    std::string chLbl   = challOn ? "CHALLENGES: ON" : "CHALLENGES: OFF";

    if (hostLbl != g_scene.nativeBtns.lastHostLabel) {
        il2cpp::SetNativeButtonLabel(g_scene.nativeBtns.btnHost, hostLbl.c_str());
        g_scene.nativeBtns.lastHostLabel = hostLbl;
    }
    if (joinLbl != g_scene.nativeBtns.lastJoinLabel) {
        il2cpp::SetNativeButtonLabel(g_scene.nativeBtns.btnJoin, joinLbl.c_str());
        g_scene.nativeBtns.lastJoinLabel = joinLbl;
    }
    if (xpLbl != g_scene.nativeBtns.lastXpLabel) {
        il2cpp::SetNativeButtonLabel(g_scene.nativeBtns.btnSharedXp, xpLbl.c_str());
        g_scene.nativeBtns.lastXpLabel = xpLbl;
    }
    if (itmLbl != g_scene.nativeBtns.lastItemsLabel) {
        il2cpp::SetNativeButtonLabel(g_scene.nativeBtns.btnSharedItems, itmLbl.c_str());
        g_scene.nativeBtns.lastItemsLabel = itmLbl;
    }
    if (chLbl != g_scene.nativeBtns.lastChallLabel) {
        il2cpp::SetNativeButtonLabel(g_scene.nativeBtns.btnChallenges, chLbl.c_str());
        g_scene.nativeBtns.lastChallLabel = chLbl;
    }
}

void EnterCampfireLobby(const LobbyRuntimeRefs& refs) {
    if (g_scene.active) return;

    // 1. Hide Megabonk's Main Menu buttons panel & any raycast blocker overlay cleanly
    Il2CppObject* canvasTf = nullptr;
    if (refs.mainMenu && refs.fMainMenuTabMenu) {
        void* tabPtr = nullptr;
        if (il2cpp::ReadPtrField(refs.mainMenu, refs.fMainMenuTabMenu, &tabPtr) && tabPtr) {
            Il2CppObject* tabGo = AsGameObject(static_cast<Il2CppObject*>(tabPtr));
            canvasTf = il2cpp::GetTransformParent(il2cpp::GetGameObjectTransform(tabGo));
            il2cpp::SetGameObjectActive(tabGo, false);
        }
    }
    if (refs.mainMenu && refs.fMainMenuBlockRaycast) {
        void* blkPtr = nullptr;
        if (il2cpp::ReadPtrField(refs.mainMenu, refs.fMainMenuBlockRaycast, &blkPtr) && blkPtr) {
            il2cpp::SetGameObjectActive(AsGameObject(static_cast<Il2CppObject*>(blkPtr)), false);
        }
    }

    // Immediately keep mouse cursor unlocked & visible (hiding tabMenu triggers WindowManager.RefreshCursor!)
    il2cpp::SetCursorUnlockedAndVisible(true);

    // 2. Dim MenuVisuals.sunLight into rich twilight ambiance matching reference image
    if (refs.cMenuVisuals && refs.fMenuVisualsSunLight) {
        Il2CppObject* mv = il2cpp::FindObjectOfTypeByClass(refs.cMenuVisuals);
        if (mv) {
            void* sunPtr = nullptr;
            if (il2cpp::ReadPtrField(mv, refs.fMenuVisualsSunLight, &sunPtr) && sunPtr) {
                g_scene.sunLightComp = static_cast<Il2CppObject*>(sunPtr);
                g_scene.savedSun = il2cpp::GetLightColorAndIntensity(
                    g_scene.sunLightComp, g_scene.origSunColor, g_scene.origSunIntensity);
                il2cpp::SetLightColorAndIntensity(g_scene.sunLightComp, UnityColor{0.15f, 0.24f, 0.50f, 1.0f}, 0.22f);
            }
        }
    }

    // 3. Locate Megabonk's 3D CharacterDisplay.playerRenderer on real menu terrain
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
        void* camPtr = nullptr;
        if (il2cpp::ReadPtrField(refs.menuCamera, refs.fMenuCameraCamera, &camPtr) && camPtr) {
            Vec3 cPos{};
            float cYaw = 0.0f;
            if (il2cpp::GetComponentWorldPosition(static_cast<Il2CppObject*>(camPtr), cPos, cYaw)) {
                float rad = cYaw * (kPi / 180.0f);
                g_scene.stageCenter = Vec3{cPos.x + std::sin(rad) * 4.5f, cPos.y - 1.15f, cPos.z + std::cos(rad) * 4.5f};
                g_scene.stageYaw = cYaw + 180.0f;
            }
        }
    }

    // 4. Orient the campfire stage directly toward Megabonk's own CharacterSelection camera angle
    //    so the campfire & 4 heroes ALWAYS face open air and never clip into terrain!
    bool gotCamDir = false;
    Vec3 selCamPos{};
    float selCamYaw = 0.0f;
    if (refs.menuCamera && refs.fMenuCameraCharSelectTf) {
        void* tfPtr = nullptr;
        if (il2cpp::ReadPtrField(refs.menuCamera, refs.fMenuCameraCharSelectTf, &tfPtr) && tfPtr) {
            if (il2cpp::GetTransformWorldPosition(static_cast<Il2CppObject*>(tfPtr), selCamPos, selCamYaw)) {
                float dx = selCamPos.x - g_scene.stageCenter.x;
                float dz = selCamPos.z - g_scene.stageCenter.z;
                float len = std::sqrt(dx * dx + dz * dz);
                if (len > 0.25f) {
                    g_scene.forward = Vec3{dx / len, 0.0f, dz / len};
                    gotCamDir = true;
                }
            }
        }
    }
    if (!gotCamDir) {
        float rad = g_scene.stageYaw * (kPi / 180.0f);
        g_scene.forward = Vec3{std::sin(rad), 0.0f, std::cos(rad)};
    }
    // Screen-right when looking from camera toward the campfire & heroes (Unity left-handed cross)
    g_scene.right = Vec3{-g_scene.forward.z, 0.0f, g_scene.forward.x};
    g_scene.stageYaw = std::atan2(g_scene.forward.x, g_scene.forward.z) * (180.0f / kPi);

    // Campfire placed cleanly in front of the 4 posing heroes so both the fire AND all 4 full
    // characters (head-to-toe) are clearly framed just like the reference image!
    g_scene.campfireCenter = Vec3{
        g_scene.stageCenter.x + g_scene.forward.x * 1.65f,
        g_scene.stageCenter.y,
        g_scene.stageCenter.z + g_scene.forward.z * 1.65f
    };

    BuildCampfireProps();
    TryDockNativeCharacterRow(refs);
    SpawnNativeLobbyButtons(refs, canvasTf);
    g_scene.active = true;

    {
        auto& st = CoopState::Get();
        std::lock_guard<std::mutex> lock(st.mutex);
        st.in3DCampfireLobby = true;
        st.players[st.localSlot].active = true;
        st.players[st.localSlot].name = ModConfig::Get().playerName;
    }

    // Save and widen MenuCamera FOV to 55 deg for a natural cinematic campfire group shot
    g_scene.savedCamObj = nullptr;
    g_scene.savedCamFov = false;
    if (refs.menuCamera && refs.fMenuCameraCamera) {
        void* camPtr = nullptr;
        if (il2cpp::ReadPtrField(refs.menuCamera, refs.fMenuCameraCamera, &camPtr) && camPtr) {
            g_scene.savedCamObj = static_cast<Il2CppObject*>(camPtr);
            g_scene.origCamFov = il2cpp::GetCameraFov(g_scene.savedCamObj, 60.0f);
            g_scene.savedCamFov = true;
            il2cpp::SetCameraFov(g_scene.savedCamObj, 55.0f);
        }
    }

    log::Info("Entered 3D Campfire Lobby @ stage=(%.2f,%.2f,%.2f) fire=(%.2f,%.2f,%.2f) selCam=(%.2f,%.2f,%.2f) origFov=%.1f",
              g_scene.stageCenter.x, g_scene.stageCenter.y, g_scene.stageCenter.z,
              g_scene.campfireCenter.x, g_scene.campfireCenter.y, g_scene.campfireCenter.z,
              selCamPos.x, selCamPos.y, selCamPos.z, g_scene.origCamFov);
}

void UpdateLobbyCharactersAndCamera(const LobbyRuntimeRefs& refs, double now) {
    // Always keep the mouse cursor unlocked & visible while inside the Campfire Lobby!
    il2cpp::SetCursorUnlockedAndVisible(true);
    SyncNativeLobbyButtonLabels();

    // 1. Wide cinematic campfire framing matching the reference photo (55 deg FOV):
    //    Campfire sits clearly in the lower-center foreground above the character row,
    //    while all 4 posing heroes stand fully visible head-to-toe behind the flames!
    Il2CppObject* camObj = nullptr;
    Vec3 camPos{
        g_scene.campfireCenter.x + g_scene.forward.x * 5.80f,
        g_scene.campfireCenter.y + 2.15f,
        g_scene.campfireCenter.z + g_scene.forward.z * 5.80f
    };
    Vec3 lookTarget{
        g_scene.stageCenter.x + g_scene.forward.x * 0.45f,
        g_scene.stageCenter.y + 1.15f,
        g_scene.stageCenter.z + g_scene.forward.z * 0.45f
    };

    if (refs.menuCamera) {
        if (Il2CppObject* menuCamTf = il2cpp::GetComponentTransform(refs.menuCamera)) {
            il2cpp::SetTransformWorldPosition(menuCamTf, camPos, g_scene.stageYaw + 180.0f);
            il2cpp::TransformLookAt(menuCamTf, lookTarget);
        }
        if (refs.fMenuCameraCamera) {
            void* camPtr = nullptr;
            if (il2cpp::ReadPtrField(refs.menuCamera, refs.fMenuCameraCamera, &camPtr) && camPtr) {
                camObj = static_cast<Il2CppObject*>(camPtr);
                il2cpp::SetCameraFov(camObj, 55.0f);
                if (Il2CppObject* camTf = il2cpp::GetComponentTransform(camObj)) {
                    il2cpp::SetTransformWorldPosition(camTf, camPos, g_scene.stageYaw + 180.0f);
                    il2cpp::TransformLookAt(camTf, lookTarget);
                }
            }
        }
    }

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
        active[localSlot] = true;
    }

    // Slot 0 (local player) sits center-left right behind the fire; Slots 1, 2, 3 fill symmetrically!
    static constexpr float kSlotR[kMaxPlayers] = {-0.58f,  0.58f, -1.62f,  1.62f};
    static constexpr float kSlotF[kMaxPlayers] = {-0.18f, -0.18f,  0.42f,  0.42f};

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
        // Face warmly toward the campfire in front of each hero
        float toFireX = g_scene.campfireCenter.x - slotPos.x;
        float toFireZ = g_scene.campfireCenter.z - slotPos.z;
        float slotYaw = std::atan2(toFireX, toFireZ) * (180.0f / kPi);
        CampfirePose pose = GetPoseForCharacter(charIds[i]);

        if (i == localSlot && g_scene.baseRenderer) {
            if (g_scene.slotAppliedChar[i] != charIds[i]) {
                ApplyCharacterAndRim(refs, g_scene.baseRenderer, charIds[i], i);
                g_scene.slotAppliedChar[i] = charIds[i];
                BuildSlotPoseProps(i, pose, slotPos, slotYaw);
            } else if (!g_scene.slotProps[i].built || g_scene.slotProps[i].builtPose != pose) {
                BuildSlotPoseProps(i, pose, slotPos, slotYaw);
            }
            ApplyLivePoseAnimation(refs, g_scene.baseRenderer, i, pose, slotPos, slotYaw, now);
            if (g_scene.slotClones[i]) il2cpp::SetGameObjectActive(g_scene.slotClones[i], false);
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
                Il2CppObject* pr = refs.cPlayerRenderer
                                     ? il2cpp::GetComponentInChildrenByClass(g_scene.slotClones[i], refs.cPlayerRenderer, true)
                                     : nullptr;
                if (pr) {
                    if (g_scene.slotAppliedChar[i] != charIds[i]) {
                        ApplyCharacterAndRim(refs, pr, charIds[i], i);
                        g_scene.slotAppliedChar[i] = charIds[i];
                        BuildSlotPoseProps(i, pose, slotPos, slotYaw);
                    } else if (!g_scene.slotProps[i].built || g_scene.slotProps[i].builtPose != pose) {
                        BuildSlotPoseProps(i, pose, slotPos, slotYaw);
                    }
                    ApplyLivePoseAnimation(refs, pr, i, pose, slotPos, slotYaw, now);
                } else {
                    il2cpp::SetObjectWorldPosition(g_scene.slotClones[i], slotPos, slotYaw);
                }
            }
        } else {
            if (g_scene.slotClones[i]) il2cpp::SetGameObjectActive(g_scene.slotClones[i], false);
            if (g_scene.slotProps[i].built) ClearSlotPoseProps(i);
        }

        if (camObj) {
            Vec3 scr{};
            float plateH = (active[i] && pose == CampfirePose::Sitting) ? 2.15f : 2.42f;
            if (il2cpp::CameraWorldToScreenPoint(camObj, Vec3{slotPos.x, slotPos.y + plateH, slotPos.z}, scr)) {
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

const char* GetCharacterCampfirePoseLabel(int32_t characterId) {
    return PoseLabel(GetPoseForCharacter(characterId));
}

void TeardownCampfireLobbyOnMainThread(const LobbyRuntimeRefs& refs, bool restoreMainMenuTab) {
    // Destroy all cloned native Megabonk lobby buttons
    DestroyNativeLobbyButtons();

    // Restore Megabonk's native CharacterMenu portrait grid back to its exact original layout
    if (g_scene.dockedGridGo) {
        il2cpp::RestoreDockedGrid(g_scene.dockedGridGo, g_scene.savedGridLayout);
        g_scene.dockedGridGo = nullptr;
        g_scene.savedGridLayout = il2cpp::SavedRectLayout{};
    }

    for (auto* go : g_scene.staticProps) if (go) il2cpp::DestroyUnityObject(go);
    g_scene.staticProps.clear();

    for (auto& fl : g_scene.flames) if (fl.go) il2cpp::DestroyUnityObject(fl.go);
    g_scene.flames.clear();

    for (auto& em : g_scene.embers) if (em.go) il2cpp::DestroyUnityObject(em.go);
    g_scene.embers.clear();
    g_scene.fireLightComp = nullptr;

    for (uint8_t i = 0; i < kMaxPlayers; ++i) {
        ClearSlotPoseProps(i);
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

    if (g_scene.savedCamObj && g_scene.savedCamFov) {
        il2cpp::SetCameraFov(g_scene.savedCamObj, g_scene.origCamFov);
    }
    g_scene.savedCamObj = nullptr;
    g_scene.savedCamFov = false;

    if (g_scene.sunLightComp && g_scene.savedSun) {
        il2cpp::SetLightColorAndIntensity(g_scene.sunLightComp, g_scene.origSunColor, g_scene.origSunIntensity);
    }
    g_scene.sunLightComp = nullptr;
    g_scene.savedSun = false;

    if (restoreMainMenuTab && refs.mainMenu) {
        if (refs.menuCamera && refs.mMenuCameraGoToMain && refs.mMenuCameraGoToMain->methodPointer) {
            using FnVoid = void (*)(Il2CppObject*, const MethodInfo*);
            reinterpret_cast<FnVoid>(refs.mMenuCameraGoToMain->methodPointer)(refs.menuCamera, refs.mMenuCameraGoToMain);
        }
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
    st.nativeCharRowDocked = false;
    st.nativeLobbyUiActive = false;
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

    if (reqEnter) EnterCampfireLobby(refs);

    if (reqChar >= 0) {
        {
            auto& st = CoopState::Get();
            std::lock_guard<std::mutex> lock(st.mutex);
            st.players[st.localSlot].characterId = reqChar;
        }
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
