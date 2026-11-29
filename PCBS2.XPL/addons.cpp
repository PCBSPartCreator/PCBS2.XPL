#include "addons.h"
#include "hooking.h"
#include "il2cpp.h"
#include "logger.h"
#include "pathutil.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

// Addon folder first, then game folder and System32 (no PATH/CWD).
static HMODULE LoadAddonModule(const std::wstring& path)
{
    return LoadLibraryExW(path.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
}

using XPL_CreateHookFn = bool (*)(void* target, void* detour, void** original);
using XPL_TargetHookFn = bool (*)(void* target);
using XPL_InitializeFn = bool (*)(const char* gameDir);
using XPL_ShutdownFn = void (*)();
using XPL_StringFn = const char* (*)();
using XPL_TickFn = void (*)();
using XPL_GetFlagsFn = uint32_t(*)();

enum XplAddonFlags : uint32_t {
    XPL_ADDON_FLAG_NONE = 0,
    XPL_ADDON_FLAG_NO_UNLOAD = 1 << 0
};

struct LoadedAddon {
    std::string    name;
    XPL_ShutdownFn shutdown = nullptr;
    XPL_TickFn     tick = nullptr;
};

static std::vector<LoadedAddon> g_addons;
static std::vector<std::string> g_nonXplNames;   // lower-case file names

// 0 = running, 1 = shutdown in progress, 2 = shutdown complete.
// Also stops addon ticks as soon as Unity starts quitting.
static volatile LONG g_shutdownState = 0;

// DllMain runs on Unity's main thread (UnityPlayer imports version.dll statically).
static DWORD g_mainThreadId = 0;

// Faults while Unity is still initializing, see Addons_Tick.
typedef int (*Time_GetFrameCount_t)();
static Time_GetFrameCount_t g_getFrameCount = nullptr;
static int                  g_lastTickFrame = -1;

// ------------------------------------------------------------
// Hook service
// ------------------------------------------------------------

static bool    g_isPrimary = false;
static HMODULE g_selfModule = nullptr;
static HMODULE g_primaryModule = nullptr;

void Addons_SetInstance(HMODULE self, HMODULE primary, bool isPrimary)
{
    g_mainThreadId = GetCurrentThreadId();
    g_selfModule = self;
    g_primaryModule = primary;
    g_isPrimary = isPrimary;
}

static FARPROC GetPrimaryExport(const char* name)
{
    if (!g_primaryModule || g_primaryModule == g_selfModule)
        return nullptr;
    return GetProcAddress(g_primaryModule, name);
}

// Hooks created by an addon while it loads. Rolled back if the addon fails,
// so no detour is left pointing into a module that is about to be unloaded.
// Only the loading thread is tracked.
static std::vector<void*>* g_pendingHooks = nullptr;
static DWORD g_pendingThread = 0;

// MinHook is initialized before Bootstrap runs, so this is usable from an
// addon's DllMain and XPL_Initialize onwards.
extern "C" __declspec(dllexport)
bool XPL_CreateHook(void* target, void* detour, void** original)
{
    if (!g_isPrimary) {
        auto primary = reinterpret_cast<XPL_CreateHookFn>(GetPrimaryExport("XPL_CreateHook"));
        return primary ? primary(target, detour, original) : false;
    }

    if (!target || !detour || Hook_Attach(target, detour, original) != MH_OK)
        return false;

    if (g_pendingHooks && GetCurrentThreadId() == g_pendingThread)
        g_pendingHooks->push_back(target);
    return true;
}

// The hook stays registered and can still be removed with XPL_RemoveHook.
extern "C" __declspec(dllexport)
bool XPL_DisableHook(void* target)
{
    if (!g_isPrimary) {
        auto primary = reinterpret_cast<XPL_TargetHookFn>(GetPrimaryExport("XPL_DisableHook"));
        return primary ? primary(target) : false;
    }
    return target && MH_DisableHook(target) == MH_OK;
}

// Restores the target and frees the trampoline; the addon must not call its
// saved original pointer after this succeeds.
extern "C" __declspec(dllexport)
bool XPL_RemoveHook(void* target)
{
    if (!g_isPrimary) {
        auto primary = reinterpret_cast<XPL_TargetHookFn>(GetPrimaryExport("XPL_RemoveHook"));
        return primary ? primary(target) : false;
    }
    return target && MH_RemoveHook(target) == MH_OK;
}

static void BeginHookTracking(std::vector<void*>& hooks)
{
    hooks.clear();
    g_pendingThread = GetCurrentThreadId();
    g_pendingHooks = &hooks;
}

static void EndHookTracking()
{
    g_pendingHooks = nullptr;
    g_pendingThread = 0;
}

static void RollbackHooks(const std::vector<void*>& hooks, const std::string& dllPath)
{
    size_t removed = 0;
    for (size_t i = hooks.size(); i > 0; --i) {
        if (MH_RemoveHook(hooks[i - 1]) == MH_OK)
            ++removed;
    }
    if (removed > 0)
        Logger::Logf("[*] Removed %zu hook(s) created by failed addon: %s", removed, dllPath.c_str());
}

// ------------------------------------------------------------
// PE export check
// Reads the export table from a file mapping, so DllMain of random helper
// DLLs in addons\ never runs.
// ------------------------------------------------------------

static const unsigned char* RvaToPtr(const unsigned char* base, size_t size,
    const IMAGE_NT_HEADERS64* nt, DWORD rva)
{
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        const DWORD span = sec->Misc.VirtualSize ? sec->Misc.VirtualSize : sec->SizeOfRawData;
        if (rva < sec->VirtualAddress || rva >= sec->VirtualAddress + span)
            continue;

        const size_t offset = (size_t)sec->PointerToRawData + (rva - sec->VirtualAddress);
        return offset < size ? base + offset : nullptr;
    }
    return nullptr;
}

