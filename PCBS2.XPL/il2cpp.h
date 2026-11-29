#pragma once
#include <windows.h>
#include <cstdint>
#include <string>

struct Il2CppDomain;
struct Il2CppAssembly;
struct Il2CppImage;
struct Il2CppClass;
struct Il2CppMethodInfo;
struct Il2CppFieldInfo;
struct Il2CppObject;
struct Il2CppException;

struct Il2CppString {
    void* klass;
    void* monitor;
    int32_t length;
    wchar_t chars[1];
};

// Object-array layout (x64): klass, monitor, bounds, max_length, [data].
struct Il2CppArrayHeader {
    void* klass;
    void* monitor;
    void* bounds;
    uintptr_t max_length;
};

#define DECL_IL2CPP(ret, name, ...) \
    typedef ret (*t_##name)(__VA_ARGS__); \
    extern t_##name name;

DECL_IL2CPP(Il2CppDomain*, il2cpp_domain_get);
DECL_IL2CPP(const Il2CppAssembly**, il2cpp_domain_get_assemblies, Il2CppDomain*, size_t*);
DECL_IL2CPP(const Il2CppImage*, il2cpp_assembly_get_image, const Il2CppAssembly*);
DECL_IL2CPP(Il2CppClass*, il2cpp_class_from_name, const Il2CppImage*, const char*, const char*);
DECL_IL2CPP(const Il2CppMethodInfo*, il2cpp_class_get_method_from_name, Il2CppClass*, const char*, int);
DECL_IL2CPP(Il2CppFieldInfo*, il2cpp_class_get_field_from_name, Il2CppClass*, const char*);
DECL_IL2CPP(size_t, il2cpp_field_get_offset, Il2CppFieldInfo*);
DECL_IL2CPP(Il2CppObject*, il2cpp_object_new, Il2CppClass*);
DECL_IL2CPP(Il2CppString*, il2cpp_string_new, const char*);
DECL_IL2CPP(void*, il2cpp_thread_attach, Il2CppDomain*);
DECL_IL2CPP(void*, il2cpp_array_new, Il2CppClass*, uintptr_t);
DECL_IL2CPP(Il2CppObject*, il2cpp_runtime_invoke, const Il2CppMethodInfo*, void*, void**, Il2CppException**);

// Optional, may be null depending on the Unity/IL2CPP build.
DECL_IL2CPP(void*, il2cpp_thread_current);
DECL_IL2CPP(void, il2cpp_thread_detach, void*);
DECL_IL2CPP(void, il2cpp_gc_wbarrier_set_field, Il2CppObject*, void**, void*);
DECL_IL2CPP(void*, il2cpp_resolve_icall, const char*);

#undef DECL_IL2CPP

bool         IL2CPP_Init(HMODULE gameAssembly);
Il2CppClass* IL2CPP_FindClass(const char* nameSpace, const char* name);

inline void* IL2CPP_GetMethodPointer(const Il2CppMethodInfo* method)
{
    return method ? *(void**)method : nullptr;
}

// Null-safe. outInfo receives the MethodInfo for the hidden last argument.
void* IL2CPP_ResolveMethod(Il2CppClass* klass, const char* name, int argc,
    const Il2CppMethodInfo** outInfo = nullptr);

// --- Raw managed memory access ------------------------------------------------
int FieldOff(Il2CppClass* klass, const char* name);   // -1 if missing

inline void* GetRef(void* obj, int off)
{
    return (obj && off >= 0) ? *(void**)((uint8_t*)obj + off) : nullptr;
}

// Reference stores into managed memory go through the GC write barrier when
// the runtime exports one; with incremental GC a plain store can let the
// collector miss the new reference.
void StoreRef(void* owner, void** slot, void* value);
void SetRef(void* obj, int off, void* value);

inline uintptr_t ArrLen(void* arr) { return arr ? ((Il2CppArrayHeader*)arr)->max_length : 0; }
inline void** ArrData(void* arr) { return (void**)((uint8_t*)arr + sizeof(Il2CppArrayHeader)); }

std::string Utf16ToUtf8(Il2CppString* s);

// Managed allocation on an unregistered thread aborts the Boehm GC
// ("Collecting from unknown thread"). Attaches if needed and detaches only
// what it attached itself.
struct GcThreadGuard {
    void* attached = nullptr;
    GcThreadGuard();
    ~GcThreadGuard();
    GcThreadGuard(const GcThreadGuard&) = delete;
    GcThreadGuard& operator=(const GcThreadGuard&) = delete;
};