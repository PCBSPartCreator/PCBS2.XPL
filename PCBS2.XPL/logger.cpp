#include "logger.h"
#include "pathutil.h"
#include "version.h"
#include <windows.h>
#include <strsafe.h>
#include <cstdarg>
#include <cstring>

namespace {
    HANDLE  g_file = INVALID_HANDLE_VALUE;
    SRWLOCK g_lock = SRWLOCK_INIT;

    // Caller holds g_lock.
    void WriteLine(const char* s, size_t len)
    {
        DWORD written = 0;
        WriteFile(g_file, s, (DWORD)len, &written, nullptr);
        WriteFile(g_file, "\r\n", 2, &written, nullptr);
    }
}

namespace Logger {

    void Init(const char* dir)
    {
        const std::wstring path = Utf8ToWide(std::string(dir ? dir : "") + "PCBS2.XPL.log");

        AcquireSRWLockExclusive(&g_lock);
        if (g_file != INVALID_HANDLE_VALUE)
            CloseHandle(g_file);

        g_file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

        if (g_file != INVALID_HANDLE_VALUE) {
            static const char kBanner[] =
                "========================================\r\n"
                "PCBS2.XPL v" XPL_VERSION_STR " - XML Part Loader\r\n"
                "========================================";
            WriteLine(kBanner, sizeof(kBanner) - 1);
        }
        ReleaseSRWLockExclusive(&g_lock);
    }

    void Log(const char* msg)
    {
        if (!msg)
            return;

        AcquireSRWLockExclusive(&g_lock);
        if (g_file != INVALID_HANDLE_VALUE)
            WriteLine(msg, strlen(msg));
        ReleaseSRWLockExclusive(&g_lock);
    }

    void Logf(const char* fmt, ...)
    {
        char buf[1024];
        va_list args;
        va_start(args, fmt);
        StringCchVPrintfA(buf, ARRAYSIZE(buf), fmt, args);   // truncates, always terminated
        va_end(args);
        Log(buf);
    }

    void Close()
    {
        AcquireSRWLockExclusive(&g_lock);
        if (g_file != INVALID_HANDLE_VALUE) {
            CloseHandle(g_file);
            g_file = INVALID_HANDLE_VALUE;
        }
        ReleaseSRWLockExclusive(&g_lock);
    }

}