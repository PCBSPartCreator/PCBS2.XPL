<div align="center">
   
<img src="assets/PCBS2_XPL_Logo.png" alt="PCBS2.XPL Logo"  width="160" />  </br>

# PC Building Simulator 2 - XML Part Loader

[![Version](https://img.shields.io/badge/version-1.0.6-blue.svg)](https://github.com/PCBSPartCreator/PCBS2.XPL/releases)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](https://github.com/PCBSPartCreator/PCBS2.XPL/blob/main/LICENSE)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64-lightgrey.svg)](https://github.com/PCBSPartCreator/PCBS2.XPL/blob/main)
[![Game](https://img.shields.io/badge/game-PC%20Building%20Simulator%202-orange.svg)](https://www.pcbuildingsim.com/)
[![C++](https://img.shields.io/badge/C%2B%2B-14-00599C.svg?logo=cplusplus)](https://github.com/PCBSPartCreator/PCBS2.XPL/blob/main)

A `version.dll` proxy that injects custom parts into PC Building Simulator 2 at startup.
Designed as a companion to [PCBS2 Part Creator](https://www.nexusmods.com/pcbuildingsimulator2/mods/102), which produces compatible XML files through a visual editor.
PCBS2.XPL reads XML part definitions from the `mods/` folder and feeds them through the game's own `ImportFromHTML` pipeline, so they appear alongside the built-in catalog as if they were vanilla content.
It also ships **SaveFix**, which keeps your saves loadable after a part mod is removed by cleanly pruning the leftover parts on load, and an **addon system** that lets other native mods run inside the same process through a small, stable `XPL_*` interface.

[✨ Features](#-features) • [🔧 Requirements](#-requirements) • [📦 Installation](#-installation) • [🧩 Addons](#-addons) • [🛠 Building from Source](#-building-from-source) • [📄 Mod XML Format](#-mod-xml-format) • [🔬 How It Works](#-how-it-works) • [🌟 Part Types](#-part-types) • [📖 Usage Notes](#-usage-notes) • [🐛 Troubleshooting](#-troubleshooting) • [© Credits](#-credits)

</div>

## ✨ Features

✅ **Drop-in Installation**:  
Single `version.dll` proxy, no BepInEx or MelonLoader required

✅ **All Part Categories**:  
Supports every part type the game registers internally - RAM, CPU, GPU, Storage, PSU, Motherboard & [much more](#-part-types)

✅ **Native Behavior**:  
Mod XMLs pass through the game's own `ImportFromHTML` method, identical to how vanilla parts are loaded - no manual reconstruction

✅ **Folder Structure**:  
Mods are scanned recursively, so they can be organized into subfolders by category (`mods/GPU/`, `mods/CPU/`, ...) or kept flat - both work

✅ **Multiple Parts per File**:  
A single XML can carry many parts of the same type, matching the game's own part-pack layout

✅ **Vanilla Override**:  
Mods that reuse a vanilla `ID` override that specific part - useful for balance tweaks

✅ **SaveFix**:  
Removing a part mod no longer breaks your saves - on load, parts left behind by an uninstalled mod are pruned cleanly (including water-cooling loops and tubing), so the save opens normally and the freed slots stay buildable

✅ **Addon System**:  
A stable `XPL_*` C interface lets other native mods load out of an `addons/` folder, run inside the game process, and share PCBS2.XPL's MinHook instance through the exported `XPL_CreateHook`, `XPL_DisableHook` and `XPL_RemoveHook` helpers - see [🧩 Addons](#-addons)

✅ **Crash-Isolated Addons**:  
Each addon's `XPL_Initialize`, `XPL_Tick` and `XPL_Shutdown` run behind an SEH guard - a misbehaving addon is disabled and logged instead of taking the game down with it. If an addon fails to initialize, every hook it created is removed automatically

✅ **Clean Shutdown**:  
PCBS2.XPL hooks Unity's own application-quit path, so every addon's `XPL_Shutdown` runs reliably while the game is still alive - not during process teardown

✅ **Other Mods' DLLs**:  
DLLs that don't use the XPL interface (e.g. Jelly's Socket Creator, GlumityToolSuite2) can be placed in `addons/_nonXPL/` and are loaded alongside everything else - no hard-coded file names

✅ **Unicode Paths, Any Drive**:  
All file handling is Unicode, so game folders and user names with special characters work. The real `version.dll` is located through the Windows system directory, so PCBS2.XPL works even when Windows isn't installed on `C:`

✅ **Complete Proxy**:  
All 17 functions of the Windows `version.dll` are forwarded, so tools and libraries that use the less common ones keep working

✅ **Version Banner**:  
The main-menu version text is patched to show the active PCBS2.XPL and game build, so you can confirm at a glance that the loader is running

✅ **Configurable**:  
A self-creating `config/PCBS2.XPL.cfg` lets you toggle SaveFix on or off (`SaveFix=true` by default)

✅ **Reliable Startup**:  
Bootstrap is deferred onto a real game thread via an `il2cpp_runtime_invoke` hook, avoiding the IL2CPP/GC race that could crash the first launch after a reboot

✅ **Lightweight**:  
Size-optimized release build that ships as a single drop-in `version.dll` - no Visual C++ Redistributable required

✅ **Companion Tool**:  
XML files can be generated visually with [PCBS2 Part Creator](https://www.nexusmods.com/pcbuildingsimulator2/mods/102)

✅ **Safe Injection**:  
SEH-guarded database calls prevent a malformed mod from crashing the game

✅ **Detailed Logging**:  
Per-addon status, loader and process paths, and Windows error codes written to `PCBS2.XPL.log` next to the executable


## 🔧 Requirements

- **Game**: [PC Building Simulator 2](https://store.epicgames.com/p/pc-building-simulator-2)
- **Game version**: v1.18.x
- **OS**: Windows 10 / 11 (x64) - no additional runtime needed


## 📦 Installation

### Step 1: Install PCBS2.XPL

1. Download the latest version from [NexusMods](https://www.nexusmods.com/pcbuildingsimulator2/mods/135)
2. Copy it into your PC Building Simulator 2 directory, next to `PCBS2.exe`.
Default Epic Games path: `...\Epic Games\PCBuildingSimulator2\`
3. Launch the game once. **PCBS2.XPL** will create a `mods/` folder and an `addons/` folder in the same directory if they don't exist, along with a `config/PCBS2.XPL.cfg` you can use to toggle SaveFix.

> **Note**: If you already have a `version.dll`-based mod such as [Jelly's Socket Creator](https://github.com/ZeOs360/JellysSocketCreator) installed, rename it (e.g. to `JellysSockets.dll`), move it into `addons/_nonXPL/`, then place **PCBS2.XPL** as the new `version.dll`. **PCBS2.XPL** will load it automatically - see [Note 6](#note-6-running-alongside-other-dll-mods).

> **Upgrading from 1.0.5?** Replace `version.dll` and you're done. If you used the old legacy exceptions (`JellysSockets.dll` or `GlumityToolSuite2.dll` in the game folder), move those files into `addons/_nonXPL/` - 1.0.6 no longer looks for them by name.

### Step 2: Add Mod Files

1. Place `.xml` part files into the `mods/` folder. Subfolders are allowed and scanned recursively.
2. The easiest way to produce valid files is through [PCBS2 Part Creator](https://www.nexusmods.com/pcbuildingsimulator2/mods/102).
3. Launch the game.

### Step 3 (optional): Add Addons

Native addons are `.dll` files that go under `addons/`, one folder per addon: `addons/<AddonName>/<AddonName>.dll`. DLLs from other mods that don't use the XPL interface go into `addons/_nonXPL/`. See [🧩 Addons](#-addons) for the full setup and the developer interface.


### Verification

Check `PCBS2.XPL.log` next to the game executable for entries like:

```
========================================
PCBS2.XPL v1.0.6 - XML Part Loader
========================================
[*] Process: ...\PCBuildingSimulator2\PCBS2.exe
[*] Loader:  ...\PCBuildingSimulator2\version.dll
[+] IL2CPP API loaded
[+] runtime_invoke hooked, bootstrap deferred to game thread
[+] Unity quit lifecycle hook installed
[+] Unity unload lifecycle hook installed
[+] Addon scan found 3 DLL candidate(s)
[+] Loaded XPL addon: CustomStickerImporter v1.0.0 [...\addons\CustomStickerImporter\CustomStickerImporter.dll]
[+] Loaded XPL addon: PCBS2.SocketLoader v1.0.0 [...\addons\PCBS2.SocketLoader\PCBS2.SocketLoader.dll]
[+] Loaded non-XPL DLL: GlumityToolSuite2.dll [...\addons\_nonXPL\GlumityToolSuite2.dll]
[+] Active XPL addons: 2
[+] Active non-XPL DLLs: 1
[+] Total mod files: 8
[+] TextAsset .ctor(CreateOptions, string) resolved
[+] Hooked PartsDatabase.Load
[+] Hooked PartsDatabase.ImportFromHTML
[+] Hooked CommonUI.SetVersionText
[+] SaveFix ready
[+] Hooked SaveLoadSystem.LoadPC
[+] Hooked SaveLoadSystem.LoadGame
[+] Hooked PartInstance.FixForVersion
[+] Hooked Inventory.OnInventoryUpdated
[+] Hooked VirtualComputer.CheckBiosError
[+] Hooked VirtualComputer.UpdateTabletApps
[+] Hooked OS.OnStartup
[+] Hooked WalkingState.SetSelected
[+] Hooked ComputerSave.GetBaseRAMInstance
[+] Hooked Slot.HandleRadiator
[+] Hooked ComputerSave.OnAfterDeserialize
[+] Hooked CalendarDay.UpdateEvents
[+] Hooked Job.OnDeserialization
[+] Ready
[=] Mod load complete: 8 imported, 0 failed, 8 header(s) injected
[=] Loaded Parts: 3052
[+] Main menu version text patched: PCBS2.XPL v1.0.6 | PC Building Simulator 2 v1.18.xx
```

> From 1.0.6 the log no longer lists every mod file individually - successful imports are summarized in the `Mod load complete` line, and only problems (`Empty or unreadable`, `ImportFromHTML crashed for`) are reported per file.

## 🧩 Addons

Since **v1.0.5**, PCBS2.XPL is also a small addon host. Native `.dll` addons placed under `addons/` are loaded into the game process during bootstrap, can resolve IL2CPP classes, and can create, disable and remove their own MinHook detours through helpers that PCBS2.XPL exports. This is how mods like the [Custom Sticker Importer](https://www.nexusmods.com/pcbuildingsimulator2/mods/144) and the [SocketLoader](https://www.nexusmods.com/pcbuildingsimulator2/mods/143) run alongside the part loader without each shipping its own `version.dll`.

### Folder Layout

The `addons/` folder is scanned **recursively**, and candidates load in alphabetical path order. The recommended layout is one subfolder per addon:

```
addons/
  CustomStickerImporter/
    CustomStickerImporter.dll
  PCBS2.SocketLoader/
    PCBS2.SocketLoader.dll
  _nonXPL/
    JellysSockets.dll
```

Any `.dll` that does **not** export the required `XPL_*` functions is skipped without being loaded (its `DllMain` is never executed - PCBS2.XPL inspects the PE export table on disk first). The exception is the `addons/_nonXPL/` folder (created automatically on first launch): every DLL in it, including subfolders, is loaded as a plain DLL, without the interface. This is the place for other mods' DLLs - see [Note 6](#note-6-running-alongside-other-dll-mods). If the same file name appears twice under `_nonXPL/`, only the first one in sorted order is loaded.

Addons and their dependencies are loaded with a restricted search path: the addon's own folder first, then the game folder and System32 - never `PATH` or the working directory. So a helper DLL your addon needs can simply sit next to it.

### Addon Interface

An addon is a normal 64-bit DLL that exports the following C functions. Three are required; three are optional.

| Export | Signature | Required | Purpose |
| ------ | --------- | :------: | ------- |
| `XPL_GetName`    | `const char* XPL_GetName()`               | ✅ | Display name shown in the log |
| `XPL_GetVersion` | `const char* XPL_GetVersion()`            | ✅ | Version string shown in the log |
| `XPL_Initialize` | `bool XPL_Initialize(const char* gameDir)` | ✅ | Setup. Return `true` to activate, `false` to abort/unload |
| `XPL_Tick`       | `void XPL_Tick()`                          | ➖ | Called once per frame on the game thread after bootstrap |
| `XPL_Shutdown`   | `void XPL_Shutdown()`                       | ➖ | Cleanup when the game quits |
| `XPL_GetFlags`   | `uint32_t XPL_GetFlags()`                   | ➖ | Optional behavior flags, see [Addon Flags](#addon-flags) |

Lifecycle and guarantees:

- **`XPL_Initialize`** runs *inside PCBS2.XPL's bootstrap*, on a real GC-tracked game thread, after the IL2CPP runtime is available and after `MH_Initialize()` has been called. That means it is safe to resolve IL2CPP classes and install hooks from here. `gameDir` is the folder containing `PCBS2.exe`, with a trailing separator, in the system's active code page (internally PCBS2.XPL uses Unicode paths). Returning `false` (or throwing) deactivates the addon: every hook it created through `XPL_CreateHook` - from the moment its DLL was loaded, including its `DllMain` - is removed again in reverse order, and the DLL is unloaded with `FreeLibrary` unless it sets the `NO_UNLOAD` [flag](#addon-flags).
- **`XPL_Tick`** runs on Unity's main thread only and is throttled with Unity's `Time.frameCount`, so it fires **once per frame**. During Unity's startup frame (which includes the part database load) it still runs once per managed invoke, as before. Nested ticks are skipped, and no new tick starts once the game is quitting. Keep the work light. If a tick throws, PCBS2.XPL catches it, disables further ticks for that addon, and logs it - the rest of the game keeps running. (If the frame counter can't be resolved, a warning is logged and the tick falls back to every main-thread invoke.)
- **`XPL_Shutdown`** is called from a hook on Unity's `Application.Internal_ApplicationQuit` / `Internal_ApplicationUnload`, after `Application.quitting` but while IL2CPP is still alive. Addons are shut down in reverse load order, each behind an SEH guard, and only once even if Unity raises both callbacks. The modules are intentionally not unloaded afterwards, so detours an addon couldn't remove never point into freed memory. PCBS2.XPL installs this hook *before* loading addons, so no addon can pre-empt it.

### Addon Flags

An addon may export `uint32_t XPL_GetFlags()` to tune how PCBS2.XPL treats it. The function is called right after the DLL is loaded; if it is missing or throws, no flags are set.

| Flag | Value | Effect |
| ---- | :---: | ------ |
| `XPL_ADDON_FLAG_NO_UNLOAD` | `1` | If the addon fails to start, it is **not** unloaded with `FreeLibrary` and stays mapped until the process exits. Use it when your DLL can't be unloaded safely - for example because its `DllMain` started threads or installed callbacks. Its hooks are still rolled back. |

```cpp
extern "C" __declspec(dllexport) uint32_t XPL_GetFlags() { return 1; /* XPL_ADDON_FLAG_NO_UNLOAD */ }
```

### Hook Service

PCBS2.XPL exports helpers so addons can share its already-initialized MinHook instance instead of initializing MinHook themselves:

```cpp
// Exported by version.dll (PCBS2.XPL). All return false on failure.

// Creates AND enables a hook in one call.
bool XPL_CreateHook(void* target, void* detour, void** original);

// New in 1.0.6: disable a hook. It stays registered and can still be
// removed with XPL_RemoveHook.
bool XPL_DisableHook(void* target);

// New in 1.0.6: remove a hook completely - restores the target and frees the
// trampoline. Don't call your saved `original` pointer after this succeeds.
bool XPL_RemoveHook(void* target);
```

Resolve them once from your DLL (for example in `XPL_Initialize`) with `GetProcAddress(GetModuleHandleA("version.dll"), "XPL_CreateHook")` and so on. `XPL_CreateHook` works from your `DllMain` onwards. Hooks created while your addon loads are tracked and cleaned up for you if it fails to start. If a second copy of PCBS2.XPL ends up in the process (for example under another proxy name), only the first one runs; the second stays passive and forwards these three calls to the first.

### Minimal Example Addon

A complete, buildable addon in a single file. It logs its name at startup and, as a demonstration, hooks a game method through `XPL_CreateHook`.

```cpp
// ExampleAddon.cpp  ->  addons/ExampleAddon/ExampleAddon.dll
#include <windows.h>

// ---- Hook service provided by PCBS2.XPL (version.dll) ----------------------
using XPL_CreateHookFn = bool (*)(void* target, void* detour, void** original);
static XPL_CreateHookFn g_createHook = nullptr;

// Example: intercept some game method. Resolve `targetPtr` however you like
// (IL2CPP class/method lookup, a known RVA, etc.).
using SomeMethod_t = void (*)(void* self, void* methodInfo);
static SomeMethod_t g_someMethod_orig = nullptr;

static void Hook_SomeMethod(void* self, void* methodInfo)
{
    // ... your logic here ...
    g_someMethod_orig(self, methodInfo);   // call the original
}

// ---- Required exports ------------------------------------------------------
extern "C" __declspec(dllexport) const char* XPL_GetName()    { return "Example Addon"; }
extern "C" __declspec(dllexport) const char* XPL_GetVersion() { return "1.0.0"; }

extern "C" __declspec(dllexport) bool XPL_Initialize(const char* gameDir)
{
    // Runs on a GC-tracked game thread; IL2CPP + MinHook are ready here.
    g_createHook = reinterpret_cast<XPL_CreateHookFn>(
        GetProcAddress(GetModuleHandleA("version.dll"), "XPL_CreateHook"));
    if (!g_createHook)
        return false;   // PCBS2.XPL unloads us

    // void* targetPtr = /* resolve the game method you want to hook */;
    // if (targetPtr)
    //     g_createHook(targetPtr, (void*)Hook_SomeMethod, (void**)&g_someMethod_orig);

    return true;        // activate
}

// ---- Optional exports ------------------------------------------------------
extern "C" __declspec(dllexport) void XPL_Tick()     { /* once per frame - keep it light */ }
extern "C" __declspec(dllexport) void XPL_Shutdown() { /* cleanup when the game quits */ }

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(h);
    return TRUE;
}
```

Build it as a 64-bit DLL (Release / x64) and drop the result at `addons/ExampleAddon/ExampleAddon.dll`. On the next launch it should appear in `PCBS2.XPL.log` as:

```
[+] Loaded XPL addon: Example Addon v1.0.0 [...\addons\ExampleAddon\ExampleAddon.dll]
```

> **Tip**: The exports must be undecorated C names (`XPL_GetName`, not `?XPL_GetName@@...`). Marking them `extern "C" __declspec(dllexport)` as above is enough; if you use a `.def` file, list the five names there instead.


## 🛠 Building from Source

### Requirements

- **[Visual Studio](https://visualstudio.microsoft.com/de/downloads/)** or newer with the *Desktop development with C++* workload
- **[Windows SDK 10](https://learn.microsoft.com/de-de/windows/apps/windows-sdk/downloads)**
- **C++ 14 or newer**


### Steps

1. Clone the repository - MinHook is already vendored under `third_party/minhook` so no additional dependencies are needed.
2. Open the solution in Visual Studio.
3. Set configuration to **Release / x64**.
4. Build. The output is `version.dll`. The release build links the C runtime statically, which is why no Visual C++ Redistributable is needed.


The project targets x64 only - PC Building Simulator 2 is a 64-bit IL2CPP Unity build, a 32-bit proxy would not load.

### Project Layout

| File             | Purpose |
| ---------------- | ------- |
| `dllmain.cpp`    | DllMain, single-instance claim, native init thread, and the deferred bootstrap via `il2cpp_runtime_invoke` |
| `proxy.cpp`      | Forwards all 17 `version.dll` exports to the real DLL, located via `GetSystemDirectoryW` at runtime |
| `addons.*`       | Addon loader (`XPL_*` addons and `addons/_nonXPL/`), PE export check, `XPL_CreateHook` / `XPL_DisableHook` / `XPL_RemoveHook`, `XPL_GetFlags`, hook rollback, per-frame tick and Unity quit/unload lifecycle hooks |
| `partloader.*`   | Recursive `mods/` scan, `PartsDatabase.Load` / `ImportFromHTML` hooks, dynamic header injection and the part-ID whitelist used by SaveFix |
| `savefix.*`      | SaveFix: in-memory pruning on save load (`SaveLoadSystem.LoadPC` / `LoadGame`, `ComputerSave.OnAfterDeserialize`, `Job.OnDeserialization`, ...) and SEH safety nets on game methods that fail on orphaned parts |
| `menuText.*`     | Main-menu version-text hook (`CommonUI.SetVersionText`) that prepends the PCBS2.XPL banner |
| `il2cpp.*`       | IL2CPP API loader and class/method/field lookup helpers |
| `hooking.*`      | Thin MinHook wrappers (create + enable in one step, with optional logging) |
| `config.*`       | `config/PCBS2.XPL.cfg` parsing and default creation (SaveFix toggle) |
| `pathutil.*`     | UTF-8/Unicode path conversion, recursive file search and folder creation |
| `logger.*`       | Win32 file logger writing to `PCBS2.XPL.log` |
| `version.h` / `version.rc` | Single source of truth for the version number and the DLL's version resource |


## 📄 Mod XML Format

PCBS2.XPL reads the exact same XML layout the game uses for its own parts. The file is parsed by the game's built-in `HTMLTableReader`, so no separate format spec or schema exists - if it works for a vanilla part, it works for a mod.

### File Format

A mod XML has two structural pieces:

1. **First line**: An asset name (any text - used for logging and error messages).
2. **Data row(s)**: One `<tr>` per part. Each `<td>` carries the value, and a `div="..."` attribute identifying which property it corresponds to.


```
GPU_Example
<table>
  <tr>
    <td div=""></td>
    <td div="Part Type">GPU</td>
    <td div="ID">GPU_Example_001</td>
    <td div="In Game">Yes</td>
    <td div="Manufacturer">ExampleCorp</td>
    <td div="Part Name">Example GPU</td>
    <td div="Price">1500</td>
  </tr>
</table>
```

PCBS2.XPL builds the property header automatically at runtime from the `div="..."` attributes of each row, so mod authors only need to write the data rows.

### Format Rules

- **Property Name**: Set via the `div="..."` attribute on each data cell. Case-sensitive
- **Property Value**: Goes between `<td>` and `</td>` on the data row
- **Required Fields**: `Part Type`, `ID`, and `In Game = Yes` must be present, otherwise the row is silently skipped by the game's reader
- **Multiple Parts**: A single XML may contain multiple data rows - useful for shipping a whole pack as one file. All parts in one XML must share the same `Part Type`
- **Overrides**: A row whose `ID` matches an existing vanilla or modded part overwrites that part rather than adding a new one


## 🔬 How It Works

PCBS2.XPL is a proxy DLL that loads into the game process at startup, then uses [MinHook](https://github.com/TsudaKageyu/minhook) to intercept a few methods of the game and hand it the mod XMLs - and, for SaveFix, to clean up loaded saves before the game uses them. Since v1.0.5 it also loads native addons during the same bootstrap.

1. **Proxy Load**: PCBS2.XPL is named `version.dll` and placed next to `PCBS2.exe`. Windows loads DLLs from the program's own folder before the system folder, so the game loads PCBS2.XPL instead of the real one. All 17 exports are forwarded to the real `version.dll`, which is located through the Windows system directory (`GetSystemDirectoryW`) rather than a fixed `C:\` path. A per-process marker makes sure only one copy of PCBS2.XPL initializes, even if it gets loaded a second time under another name; that copy stays passive and forwards the hook API to the first.
2. **Wait for the Game**: A background thread waits for `GameAssembly.dll` to load, then resolves the IL2CPP runtime API used to look up game classes by name.
3. **Defer Bootstrap to a Game Thread**: Doing IL2CPP work from the native init thread is unsafe - that thread is invisible to the runtime's garbage collector, which was the cause of the old cold-start crash. PCBS2.XPL therefore installs a single detour on `il2cpp_runtime_invoke` and stops there. The first time the game invokes a managed method - on a real, GC-tracked thread - the detour runs the bootstrap below exactly once (CAS-gated, with retries) and then steps aside.
4. **Load Addons**: The Unity quit/unload lifecycle hooks are installed first, so no addon can pre-empt them. Then every DLL in `addons/_nonXPL/` is loaded as a plain DLL, then every `.dll` under `addons/` that exports the `XPL_*` interface is loaded, its `XPL_Initialize(gameDir)` is called behind an SEH guard, and it is added to the active list. If initialization fails, the hooks that addon created are removed again.
5. **Install the Hooks**: MinHook places detours on `PartsDatabase.Load` (part injection), `CommonUI.SetVersionText` (version banner), and, when SaveFix is on, on `SaveLoadSystem.LoadPC` / `LoadGame`, `PartInstance.FixForVersion`, `Inventory.OnInventoryUpdated` and the related safety-net methods. Method pointers to `PartsDatabase.ImportFromHTML` and the `UnityEngine.TextAsset(CreateOptions, string)` constructor are resolved at the same time.
6. **Scan Mods**: The `mods/` folder is walked recursively, every `.xml` file found is queued by path.
7. **Injection**: When the game calls `PartsDatabase.Load()`, the detour first runs the original method (loading every vanilla part). It then iterates the queued mod files: each XML is read from disk, a property header is built from the `div="..."` attributes of the first data row and prepended to the table, the result is wrapped in a `TextAsset`, and passed to `ImportFromHTML` - the same method the game uses internally for its own part assets.
The game's own `HTMLTableReader` parses the table, the game's own `PartDesc.Create` factory builds the right subclass for each row, and the game's own virtual `ImportProp` dispatch sets every property. PCBS2.XPL never constructs a `PartDesc`, never sets a property, never touches the database directly - it just hands the game a `TextAsset` and lets the vanilla loading code do the rest.
8. **SaveFix**: Once the full part list is known, the `SaveLoadSystem` detours inspect each save as it loads and remove any part whose `ID` is no longer present in the database - the leftover of an uninstalled mod - before the game can choke on it. Emptied slots are nulled and any water-cooling loops or tubing that referenced the removed part are pruned, so the rest of the build stays intact. Pruning happens in memory only - the save file on disk is never modified by SaveFix itself. The whole pass is SEH-guarded: if anything unexpected happens, the error is logged, pruning stops, and the game keeps running (the loaded save may then be only partially cleaned). SaveFix can be disabled in `config/PCBS2.XPL.cfg`.
9. **Tick**: After bootstrap, `XPL_Tick` runs once per frame across the active addons (SEH-guarded per addon).
10. **Shutdown**: When the game quits, the Unity lifecycle hook runs `XPL_Shutdown` for every active addon before the process is torn down.


### Technical Flow

```
┌─────────────────────────────────────────────────────────────┐
│ Setup Phase  (native init thread)                           │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│     Game starts                                             │
│         │                                                   │
│         ▼                                                   │
│     Windows loads version.dll (PCBS2.XPL)                   │
│         │                                                   │
│         ▼                                                   │
│     Wait for GameAssembly.dll                               │
│         │                                                   │
│         ▼                                                   │
│     Resolve IL2CPP runtime + MH_Initialize()                │
│         │                                                   │
│         ▼                                                   │
│     Hook il2cpp_runtime_invoke, defer the rest              │
│                                                             │
└─────────────────────────────────────────────────────────────┘
                               │
                               ▼
┌─────────────────────────────────────────────────────────────┐
│ Bootstrap Phase  (first managed call, GC-tracked thread)    │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│     runtime_invoke detour fires once (CAS-gated)            │
│         │                                                   │
│         ├──────────────────┬──────────────────┐            │
│         ▼                  ▼                  ▼            │
│     Load addons/       Install hooks:     Scan mods/       │
│      • _nonXPL DLLs      • PartsDatabase    recursively    │
│      • XPL_* addons        .Load            into queue     │
│        (Initialize)      • SetVersionText                  │
│                          • SaveFix set                     │
│                          • Unity quit                      │
│                                                             │
└─────────────────────────────────────────────────────────────┘
                               │
                               ▼
┌─────────────────────────────────────────────────────────────┐
│ Injection Phase  (on PartsDatabase.Load)                    │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│     Run original Load() - vanilla parts populate m_parts    │
│         │                                                   │
│         ▼                                                   │
│     For each queued mod XML:                                │
│       • Read file into memory                               │
│       • Inject property header from div="..." attributes    │
│       • Wrap content in a TextAsset                         │
│       • Call PartsDatabase.ImportFromHTML(asset)            │
│         │                                                   │
│         ▼                                                   │
│     Vanilla pipeline parses rows, builds PartDescs, adds    │
│     them to m_parts - mods now indistinguishable from       │
│     built-in content                                        │
│                                                             │
└─────────────────────────────────────────────────────────────┘
                               │
                               ▼
┌─────────────────────────────────────────────────────────────┐
│ Runtime Phase  (per frame / per save load)                  │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│     • XPL_Tick() once per frame (SEH-guarded per addon)     │
│     • SaveFix on SaveLoadSystem.LoadPC / LoadGame:          │
│         prune parts whose ID left the database,             │
│         null emptied slots, drop orphaned water loops       │
│         (SEH-guarded - errors are logged, game continues)   │
│                                                             │
└─────────────────────────────────────────────────────────────┘
                               │
                               ▼
┌─────────────────────────────────────────────────────────────┐
│ Shutdown Phase  (on Application quit / unload)              │
├─────────────────────────────────────────────────────────────┤
│                                                             │
│     • XPL_Shutdown() across active addons (SEH-guarded)     │
│     • Modules stay loaded until process teardown            │
│                                                             │
└─────────────────────────────────────────────────────────────┘
```

## 🌟 Part Types

The `Part Type` field of each mod row must match a string the game's `PartDesc.Create` factory recognizes. PCBS2 Part Creator exports the correct strings automatically, so manual editing is rarely needed.

### Supported Part Type values

| Category        | Accepted `Part Type` values                                                                   |
| --------------- | --------------------------------------------------------------------------------------------- |
| Core components | `GPU`, `WaterCooledGPU`, `CPU`, `RAM`, `Motherboard`, `PSU`, `Case`                           |
| Storage         | `HDD`, `SSD`, `M2`                                                                            |
| Cooling         | `Air Cooler`, `Liquid Cooler`, `Case Fan`, `Radiator`                                         |
| Water cooling   | `CPUBlock`, `GPUBlock`, `MotherboardBlock`, `MemoryBlock`, `Pump`, `PumpReservoir`, `Coolant` |
| Connectivity    | `Cable`, `CableConnectors`, `Pipes`, `PipeConnectors`                                         |
| Peripherals     | `Monitor`, `Keyboard`, `Mouse`, `Mousepad`, `Headset`, `Microphone`                           |
| Accessories     | `Decoration`, `RamHeatsink`, `PowerSplitter`, `PowerAdapter`                                  |
| Software & misc | `Program`, `USB Drive`, `Tool`, `Tool Upgrade`                                                |

> **Note**: Strings are case-sensitive and the spaces in multi-word values (`Air Cooler`, `Case Fan`, `Tool Upgrade`, `USB Drive`) are part of the name - omit or replace them and the game will reject the row.

## 📖 Usage Notes

This section is for mod authors and players setting up a `mods/` folder for the first time. If you only want to use existing mods, follow the [Installation](#-installation) steps - the notes below cover common questions that come up during authoring and distribution.

### Note 1: Adding a Single Part

Place `mods/MyCustomGPU.xml` in the mods folder. The filename doesn't matter - the game identifies parts by their `ID` field.
Launch the game and the part appears in the shop and inventory.

### Note 2: One or Multiple Parts Per File

A mod XML can contain a single part or many. PCBS2.XPL builds the property header from the first data row's `div="..."` attributes, then every `<tr>` in the file becomes one part.
The catch: all parts in one XML must be of the same `Part Type`, since they share the same generated header. A pack of fifteen GPUs in one XML is fine; mixing one GPU and one CPU in the same file is not - use two files instead.

### Note 3: Organizing the mods/ Folder

PCBS2.XPL scans `mods/` recursively, so subfolders are allowed and never required. Both layouts work:

```
mods/
  MyGPU.xml
  MyCPU.xml
```

```
mods/
  GPU/
    MyGPU.xml
  CPU/
    MyCPU.xml
```

Use whatever makes sense for your collection. The game only sees the parts inside the files, not their folder structure.

### Note 4: Shipping a Parts Pack

Drop all `.xml` files (and any subfolders) into `mods/` - no manifest, no installer, no load order. The game's pipeline handles every part type uniformly.
To distribute the pack, zip the XMLs (with their folder structure if any) and let users extract them into their own `mods/` folder.

### Note 5: Overriding Vanilla Parts

If a mod row uses an `ID` that already exists in the parts database (vanilla or from another mod), the existing part is overwritten with the new values.
This is useful for balance mods that want to tweak a specific vanilla part without redefining it from scratch. To **add** a new part instead of overriding, simply pick an `ID` that doesn't collide with anything in vanilla - PCBS2 Part Creator's `_Custom_######` suffix is one common convention.

### Note 6: Running Alongside Other DLL Mods

Some mods (e.g. [Jelly's Socket Creator](https://github.com/ZeOs360/JellysSocketCreator), GlumityToolSuite2) ship as native DLLs without the XPL interface - some of them even as `version.dll`, so they compete for the same slot.
Keep PCBS2.XPL as `version.dll`, give the other mod's DLL its own name (for example `JellysSockets.dll`), and move it into `addons/_nonXPL/`.
PCBS2.XPL loads every DLL in that folder on startup, so both run side by side. Duplicates are skipped, so the same file is never loaded twice. Any *new* addon should use the [XPL interface](#-addons) instead.

> **Changed in 1.0.6**: Earlier versions only accepted two hard-coded file names (`JellysSockets.dll`, `GlumityToolSuite2.dll`) in the game folder. That list is gone - use `addons/_nonXPL/` for any non-XPL DLL.

### Note 7: Updating or Removing Mods

Modded parts are loaded fresh on every launch, so updating a mod is just replacing its XML file. Removing a mod is deleting the XML.
Save files reference parts by `ID`. With **SaveFix** enabled (the default), removing a mod no longer breaks the save - on load, any part whose `ID` is no longer present is pruned out, emptied slots are cleared, and water-cooling loops or pipes that used the part are cleaned up, so the save still opens and the freed slots can be rebuilt. Keeping `ID`s stable across updates is still good practice, since a changed `ID` is treated as a removed part.
SaveFix can be turned off in `config/PCBS2.XPL.cfg` (`SaveFix=false`); with it disabled, a save that references a missing modded part will fail to load that part, as before. See [Note 9](#note-9-savefix).

### Note 8: Duplicate IDs Across Files

If two XML files declare the same `ID`, the file loaded last wins (the earlier one is effectively overwritten).
File load order follows the recursive directory walk, which is not strictly alphabetical. For predictable behavior, ensure every mod uses a unique `ID` unless you specifically intend to override another mod.

### Note 9: SaveFix

SaveFix keeps your saves loadable when a part mod is removed or its `ID` changes. Without it, the game throws as soon as it tries to load a part `ID` that no longer exists in the database, and the save won't open.

On every save load, SaveFix:

- Removes parts whose `ID` is no longer present - across the active PC plus parts in storage, on the bench, and being carried
- Clears the slots those parts occupied, so they read as empty and can be rebuilt
- Prunes any custom water-cooling loops and the tubing connected to a removed part, leaving the rest of the loop intact


It only ever runs once the full part database has loaded, and it refuses to prune if the list of known parts looks too small (a sign that part loading failed), so it won't remove valid parts by mistake. Pruning happens in memory on load; the save file on disk is not modified by SaveFix itself (it changes only when the game saves again). The entire pass is SEH-guarded - if anything unexpected happens, the error is logged and pruning stops, which can leave the loaded save partially cleaned. Every cleanup is recorded in `PCBS2.XPL.log`. To disable it, set `SaveFix=false` in `config/PCBS2.XPL.cfg` (created automatically on first launch).
> **Save still won't load?** If a save doesn't open and SaveFix can't rescue it, please send me your `Player.log` on [Discord](https://discord.gg/TNx7MAR) so I can look into a fix. You'll find it at `%USERPROFILE%\AppData\LocalLow\Epic Games Publishing\PCBS2\Player.log`.

### Note 10: Writing an Addon

Native addons live under `addons/` and use the small `XPL_*` interface documented in [🧩 Addons](#-addons). The three required exports are `XPL_GetName`, `XPL_GetVersion` and `XPL_Initialize`; `XPL_Tick`, `XPL_Shutdown` and `XPL_GetFlags` are optional. Use the exported `XPL_CreateHook`, `XPL_DisableHook` and `XPL_RemoveHook` to share PCBS2.XPL's MinHook instance rather than initializing MinHook again in your own DLL.

## 🐛 Troubleshooting

Most issues can be diagnosed from `PCBS2.XPL.log` in the game directory. Check it first - the prefixes (`[+]` success, `[*]` info, `[ ]` skipped, `[!]` warning, `[-]` error, `[=]` summary) indicate the severity of each event. For issues with the parts themselves, the game's own `Player.log` (under `%USERPROFILE%\AppData\LocalLow\Epic Games Publishing\PCBS2\`) often contains additional clues from the vanilla loading pipeline. If neither log helps, the categories below cover the common failure modes.

### Game Doesn't Start

**Symptoms**: Game window flashes and closes, or doesn't launch at all. No `PCBS2.XPL.log` is created.

**Solutions**:

- Verify `version.dll` is directly next to `PCBS2.exe`, not in a subfolder
- Confirm the build matches your platform - only an x64 build exists, 32-bit Windows is not supported
- Temporarily rename `version.dll` to confirm it's the cause. If the game still doesn't start, the issue is unrelated to PCBS2.XPL
- Antivirus software sometimes quarantines unknown DLLs in game directories - check the quarantine folder


### No Log File Is Created

**Symptoms**: Game launches normally, but `PCBS2.XPL.log` doesn't appear.

**Solutions**:

- The proxy isn't loading. Verify the filename is exactly `version.dll`, not `version (1).dll` or similar
- The game folder must be writable. Epic Games libraries under `Program Files` may require running the game once as administrator, or moving the library to a user-writable location
- Another mod's `version.dll` may still be occupying the slot - rename it and move it to `addons/_nonXPL/`, see [Note 6](#note-6-running-alongside-other-dll-mods)


### Mods Don't Appear In-Game

**Symptoms**: The log shows `[=] Mod load complete: N imported, 0 failed`, but the modded parts aren't visible in the shop or inventory.

**Solutions**:

1. **Check Player.log**. The game's `HTMLTableReader` logs a `Couldn't find parts in <name>` warning when an XML's structure doesn't match what it expects. Open `%USERPROFILE%\AppData\LocalLow\Epic Games Publishing\PCBS2\Player.log` and search for "Couldn't find parts" - if present, the XML format is off
2. **Verify `In Game = Yes`**. Rows where `In Game` is empty, `No`, or missing are silently dropped by the game's loader, even if everything else is correct
3. **Confirm the `Part Type` is supported**. If the type isn't one of the [supported values](#supported-part-type-values), the part will never appear - the loader has no class to instantiate
4. **Watch for ImportFromHTML crashes**. `[-] ImportFromHTML crashed for: <file>` in `PCBS2.XPL.log` indicates the XML caused an exception inside the game's loader. Compare structurally against a known-working PCBS2 Part Creator export


### An Addon Doesn't Load

**Symptoms**: An addon DLL is in `addons/` but the log shows `[ ] Skipping non-XPL DLL: ...` or no `[+] Loaded XPL addon` line for it.

**Solutions**:

- Confirm the DLL exports all three required functions with **undecorated** names: `XPL_Initialize`, `XPL_GetName`, `XPL_GetVersion`. A C++-mangled name won't be recognized - use `extern "C" __declspec(dllexport)` or a `.def` file
- Confirm it's a 64-bit DLL. A 32-bit DLL is rejected
- `[-] LoadLibrary failed for addon: <file> (GLE=<code>)` shows the Windows error code - `126` usually means a dependency of the addon is missing (place it next to the addon DLL), `193` means it isn't a 64-bit DLL
- `[-] Addon initialize failed` / `[-] Addon initialize crashed` means `XPL_Initialize` returned `false` or threw - check the addon's own logging. A following `[*] Removed N hook(s) created by failed addon` line confirms its hooks were cleaned up
- `[-] Addon tick crashed; disabling tick for: <name>` means the addon stayed loaded but its `XPL_Tick` faulted and was disabled; the rest of the game is unaffected
- If the DLL is from another mod and has no XPL interface, move it to `addons/_nonXPL/` - it should then appear as `[+] Loaded non-XPL DLL: ...`


### Cold-Start Crash

**Symptoms**: The first launch after a reboot crashes; subsequent launches work fine. (Fixed in 1.0.2.)

**Solutions**:

- This was caused by PCBS2.XPL doing IL2CPP work on its native init thread, which the runtime's garbage collector doesn't track. As of 1.0.2 the bootstrap is deferred onto a real, GC-tracked game thread via an `il2cpp_runtime_invoke` hook, which resolves it - make sure you're on 1.0.2 or newer
- If it still occurs on a current build, the timing window may be unusual on your system. Open an [issue](https://github.com/PCBSPartCreator/PCBS2.XPL/issues) with the log and approximate hardware specs


### "Class Not Found" Errors

**Symptoms**: Log lines like `[-] PartsDatabase unresolved, giving up`, `[-] UnityEngine.TextAsset class not found` or other `... not found` messages.

**Solutions**:

- A game update changed the IL2CPP class layout. Check the [Issues](https://github.com/PCBSPartCreator/PCBS2.XPL/issues) page for a tracking ticket, or wait for an updated PCBS2.XPL release
- Confirm you're running the official Epic Games release - modified or pirated builds may have stripped or renamed classes


### Hook Installation Failed

**Symptoms**: `[-] Hook on PartsDatabase.Load failed (MH_STATUS=...)` in the log.

**Solutions**:

- Another mod may have already hooked the same method. Disable other DLL-based mods one at a time to identify the conflict
- For any other status code, open an [issue](https://github.com/PCBSPartCreator/PCBS2.XPL/issues) with the full log attached


### Game Crashes Mid-Injection

**Symptoms**: Game crashes shortly after launch. The log ends after `[+] Ready` without a `[=] Mod load complete` line.

**Solutions**:

- One of the mod XMLs is the likely cause. To identify it, move all XMLs out of `mods/`, then add them back in halves until the crash returns
- Open the suspected XML and verify it has all required fields - comparing against a vanilla part exported through PCBS2 Part Creator is the fastest cross-check
- A missing or invalid `Asset Path` is a frequent culprit: the part loads, but crashes the game when it later tries to instantiate the (nonexistent) prefab
- If the crash persists with a single isolated XML, the file is the cause - report it to the mod's author


## © Credits

PCBS2.XPL bundles the following third-party libraries:

- **[MinHook](https://github.com/TsudaKageyu/minhook)** by Tsuda Kageyu - minimal x86/x64 API hooking library, used for the game-method detours and shared with addons via `XPL_CreateHook`, `XPL_DisableHook` and `XPL_RemoveHook` [(BSD-2-Clause)](https://opensource.org/license/BSD-2-Clause)

---


<div align="center">

**Made with ❤️ by anonymus637**  
<sub>Parts of this project and its documentation were created with the help of AI.</sub>
</div>
