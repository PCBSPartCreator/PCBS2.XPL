#pragma once
#include <string>

struct Il2CppClass;

// Scans mods\ for XML part tables and hooks PartsDatabase so they are
// imported on the first Load. False if a required hook could not be installed.
bool PartLoader_Install(Il2CppClass* partsDatabase, const std::string& gameDir);

// Part-ID whitelist (stock + imported mods). Usable once the first Load has
// finished and the list is above the sanity floor.
bool PartLoader_WhitelistUsable();
bool PartLoader_IsKnownId(const std::string& id);