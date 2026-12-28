#pragma once

#include "core/coop_state.h"

#include <cstdint>
#include <string>
#include <windows.h>

namespace mbcoop::il2cpp {

struct Il2CppDomain;
struct Il2CppAssembly;
struct Il2CppImage;
struct Il2CppClass;
struct Il2CppObject;
struct Il2CppFieldInfo;
struct Il2CppType;
struct Il2CppString;
struct Il2CppThread;

// First member in Unity IL2CPP v29 MethodInfo is always the native code pointer.
struct MethodInfo {
    void* methodPointer;
    void* virtualMethodPointer;
    void* invoker_method;
    const char* name;
    Il2CppClass* klass;
    const Il2CppType* return_type;
    const Il2CppType** parameters;
};

enum Il2CppTypeEnum : int {
    IL2CPP_TYPE_BOOLEAN   = 0x02,
    IL2CPP_TYPE_I4        = 0x08,
    IL2CPP_TYPE_U4        = 0x09,
    IL2CPP_TYPE_R4        = 0x0C,
    IL2CPP_TYPE_R8        = 0x0D,
    IL2CPP_TYPE_VALUETYPE = 0x11
};

struct UnityColor {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct UnityRect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

struct SavedRectLayout {
    bool valid = false;
    Il2CppObject* origParent = nullptr;
    Vec2 anchorMin{};
    Vec2 anchorMax{};
    Vec2 offsetMin{};
    Vec2 offsetMax{};
    bool hasGrid = false;
    Vec2 cellSize{};
    Vec2 spacing{};
    int32_t constraint = 0;
    int32_t constraintCount = 1;
    int32_t childAlignment = 0;
};

struct Api {
    using FnDomainGet               = Il2CppDomain* (*)();
    using FnDomainGetAssemblies     = const Il2CppAssembly** (*)(const Il2CppDomain*, size_t*);
    using FnAssemblyGetImage        = const Il2CppImage* (*)(const Il2CppAssembly*);
    using FnImageGetName            = const char* (*)(const Il2CppImage*);
    using FnClassFromName           = Il2CppClass* (*)(const Il2CppImage*, const char*, const char*);
    using FnClassGetMethodFromName  = const MethodInfo* (*)(Il2CppClass*, const char*, int);
    using FnClassGetMethods         = const MethodInfo* (*)(Il2CppClass*, void**);
    using FnClassGetFieldFromName   = Il2CppFieldInfo* (*)(Il2CppClass*, const char*);
    using FnClassGetType            = const Il2CppType* (*)(Il2CppClass*);
    using FnTypeGetObject           = Il2CppObject* (*)(const Il2CppType*);
    using FnMethodIsGeneric         = bool (*)(const MethodInfo*);
    using FnFieldGetOffset          = size_t (*)(Il2CppFieldInfo*);
    using FnFieldGetValue           = void (*)(Il2CppObject*, Il2CppFieldInfo*, void*);
    using FnFieldSetValue           = void (*)(Il2CppObject*, Il2CppFieldInfo*, void*);
    using FnFieldStaticGetValue     = void (*)(Il2CppFieldInfo*, void*);
    using FnFieldStaticSetValue     = void (*)(Il2CppFieldInfo*, void*);
    using FnFieldGetType            = const Il2CppType* (*)(Il2CppFieldInfo*);
    using FnTypeGetType             = int (*)(const Il2CppType*);
    using FnMethodGetParam          = const Il2CppType* (*)(const MethodInfo*, uint32_t);
    using FnMethodGetParamCount     = uint32_t (*)(const MethodInfo*);
    using FnRuntimeInvoke           = Il2CppObject* (*)(const MethodInfo*, void*, void**, Il2CppObject**);
    using FnThreadAttach            = Il2CppThread* (*)(Il2CppDomain*);
    using FnThreadDetach            = void (*)(Il2CppThread*);
    using FnStringNew               = Il2CppString* (*)(const char*);
    using FnStringChars             = const wchar_t* (*)(Il2CppString*);
    using FnStringLength            = int32_t (*)(Il2CppString*);
    using FnObjectGetClass          = Il2CppClass* (*)(Il2CppObject*);
    using FnClassGetName            = const char* (*)(Il2CppClass*);

    FnDomainGet              domain_get = nullptr;
    FnDomainGetAssemblies    domain_get_assemblies = nullptr;
    FnAssemblyGetImage       assembly_get_image = nullptr;
    FnImageGetName           image_get_name = nullptr;
    FnClassFromName          class_from_name = nullptr;
    FnClassGetMethodFromName class_get_method_from_name = nullptr;
    FnClassGetMethods        class_get_methods = nullptr;
    FnClassGetFieldFromName  class_get_field_from_name = nullptr;
    FnClassGetType           class_get_type = nullptr;
    FnTypeGetObject          type_get_object = nullptr;
    FnMethodIsGeneric        method_is_generic = nullptr;
    FnFieldGetOffset         field_get_offset = nullptr;
    FnFieldGetValue          field_get_value = nullptr;
    FnFieldSetValue          field_set_value = nullptr;
    FnFieldStaticGetValue    field_static_get_value = nullptr;
    FnFieldStaticSetValue    field_static_set_value = nullptr;
    FnFieldGetType           field_get_type = nullptr;
    FnTypeGetType            type_get_type = nullptr;
    FnMethodGetParam         method_get_param = nullptr;
    FnMethodGetParamCount    method_get_param_count = nullptr;
    FnRuntimeInvoke          runtime_invoke = nullptr;
    FnThreadAttach           thread_attach = nullptr;
    FnThreadDetach           thread_detach = nullptr;
    FnStringNew              string_new = nullptr;
    FnStringChars            string_chars = nullptr;
    FnStringLength           string_length = nullptr;
    FnObjectGetClass         object_get_class = nullptr;
    FnClassGetName           class_get_name = nullptr;

