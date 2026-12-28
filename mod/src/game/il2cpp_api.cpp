#include "game/il2cpp_api.h"
#include "core/logger.h"

#include <cmath>
#include <cstring>

namespace mbcoop::il2cpp {

namespace {
Api g_api{};

// Cached UnityEngine / TextMeshPro / Localization reflection handles
const MethodInfo* g_componentGetTransform = nullptr;
const MethodInfo* g_componentGetGameObject = nullptr;
const MethodInfo* g_gameObjectGetTransform = nullptr;
const MethodInfo* g_gameObjectSetActive = nullptr;
const MethodInfo* g_gameObjectCreatePrimitive = nullptr;
const MethodInfo* g_gameObjectGetComponentInChildrenTypeBool = nullptr;
const MethodInfo* g_gameObjectAddComponentType = nullptr;
Il2CppClass* g_cCollider = nullptr;

const MethodInfo* g_transformGetPosition = nullptr;
const MethodInfo* g_transformSetPosition = nullptr;
const MethodInfo* g_transformGetEulerAngles = nullptr;
const MethodInfo* g_transformSetEulerAngles = nullptr;
const MethodInfo* g_transformSetLocalScale = nullptr;
const MethodInfo* g_transformGetParent = nullptr;
const MethodInfo* g_transformSetParent2 = nullptr;
const MethodInfo* g_transformGetChildCount = nullptr;
const MethodInfo* g_transformGetChild = nullptr;

const MethodInfo* g_objectGetName = nullptr;
const MethodInfo* g_objectSetName = nullptr;
const MethodInfo* g_objectDestroy = nullptr;
const MethodInfo* g_objectInstantiate1 = nullptr;
const MethodInfo* g_objectFindObjectOfType1 = nullptr;

const MethodInfo* g_cameraWorldToScreen1 = nullptr;
const MethodInfo* g_cameraWorldToViewport1 = nullptr;
const MethodInfo* g_cameraGetFov = nullptr;
const MethodInfo* g_cameraSetFov = nullptr;

Il2CppClass* g_cRenderer = nullptr;
const MethodInfo* g_rendererGetMaterial = nullptr;
const MethodInfo* g_materialSetColor1 = nullptr;
const MethodInfo* g_materialSetColor2 = nullptr;
const MethodInfo* g_materialEnableKeyword = nullptr;

Il2CppClass* g_cLight = nullptr;
const MethodInfo* g_lightGetColor = nullptr;
const MethodInfo* g_lightSetColor = nullptr;
const MethodInfo* g_lightGetIntensity = nullptr;
const MethodInfo* g_lightSetIntensity = nullptr;

Il2CppClass* g_cRectTransform = nullptr;
const MethodInfo* g_rtGetAnchorMin = nullptr;
const MethodInfo* g_rtSetAnchorMin = nullptr;
const MethodInfo* g_rtGetAnchorMax = nullptr;
const MethodInfo* g_rtSetAnchorMax = nullptr;
const MethodInfo* g_rtGetOffsetMin = nullptr;
const MethodInfo* g_rtSetOffsetMin = nullptr;
const MethodInfo* g_rtGetOffsetMax = nullptr;
const MethodInfo* g_rtSetOffsetMax = nullptr;
const MethodInfo* g_rtSetPivot     = nullptr;
const MethodInfo* g_rtGetRect      = nullptr;

Il2CppClass* g_cGridLayout = nullptr;
const MethodInfo* g_gridGetCellSize = nullptr;
const MethodInfo* g_gridSetCellSize = nullptr;
const MethodInfo* g_gridGetSpacing = nullptr;
const MethodInfo* g_gridSetSpacing = nullptr;
const MethodInfo* g_gridGetConstraint = nullptr;
const MethodInfo* g_gridSetConstraint = nullptr;
const MethodInfo* g_gridGetConstraintCount = nullptr;
const MethodInfo* g_gridSetConstraintCount = nullptr;
const MethodInfo* g_layoutGetChildAlign = nullptr;
const MethodInfo* g_layoutSetChildAlign = nullptr;

Il2CppClass* g_cCursor = nullptr;
const MethodInfo* g_cursorSetLockState = nullptr;
const MethodInfo* g_cursorSetVisible = nullptr;

Il2CppClass* g_cTmpText = nullptr;
const MethodInfo* g_tmpSetText = nullptr;
const MethodInfo* g_tmpSetFontSize = nullptr;
const MethodInfo* g_tmpSetAutoSize = nullptr;
const MethodInfo* g_tmpSetFontSizeMin = nullptr;
const MethodInfo* g_tmpSetFontSizeMax = nullptr;
Il2CppClass* g_cLocalizeStringEvent = nullptr;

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
    Il2CppClass* cCamera     = FindClass(coreImg, "UnityEngine", "Camera");

    if (cComponent) {
        g_componentGetTransform  = FindNonGenericMethod(cComponent, "get_transform", 0);
        g_componentGetGameObject = FindNonGenericMethod(cComponent, "get_gameObject", 0);
    }
    if (cGameObject) {
        g_gameObjectGetTransform                   = FindNonGenericMethod(cGameObject, "get_transform", 0);
        g_gameObjectSetActive                      = FindNonGenericMethod(cGameObject, "SetActive", 1);
        g_gameObjectCreatePrimitive                = FindNonGenericMethod(cGameObject, "CreatePrimitive", 1);
        g_gameObjectGetComponentInChildrenTypeBool = FindNonGenericMethod(cGameObject, "GetComponentInChildren", 2);
        g_gameObjectAddComponentType               = FindNonGenericMethod(cGameObject, "AddComponent", 1);
    }
    g_cCollider = FindClass("UnityEngine.PhysicsModule.dll", "UnityEngine", "Collider");
    if (cTransform) {
        g_transformGetPosition    = FindNonGenericMethod(cTransform, "get_position", 0);
        g_transformSetPosition    = FindNonGenericMethod(cTransform, "set_position", 1);
        g_transformGetEulerAngles = FindNonGenericMethod(cTransform, "get_eulerAngles", 0);
        g_transformSetEulerAngles = FindNonGenericMethod(cTransform, "set_eulerAngles", 1);
        g_transformSetLocalScale  = FindNonGenericMethod(cTransform, "set_localScale", 1);
        g_transformGetParent      = FindNonGenericMethod(cTransform, "get_parent", 0);
        g_transformSetParent2     = FindNonGenericMethod(cTransform, "SetParent", 2);
        g_transformGetChildCount  = FindNonGenericMethod(cTransform, "get_childCount", 0);
        g_transformGetChild       = FindNonGenericMethod(cTransform, "GetChild", 1);
    }
    if (cObject) {
        g_objectGetName           = FindNonGenericMethod(cObject, "get_name", 0);
        g_objectSetName           = FindNonGenericMethod(cObject, "set_name", 1);
        g_objectDestroy           = FindNonGenericMethod(cObject, "Destroy", 1);
        g_objectInstantiate1      = FindNonGenericMethod(cObject, "Instantiate", 1);
        g_objectFindObjectOfType1 = FindNonGenericMethod(cObject, "FindObjectOfType", 1);
    }
    if (cCamera) {
        g_cameraWorldToScreen1   = FindNonGenericMethod(cCamera, "WorldToScreenPoint", 1);
        g_cameraWorldToViewport1 = FindNonGenericMethod(cCamera, "WorldToViewportPoint", 1);
        g_cameraGetFov           = FindNonGenericMethod(cCamera, "get_fieldOfView", 0);
        g_cameraSetFov           = FindNonGenericMethod(cCamera, "set_fieldOfView", 1);
    }

