#include "menuText.h"
#include "hooking.h"
#include "il2cpp.h"
#include "logger.h"
#include "version.h"
#include <cstring>
#include <string>

typedef void (*CommonUI_SetVersionText_t)(void* self, bool forceOff, void* mi);
typedef Il2CppString* (*UIText_GetText_t)(void* self, void* mi);
typedef void (*UIText_SetText_t)(void* self, Il2CppString* value, void* mi);

static CommonUI_SetVersionText_t g_setVersionTextOrig = nullptr;
static UIText_GetText_t          g_getText = nullptr;
static UIText_SetText_t          g_setText = nullptr;
static const Il2CppMethodInfo* g_getTextInfo = nullptr;
static const Il2CppMethodInfo* g_setTextInfo = nullptr;
static int                       g_versionTextOffset = -1;

static const char kVersionPrefix[] = "PCBS2.XPL v" XPL_VERSION_STR " | PC Building Simulator 2 ";

static void Hook_CommonUI_SetVersionText(void* self, bool forceOff, void* mi)
{
    GcThreadGuard guard;
    g_setVersionTextOrig(self, forceOff, mi);

    if (forceOff)
        return;

    void* versionText = GetRef(self, g_versionTextOffset);
    if (!versionText)
        return;

    const std::string current = Utf16ToUtf8(g_getText(versionText, (void*)g_getTextInfo));
    if (current.empty() || current.compare(0, sizeof(kVersionPrefix) - 1, kVersionPrefix) == 0)
        return;

    const std::string patched = kVersionPrefix + current;
    Il2CppString* managedText = il2cpp_string_new(patched.c_str());
    if (!managedText)
        return;

    g_setText(versionText, managedText, (void*)g_setTextInfo);

    // Runs on every pause-menu open; a log write each time caused a visible stutter.
    static bool s_logged = false;
    if (!s_logged) {
        s_logged = true;
        Logger::Logf("[+] Main menu version text patched: %s", patched.c_str());
    }
}

bool VersionTextHook_Install()
{
    static bool s_installed = false;
    if (s_installed)
        return true;

    Il2CppClass* commonUI = IL2CPP_FindClass("", "CommonUI");
    Il2CppClass* text = IL2CPP_FindClass("UnityEngine.UI", "Text");

    const char* missing = nullptr;
    void* target = nullptr;
    if (!commonUI)
        missing = "CommonUI class";
    else if (!text)
        missing = "UnityEngine.UI.Text class";
    else if ((g_versionTextOffset = FieldOff(commonUI, "VersionText")) < 0)
        missing = "CommonUI.VersionText field";
    else if (!(g_setText = (UIText_SetText_t)IL2CPP_ResolveMethod(text, "set_text", 1, &g_setTextInfo)))
        missing = "Text.set_text";
    else if (!(g_getText = (UIText_GetText_t)IL2CPP_ResolveMethod(text, "get_text", 0, &g_getTextInfo)))
        missing = "Text.get_text";
    else if (!(target = IL2CPP_ResolveMethod(commonUI, "SetVersionText", 1)))
        missing = "CommonUI.SetVersionText";

    if (missing) {
        Logger::Logf("[!] Main menu version text hook skipped: %s not found", missing);
        return false;
    }

    s_installed = Hook_AttachLogged(target, Hook_CommonUI_SetVersionText, &g_setVersionTextOrig,
        "CommonUI.SetVersionText");
    return s_installed;
}