    HMODULE gameAssembly = nullptr;
    bool initialized = false;
};

Api& GetApi();
bool Initialize();

const Il2CppImage* FindImage(const char* imageName);
Il2CppClass* FindClass(const char* imageName, const char* namespaze, const char* name);
const MethodInfo* FindMethod(Il2CppClass* klass, const char* name, int argCount);
const MethodInfo* FindNonGenericMethod(Il2CppClass* klass, const char* name, int argCount);
Il2CppFieldInfo* FindField(Il2CppClass* klass, const char* name);
Il2CppObject* GetSystemTypeObject(Il2CppClass* klass);
std::string Il2CppStringToUtf8(Il2CppString* str);

// Safe field readers/writers
bool ReadPtrField(Il2CppObject* obj, Il2CppFieldInfo* field, void** outPtr);
bool ReadStaticPtrField(Il2CppFieldInfo* field, void** outPtr);
float ReadNumericField(Il2CppObject* obj, Il2CppFieldInfo* field, float fallback = 0.0f);
int32_t ReadIntField(Il2CppObject* obj, Il2CppFieldInfo* field, int32_t fallback = 0);
bool WriteIntField(Il2CppObject* obj, Il2CppFieldInfo* field, int32_t value);
bool ReadBoolField(Il2CppObject* obj, Il2CppFieldInfo* field, bool fallback = false);

// UnityEngine / UI / TextMeshPro native helpers (call strictly on Unity main thread)
std::string GetObjectName(Il2CppObject* unityObj);
void SetObjectName(Il2CppObject* unityObj, const char* name);
Il2CppObject* GetComponentGameObject(Il2CppObject* component);
Il2CppObject* GetComponentTransform(Il2CppObject* component);
Il2CppObject* GetGameObjectTransform(Il2CppObject* gameObject);
Il2CppObject* GetTransformParent(Il2CppObject* transform);
void SetTransformParent(Il2CppObject* transform, Il2CppObject* parent, bool worldPositionStays);
int32_t GetTransformChildCount(Il2CppObject* transform);
Il2CppObject* GetTransformChild(Il2CppObject* transform, int32_t index);
void SetGameObjectActive(Il2CppObject* gameObject, bool active);
Il2CppObject* GetComponentInChildrenByClass(Il2CppObject* gameObject, Il2CppClass* klass, bool includeInactive = true);
Il2CppObject* FindObjectOfTypeByClass(Il2CppClass* klass);
Il2CppObject* CloneUnityObject(Il2CppObject* original);
void DestroyUnityObject(Il2CppObject* obj);

// Clones an existing native Megabonk UI button GameObject into parentTf (or same parent),
// strips Unity Localization so label never reverts, renames it, and sets its TMP_Text label.
Il2CppObject* CloneNativeMegabonkButton(Il2CppObject* templateGo,
                                        const char* internalName,
                                        const char* labelText,
                                        Il2CppObject* parentTf = nullptr);
void SetNativeButtonLabel(Il2CppObject* buttonGo, const char* labelText);
void SetNativeButtonFontSize(Il2CppObject* buttonGo, float minSize, float maxSize);
void SetRectTransformNormalizedBox(Il2CppObject* go, Vec2 anchorMin, Vec2 anchorMax);
void SetCursorUnlockedAndVisible(bool unlockedAndVisible);
float GetCameraFov(Il2CppObject* camera, float fallback = 60.0f);
void SetCameraFov(Il2CppObject* camera, float fovDeg);

// Transform, Camera, Light & 3D Primitive helpers
bool GetComponentWorldPosition(Il2CppObject* component, Vec3& outPos, float& outYawDeg);
bool GetTransformWorldPosition(Il2CppObject* transform, Vec3& outPos, float& outYawDeg);
void SetTransformWorldPosition(Il2CppObject* transform, const Vec3& pos, float yawDeg);
void SetTransformWorldEuler(Il2CppObject* transform, const Vec3& eulerDeg);
void SetTransformLocalScale(Il2CppObject* transform, const Vec3& scale);
void TransformLookAt(Il2CppObject* transform, const Vec3& worldTarget);
void SetObjectWorldPosition(Il2CppObject* gameObject, const Vec3& pos, float yawDeg);
Il2CppObject* CreateRemoteMarkerObject(const char* name, const Vec3& pos);
Il2CppObject* CreateColoredPrimitive(int32_t primitiveType, const char* name,
                                     const Vec3& pos, const Vec3& eulerDeg, const Vec3& scale,
                                     const UnityColor& color, bool emissive = false);
Il2CppObject* AddPointLightToObject(Il2CppObject* gameObject, const UnityColor& color, float intensity);
bool GetLightColorAndIntensity(Il2CppObject* lightComp, UnityColor& outColor, float& outIntensity);
void SetLightColorAndIntensity(Il2CppObject* lightComp, const UnityColor& color, float intensity);
bool CameraWorldToScreenPoint(Il2CppObject* camera, const Vec3& worldPos, Vec3& outScreen);
bool CameraWorldToViewportPoint(Il2CppObject* camera, const Vec3& worldPos, Vec3& outViewport);

// Native RectTransform & GridLayoutGroup docking (for moving Megabonk's real CharacterMenu row to bottom)
bool DockGridAsBottomSingleRow(Il2CppObject* gridGo, Il2CppObject* targetCanvasTf, SavedRectLayout& outSaved);
void RestoreDockedGrid(Il2CppObject* gridGo, const SavedRectLayout& saved);

} // namespace mbcoop::il2cpp
