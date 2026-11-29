#pragma once
#include <sal.h>

// Plain Win32 file log (PCBS2.XPL.log). No per-line flush: WriteFile data
// sits in the system cache and still reaches the disk if the game crashes.
namespace Logger {
    void Init(const char* dir);   // UTF-8, with trailing backslash
    void Log(const char* msg);
    void Logf(_Printf_format_string_ const char* fmt, ...);
    void Close();
}