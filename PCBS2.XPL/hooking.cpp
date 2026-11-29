#include "hooking.h"
#include "logger.h"

MH_STATUS Hook_Attach(void* target, void* detour, void** original)
{
    MH_STATUS status = MH_CreateHook(target, detour, original);
    if (status != MH_OK)
        return status;

    status = MH_EnableHook(target);
    if (status != MH_OK) {
        MH_RemoveHook(target);
        if (original)
            *original = nullptr;
    }
    return status;
}

bool Hook_AttachLogged(void* target, void* detour, void** original, const char* name)
{
    const MH_STATUS status = Hook_Attach(target, detour, original);
    if (status == MH_OK) {
        Logger::Logf("[+] Hooked %s", name);
        return true;
    }
    Logger::Logf("[-] Hook on %s failed (MH_STATUS=%d)", name, (int)status);
    return false;
}