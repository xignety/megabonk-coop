#pragma once

#include "core/coop_state.h"

#include <cstdint>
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
    IL2CPP_TYPE_BOOLEAN = 0x02,
    IL2CPP_TYPE_I4      = 0x08,
    IL2CPP_TYPE_U4      = 0x09,
    IL2CPP_TYPE_R4      = 0x0C,
    IL2CPP_TYPE_R8      = 0x0D
};

struct UnityColor {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

struct Api {
    using FnDomainGet               = Il2CppDomain* (*)();
    using FnDomainGetAssemblies     = const Il2CppAssembly** (*)(const Il2CppDomain*, size_t*);
    using FnAssemblyGetImage        = const Il2CppImage* (*)(const Il2CppAssembly*);
    using FnImageGetName            = const char* (*)(const Il2CppImage*);
    using FnClassFromName           = Il2CppClass* (*)(const Il2CppImage*, const char*, const char*);
    using FnClassGetMethodFromName  = const MethodInfo* (*)(Il2CppClass*, const char*, int);
    using FnClassGetFieldFromName   = Il2CppFieldInfo* (*)(Il2CppClass*, const char*);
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
    using FnObjectGetClass          = Il2CppClass* (*)(Il2CppObject*);
    using FnClassGetName            = const char* (*)(Il2CppClass*);

    FnDomainGet              domain_get = nullptr;
    FnDomainGetAssemblies    domain_get_assemblies = nullptr;
    FnAssemblyGetImage       assembly_get_image = nullptr;
    FnImageGetName           image_get_name = nullptr;
    FnClassFromName          class_from_name = nullptr;
    FnClassGetMethodFromName class_get_method_from_name = nullptr;
    FnClassGetFieldFromName  class_get_field_from_name = nullptr;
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
Il2CppFieldInfo* FindField(Il2CppClass* klass, const char* name);

// Safe field readers/writers that automatically handle int32 vs float types.
bool ReadPtrField(Il2CppObject* obj, Il2CppFieldInfo* field, void** outPtr);
bool ReadStaticPtrField(Il2CppFieldInfo* field, void** outPtr);
float ReadNumericField(Il2CppObject* obj, Il2CppFieldInfo* field, float fallback = 0.0f);
int32_t ReadIntField(Il2CppObject* obj, Il2CppFieldInfo* field, int32_t fallback = 0);
bool WriteIntField(Il2CppObject* obj, Il2CppFieldInfo* field, int32_t value);
bool ReadBoolField(Il2CppObject* obj, Il2CppFieldInfo* field, bool fallback = false);

// UnityEngine.CoreModule helpers (must be invoked on Unity main thread)
bool GetComponentWorldPosition(Il2CppObject* component, Vec3& outPos, float& outYawDeg);
Il2CppObject* CreateRemoteMarkerObject(const char* name, const Vec3& pos);
void SetObjectWorldPosition(Il2CppObject* gameObject, const Vec3& pos, float yawDeg);
void DestroyUnityObject(Il2CppObject* obj);
Il2CppObject* GetGameObjectTransform(Il2CppObject* gameObject);

} // namespace mbcoop::il2cpp
