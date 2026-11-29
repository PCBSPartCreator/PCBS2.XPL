#pragma once

// Prunes parts of uninstalled mods from saves at load time (in memory only,
// the save file is untouched) and installs SEH nets on the game methods that
// NRE on such orphans.
void SaveFix_Install();