// No C++ objects here: runs under SEH, a malformed file just faults out.
static bool ScanXplExports(const unsigned char* base, size_t size)
{
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (size < sizeof(IMAGE_DOS_HEADER) || dos->e_magic != IMAGE_DOS_SIGNATURE)
        return false;
    if (dos->e_lfanew <= 0 || (size_t)dos->e_lfanew + sizeof(IMAGE_NT_HEADERS64) > size)
        return false;

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
        return false;

    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!dir.VirtualAddress || !dir.Size)
        return false;

    const auto* exports = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(RvaToPtr(base, size, nt, dir.VirtualAddress));
    if (!exports)
        return false;

    const auto* names = reinterpret_cast<const DWORD*>(RvaToPtr(base, size, nt, exports->AddressOfNames));
    if (!names)
        return false;

    unsigned found = 0;
    for (DWORD i = 0; i < exports->NumberOfNames && found != 7; ++i) {
        const char* name = reinterpret_cast<const char*>(RvaToPtr(base, size, nt, names[i]));
        if (!name)
            continue;
        if (strcmp(name, "XPL_Initialize") == 0)      found |= 1;
        else if (strcmp(name, "XPL_GetName") == 0)    found |= 2;
        else if (strcmp(name, "XPL_GetVersion") == 0) found |= 4;
    }
    return found == 7;
}

