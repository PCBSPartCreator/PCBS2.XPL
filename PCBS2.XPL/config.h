#pragma once
#include <string>

// Reads config\PCBS2.XPL.cfg; writes a default (SaveFix=true) if missing.
bool Config_IsSaveFixEnabled(const std::string& gameDir);