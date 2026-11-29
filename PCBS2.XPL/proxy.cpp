// version.dll exports, forwarded at runtime to the real copy in the system
// directory so the proxy works regardless of the Windows install drive.
#include <windows.h>
#include <strsafe.h>
#include <cstdint>

// Every version.dll function takes at most 8 integer/pointer arguments and
// returns BOOL or DWORD, so one pass-through signature covers all of them.
using VersionProcFn = uintptr_t(WINAPI*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t,
    uintptr_t, uintptr_t, uintptr_t, uintptr_t);

static HMODULE LoadSystemVersionDll()
{
    static HMODULE s_module = nullptr;

    HMODULE module = static_cast<HMODULE>(
        InterlockedCompareExchangePointer(reinterpret_cast<PVOID volatile*>(&s_module), nullptr, nullptr));
    if (module)
        return module;

    wchar_t path[MAX_PATH];
    const UINT len = GetSystemDirectoryW(path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH || FAILED(StringCchCatW(path, MAX_PATH, L"\\version.dll")))
        return nullptr;

    // A racing thread may load it twice; LoadLibrary is ref-counted, so that is harmless.
    module = LoadLibraryW(path);
    if (module)
        InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(&s_module), module);
    return module;
}

static VersionProcFn ResolveVersionProc(const char* name, PVOID volatile* cache)
{
    PVOID proc = InterlockedCompareExchangePointer(cache, nullptr, nullptr);
    if (!proc) {
        HMODULE module = LoadSystemVersionDll();
        proc = module ? reinterpret_cast<PVOID>(GetProcAddress(module, name)) : nullptr;
        if (proc)
            InterlockedExchangePointer(cache, proc);
    }
    return reinterpret_cast<VersionProcFn>(proc);
}

#define XPL_VERSION_STUB(name)                                                          \
    extern "C" uintptr_t WINAPI Proxy_##name(uintptr_t a1, uintptr_t a2, uintptr_t a3,  \
        uintptr_t a4, uintptr_t a5, uintptr_t a6, uintptr_t a7, uintptr_t a8)           \
    {                                                                                   \
        static PVOID volatile s_proc = nullptr;                                         \
        VersionProcFn fn = ResolveVersionProc(#name, &s_proc);                          \
        if (!fn) {                                                                      \
            SetLastError(ERROR_PROC_NOT_FOUND);                                         \
            return 0;                                                                   \
        }                                                                               \
        return fn(a1, a2, a3, a4, a5, a6, a7, a8);                                      \
    }                                                                                   \
    __pragma(comment(linker, "/export:" #name "=Proxy_" #name))

XPL_VERSION_STUB(GetFileVersionInfoA)
XPL_VERSION_STUB(GetFileVersionInfoByHandle)
XPL_VERSION_STUB(GetFileVersionInfoExA)
XPL_VERSION_STUB(GetFileVersionInfoExW)
XPL_VERSION_STUB(GetFileVersionInfoSizeA)
XPL_VERSION_STUB(GetFileVersionInfoSizeExA)
XPL_VERSION_STUB(GetFileVersionInfoSizeExW)
XPL_VERSION_STUB(GetFileVersionInfoSizeW)
XPL_VERSION_STUB(GetFileVersionInfoW)
XPL_VERSION_STUB(VerFindFileA)
XPL_VERSION_STUB(VerFindFileW)
XPL_VERSION_STUB(VerInstallFileA)
XPL_VERSION_STUB(VerInstallFileW)
XPL_VERSION_STUB(VerLanguageNameA)
XPL_VERSION_STUB(VerLanguageNameW)
XPL_VERSION_STUB(VerQueryValueA)
XPL_VERSION_STUB(VerQueryValueW)