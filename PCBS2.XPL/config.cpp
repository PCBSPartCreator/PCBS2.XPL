#include "config.h"
#include "logger.h"
#include "pathutil.h"
#include <windows.h>

static std::string Trim(const std::string& s)
{
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
        return std::string();
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

static bool ParseBool(const std::string& value, bool fallback)
{
    const std::string s = ToLowerAscii(value);
    if (s == "true" || s == "1" || s == "yes" || s == "on")
        return true;
    if (s == "false" || s == "0" || s == "no" || s == "off")
        return false;
    return fallback;
}

static void WriteDefaultConfig(const std::string& path)
{
    static const char kDefault[] =
        "# PCBS2.XPL configuration\r\n"
        "# SaveFix=true  -> remove parts from saves whose mod is no longer installed\r\n"
        "# SaveFix=false -> leave saves untouched (part injection still runs)\r\n"
        "SaveFix=true\r\n";

    HANDLE h = CreateFileW(Utf8ToWide(path).c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        Logger::Logf("[-] Could not create config file (defaulting SaveFix=true): %s", path.c_str());
        return;
    }

    DWORD written = 0;
    WriteFile(h, kDefault, (DWORD)(sizeof(kDefault) - 1), &written, nullptr);
    CloseHandle(h);
    Logger::Logf("[+] Created default config: %s", path.c_str());
}

bool Config_IsSaveFixEnabled(const std::string& gameDir)
{
    const std::string dir = JoinPath(gameDir, "config");
    const std::string path = JoinPath(dir, "PCBS2.XPL.cfg");

    if (GetFileAttributesW(Utf8ToWide(dir).c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (CreateDirectoryW(Utf8ToWide(dir).c_str(), nullptr))
            Logger::Logf("[+] Created config folder: %s", dir.c_str());
        else
            Logger::Logf("[-] Failed to create config folder. Error: %lu", GetLastError());
    }

    if (GetFileAttributesW(Utf8ToWide(path).c_str()) == INVALID_FILE_ATTRIBUTES) {
        WriteDefaultConfig(path);
        return true;
    }

    // An unreadable file reads as empty and falls back to the default.
    const std::string data = ReadWholeFile(path);
    bool saveFix = true;

    size_t start = 0;
    while (start < data.size()) {
        const size_t nl = data.find('\n', start);
        const size_t end = (nl == std::string::npos) ? data.size() : nl;
        const std::string line = Trim(data.substr(start, end - start));
        start = end + 1;

        if (line.empty() || line[0] == '#' || line[0] == ';')
            continue;
        const size_t eq = line.find('=');
        if (eq != std::string::npos && ToLowerAscii(Trim(line.substr(0, eq))) == "savefix")
            saveFix = ParseBool(Trim(line.substr(eq + 1)), true);
    }
    return saveFix;
}