    g_cRenderer = FindClass(coreImg, "UnityEngine", "Renderer");
    if (g_cRenderer) {
        g_rendererGetMaterial = FindNonGenericMethod(g_cRenderer, "get_material", 0);
    }
    Il2CppClass* cMaterial = FindClass(coreImg, "UnityEngine", "Material");
    if (cMaterial) {
        g_materialSetColor1     = FindNonGenericMethod(cMaterial, "set_color", 1);
        g_materialEnableKeyword = FindNonGenericMethod(cMaterial, "EnableKeyword", 1);
        // Explicitly select Material.SetColor(string name, Color value) (param 0 == IL2CPP_TYPE_STRING = 0x0E)
        void* iter = nullptr;
        while (const MethodInfo* m = g_api.class_get_methods(cMaterial, &iter)) {
            if (!m->name || std::strcmp(m->name, "SetColor") != 0) continue;
            if (g_api.method_get_param_count(m) != 2 || !m->methodPointer) continue;
            const Il2CppType* p0 = g_api.method_get_param(m, 0);
            if (p0 && g_api.type_get_type(p0) == 0x0E) {
                g_materialSetColor2 = m;
                break;
            }
        }
    }
    g_cLight = FindClass(coreImg, "UnityEngine", "Light");
    if (g_cLight) {
        g_lightGetColor     = FindNonGenericMethod(g_cLight, "get_color", 0);
        g_lightSetColor     = FindNonGenericMethod(g_cLight, "set_color", 1);
        g_lightGetIntensity = FindNonGenericMethod(g_cLight, "get_intensity", 0);
        g_lightSetIntensity = FindNonGenericMethod(g_cLight, "set_intensity", 1);
    }

    g_cRectTransform = FindClass(coreImg, "UnityEngine", "RectTransform");
    if (g_cRectTransform) {
        g_rtGetAnchorMin = FindNonGenericMethod(g_cRectTransform, "get_anchorMin", 0);
        g_rtSetAnchorMin = FindNonGenericMethod(g_cRectTransform, "set_anchorMin", 1);
        g_rtGetAnchorMax = FindNonGenericMethod(g_cRectTransform, "get_anchorMax", 0);
        g_rtSetAnchorMax = FindNonGenericMethod(g_cRectTransform, "set_anchorMax", 1);
        g_rtGetOffsetMin = FindNonGenericMethod(g_cRectTransform, "get_offsetMin", 0);
        g_rtSetOffsetMin = FindNonGenericMethod(g_cRectTransform, "set_offsetMin", 1);
        g_rtGetOffsetMax = FindNonGenericMethod(g_cRectTransform, "get_offsetMax", 0);
        g_rtSetOffsetMax = FindNonGenericMethod(g_cRectTransform, "set_offsetMax", 1);
        g_rtSetPivot     = FindNonGenericMethod(g_cRectTransform, "set_pivot", 1);
        g_rtGetRect      = FindNonGenericMethod(g_cRectTransform, "get_rect", 0);
    }
    g_cGridLayout = FindClass("UnityEngine.UI.dll", "UnityEngine.UI", "GridLayoutGroup");
    if (g_cGridLayout) {
        g_gridGetCellSize        = FindNonGenericMethod(g_cGridLayout, "get_cellSize", 0);
        g_gridSetCellSize        = FindNonGenericMethod(g_cGridLayout, "set_cellSize", 1);
        g_gridGetSpacing         = FindNonGenericMethod(g_cGridLayout, "get_spacing", 0);
        g_gridSetSpacing         = FindNonGenericMethod(g_cGridLayout, "set_spacing", 1);
        g_gridGetConstraint      = FindNonGenericMethod(g_cGridLayout, "get_constraint", 0);
        g_gridSetConstraint      = FindNonGenericMethod(g_cGridLayout, "set_constraint", 1);
        g_gridGetConstraintCount = FindNonGenericMethod(g_cGridLayout, "get_constraintCount", 0);
        g_gridSetConstraintCount = FindNonGenericMethod(g_cGridLayout, "set_constraintCount", 1);
    }
    Il2CppClass* cLayoutGrp = FindClass("UnityEngine.UI.dll", "UnityEngine.UI", "LayoutGroup");
    if (cLayoutGrp) {
        g_layoutGetChildAlign = FindNonGenericMethod(cLayoutGrp, "get_childAlignment", 0);
        g_layoutSetChildAlign = FindNonGenericMethod(cLayoutGrp, "set_childAlignment", 1);
    }

    g_cCursor = FindClass(coreImg, "UnityEngine", "Cursor");
    if (g_cCursor) {
        g_cursorSetLockState = FindNonGenericMethod(g_cCursor, "set_lockState", 1);
        g_cursorSetVisible   = FindNonGenericMethod(g_cCursor, "set_visible", 1);
    }

