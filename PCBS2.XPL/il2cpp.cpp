#include "il2cpp.h"
#include "logger.h"

#define DEF_IL2CPP(name) t_##name name = nullptr;
DEF_IL2CPP(il2cpp_domain_get)
DEF_IL2CPP(il2cpp_domain_get_assemblies)
DEF_IL2CPP(il2cpp_assembly_get_image)
DEF_IL2CPP(il2cpp_class_from_name)
DEF_IL2CPP(il2cpp_class_get_method_from_name)
DEF_IL2CPP(il2cpp_class_get_field_from_name)
DEF_IL2CPP(il2cpp_field_get_offset)
DEF_IL2CPP(il2cpp_object_new)
DEF_IL2CPP(il2cpp_string_new)
DEF_IL2CPP(il2cpp_thread_attach)
DEF_IL2CPP(il2cpp_array_new)
DEF_IL2CPP(il2cpp_runtime_invoke)
DEF_IL2CPP(il2cpp_thread_current)
DEF_IL2CPP(il2cpp_thread_detach)
DEF_IL2CPP(il2cpp_gc_wbarrier_set_field)
DEF_IL2CPP(il2cpp_resolve_icall)
#undef DEF_IL2CPP

bool IL2CPP_Init(HMODULE hGA)
{
    struct Api { const char* name; void** slot; bool required; };
#define API(name, required) { #name, reinterpret_cast<void**>(&name), required }
    static const Api kApis[] = {
        API(il2cpp_domain_get, true),
        API(il2cpp_domain_get_assemblies, true),
        API(il2cpp_assembly_get_image, true),
        API(il2cpp_class_from_name, true),
        API(il2cpp_class_get_method_from_name, true),
        API(il2cpp_class_get_field_from_name, true),
        API(il2cpp_field_get_offset, true),
        API(il2cpp_object_new, true),
        API(il2cpp_string_new, true),
        API(il2cpp_thread_attach, true),
        API(il2cpp_array_new, true),
        API(il2cpp_runtime_invoke, true),
        API(il2cpp_thread_current, false),
        API(il2cpp_thread_detach, false),
        API(il2cpp_gc_wbarrier_set_field, false),
        API(il2cpp_resolve_icall, false),
    };
#undef API

    for (const Api& api : kApis) {
        *api.slot = reinterpret_cast<void*>(GetProcAddress(hGA, api.name));
        if (!*api.slot && api.required) {
            Logger::Logf("[-] Missing: %s", api.name);
            return false;
        }
    }

    if (!il2cpp_thread_current || !il2cpp_thread_detach)
        Logger::Log("[!] Optional thread API missing; GC thread-attach guard degraded");

    Logger::Log("[+] IL2CPP API loaded");
    return true;
}

Il2CppClass* IL2CPP_FindClass(const char* nameSpace, const char* name)
{
    Il2CppDomain* domain = il2cpp_domain_get();
    if (!domain)
        return nullptr;

    size_t count = 0;
    const Il2CppAssembly** assemblies = il2cpp_domain_get_assemblies(domain, &count);
    if (!assemblies)
        return nullptr;

    for (size_t i = 0; i < count; i++) {
        const Il2CppImage* image = il2cpp_assembly_get_image(assemblies[i]);
        if (!image)
            continue;
        if (Il2CppClass* klass = il2cpp_class_from_name(image, nameSpace, name))
            return klass;
    }
    return nullptr;
}

void* IL2CPP_ResolveMethod(Il2CppClass* klass, const char* name, int argc,
    const Il2CppMethodInfo** outInfo)
{
    const Il2CppMethodInfo* method = klass ? il2cpp_class_get_method_from_name(klass, name, argc) : nullptr;
    if (outInfo)
        *outInfo = method;
    return IL2CPP_GetMethodPointer(method);
}

int FieldOff(Il2CppClass* klass, const char* name)
{
    if (!klass)
        return -1;
    Il2CppFieldInfo* field = il2cpp_class_get_field_from_name(klass, name);
    return field ? (int)il2cpp_field_get_offset(field) : -1;
}

void StoreRef(void* owner, void** slot, void* value)
{
    // Store ourselves so the result doesn't depend on whether the export stores too.
    *slot = value;
    if (value && il2cpp_gc_wbarrier_set_field)
        il2cpp_gc_wbarrier_set_field((Il2CppObject*)owner, slot, value);
}

void SetRef(void* obj, int off, void* value)
{
    if (obj && off >= 0)
        StoreRef(obj, (void**)((uint8_t*)obj + off), value);
}

std::string Utf16ToUtf8(Il2CppString* s)
{
    if (!s || s->length <= 0)
        return std::string();

    const int n = WideCharToMultiByte(CP_UTF8, 0, s->chars, s->length, nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        return std::string();

    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s->chars, s->length, &out[0], n, nullptr, nullptr);
    return out;
}

GcThreadGuard::GcThreadGuard()
{
    if (il2cpp_thread_current && !il2cpp_thread_current()) {
        if (Il2CppDomain* domain = il2cpp_domain_get())
            attached = il2cpp_thread_attach(domain);
    }
}

GcThreadGuard::~GcThreadGuard()
{
    if (attached && il2cpp_thread_detach)
        il2cpp_thread_detach(attached);
}