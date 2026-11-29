#include "pathutil.h"
#include "logger.h"
#include <windows.h>
#include <cstring>

std::wstring Utf8ToWide(const std::string& s)
{
    if (s.empty())
        return std::wstring();

    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0)
        return std::wstring();

    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

static std::string WideToCodePage(const std::wstring& w, UINT codePage)
{
    if (w.empty())
        return std::string();

    const int n = WideCharToMultiByte(codePage, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        return std::string();

    std::string s((size_t)n, '\0');
    WideCharToMultiByte(codePage, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

std::string WideToUtf8(const std::wstring& w) { return WideToCodePage(w, CP_UTF8); }
std::string WideToAnsi(const std::wstring& w) { return WideToCodePage(w, CP_ACP); }

std::string JoinPath(const std::string& dir, const char* name)
{
    if (dir.empty())
        return name;

    const char last = dir.back();
    return (last == '\\' || last == '/') ? dir + name : dir + "\\" + name;
}

std::string FileNameOf(const std::string& path)
{
    const size_t pos = path.find_last_of("\\/");
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

std::string ToLowerAscii(std::string s)
{
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
    }
    return s;
}

bool EndsWithNoCase(const std::string& s, const char* suffix)
{
    const size_t n = strlen(suffix);
    if (n > s.size())
        return false;

    const char* tail = s.c_str() + (s.size() - n);
    for (size_t i = 0; i < n; ++i) {
        char a = tail[i], b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b)
            return false;
    }
    return true;
}

void FindFilesRecursive(const std::string& dir, const char* ext, std::vector<std::string>& out, int depth)
{
    // Guards against junction/symlink cycles; real mod trees are far shallower.
    if (depth > 16)
        return;

    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(Utf8ToWide(JoinPath(dir, "*")).c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE)
        return;

    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;

        const std::string fullPath = JoinPath(dir, WideToUtf8(fd.cFileName).c_str());
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            FindFilesRecursive(fullPath, ext, out, depth + 1);
        else if (EndsWithNoCase(fullPath, ext))
            out.push_back(fullPath);
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
}

bool PrepareScanFolder(const std::string& dir, const char* label)
{
    const std::wstring wide = Utf8ToWide(dir);
    const DWORD attrs = GetFileAttributesW(wide.c_str());

    if (attrs == INVALID_FILE_ATTRIBUTES) {
        if (!CreateDirectoryW(wide.c_str(), nullptr))
            Logger::Logf("[-] Failed to create %s folder. Error: %lu", label, GetLastError());
        else
            Logger::Logf("[+] Created %s folder: %s", label, dir.c_str());
        return false;
    }
    if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        Logger::Logf("[-] %s exists but is not a folder: %s", label, dir.c_str());
        return false;
    }
    return true;
}

std::string ReadWholeFile(const std::string& path)
{
    HANDLE h = CreateFileW(Utf8ToWide(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return std::string();

    std::string data;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(h, &size) && size.QuadPart > 0) {
        data.resize((size_t)size.QuadPart);
        DWORD got = 0;
        if (!ReadFile(h, &data[0], (DWORD)data.size(), &got, nullptr))
            got = 0;
        data.resize(got);
    }
    CloseHandle(h);
    return data;
}