    g_cTmpText = FindClass("Unity.TextMeshPro.dll", "TMPro", "TMP_Text");
    if (g_cTmpText) {
        g_tmpSetText        = FindNonGenericMethod(g_cTmpText, "set_text", 1);
        g_tmpSetFontSize    = FindNonGenericMethod(g_cTmpText, "set_fontSize", 1);
        g_tmpSetAutoSize    = FindNonGenericMethod(g_cTmpText, "set_enableAutoSizing", 1);
        g_tmpSetFontSizeMin = FindNonGenericMethod(g_cTmpText, "set_fontSizeMin", 1);
        g_tmpSetFontSizeMax = FindNonGenericMethod(g_cTmpText, "set_fontSizeMax", 1);
    }
    g_cLocalizeStringEvent = FindClass("Unity.Localization.dll",
                                       "UnityEngine.Localization.Components",
                                       "LocalizeStringEvent");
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
    ok &= Resolve(mod, g_api.class_get_methods,          "il2cpp_class_get_methods");
    ok &= Resolve(mod, g_api.class_get_field_from_name,  "il2cpp_class_get_field_from_name");
    ok &= Resolve(mod, g_api.class_get_type,             "il2cpp_class_get_type");
    ok &= Resolve(mod, g_api.type_get_object,            "il2cpp_type_get_object");
    ok &= Resolve(mod, g_api.method_is_generic,          "il2cpp_method_is_generic");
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
    ok &= Resolve(mod, g_api.string_chars,               "il2cpp_string_chars");
    ok &= Resolve(mod, g_api.string_length,              "il2cpp_string_length");
    ok &= Resolve(mod, g_api.object_get_class,           "il2cpp_object_get_class");
    ok &= Resolve(mod, g_api.class_get_name,             "il2cpp_class_get_name");

