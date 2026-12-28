#include "game/il2cpp_api.h"
#include "core/logger.h"

#include <cstring>

namespace mbcoop::il2cpp {

namespace {
Api g_api{};

// Cached UnityEngine.CoreModule methods for Transform & GameObject manipulation
const MethodInfo* g_componentGetTransform = nullptr;
const MethodInfo* g_gameObjectGetTransform = nullptr;
const MethodInfo* g_gameObjectCreatePrimitive = nullptr;
const MethodInfo* g_gameObjectGetComponentByName = nullptr;
const MethodInfo* g_transformGetPosition = nullptr;
const MethodInfo* g_transformSetPosition = nullptr;
const MethodInfo* g_transformGetEulerAngles = nullptr;
const MethodInfo* g_transformSetEulerAngles = nullptr;
const MethodInfo* g_transformSetLocalScale = nullptr;
const MethodInfo* g_objectSetName = nullptr;
const MethodInfo* g_objectDestroy = nullptr;
bool g_unityHelpersResolved = false;

template <typename T>
bool Resolve(HMODULE mod, T& out, const char* name) {
    out = reinterpret_cast<T>(GetProcAddress(mod, name));
    if (!out) {
        log::Error("Missing IL2CPP export: %s", name);
        return false;
    }
    return true;
}

void EnsureUnityHelpers() {
    if (g_unityHelpersResolved) return;
    g_unityHelpersResolved = true;

    const char* coreImg = "UnityEngine.CoreModule.dll";
    Il2CppClass* cComponent  = FindClass(coreImg, "UnityEngine", "Component");
    Il2CppClass* cGameObject = FindClass(coreImg, "UnityEngine", "GameObject");
    Il2CppClass* cTransform  = FindClass(coreImg, "UnityEngine", "Transform");
    Il2CppClass* cObject     = FindClass(coreImg, "UnityEngine", "Object");

    if (cComponent)  g_componentGetTransform = FindMethod(cComponent, "get_transform", 0);
    if (cGameObject) {
        g_gameObjectGetTransform       = FindMethod(cGameObject, "get_transform", 0);
        g_gameObjectCreatePrimitive    = FindMethod(cGameObject, "CreatePrimitive", 1);
        g_gameObjectGetComponentByName = FindMethod(cGameObject, "GetComponent", 1);
    }
    if (cTransform) {
        g_transformGetPosition    = FindMethod(cTransform, "get_position", 0);
        g_transformSetPosition    = FindMethod(cTransform, "set_position", 1);
        g_transformGetEulerAngles = FindMethod(cTransform, "get_eulerAngles", 0);
        g_transformSetEulerAngles = FindMethod(cTransform, "set_eulerAngles", 1);
        g_transformSetLocalScale  = FindMethod(cTransform, "set_localScale", 1);
    }
    if (cObject) {
        g_objectSetName = FindMethod(cObject, "set_name", 1);
        g_objectDestroy = FindMethod(cObject, "Destroy", 1);
    }
}

} // namespace

Api& GetApi() {
    return g_api;
}

bool Initialize() {
    if (g_api.initialized) return true;

    HMODULE mod = GetModuleHandleA("GameAssembly.dll");
    if (!mod) return false;

    g_api.gameAssembly = mod;
    bool ok = true;
    ok &= Resolve(mod, g_api.domain_get,                 "il2cpp_domain_get");
    ok &= Resolve(mod, g_api.domain_get_assemblies,      "il2cpp_domain_get_assemblies");
    ok &= Resolve(mod, g_api.assembly_get_image,         "il2cpp_assembly_get_image");
    ok &= Resolve(mod, g_api.image_get_name,             "il2cpp_image_get_name");
    ok &= Resolve(mod, g_api.class_from_name,            "il2cpp_class_from_name");
    ok &= Resolve(mod, g_api.class_get_method_from_name, "il2cpp_class_get_method_from_name");
    ok &= Resolve(mod, g_api.class_get_field_from_name,  "il2cpp_class_get_field_from_name");
    ok &= Resolve(mod, g_api.field_get_offset,           "il2cpp_field_get_offset");
    ok &= Resolve(mod, g_api.field_get_value,            "il2cpp_field_get_value");
    ok &= Resolve(mod, g_api.field_set_value,            "il2cpp_field_set_value");
    ok &= Resolve(mod, g_api.field_static_get_value,     "il2cpp_field_static_get_value");
    ok &= Resolve(mod, g_api.field_static_set_value,     "il2cpp_field_static_set_value");
    ok &= Resolve(mod, g_api.field_get_type,             "il2cpp_field_get_type");
    ok &= Resolve(mod, g_api.type_get_type,              "il2cpp_type_get_type");
    ok &= Resolve(mod, g_api.method_get_param,           "il2cpp_method_get_param");
    ok &= Resolve(mod, g_api.method_get_param_count,     "il2cpp_method_get_param_count");
    ok &= Resolve(mod, g_api.runtime_invoke,             "il2cpp_runtime_invoke");
    ok &= Resolve(mod, g_api.thread_attach,              "il2cpp_thread_attach");
    ok &= Resolve(mod, g_api.thread_detach,              "il2cpp_thread_detach");
    ok &= Resolve(mod, g_api.string_new,                 "il2cpp_string_new");
    ok &= Resolve(mod, g_api.object_get_class,           "il2cpp_object_get_class");
    ok &= Resolve(mod, g_api.class_get_name,             "il2cpp_class_get_name");

    if (!ok) {
        log::Error("Failed to resolve required IL2CPP exports from GameAssembly.dll");
        return false;
    }

    // Ensure domain is live before declaring ready
    if (!g_api.domain_get()) {
        return false;
    }

    g_api.initialized = true;
    log::Info("IL2CPP API initialized successfully (GameAssembly.dll @ %p)", mod);
    return true;
}

const Il2CppImage* FindImage(const char* imageName) {
    if (!g_api.initialized || !imageName) return nullptr;
    Il2CppDomain* domain = g_api.domain_get();
    if (!domain) return nullptr;

    size_t count = 0;
    const Il2CppAssembly** assemblies = g_api.domain_get_assemblies(domain, &count);
    for (size_t i = 0; i < count; ++i) {
        const Il2CppImage* img = g_api.assembly_get_image(assemblies[i]);
        if (!img) continue;
        const char* name = g_api.image_get_name(img);
        if (name && std::strcmp(name, imageName) == 0) {
            return img;
        }
    }
    return nullptr;
}

Il2CppClass* FindClass(const char* imageName, const char* namespaze, const char* name) {
    const Il2CppImage* img = FindImage(imageName);
    if (!img) return nullptr;
    return g_api.class_from_name(img, namespaze ? namespaze : "", name);
}

const MethodInfo* FindMethod(Il2CppClass* klass, const char* name, int argCount) {
    if (!klass || !name) return nullptr;
    return g_api.class_get_method_from_name(klass, name, argCount);
}

Il2CppFieldInfo* FindField(Il2CppClass* klass, const char* name) {
    if (!klass || !name) return nullptr;
    return g_api.class_get_field_from_name(klass, name);
}

bool ReadPtrField(Il2CppObject* obj, Il2CppFieldInfo* field, void** outPtr) {
    if (!obj || !field || !outPtr) return false;
    void* val = nullptr;
    g_api.field_get_value(obj, field, &val);
    *outPtr = val;
    return val != nullptr;
}

bool ReadStaticPtrField(Il2CppFieldInfo* field, void** outPtr) {
    if (!field || !outPtr) return false;
    void* val = nullptr;
    g_api.field_static_get_value(field, &val);
    *outPtr = val;
    return val != nullptr;
}

float ReadNumericField(Il2CppObject* obj, Il2CppFieldInfo* field, float fallback) {
    if (!obj || !field) return fallback;
    const Il2CppType* t = g_api.field_get_type(field);
    int kind = t ? g_api.type_get_type(t) : IL2CPP_TYPE_R4;
    if (kind == IL2CPP_TYPE_R4) {
        float v = fallback;
        g_api.field_get_value(obj, field, &v);
        return v;
    } else if (kind == IL2CPP_TYPE_R8) {
        double v = fallback;
        g_api.field_get_value(obj, field, &v);
        return static_cast<float>(v);
    } else if (kind == IL2CPP_TYPE_I4) {
        int32_t v = 0;
        g_api.field_get_value(obj, field, &v);
        return static_cast<float>(v);
    }
    return fallback;
}

int32_t ReadIntField(Il2CppObject* obj, Il2CppFieldInfo* field, int32_t fallback) {
    if (!obj || !field) return fallback;
    const Il2CppType* t = g_api.field_get_type(field);
    int kind = t ? g_api.type_get_type(t) : IL2CPP_TYPE_I4;
    if (kind == IL2CPP_TYPE_R4) {
        float v = 0.0f;
        g_api.field_get_value(obj, field, &v);
        return static_cast<int32_t>(v);
    }
    int32_t v = fallback;
    g_api.field_get_value(obj, field, &v);
    return v;
}

bool WriteIntField(Il2CppObject* obj, Il2CppFieldInfo* field, int32_t value) {
    if (!obj || !field) return false;
    g_api.field_set_value(obj, field, &value);
    return true;
}

bool ReadBoolField(Il2CppObject* obj, Il2CppFieldInfo* field, bool fallback) {
    if (!obj || !field) return fallback;
    uint8_t v = fallback ? 1 : 0;
    g_api.field_get_value(obj, field, &v);
    return v != 0;
}

bool GetComponentWorldPosition(Il2CppObject* component, Vec3& outPos, float& outYawDeg) {
    EnsureUnityHelpers();
    if (!component || !g_componentGetTransform || !g_transformGetPosition) return false;

    using FnGetTransform = Il2CppObject* (*)(Il2CppObject*, const MethodInfo*);
    using FnGetVec3      = Vec3 (*)(Il2CppObject*, const MethodInfo*);

    auto getTf = reinterpret_cast<FnGetTransform>(g_componentGetTransform->methodPointer);
    if (!getTf) return false;

    Il2CppObject* tf = getTf(component, g_componentGetTransform);
    if (!tf) return false;

    auto getPos = reinterpret_cast<FnGetVec3>(g_transformGetPosition->methodPointer);
    if (!getPos) return false;

    outPos = getPos(tf, g_transformGetPosition);

    if (g_transformGetEulerAngles && g_transformGetEulerAngles->methodPointer) {
        auto getEuler = reinterpret_cast<FnGetVec3>(g_transformGetEulerAngles->methodPointer);
        Vec3 euler = getEuler(tf, g_transformGetEulerAngles);
        outYawDeg = euler.y;
    }
    return true;
}

Il2CppObject* GetGameObjectTransform(Il2CppObject* gameObject) {
    EnsureUnityHelpers();
    if (!gameObject || !g_gameObjectGetTransform || !g_gameObjectGetTransform->methodPointer) {
        return nullptr;
    }
    using FnGetTransform = Il2CppObject* (*)(Il2CppObject*, const MethodInfo*);
    auto fn = reinterpret_cast<FnGetTransform>(g_gameObjectGetTransform->methodPointer);
    return fn(gameObject, g_gameObjectGetTransform);
}

Il2CppObject* CreateRemoteMarkerObject(const char* name, const Vec3& pos) {
    EnsureUnityHelpers();
    if (!g_gameObjectCreatePrimitive || !g_gameObjectCreatePrimitive->methodPointer) {
        return nullptr;
    }

    // Unity PrimitiveType::Capsule = 1
    using FnCreatePrimitive = Il2CppObject* (*)(int32_t, const MethodInfo*);
    auto createFn = reinterpret_cast<FnCreatePrimitive>(g_gameObjectCreatePrimitive->methodPointer);
    Il2CppObject* go = createFn(1, g_gameObjectCreatePrimitive);
    if (!go) return nullptr;

    if (g_objectSetName && g_objectSetName->methodPointer && name) {
        using FnSetName = void (*)(Il2CppObject*, Il2CppString*, const MethodInfo*);
        auto setNameFn = reinterpret_cast<FnSetName>(g_objectSetName->methodPointer);
        setNameFn(go, g_api.string_new(name), g_objectSetName);
    }

    // Remove the primitive's CapsuleCollider so remote avatars never block bullets/movement.
    if (g_gameObjectGetComponentByName && g_gameObjectGetComponentByName->methodPointer &&
        g_objectDestroy && g_objectDestroy->methodPointer) {
        using FnGetCompStr = Il2CppObject* (*)(Il2CppObject*, Il2CppString*, const MethodInfo*);
        using FnDestroy    = void (*)(Il2CppObject*, const MethodInfo*);
        auto getComp = reinterpret_cast<FnGetCompStr>(g_gameObjectGetComponentByName->methodPointer);
        Il2CppObject* col = getComp(go, g_api.string_new("Collider"), g_gameObjectGetComponentByName);
        if (col) {
            auto destroyFn = reinterpret_cast<FnDestroy>(g_objectDestroy->methodPointer);
            destroyFn(col, g_objectDestroy);
        }
    }

    Il2CppObject* tf = GetGameObjectTransform(go);
    if (tf && g_transformSetLocalScale && g_transformSetLocalScale->methodPointer) {
        using FnSetVec3 = void (*)(Il2CppObject*, Vec3, const MethodInfo*);
        auto setScale = reinterpret_cast<FnSetVec3>(g_transformSetLocalScale->methodPointer);
        setScale(tf, Vec3{0.85f, 1.0f, 0.85f}, g_transformSetLocalScale);
    }

    SetObjectWorldPosition(go, pos, 0.0f);
    return go;
}

void SetObjectWorldPosition(Il2CppObject* gameObject, const Vec3& pos, float yawDeg) {
    EnsureUnityHelpers();
    Il2CppObject* tf = GetGameObjectTransform(gameObject);
    if (!tf) return;

    using FnSetVec3 = void (*)(Il2CppObject*, Vec3, const MethodInfo*);
    if (g_transformSetPosition && g_transformSetPosition->methodPointer) {
        auto setPos = reinterpret_cast<FnSetVec3>(g_transformSetPosition->methodPointer);
        setPos(tf, Vec3{pos.x, pos.y + 1.0f, pos.z}, g_transformSetPosition);
    }
    if (g_transformSetEulerAngles && g_transformSetEulerAngles->methodPointer) {
        auto setEuler = reinterpret_cast<FnSetVec3>(g_transformSetEulerAngles->methodPointer);
        setEuler(tf, Vec3{0.0f, yawDeg, 0.0f}, g_transformSetEulerAngles);
    }
}

void DestroyUnityObject(Il2CppObject* obj) {
    EnsureUnityHelpers();
    if (!obj || !g_objectDestroy || !g_objectDestroy->methodPointer) return;
    using FnDestroy = void (*)(Il2CppObject*, const MethodInfo*);
    auto destroyFn = reinterpret_cast<FnDestroy>(g_objectDestroy->methodPointer);
    destroyFn(obj, g_objectDestroy);
}

} // namespace mbcoop::il2cpp
