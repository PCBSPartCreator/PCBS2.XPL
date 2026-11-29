#pragma once
#include <MinHook.h>

// Create + enable in one step. On failure nothing stays registered and
// *original is cleared, so no half-installed hook is left behind.
MH_STATUS Hook_Attach(void* target, void* detour, void** original);

// Same, with a "[+] Hooked <name>" / "[-] Hook on <name> failed" log line.
bool Hook_AttachLogged(void* target, void* detour, void** original, const char* name);

// Typed overloads: detour and original must share one signature, so a
// mismatched typedef fails to compile instead of corrupting the call.
template <class Fn>
inline MH_STATUS Hook_Attach(void* target, Fn detour, Fn* original)
{
    return Hook_Attach(target, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original));
}

template <class Fn>
inline bool Hook_AttachLogged(void* target, Fn detour, Fn* original, const char* name)
{
    return Hook_AttachLogged(target, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original), name);
}