    if (!ok) {
        log::Error("Failed to resolve required IL2CPP exports from GameAssembly.dll");
        return false;
    }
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

const MethodInfo* FindNonGenericMethod(Il2CppClass* klass, const char* name, int argCount) {
    if (!klass || !name || !g_api.class_get_methods) return nullptr;
    void* iter = nullptr;
    while (const MethodInfo* m = g_api.class_get_methods(klass, &iter)) {
        if (!m->name || std::strcmp(m->name, name) != 0) continue;
        if (static_cast<int>(g_api.method_get_param_count(m)) != argCount) continue;
        if (g_api.method_is_generic && g_api.method_is_generic(m)) continue;
        if (!m->methodPointer) continue;
        return m;
    }
    return FindMethod(klass, name, argCount);
}

Il2CppFieldInfo* FindField(Il2CppClass* klass, const char* name) {
    if (!klass || !name) return nullptr;
    return g_api.class_get_field_from_name(klass, name);
}

Il2CppObject* GetSystemTypeObject(Il2CppClass* klass) {
    if (!klass || !g_api.class_get_type || !g_api.type_get_object) return nullptr;
    const Il2CppType* t = g_api.class_get_type(klass);
    return t ? g_api.type_get_object(t) : nullptr;
}

std::string Il2CppStringToUtf8(Il2CppString* str) {
    if (!str || !g_api.string_chars || !g_api.string_length) return {};
    int32_t len = g_api.string_length(str);
    if (len <= 0) return {};
    const wchar_t* wchars = g_api.string_chars(str);
    if (!wchars) return {};

    int utf8Len = WideCharToMultiByte(CP_UTF8, 0, wchars, len, nullptr, 0, nullptr, nullptr);
    if (utf8Len <= 0) return {};
    std::string out(static_cast<size_t>(utf8Len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wchars, len, out.data(), utf8Len, nullptr, nullptr);
    return out;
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

std::string GetObjectName(Il2CppObject* unityObj) {
    EnsureUnityHelpers();
    if (!unityObj || !g_objectGetName || !g_objectGetName->methodPointer) return {};
    using FnGetName = Il2CppString* (*)(Il2CppObject*, const MethodInfo*);
    auto fn = reinterpret_cast<FnGetName>(g_objectGetName->methodPointer);
    return Il2CppStringToUtf8(fn(unityObj, g_objectGetName));
}

void SetObjectName(Il2CppObject* unityObj, const char* name) {
    EnsureUnityHelpers();
    if (!unityObj || !name || !g_objectSetName || !g_objectSetName->methodPointer) return;
    using FnSetName = void (*)(Il2CppObject*, Il2CppString*, const MethodInfo*);
    auto fn = reinterpret_cast<FnSetName>(g_objectSetName->methodPointer);
    fn(unityObj, g_api.string_new(name), g_objectSetName);
}

Il2CppObject* GetComponentGameObject(Il2CppObject* component) {
    EnsureUnityHelpers();
    if (!component || !g_componentGetGameObject || !g_componentGetGameObject->methodPointer) return nullptr;
    using FnGetGo = Il2CppObject* (*)(Il2CppObject*, const MethodInfo*);
    auto fn = reinterpret_cast<FnGetGo>(g_componentGetGameObject->methodPointer);
    return fn(component, g_componentGetGameObject);
}

Il2CppObject* GetComponentTransform(Il2CppObject* component) {
    EnsureUnityHelpers();
    if (!component || !g_componentGetTransform || !g_componentGetTransform->methodPointer) return nullptr;
    using FnGetTf = Il2CppObject* (*)(Il2CppObject*, const MethodInfo*);
    auto fn = reinterpret_cast<FnGetTf>(g_componentGetTransform->methodPointer);
    return fn(component, g_componentGetTransform);
}

Il2CppObject* GetGameObjectTransform(Il2CppObject* gameObject) {
    EnsureUnityHelpers();
    if (!gameObject || !g_gameObjectGetTransform || !g_gameObjectGetTransform->methodPointer) return nullptr;
    using FnGetTf = Il2CppObject* (*)(Il2CppObject*, const MethodInfo*);
    auto fn = reinterpret_cast<FnGetTf>(g_gameObjectGetTransform->methodPointer);
    return fn(gameObject, g_gameObjectGetTransform);
}

Il2CppObject* GetTransformParent(Il2CppObject* transform) {
    EnsureUnityHelpers();
    if (!transform || !g_transformGetParent || !g_transformGetParent->methodPointer) return nullptr;
    using FnGetParent = Il2CppObject* (*)(Il2CppObject*, const MethodInfo*);
    auto fn = reinterpret_cast<FnGetParent>(g_transformGetParent->methodPointer);
    return fn(transform, g_transformGetParent);
}

void SetTransformParent(Il2CppObject* transform, Il2CppObject* parent, bool worldPositionStays) {
    EnsureUnityHelpers();
    if (!transform || !g_transformSetParent2 || !g_transformSetParent2->methodPointer) return;
    using FnSetParent = void (*)(Il2CppObject*, Il2CppObject*, bool, const MethodInfo*);
    auto fn = reinterpret_cast<FnSetParent>(g_transformSetParent2->methodPointer);
    fn(transform, parent, worldPositionStays, g_transformSetParent2);
}

int32_t GetTransformChildCount(Il2CppObject* transform) {
    EnsureUnityHelpers();
    if (!transform || !g_transformGetChildCount || !g_transformGetChildCount->methodPointer) return 0;
    using FnCount = int32_t (*)(Il2CppObject*, const MethodInfo*);
    auto fn = reinterpret_cast<FnCount>(g_transformGetChildCount->methodPointer);
    return fn(transform, g_transformGetChildCount);
}

Il2CppObject* GetTransformChild(Il2CppObject* transform, int32_t index) {
    EnsureUnityHelpers();
    if (!transform || !g_transformGetChild || !g_transformGetChild->methodPointer) return nullptr;
    using FnChild = Il2CppObject* (*)(Il2CppObject*, int32_t, const MethodInfo*);
    auto fn = reinterpret_cast<FnChild>(g_transformGetChild->methodPointer);
    return fn(transform, index, g_transformGetChild);
}

void SetGameObjectActive(Il2CppObject* gameObject, bool active) {
    EnsureUnityHelpers();
    if (!gameObject || !g_gameObjectSetActive || !g_gameObjectSetActive->methodPointer) return;
    using FnSetActive = void (*)(Il2CppObject*, bool, const MethodInfo*);
    auto fn = reinterpret_cast<FnSetActive>(g_gameObjectSetActive->methodPointer);
    fn(gameObject, active, g_gameObjectSetActive);
}

Il2CppObject* GetComponentInChildrenByClass(Il2CppObject* gameObject, Il2CppClass* klass, bool includeInactive) {
    EnsureUnityHelpers();
    if (!gameObject || !klass || !g_gameObjectGetComponentInChildrenTypeBool ||
        !g_gameObjectGetComponentInChildrenTypeBool->methodPointer) {
        return nullptr;
    }
    Il2CppObject* sysType = GetSystemTypeObject(klass);
    if (!sysType) return nullptr;
    using FnGetComp = Il2CppObject* (*)(Il2CppObject*, Il2CppObject*, bool, const MethodInfo*);
    auto fn = reinterpret_cast<FnGetComp>(g_gameObjectGetComponentInChildrenTypeBool->methodPointer);
    return fn(gameObject, sysType, includeInactive, g_gameObjectGetComponentInChildrenTypeBool);
}

Il2CppObject* FindObjectOfTypeByClass(Il2CppClass* klass) {
    EnsureUnityHelpers();
    if (!klass || !g_objectFindObjectOfType1 || !g_objectFindObjectOfType1->methodPointer) return nullptr;
    Il2CppObject* sysType = GetSystemTypeObject(klass);
    if (!sysType) return nullptr;
    using FnFind = Il2CppObject* (*)(Il2CppObject*, const MethodInfo*);
    auto fn = reinterpret_cast<FnFind>(g_objectFindObjectOfType1->methodPointer);
    return fn(sysType, g_objectFindObjectOfType1);
}

Il2CppObject* CloneUnityObject(Il2CppObject* original) {
    EnsureUnityHelpers();
    if (!original || !g_objectInstantiate1 || !g_objectInstantiate1->methodPointer) return nullptr;
    using FnInst = Il2CppObject* (*)(Il2CppObject*, const MethodInfo*);
    auto fn = reinterpret_cast<FnInst>(g_objectInstantiate1->methodPointer);
    return fn(original, g_objectInstantiate1);
}

void DestroyUnityObject(Il2CppObject* obj) {
    EnsureUnityHelpers();
    if (!obj || !g_objectDestroy || !g_objectDestroy->methodPointer) return;
    using FnDestroy = void (*)(Il2CppObject*, const MethodInfo*);
    auto destroyFn = reinterpret_cast<FnDestroy>(g_objectDestroy->methodPointer);
    destroyFn(obj, g_objectDestroy);
}

Il2CppObject* CloneNativeMegabonkButton(Il2CppObject* templateGo,
                                        const char* internalName,
                                        const char* labelText,
                                        Il2CppObject* parentTf) {
    EnsureUnityHelpers();
    if (!templateGo || !internalName || !labelText) return nullptr;

    Il2CppObject* targetParent = parentTf;
    if (!targetParent) {
        Il2CppObject* origTf = GetGameObjectTransform(templateGo);
        targetParent = GetTransformParent(origTf);
    }

    Il2CppObject* cloneGo = CloneUnityObject(templateGo);
    if (!cloneGo) return nullptr;

    Il2CppObject* cloneTf = GetGameObjectTransform(cloneGo);
    if (cloneTf && targetParent) {
        SetTransformParent(cloneTf, targetParent, false);
    }
    SetObjectName(cloneGo, internalName);
    SetGameObjectActive(cloneGo, true);

    // Strip any LocalizeStringEvent so Unity Localization never overwrites our custom button text
    if (g_cLocalizeStringEvent) {
        for (int tries = 0; tries < 4; ++tries) {
            Il2CppObject* loc = GetComponentInChildrenByClass(cloneGo, g_cLocalizeStringEvent, true);
            if (!loc) break;
            DestroyUnityObject(loc);
        }
    }

    // Set the native TextMeshPro label text
    SetNativeButtonLabel(cloneGo, labelText);

    log::Info("Cloned native Megabonk button '%s' -> label '%s'", internalName, labelText);
    return cloneGo;
}

void SetNativeButtonLabel(Il2CppObject* buttonGo, const char* labelText) {
    EnsureUnityHelpers();
    if (!buttonGo || !labelText || !g_cTmpText || !g_tmpSetText || !g_tmpSetText->methodPointer) return;
    Il2CppObject* tmp = GetComponentInChildrenByClass(buttonGo, g_cTmpText, true);
    if (tmp) {
        using FnSetText = void (*)(Il2CppObject*, Il2CppString*, const MethodInfo*);
        auto setText = reinterpret_cast<FnSetText>(g_tmpSetText->methodPointer);
        setText(tmp, g_api.string_new(labelText), g_tmpSetText);
    }
}

void SetNativeButtonFontSize(Il2CppObject* buttonGo, float minSize, float maxSize) {
    EnsureUnityHelpers();
    if (!buttonGo || !g_cTmpText) return;
    Il2CppObject* tmp = GetComponentInChildrenByClass(buttonGo, g_cTmpText, true);
    if (!tmp) return;
    using FnSetBool  = void (*)(Il2CppObject*, bool, const MethodInfo*);
    using FnSetFloat = void (*)(Il2CppObject*, float, const MethodInfo*);
    if (g_tmpSetAutoSize && g_tmpSetAutoSize->methodPointer) {
        reinterpret_cast<FnSetBool>(g_tmpSetAutoSize->methodPointer)(tmp, true, g_tmpSetAutoSize);
    }
    if (g_tmpSetFontSizeMin && g_tmpSetFontSizeMin->methodPointer) {
        reinterpret_cast<FnSetFloat>(g_tmpSetFontSizeMin->methodPointer)(tmp, minSize, g_tmpSetFontSizeMin);
    }
    if (g_tmpSetFontSizeMax && g_tmpSetFontSizeMax->methodPointer) {
        reinterpret_cast<FnSetFloat>(g_tmpSetFontSizeMax->methodPointer)(tmp, maxSize, g_tmpSetFontSizeMax);
    }
    if (g_tmpSetFontSize && g_tmpSetFontSize->methodPointer) {
        reinterpret_cast<FnSetFloat>(g_tmpSetFontSize->methodPointer)(tmp, maxSize, g_tmpSetFontSize);
    }
}

void SetRectTransformNormalizedBox(Il2CppObject* go, Vec2 anchorMin, Vec2 anchorMax) {
    EnsureUnityHelpers();
    if (!go || !g_cRectTransform) return;
    Il2CppObject* rt = GetComponentInChildrenByClass(go, g_cRectTransform, true);
    if (!rt) return;

    // Keep localScale = (1, 1, 1) so Megabonk's MyButton::Update() hover animation never
    // fights our layout or expands the button outside its exact [anchorMin .. anchorMax] box!
    using FnSetVec2 = void (*)(Il2CppObject*, Vec2, const MethodInfo*);
    if (g_rtSetPivot && g_rtSetPivot->methodPointer) {
        reinterpret_cast<FnSetVec2>(g_rtSetPivot->methodPointer)(rt, Vec2{0.5f, 0.5f}, g_rtSetPivot);
    }
    if (g_rtSetAnchorMin && g_rtSetAnchorMin->methodPointer) {
        reinterpret_cast<FnSetVec2>(g_rtSetAnchorMin->methodPointer)(rt, anchorMin, g_rtSetAnchorMin);
    }
    if (g_rtSetAnchorMax && g_rtSetAnchorMax->methodPointer) {
        reinterpret_cast<FnSetVec2>(g_rtSetAnchorMax->methodPointer)(rt, anchorMax, g_rtSetAnchorMax);
    }
    if (g_rtSetOffsetMin && g_rtSetOffsetMin->methodPointer) {
        reinterpret_cast<FnSetVec2>(g_rtSetOffsetMin->methodPointer)(rt, Vec2{0.0f, 0.0f}, g_rtSetOffsetMin);
    }
    if (g_rtSetOffsetMax && g_rtSetOffsetMax->methodPointer) {
        reinterpret_cast<FnSetVec2>(g_rtSetOffsetMax->methodPointer)(rt, Vec2{0.0f, 0.0f}, g_rtSetOffsetMax);
    }
    SetTransformLocalScale(rt, Vec3{1.0f, 1.0f, 1.0f});
}

float GetCameraFov(Il2CppObject* camera, float fallback) {
    EnsureUnityHelpers();
    if (!camera || !g_cameraGetFov || !g_cameraGetFov->methodPointer) return fallback;
    using FnGetFloat = float (*)(Il2CppObject*, const MethodInfo*);
    return reinterpret_cast<FnGetFloat>(g_cameraGetFov->methodPointer)(camera, g_cameraGetFov);
}

void SetCameraFov(Il2CppObject* camera, float fovDeg) {
    EnsureUnityHelpers();
    if (!camera || !g_cameraSetFov || !g_cameraSetFov->methodPointer) return;
    using FnSetFloat = void (*)(Il2CppObject*, float, const MethodInfo*);
    reinterpret_cast<FnSetFloat>(g_cameraSetFov->methodPointer)(camera, fovDeg, g_cameraSetFov);
}

void SetCursorUnlockedAndVisible(bool unlockedAndVisible) {
    EnsureUnityHelpers();
    if (unlockedAndVisible) {
        if (g_cursorSetLockState && g_cursorSetLockState->methodPointer) {
            using FnSetLock = void (*)(int32_t, const MethodInfo*);
            reinterpret_cast<FnSetLock>(g_cursorSetLockState->methodPointer)(0, g_cursorSetLockState); // CursorLockMode.None
        }
        if (g_cursorSetVisible && g_cursorSetVisible->methodPointer) {
            using FnSetVis = void (*)(bool, const MethodInfo*);
            reinterpret_cast<FnSetVis>(g_cursorSetVisible->methodPointer)(true, g_cursorSetVisible);
        }
    }
}

bool GetTransformWorldPosition(Il2CppObject* transform, Vec3& outPos, float& outYawDeg) {
    EnsureUnityHelpers();
    if (!transform || !g_transformGetPosition || !g_transformGetPosition->methodPointer) return false;
    using FnGetVec3 = Vec3 (*)(Il2CppObject*, const MethodInfo*);
    auto getPos = reinterpret_cast<FnGetVec3>(g_transformGetPosition->methodPointer);
    outPos = getPos(transform, g_transformGetPosition);

    if (g_transformGetEulerAngles && g_transformGetEulerAngles->methodPointer) {
        auto getEuler = reinterpret_cast<FnGetVec3>(g_transformGetEulerAngles->methodPointer);
        Vec3 euler = getEuler(transform, g_transformGetEulerAngles);
        outYawDeg = euler.y;
    }
    return true;
}

bool GetComponentWorldPosition(Il2CppObject* component, Vec3& outPos, float& outYawDeg) {
    Il2CppObject* tf = GetComponentTransform(component);
    return GetTransformWorldPosition(tf, outPos, outYawDeg);
}

void SetTransformWorldPosition(Il2CppObject* transform, const Vec3& pos, float yawDeg) {
    EnsureUnityHelpers();
    if (!transform) return;
    using FnSetVec3 = void (*)(Il2CppObject*, Vec3, const MethodInfo*);
    if (g_transformSetPosition && g_transformSetPosition->methodPointer) {
        auto setPos = reinterpret_cast<FnSetVec3>(g_transformSetPosition->methodPointer);
        setPos(transform, pos, g_transformSetPosition);
    }
    if (g_transformSetEulerAngles && g_transformSetEulerAngles->methodPointer) {
        auto setEuler = reinterpret_cast<FnSetVec3>(g_transformSetEulerAngles->methodPointer);
        setEuler(transform, Vec3{0.0f, yawDeg, 0.0f}, g_transformSetEulerAngles);
    }
}

void SetTransformWorldEuler(Il2CppObject* transform, const Vec3& eulerDeg) {
    EnsureUnityHelpers();
    if (!transform || !g_transformSetEulerAngles || !g_transformSetEulerAngles->methodPointer) return;
    using FnSetVec3 = void (*)(Il2CppObject*, Vec3, const MethodInfo*);
    auto setEuler = reinterpret_cast<FnSetVec3>(g_transformSetEulerAngles->methodPointer);
    setEuler(transform, eulerDeg, g_transformSetEulerAngles);
}

void SetTransformLocalScale(Il2CppObject* transform, const Vec3& scale) {
    EnsureUnityHelpers();
    if (!transform || !g_transformSetLocalScale || !g_transformSetLocalScale->methodPointer) return;
    using FnSetVec3 = void (*)(Il2CppObject*, Vec3, const MethodInfo*);
    auto setScale = reinterpret_cast<FnSetVec3>(g_transformSetLocalScale->methodPointer);
    setScale(transform, scale, g_transformSetLocalScale);
}

void TransformLookAt(Il2CppObject* transform, const Vec3& worldTarget) {
    EnsureUnityHelpers();
    if (!transform) return;
    Vec3 curPos{};
    float curYaw = 0.0f;
    if (!GetTransformWorldPosition(transform, curPos, curYaw)) return;

    float dx = worldTarget.x - curPos.x;
    float dy = worldTarget.y - curPos.y;
    float dz = worldTarget.z - curPos.z;
    float horiz = std::sqrt(dx * dx + dz * dz);
    if (horiz < 0.0001f) return;

    constexpr float kRadToDeg = 57.2957795f;
    float yawDeg = std::atan2(dx, dz) * kRadToDeg;
    float pitchDeg = -std::atan2(dy, horiz) * kRadToDeg;
    SetTransformWorldEuler(transform, Vec3{pitchDeg, yawDeg, 0.0f});
}

void SetObjectWorldPosition(Il2CppObject* gameObject, const Vec3& pos, float yawDeg) {
    Il2CppObject* tf = GetGameObjectTransform(gameObject);
    if (!tf) return;
    SetTransformWorldPosition(tf, pos, yawDeg);
}

Il2CppObject* CreateColoredPrimitive(int32_t primitiveType, const char* name,
                                     const Vec3& pos, const Vec3& eulerDeg, const Vec3& scale,
                                     const UnityColor& color, bool emissive) {
    EnsureUnityHelpers();
    if (!g_gameObjectCreatePrimitive || !g_gameObjectCreatePrimitive->methodPointer) return nullptr;
    using FnCreatePrimitive = Il2CppObject* (*)(int32_t, const MethodInfo*);
    auto createFn = reinterpret_cast<FnCreatePrimitive>(g_gameObjectCreatePrimitive->methodPointer);
    Il2CppObject* go = createFn(primitiveType, g_gameObjectCreatePrimitive);
    if (!go) return nullptr;

    if (name) SetObjectName(go, name);

    // Strip collider safely using UnityEngine.Collider's real System.Type*
    if (g_cCollider) {
        Il2CppObject* col = GetComponentInChildrenByClass(go, g_cCollider, true);
        if (col) DestroyUnityObject(col);
    }

    Il2CppObject* tf = GetGameObjectTransform(go);
    if (tf) {
        using FnSetVec3 = void (*)(Il2CppObject*, Vec3, const MethodInfo*);
        if (g_transformSetPosition && g_transformSetPosition->methodPointer) {
            reinterpret_cast<FnSetVec3>(g_transformSetPosition->methodPointer)(tf, pos, g_transformSetPosition);
        }
        SetTransformWorldEuler(tf, eulerDeg);
        SetTransformLocalScale(tf, scale);
    }

    // Apply stylized color & optional emission glow directly on the Renderer's Material
    if (g_cRenderer && g_rendererGetMaterial && g_rendererGetMaterial->methodPointer) {
        Il2CppObject* rend = GetComponentInChildrenByClass(go, g_cRenderer, true);
        if (rend) {
            using FnGetMat = Il2CppObject* (*)(Il2CppObject*, const MethodInfo*);
            Il2CppObject* mat = reinterpret_cast<FnGetMat>(g_rendererGetMaterial->methodPointer)(rend, g_rendererGetMaterial);
            if (mat) {
                if (g_materialSetColor1 && g_materialSetColor1->methodPointer) {
                    using FnSetCol1 = void (*)(Il2CppObject*, UnityColor, const MethodInfo*);
                    reinterpret_cast<FnSetCol1>(g_materialSetColor1->methodPointer)(mat, color, g_materialSetColor1);
                }
                if (g_materialSetColor2 && g_materialSetColor2->methodPointer) {
                    using FnSetCol2 = void (*)(Il2CppObject*, Il2CppString*, UnityColor, const MethodInfo*);
                    auto setCol2 = reinterpret_cast<FnSetCol2>(g_materialSetColor2->methodPointer);
                    setCol2(mat, g_api.string_new("_BaseColor"), color, g_materialSetColor2);
                    if (emissive) {
                        if (g_materialEnableKeyword && g_materialEnableKeyword->methodPointer) {
                            using FnEnableKw = void (*)(Il2CppObject*, Il2CppString*, const MethodInfo*);
                            reinterpret_cast<FnEnableKw>(g_materialEnableKeyword->methodPointer)(
                                mat, g_api.string_new("_EMISSION"), g_materialEnableKeyword);
                        }
                        UnityColor glow{color.r * 2.2f, color.g * 2.2f, color.b * 2.2f, 1.0f};
                        setCol2(mat, g_api.string_new("_EmissionColor"), glow, g_materialSetColor2);
                    }
                }
            }
        }
    }
    return go;
}

Il2CppObject* AddPointLightToObject(Il2CppObject* gameObject, const UnityColor& color, float intensity) {
    EnsureUnityHelpers();
    if (!gameObject || !g_cLight || !g_gameObjectAddComponentType || !g_gameObjectAddComponentType->methodPointer) {
        return nullptr;
    }
    Il2CppObject* lightType = GetSystemTypeObject(g_cLight);
    if (!lightType) return nullptr;
    using FnAddComp = Il2CppObject* (*)(Il2CppObject*, Il2CppObject*, const MethodInfo*);
    Il2CppObject* lightComp = reinterpret_cast<FnAddComp>(g_gameObjectAddComponentType->methodPointer)(
        gameObject, lightType, g_gameObjectAddComponentType);
    if (lightComp) {
        SetLightColorAndIntensity(lightComp, color, intensity);
    }
    return lightComp;
}

bool GetLightColorAndIntensity(Il2CppObject* lightComp, UnityColor& outColor, float& outIntensity) {
    EnsureUnityHelpers();
    if (!lightComp || !g_lightGetColor || !g_lightGetIntensity) return false;
    using FnGetCol = UnityColor (*)(Il2CppObject*, const MethodInfo*);
    using FnGetInt = float (*)(Il2CppObject*, const MethodInfo*);
    outColor = reinterpret_cast<FnGetCol>(g_lightGetColor->methodPointer)(lightComp, g_lightGetColor);
    outIntensity = reinterpret_cast<FnGetInt>(g_lightGetIntensity->methodPointer)(lightComp, g_lightGetIntensity);
    return true;
}

void SetLightColorAndIntensity(Il2CppObject* lightComp, const UnityColor& color, float intensity) {
    EnsureUnityHelpers();
    if (!lightComp) return;
    if (g_lightSetColor && g_lightSetColor->methodPointer) {
        using FnSetCol = void (*)(Il2CppObject*, UnityColor, const MethodInfo*);
        reinterpret_cast<FnSetCol>(g_lightSetColor->methodPointer)(lightComp, color, g_lightSetColor);
    }
    if (g_lightSetIntensity && g_lightSetIntensity->methodPointer) {
        using FnSetInt = void (*)(Il2CppObject*, float, const MethodInfo*);
        reinterpret_cast<FnSetInt>(g_lightSetIntensity->methodPointer)(lightComp, intensity, g_lightSetIntensity);
    }
}

Il2CppObject* CreateRemoteMarkerObject(const char* name, const Vec3& pos) {
    EnsureUnityHelpers();
    if (!g_gameObjectCreatePrimitive || !g_gameObjectCreatePrimitive->methodPointer) {
        return nullptr;
    }
    using FnCreatePrimitive = Il2CppObject* (*)(int32_t, const MethodInfo*);
    auto createFn = reinterpret_cast<FnCreatePrimitive>(g_gameObjectCreatePrimitive->methodPointer);
    Il2CppObject* go = createFn(1, g_gameObjectCreatePrimitive); // PrimitiveType::Capsule
    if (!go) return nullptr;

    SetObjectName(go, name ? name : "MBCoop_RemoteAvatar");

    // Remove Collider safely using UnityEngine.Collider's real System.Type*
    if (g_cCollider) {
        Il2CppObject* col = GetComponentInChildrenByClass(go, g_cCollider, true);
        if (col) DestroyUnityObject(col);
    }

    Il2CppObject* tf = GetGameObjectTransform(go);
    if (tf && g_transformSetLocalScale && g_transformSetLocalScale->methodPointer) {
        using FnSetVec3 = void (*)(Il2CppObject*, Vec3, const MethodInfo*);
        auto setScale = reinterpret_cast<FnSetVec3>(g_transformSetLocalScale->methodPointer);
        setScale(tf, Vec3{0.85f, 1.0f, 0.85f}, g_transformSetLocalScale);
    }
    SetObjectWorldPosition(go, Vec3{pos.x, pos.y + 1.0f, pos.z}, 0.0f);
    return go;
}

bool CameraWorldToScreenPoint(Il2CppObject* camera, const Vec3& worldPos, Vec3& outScreen) {
    EnsureUnityHelpers();
    if (!camera || !g_cameraWorldToScreen1 || !g_cameraWorldToScreen1->methodPointer) return false;
    using FnW2S = Vec3 (*)(Il2CppObject*, Vec3, const MethodInfo*);
    auto fn = reinterpret_cast<FnW2S>(g_cameraWorldToScreen1->methodPointer);
    outScreen = fn(camera, worldPos, g_cameraWorldToScreen1);
    return outScreen.z > 0.0f;
}

bool CameraWorldToViewportPoint(Il2CppObject* camera, const Vec3& worldPos, Vec3& outViewport) {
    EnsureUnityHelpers();
    if (!camera || !g_cameraWorldToViewport1 || !g_cameraWorldToViewport1->methodPointer) return false;
    using FnW2V = Vec3 (*)(Il2CppObject*, Vec3, const MethodInfo*);
    auto fn = reinterpret_cast<FnW2V>(g_cameraWorldToViewport1->methodPointer);
    outViewport = fn(camera, worldPos, g_cameraWorldToViewport1);
    return outViewport.z > 0.0f;
}

bool DockGridAsBottomSingleRow(Il2CppObject* gridGo, Il2CppObject* targetCanvasTf, SavedRectLayout& outSaved) {
    EnsureUnityHelpers();
    if (!gridGo || !targetCanvasTf || !g_cRectTransform) return false;

    Il2CppObject* rt = GetComponentInChildrenByClass(gridGo, g_cRectTransform, true);
    if (!rt) return false;

    using FnGetVec2 = Vec2 (*)(Il2CppObject*, const MethodInfo*);
    using FnSetVec2 = void (*)(Il2CppObject*, Vec2, const MethodInfo*);
    using FnGetInt  = int32_t (*)(Il2CppObject*, const MethodInfo*);
    using FnSetInt  = void (*)(Il2CppObject*, int32_t, const MethodInfo*);

    outSaved.valid = true;
    outSaved.origParent = GetTransformParent(rt);
    if (g_rtGetAnchorMin) outSaved.anchorMin = reinterpret_cast<FnGetVec2>(g_rtGetAnchorMin->methodPointer)(rt, g_rtGetAnchorMin);
    if (g_rtGetAnchorMax) outSaved.anchorMax = reinterpret_cast<FnGetVec2>(g_rtGetAnchorMax->methodPointer)(rt, g_rtGetAnchorMax);
    if (g_rtGetOffsetMin) outSaved.offsetMin = reinterpret_cast<FnGetVec2>(g_rtGetOffsetMin->methodPointer)(rt, g_rtGetOffsetMin);
    if (g_rtGetOffsetMax) outSaved.offsetMax = reinterpret_cast<FnGetVec2>(g_rtGetOffsetMax->methodPointer)(rt, g_rtGetOffsetMax);

    // Reparent onto the main Canvas and anchor into one large, clean bottom row (never blocks campfire!)
    SetTransformParent(rt, targetCanvasTf, false);
    if (g_rtSetAnchorMin) reinterpret_cast<FnSetVec2>(g_rtSetAnchorMin->methodPointer)(rt, Vec2{0.015f, 0.015f}, g_rtSetAnchorMin);
    if (g_rtSetAnchorMax) reinterpret_cast<FnSetVec2>(g_rtSetAnchorMax->methodPointer)(rt, Vec2{0.985f, 0.165f}, g_rtSetAnchorMax);
    if (g_rtSetOffsetMin) reinterpret_cast<FnSetVec2>(g_rtSetOffsetMin->methodPointer)(rt, Vec2{0.0f, 0.0f}, g_rtSetOffsetMin);
    if (g_rtSetOffsetMax) reinterpret_cast<FnSetVec2>(g_rtSetOffsetMax->methodPointer)(rt, Vec2{0.0f, 0.0f}, g_rtSetOffsetMax);
    SetTransformLocalScale(rt, Vec3{1.0f, 1.0f, 1.0f});

    // Auto-calculate generous portrait tile size from Canvas width & character count so tiles are large
    // and cleanly spaced in 1 single horizontal row without overflowing or overlapping!
    float canvasW = 1920.0f;
    float canvasH = 1080.0f;
    if (g_rtGetRect && g_rtGetRect->methodPointer) {
        Il2CppObject* canvasGo = GetComponentGameObject(targetCanvasTf);
        Il2CppObject* canvasRt = canvasGo ? GetComponentInChildrenByClass(canvasGo, g_cRectTransform, true) : nullptr;
        if (canvasRt) {
            using FnGetRect = UnityRect (*)(Il2CppObject*, const MethodInfo*);
            UnityRect r = reinterpret_cast<FnGetRect>(g_rtGetRect->methodPointer)(canvasRt, g_rtGetRect);
            if (r.width > 400.0f && r.height > 300.0f) {
                canvasW = r.width;
                canvasH = r.height;
            }
        }
    }
    int32_t tileCount = GetTransformChildCount(rt);
    if (tileCount < 10) tileCount = 21;
    float rowW = canvasW * 0.96f;
    float rowH = canvasH * 0.145f;
    float spacingX = 7.0f;
    float cellByW = (rowW - spacingX * static_cast<float>(tileCount - 1)) / static_cast<float>(tileCount);
    float cell = (cellByW < rowH) ? cellByW : rowH;
    if (cell < 52.0f) cell = 52.0f;
    if (cell > 110.0f) cell = 110.0f;

    // Reconfigure GridLayoutGroup into 1 single centered horizontal row of large Megabonk portrait tiles
    if (g_cGridLayout) {
        Il2CppObject* grid = GetComponentInChildrenByClass(gridGo, g_cGridLayout, true);
        if (grid) {
            outSaved.hasGrid = true;
            if (g_gridGetCellSize) outSaved.cellSize = reinterpret_cast<FnGetVec2>(g_gridGetCellSize->methodPointer)(grid, g_gridGetCellSize);
            if (g_gridGetSpacing) outSaved.spacing = reinterpret_cast<FnGetVec2>(g_gridGetSpacing->methodPointer)(grid, g_gridGetSpacing);
            if (g_gridGetConstraint) outSaved.constraint = reinterpret_cast<FnGetInt>(g_gridGetConstraint->methodPointer)(grid, g_gridGetConstraint);
            if (g_gridGetConstraintCount) outSaved.constraintCount = reinterpret_cast<FnGetInt>(g_gridGetConstraintCount->methodPointer)(grid, g_gridGetConstraintCount);
            if (g_layoutGetChildAlign) outSaved.childAlignment = reinterpret_cast<FnGetInt>(g_layoutGetChildAlign->methodPointer)(grid, g_layoutGetChildAlign);

            if (g_gridSetConstraint) reinterpret_cast<FnSetInt>(g_gridSetConstraint->methodPointer)(grid, 2, g_gridSetConstraint); // FixedRowCount
            if (g_gridSetConstraintCount) reinterpret_cast<FnSetInt>(g_gridSetConstraintCount->methodPointer)(grid, 1, g_gridSetConstraintCount);
            if (g_gridSetCellSize) reinterpret_cast<FnSetVec2>(g_gridSetCellSize->methodPointer)(grid, Vec2{cell, cell}, g_gridSetCellSize);
            if (g_gridSetSpacing) reinterpret_cast<FnSetVec2>(g_gridSetSpacing->methodPointer)(grid, Vec2{spacingX, 4.0f}, g_gridSetSpacing);
            if (g_layoutSetChildAlign) reinterpret_cast<FnSetInt>(g_layoutSetChildAlign->methodPointer)(grid, 4, g_layoutSetChildAlign); // MiddleCenter
        }
    }

    SetGameObjectActive(gridGo, true);
    log::Info("Docked native Megabonk CharacterMenu grid (%d tiles, cell=%.1fpx on %.0fx%.0f canvas)",
              tileCount, cell, canvasW, canvasH);
    return true;
}

void RestoreDockedGrid(Il2CppObject* gridGo, const SavedRectLayout& saved) {
    EnsureUnityHelpers();
    if (!gridGo || !saved.valid || !g_cRectTransform) return;

    Il2CppObject* rt = GetComponentInChildrenByClass(gridGo, g_cRectTransform, true);
    if (!rt) return;

    using FnSetVec2 = void (*)(Il2CppObject*, Vec2, const MethodInfo*);
    using FnSetInt  = void (*)(Il2CppObject*, int32_t, const MethodInfo*);

    if (saved.origParent) SetTransformParent(rt, saved.origParent, false);
    if (g_rtSetAnchorMin) reinterpret_cast<FnSetVec2>(g_rtSetAnchorMin->methodPointer)(rt, saved.anchorMin, g_rtSetAnchorMin);
    if (g_rtSetAnchorMax) reinterpret_cast<FnSetVec2>(g_rtSetAnchorMax->methodPointer)(rt, saved.anchorMax, g_rtSetAnchorMax);
    if (g_rtSetOffsetMin) reinterpret_cast<FnSetVec2>(g_rtSetOffsetMin->methodPointer)(rt, saved.offsetMin, g_rtSetOffsetMin);
    if (g_rtSetOffsetMax) reinterpret_cast<FnSetVec2>(g_rtSetOffsetMax->methodPointer)(rt, saved.offsetMax, g_rtSetOffsetMax);

    if (saved.hasGrid && g_cGridLayout) {
        Il2CppObject* grid = GetComponentInChildrenByClass(gridGo, g_cGridLayout, true);
        if (grid) {
            if (g_gridSetConstraint) reinterpret_cast<FnSetInt>(g_gridSetConstraint->methodPointer)(grid, saved.constraint, g_gridSetConstraint);
            if (g_gridSetConstraintCount) reinterpret_cast<FnSetInt>(g_gridSetConstraintCount->methodPointer)(grid, saved.constraintCount, g_gridSetConstraintCount);
            if (g_gridSetCellSize) reinterpret_cast<FnSetVec2>(g_gridSetCellSize->methodPointer)(grid, saved.cellSize, g_gridSetCellSize);
            if (g_gridSetSpacing) reinterpret_cast<FnSetVec2>(g_gridSetSpacing->methodPointer)(grid, saved.spacing, g_gridSetSpacing);
            if (g_layoutSetChildAlign) reinterpret_cast<FnSetInt>(g_layoutSetChildAlign->methodPointer)(grid, saved.childAlignment, g_layoutSetChildAlign);
        }
    }
}

} // namespace mbcoop::il2cpp
