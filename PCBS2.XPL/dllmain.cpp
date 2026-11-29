#include "addons.h"
#include "config.h"
#include "hooking.h"
#include "il2cpp.h"
#include "logger.h"
#include "menuText.h"
#include "partloader.h"
#include "pathutil.h"
#include "savefix.h"
#include <windows.h>
#include <strsafe.h>
#include <string>

static HMODULE     g_selfModule = nullptr;
static std::string g_gameDir;       // UTF-8, used internally
static std::string g_gameDirAnsi;   // active code page, handed to XPL_Initialize

// RTTI is off and type_info::name() is never called, so the CRT's cleanup has
// nothing to free; its own version would pull in the C++ name undecorator.
extern "C" void __cdecl __std_type_info_destroy_list(void*) {}

// --- Bootstrap from a game thread ------------------------------------------------
// IL2CPP metadata work (class lookups, hook install) must run on a thread the
// GC knows. Even getter APIs allocate and abort the Boehm GC with "Collecting
// from unknown thread" during cold start, so bootstrap runs inside the
// il2cpp_runtime_invoke detour, whose callers are already registered.

static t_il2cpp_runtime_invoke g_runtimeInvokeOrig = nullptr;
static volatile LONG g_bootstrapState = 0;   // 0 = pending, 1 = running, 2 = done
static LONG          g_bootstrapAttempts = 0;

static bool Bootstrap()
{
    // Resolves on the first invoke in practice; the caller retries otherwise.
    Il2CppClass* partsDatabase = IL2CPP_FindClass("", "PartsDatabase");
    if (!partsDatabase)
        return false;

    // Before the addons, so none of them can pre-empt XPL's shutdown hook.
    Addons_InstallLifecycleHooks();
    Addons_Load(g_gameDir, g_gameDirAnsi);

    const bool saveFix = Config_IsSaveFixEnabled(g_gameDir);
    if (PartLoader_Install(partsDatabase, g_gameDir)) {
        VersionTextHook_Install();
        if (saveFix)
            SaveFix_Install();
        else
            Logger::Log("[!] SaveFix disabled via config");
    }
    else {
        Logger::Log("[!] Some hooks failed");
    }

    Logger::Log("[+] Ready");
    return true;
}

static Il2CppObject* Hook_RuntimeInvoke(const Il2CppMethodInfo* method, void* obj,
    void** params, Il2CppException** exc)
{
    // One thread wins the CAS and bootstraps, others pass through. The hook
    // stays installed: disabling it from its own detour would repatch live code.
    if (g_bootstrapState != 2 && InterlockedCompareExchange(&g_bootstrapState, 1, 0) == 0) {
        if (Bootstrap()) {
            InterlockedExchange(&g_bootstrapState, 2);
        }
        else if (InterlockedIncrement(&g_bootstrapAttempts) >= 200) {
            Logger::Log("[-] PartsDatabase unresolved, giving up");
            InterlockedExchange(&g_bootstrapState, 2);
        }
        else {
            InterlockedExchange(&g_bootstrapState, 0);
        }
    }
    if (g_bootstrapState == 2)
        Addons_Tick();

    return g_runtimeInvokeOrig(method, obj, params, exc);
}

// Native only: waits for GameAssembly.dll, resolves exports and hooks
// runtime_invoke. No IL2CPP call happens on this thread.
static DWORD WINAPI InitThread(LPVOID)
{
    HMODULE hGA;
    while (!(hGA = GetModuleHandleW(L"GameAssembly.dll")))
        Sleep(10);

    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(hGA, path, MAX_PATH);
    std::wstring gameDirW(path);
    gameDirW.resize(gameDirW.find_last_of(L"\\/") + 1);
    g_gameDir = WideToUtf8(gameDirW);
    g_gameDirAnsi = WideToAnsi(gameDirW);

    Logger::Init(g_gameDir.c_str());

    wchar_t exePath[MAX_PATH] = {};
    wchar_t loaderPath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    GetModuleFileNameW(g_selfModule, loaderPath, MAX_PATH);
    Logger::Logf("[*] Process: %s", WideToUtf8(exePath).c_str());
    Logger::Logf("[*] Loader:  %s", WideToUtf8(loaderPath).c_str());

    if (!IL2CPP_Init(hGA)) {
        Logger::Log("[-] IL2CPP init failed");
        return 1;
    }

    if (MH_Initialize() != MH_OK) {
        Logger::Log("[-] MinHook init failed");
        return 1;
    }

    const MH_STATUS status = Hook_Attach((void*)il2cpp_runtime_invoke, Hook_RuntimeInvoke, &g_runtimeInvokeOrig);
    if (status != MH_OK) {
        Logger::Logf("[-] Hook on il2cpp_runtime_invoke failed (MH_STATUS=%d)", (int)status);
        return 1;
    }

    Logger::Log("[+] runtime_invoke hooked, bootstrap deferred to game thread");
    return 0;
}

// Only one XPL instance per process may run; a second copy (e.g. the same
// loader under another proxy name) stays passive. Runs under the loader lock,
// kernel32 only. The first copy stores its module handle in a named section,
// later copies read it back. Handles stay open for the process lifetime.
static bool ClaimPrimaryInstance(HMODULE self, HMODULE* primary)
{
    *primary = self;

    wchar_t name[64];
    if (FAILED(StringCchPrintfW(name, ARRAYSIZE(name), L"Local\\PCBS2.XPL.%lu", GetCurrentProcessId())))
        return true;

    HANDLE section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
        0, sizeof(HMODULE), name);
    if (!section)
        return true;

    const bool alreadyClaimed = GetLastError() == ERROR_ALREADY_EXISTS;
    auto* shared = static_cast<HMODULE*>(MapViewOfFile(section, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(HMODULE)));
    if (!shared) {
        if (alreadyClaimed)
            *primary = nullptr;
        return !alreadyClaimed;
    }

    if (!alreadyClaimed)
        *shared = self;
    *primary = *shared;
    return !alreadyClaimed;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        // No DisableThreadLibraryCalls: the static CRT needs the thread notifications.
        g_selfModule = hModule;

        HMODULE primary = nullptr;
        const bool isPrimary = ClaimPrimaryInstance(hModule, &primary);
        Addons_SetInstance(hModule, primary, isPrimary);
        if (!isPrimary)
            return TRUE;

        if (HANDLE thread = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr))
            CloseHandle(thread);
    }
    // DLL_PROCESS_DETACH: nothing on purpose. The loader lock is held, so no
    // addon code, IL2CPP, MinHook or logging; shutdown already ran from Unity's
    // quit callback and Windows owns the final teardown.
    return TRUE;
}