static bool SafeScanXplExports(const unsigned char* base, size_t size)
{
    __try { return ScanXplExports(base, size); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool FileHasXplExports(const std::string& path)
{
    HANDLE file = CreateFileW(Utf8ToWide(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;

    bool result = false;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0) {
        if (HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr)) {
            if (const void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0)) {
                result = SafeScanXplExports(static_cast<const unsigned char*>(view), (size_t)size.QuadPart);
                UnmapViewOfFile(view);
            }
            CloseHandle(mapping);
        }
    }
    CloseHandle(file);
    return result;
}

// ------------------------------------------------------------
// Fault-isolated addon calls (object-free for SEH)
// ------------------------------------------------------------

static bool SafeCallTick(XPL_TickFn fn)
{
    __try { fn(); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool SafeCallShutdown(XPL_ShutdownFn fn)
{
    __try { fn(); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static uint32_t SafeCallFlags(XPL_GetFlagsFn fn)
{
    __try { return fn ? fn() : XPL_ADDON_FLAG_NONE; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return XPL_ADDON_FLAG_NONE; }
}

// 1 = ok, 0 = returned false, -1 = crashed.
static int SafeCallInitialize(XPL_InitializeFn fn, const char* gameDir)
{
    __try { return fn(gameDir) ? 1 : 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// Copies the addon's string without trusting the returned pointer.
static void SafeCopyString(XPL_StringFn fn, char* out, size_t cap)
{
    out[0] = '\0';
    __try {
        const char* s = fn();
        if (!s)
            return;
        size_t i = 0;
        for (; i + 1 < cap && s[i]; ++i)
            out[i] = s[i];
        out[i] = '\0';
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = '\0';
    }
}

// ------------------------------------------------------------
// Loading
// ------------------------------------------------------------

// Everything under addons\_nonXPL\ loads as-is, without XPL_ exports.
static bool IsNonXplDll(const std::string& path)
{
    return ToLowerAscii(path).find("\\addons\\_nonxpl\\") != std::string::npos;
}

static void LoadNonXplDll(const std::string& path)
{
    const std::string fileName = FileNameOf(path);
    const std::string key = ToLowerAscii(fileName);

    // Same file name in two _nonXPL subfolders: the first one in sorted order wins.
    if (std::find(g_nonXplNames.begin(), g_nonXplNames.end(), key) != g_nonXplNames.end()) {
        Logger::Logf("[ ] Skipping duplicate non-XPL DLL: %s", path.c_str());
        return;
    }

    if (!LoadAddonModule(Utf8ToWide(path))) {
        const DWORD err = GetLastError();
        Logger::Logf("[-] LoadLibrary failed for non-XPL DLL: %s (GLE=%lu)", path.c_str(), err);
        return;
    }

    g_nonXplNames.push_back(key);
    Logger::Logf("[+] Loaded non-XPL DLL: %s [%s]", fileName.c_str(), path.c_str());
}

// Addons flagged NO_UNLOAD stay mapped even after a failed start.
static void ReleaseFailedAddon(HMODULE mod, uint32_t flags, const std::string& path)
{
    if (flags & XPL_ADDON_FLAG_NO_UNLOAD)
        Logger::Logf("[*] Addon cannot be unloaded and remains loaded until process exit: %s", path.c_str());
    else
        FreeLibrary(mod);
}

static bool LoadXplAddon(const std::string& path, const char* gameDirAnsi)
{
    if (!FileHasXplExports(path)) {
        Logger::Logf("[ ] Skipping non-XPL DLL: %s", path.c_str());
        return false;
    }

    std::vector<void*> hooks;
    BeginHookTracking(hooks);

    HMODULE mod = LoadAddonModule(Utf8ToWide(path));
    if (!mod) {
        const DWORD err = GetLastError();
        EndHookTracking();
        RollbackHooks(hooks, path);
        Logger::Logf("[-] LoadLibrary failed for addon: %s (GLE=%lu)", path.c_str(), err);
        return false;
    }

    auto initialize = reinterpret_cast<XPL_InitializeFn>(GetProcAddress(mod, "XPL_Initialize"));
    auto getName = reinterpret_cast<XPL_StringFn>(GetProcAddress(mod, "XPL_GetName"));
    auto getVersion = reinterpret_cast<XPL_StringFn>(GetProcAddress(mod, "XPL_GetVersion"));
    const uint32_t flags = SafeCallFlags(reinterpret_cast<XPL_GetFlagsFn>(GetProcAddress(mod, "XPL_GetFlags")));

    if (!initialize || !getName || !getVersion) {
        EndHookTracking();
        RollbackHooks(hooks, path);
        Logger::Logf("[-] Required XPL exports missing after load: %s", path.c_str());
        ReleaseFailedAddon(mod, flags, path);
        return false;
    }

    char name[128];
    char version[64];
    SafeCopyString(getName, name, sizeof(name));
    SafeCopyString(getVersion, version, sizeof(version));

    const int init = SafeCallInitialize(initialize, gameDirAnsi);
    EndHookTracking();

    if (init <= 0) {
        if (init < 0)
            Logger::Logf("[-] Addon initialize crashed: %s", path.c_str());
        Logger::Logf("[-] Addon initialize failed: %s", path.c_str());
        RollbackHooks(hooks, path);
        ReleaseFailedAddon(mod, flags, path);
        return false;
    }

    LoadedAddon addon;
    addon.name = name[0] ? name : FileNameOf(path);
    addon.shutdown = reinterpret_cast<XPL_ShutdownFn>(GetProcAddress(mod, "XPL_Shutdown"));
    addon.tick = reinterpret_cast<XPL_TickFn>(GetProcAddress(mod, "XPL_Tick"));

    Logger::Logf("[+] Loaded XPL addon: %s v%s [%s]", addon.name.c_str(),
        version[0] ? version : "unknown", path.c_str());
    g_addons.push_back(addon);
    return true;
}

void Addons_Load(const std::string& gameDir, const std::string& gameDirAnsi)
{
    const std::string dir = JoinPath(gameDir, "addons");
    const bool hasAddons = PrepareScanFolder(dir, "addons");
    // Created up front so users see where raw DLLs belong.
    PrepareScanFolder(JoinPath(dir, "_nonXPL"), "addons\\_nonXPL");
    if (!hasAddons)
        return;

    std::vector<std::string> candidates;
    FindFilesRecursive(dir, ".dll", candidates);
    std::sort(candidates.begin(), candidates.end());
    Logger::Logf("[+] Addon scan found %zu DLL candidate(s)", candidates.size());

    size_t loaded = 0;
    for (const std::string& path : candidates) {
        if (IsNonXplDll(path))
            LoadNonXplDll(path);
        else if (LoadXplAddon(path, gameDirAnsi.c_str()))
            ++loaded;
    }

    Logger::Logf("[+] Active XPL addons: %zu", loaded);
    Logger::Logf("[+] Active non-XPL DLLs: %zu", g_nonXplNames.size());
}

// ------------------------------------------------------------
// Tick / shutdown
// ------------------------------------------------------------

static SRWLOCK g_tickLock = SRWLOCK_INIT;

// Object-free for SEH. Returns false on fault, *code receives the exception.
static bool SafeGetFrameCount(int* frame, DWORD* code)
{
    __try { *frame = g_getFrameCount(); return true; }
    __except (*code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void Addons_Tick()
{
    // Once Unity is quitting no new callback starts. A running tick may finish;
    // modules stay loaded until process teardown, so nothing is unmapped under it.
    if (g_shutdownState != 0)
        return;

    if (GetCurrentThreadId() != g_mainThreadId)
        return;

    // frameCount faults while Unity is still initializing; those invokes tick
    // unthrottled. Set before ticking, so a nested invoke returns here.
    int frame = 0;
    DWORD code = 0;
    
    // Unity's startup, including the part database load, runs inside frame 0;
    // addons that set up there get a tick per invoke, as before.
    if (g_getFrameCount && SafeGetFrameCount(&frame, &code) && frame > 0) {
        if (frame == g_lastTickFrame)
            return;
        g_lastTickFrame = frame;
    }

    // Fallback while frameCount is unavailable: skips a nested tick (an addon
    // calling il2cpp_runtime_invoke from XPL_Tick re-enters here).
    if (!TryAcquireSRWLockExclusive(&g_tickLock))
        return;

    for (LoadedAddon& addon : g_addons) {
        if (addon.tick && !SafeCallTick(addon.tick)) {
            addon.tick = nullptr;
            Logger::Logf("[-] Addon tick crashed; disabling tick for: %s", addon.name.c_str());
        }
    }

    ReleaseSRWLockExclusive(&g_tickLock);
}

static void ShutdownAddons(const char* reason)
{
    // Unity may raise both unload and quit; only the first one runs this.
    if (InterlockedCompareExchange(&g_shutdownState, 1, 0) != 0)
        return;

    Logger::Logf("[*] XPL shutdown started: %s", reason);

    // Reverse load order while IL2CPP is still alive. No FreeLibrary: older
    // addons may keep detours they can't remove, and unloading them would leave
    // dangling code pointers for the rest of Unity's quit path.
    for (size_t i = g_addons.size(); i > 0; --i) {
        const LoadedAddon& addon = g_addons[i - 1];
        if (addon.shutdown && !SafeCallShutdown(addon.shutdown))
            Logger::Logf("[-] XPL addon shutdown crashed: %s", addon.name.c_str());
    }

    Logger::Log("[+] XPL addon shutdown complete; modules left loaded for process teardown");
    InterlockedExchange(&g_shutdownState, 2);
}

// Private managed callbacks Unity raises while the runtime is still alive.
// Internal_ApplicationQuit is the normal desktop path; Internal_ApplicationUnload
// covers Unity-as-a-library. The pointer parameter is the hidden MethodInfo.
using ApplicationLifecycleFn = void (*)(void* methodInfo);
static ApplicationLifecycleFn g_quitOrig = nullptr;
static ApplicationLifecycleFn g_unloadOrig = nullptr;

static void Hook_ApplicationQuit(void* methodInfo)
{
    __try {
        if (g_quitOrig)
            g_quitOrig(methodInfo);
    }
    __finally {
        // After Application.quitting, before native player/IL2CPP teardown.
        ShutdownAddons("Application.Internal_ApplicationQuit");
        Logger::Close();
    }
}

static void Hook_ApplicationUnload(void* methodInfo)
{
    __try {
        if (g_unloadOrig)
            g_unloadOrig(methodInfo);
    }
    __finally {
        ShutdownAddons("Application.Internal_ApplicationUnload");
        Logger::Close();
    }
}

static bool HookLifecycle(Il2CppClass* app, const char* method,
    ApplicationLifecycleFn detour, ApplicationLifecycleFn* original)
{
    void* target = IL2CPP_ResolveMethod(app, method, 0);
    return target && Hook_Attach(target, detour, original) == MH_OK;
}

void Addons_InstallLifecycleHooks()
{
    Il2CppClass* app = IL2CPP_FindClass("UnityEngine", "Application");

    if (HookLifecycle(app, "Internal_ApplicationQuit", Hook_ApplicationQuit, &g_quitOrig))
        Logger::Log("[+] Unity quit lifecycle hook installed");
    else
        Logger::Log("[!] Unity Internal_ApplicationQuit hook unavailable; XPL_Shutdown cannot be guaranteed before process teardown");

    if (HookLifecycle(app, "Internal_ApplicationUnload", Hook_ApplicationUnload, &g_unloadOrig))
        Logger::Log("[+] Unity unload lifecycle hook installed");

    // Native icall: no managed wrapper or MethodInfo involved.
    if (il2cpp_resolve_icall)
        g_getFrameCount = (Time_GetFrameCount_t)il2cpp_resolve_icall("UnityEngine.Time::get_frameCount()");
    if (!g_getFrameCount)
        Logger::Log("[!] Time.frameCount icall not found; XPL_Tick runs on every main-thread invoke");
}