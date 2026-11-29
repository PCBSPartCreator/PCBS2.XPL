#pragma once
#include <string>
#include <vector>

// Paths are kept as UTF-8 internally and converted at the Win32 boundary, so
// non-ANSI user or folder names work with the W APIs.
std::wstring Utf8ToWide(const std::string& s);
std::string  WideToUtf8(const std::wstring& w);
std::string  WideToAnsi(const std::wstring& w);

std::string JoinPath(const std::string& dir, const char* name);
std::string FileNameOf(const std::string& path);
std::string ToLowerAscii(std::string s);
bool        EndsWithNoCase(const std::string& s, const char* suffix);

// Recursive, in FindFirstFile order. ext is matched case-insensitively.
void FindFilesRecursive(const std::string& dir, const char* ext, std::vector<std::string>& out, int depth = 0);

// True if dir is an existing folder. A missing one is created and false is
// returned, since there is nothing in it to scan yet.
bool PrepareScanFolder(const std::string& dir, const char* label);

// Empty on failure.
std::string ReadWholeFile(const std::string& path);