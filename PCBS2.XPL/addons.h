#pragma once
#include <windows.h>
#include <string>

// Set from DllMain. A secondary XPL instance forwards the hook API to the primary.
void Addons_SetInstance(HMODULE self, HMODULE primary, bool isPrimary);

// Hooks Unity's quit/unload callbacks so XPL_Shutdown runs while IL2CPP is alive.
void Addons_InstallLifecycleHooks();

// Loads every XPL addon and non-XPL DLL under addons\ (sorted, recursive).
void Addons_Load(const std::string& gameDir, const std::string& gameDirAnsi);

void Addons_Tick();