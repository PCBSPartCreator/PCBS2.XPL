#include "partloader.h"
#include "hooking.h"
#include "il2cpp.h"
#include "logger.h"
#include "pathutil.h"
#include <set>
#include <vector>

typedef void (*PartsDatabase_Load_t)(void* self, void* mi);
typedef void (*PartsDatabase_ImportFromHTML_t)(void* self, void* asset, void* mi);
typedef void (*TextAsset_Ctor_t)(void* self, int options, Il2CppString* text, void* mi);
typedef Il2CppString* (*TextAsset_GetText_t)(void* self, void* mi);

static PartsDatabase_Load_t           g_loadOrig = nullptr;
static PartsDatabase_ImportFromHTML_t g_importFromHTML = nullptr;   // trampoline
static const Il2CppMethodInfo* g_importInfo = nullptr;

static Il2CppClass* g_textAssetClass = nullptr;
static TextAsset_Ctor_t        g_textAssetCtor = nullptr;
static const Il2CppMethodInfo* g_textAssetCtorInfo = nullptr;
static TextAsset_GetText_t     g_textAssetGetText = nullptr;
static const Il2CppMethodInfo* g_textAssetGetTextInfo = nullptr;

static std::vector<std::string> g_modFiles;
static bool g_modsLoaded = false;

// --- HTML table helpers ---------------------------------------------------------

// Value of div="..." inside a tag, or empty.
static std::string DivAttr(const std::string& tag)
{
    const size_t dp = tag.find("div=\"");
    if (dp == std::string::npos)
        return std::string();
    const size_t vs = dp + 5;
    const size_t ve = tag.find('"', vs);
    return (ve == std::string::npos) ? std::string() : tag.substr(vs, ve - vs);
}

// Calls fn(tagAttrs, contentBegin) for each <td ...> in row; fn returns false to stop.
template <class F>
static void ForEachTd(const std::string& row, F fn)
{
    size_t p = 0;
    while ((p = row.find("<td", p)) != std::string::npos) {
        const size_t tagEnd = row.find('>', p);
        if (tagEnd == std::string::npos || !fn(row.substr(p, tagEnd - p), tagEnd + 1))
            return;
        p = tagEnd + 1;
    }
}

// --- Part-ID whitelist ------------------------------------------------------------

struct SrwExclusive {
    SRWLOCK* lock;
    explicit SrwExclusive(SRWLOCK* l) : lock(l) { AcquireSRWLockExclusive(lock); }
    ~SrwExclusive() { ReleaseSRWLockExclusive(lock); }
};

static SRWLOCK               g_idLock = SRWLOCK_INIT;
static int                   g_totalIdCount = 0;
static volatile bool         g_idsComplete = false;
static std::set<std::string> g_validIds;

// Never prune against a suspiciously small whitelist: if a game update changes
// the HTML format, the list would be "complete" but short and SaveFix would
// shred real builds. Stock is ~2777.
static const size_t kMinWhitelist = 1000;

bool PartLoader_WhitelistUsable() { return g_idsComplete && g_validIds.size() >= kMinWhitelist; }
bool PartLoader_IsKnownId(const std::string& id) { return g_validIds.find(id) != g_validIds.end(); }

// Column names treated as the part ID; extend if the HTML uses another.
static const char* const kIdColumns[] = {
    "ID", "Id", "id", "PartID", "PartId", "partId", "partID", "Code"
};

static bool IsIdColumn(const std::string& col)
{
    for (const char* c : kIdColumns) {
        if (col == c)
            return true;
    }
    return false;
}

// Reads the ID column out of each <td div="Col">value</td> data row.
static void CollectPartIds(const std::string& html, const char* source)
{
    SrwExclusive lock(&g_idLock);
    if (g_idsComplete)
        return;

    int count = 0;
    int rows = 0;
    std::string firstDataRow;

    size_t pos = 0;
    while ((pos = html.find("<tr>", pos)) != std::string::npos) {
        const size_t rowEnd = html.find("</tr>", pos);
        if (rowEnd == std::string::npos)
            break;
        const std::string row = html.substr(pos + 4, rowEnd - (pos + 4));
        pos = rowEnd + 5;

        // Only data rows carry div="ColName" on their cells.
        if (row.find("div=\"") == std::string::npos)
            continue;
        rows++;
        if (firstDataRow.empty())
            firstDataRow = row.substr(0, 300);

        std::string id;
        ForEachTd(row, [&](const std::string& tag, size_t contentBegin) {
            if (!IsIdColumn(DivAttr(tag)))
                return true;
            const size_t valEnd = row.find("</td>", contentBegin);
            if (valEnd != std::string::npos)
                id = row.substr(contentBegin, valEnd - contentBegin);
            return false;
            });

        if (!id.empty()) {
            g_validIds.insert(id);
            count++;
        }
    }

    g_totalIdCount += count;
    if (count == 0 && rows > 0) {
        Logger::Logf("[!] No ID column matched in '%s' - adjust kIdColumns. First data row: %s",
            source, firstDataRow.c_str());
    }
}

// --- Injection --------------------------------------------------------------------

static Il2CppString* SafeGetText(void* asset)
{
    __try { return g_textAssetGetText(asset, (void*)g_textAssetGetTextInfo); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

static bool SafeImportFromHTML(void* db, void* asset)
{
    __try {
        g_importFromHTML(db, asset, (void*)g_importInfo);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static void* CreateTextAsset(const std::string& content)
{
    Il2CppObject* obj = il2cpp_object_new(g_textAssetClass);
    if (!obj)
        return nullptr;

    Il2CppString* text = il2cpp_string_new(content.c_str());
    if (!text)
        return nullptr;

    g_textAssetCtor(obj, 1 /* CreateOptions.CreateNativeObject */, text, (void*)g_textAssetCtorInfo);
    return obj;
}

// Header rows have empty div="" cells; a non-empty div value in the first <tr>
// means it is already a data row, i.e. the file has no header.
static bool HasHeaderRow(const std::string& content)
{
    const size_t firstTr = content.find("<tr>");
    if (firstTr == std::string::npos)
        return true;
    const size_t secondTr = content.find("<tr>", firstTr + 4);
    const size_t endOfFirstTr = (secondTr == std::string::npos) ? content.find("</tr>", firstTr) : secondTr;
    if (endOfFirstTr == std::string::npos)
        return true;

    const std::string firstRow = content.substr(firstTr, endOfFirstTr - firstTr);
    size_t p = 0;
    while ((p = firstRow.find("div=\"", p)) != std::string::npos) {
        p += 5;
        if (p < firstRow.size() && firstRow[p] != '"')
            return false;
        p++;
    }
    return true;
}

// Builds <tr><td>Col</td>...</tr> from the div names of the first data row.
static bool InjectHeaderIfMissing(std::string& content)
{
    if (HasHeaderRow(content))
        return false;

    const size_t firstTr = content.find("<tr>");
    const size_t endOfFirstTr = content.find("</tr>", firstTr);
    const size_t tablePos = content.find("<table>");
    if (firstTr == std::string::npos || endOfFirstTr == std::string::npos || tablePos == std::string::npos)
        return false;

    std::string header = "<tr>";
    ForEachTd(content.substr(firstTr, endOfFirstTr + 5 - firstTr), [&](const std::string& tag, size_t) {
        header += "<td>" + DivAttr(tag) + "</td>";
        return true;
        });
    header += "</tr>";

    content.insert(tablePos + 7, header);
    return true;
}

static void LoadAllMods(void* db)
{
    if (g_modsLoaded || g_modFiles.empty() || !g_importFromHTML)
        return;

    int loaded = 0, failed = 0, headers = 0;
    for (const std::string& path : g_modFiles) {
        const std::string fileName = FileNameOf(path);
        std::string content = ReadWholeFile(path);
        if (content.empty()) {
            Logger::Logf("[-] Empty or unreadable: %s", fileName.c_str());
            failed++;
            continue;
        }

        if (InjectHeaderIfMissing(content))
            headers++;

        void* asset = CreateTextAsset(content);
        if (!asset) {
            Logger::Logf("[-] TextAsset creation failed: %s", fileName.c_str());
            failed++;
            continue;
        }

        if (SafeImportFromHTML(db, asset)) {
            loaded++;
            // The trampoline bypasses Hook_ImportFromHTML, so collect here.
            CollectPartIds(content, ("mod: " + fileName).c_str());
        }
        else {
            Logger::Logf("[-] ImportFromHTML crashed for: %s", fileName.c_str());
            failed++;
        }
    }

    g_modsLoaded = true;
    Logger::Logf("[=] Mod load complete: %d imported, %d failed, %d header(s) injected",
        loaded, failed, headers);
}

// --- Hooks ------------------------------------------------------------------------

static void Hook_PDB_Load(void* self, void* mi)
{
    GcThreadGuard guard;

    g_loadOrig(self, mi);
    LoadAllMods(self);

    SrwExclusive lock(&g_idLock);
    if (!g_idsComplete) {
        Logger::Logf("[=] Loaded Parts: %d", g_totalIdCount);
        if (g_validIds.size() < kMinWhitelist)
            Logger::Logf("[!] SaveFix DISABLED: whitelist too small (%zu < %zu) - part loading likely failed; "
                "not pruning to avoid deleting valid parts", g_validIds.size(), kMinWhitelist);
        g_idsComplete = true;
    }
}

// Fires for stock parts (game-driven import). Injection calls the trampoline
// directly, so it never re-enters here.
static void Hook_ImportFromHTML(void* self, void* asset, void* mi)
{
    GcThreadGuard guard;
    if (asset && g_textAssetGetText && !g_idsComplete) {
        const std::string html = Utf16ToUtf8(SafeGetText(asset));
        if (!html.empty())
            CollectPartIds(html, "game (stock)");
    }
    g_importFromHTML(self, asset, mi);
}

// --- Install ----------------------------------------------------------------------

static void ScanMods(const std::string& gameDir)
{
    const std::string dir = JoinPath(gameDir, "mods");
    if (!PrepareScanFolder(dir, "mods"))
        return;

    FindFilesRecursive(dir, ".xml", g_modFiles);
    if (g_modFiles.empty())
        Logger::Log("[!] No .xml mods found in mods/ folder");
    else
        Logger::Logf("[+] Total mod files: %zu", g_modFiles.size());
}

static void* RequireMethod(Il2CppClass* klass, const char* name, int argc, const char* label,
    const Il2CppMethodInfo** outInfo = nullptr)
{
    const Il2CppMethodInfo* info = nullptr;
    void* ptr = IL2CPP_ResolveMethod(klass, name, argc, &info);
    if (!info)
        Logger::Logf("[-] %s not found", label);
    else if (!ptr)
        Logger::Logf("[-] %s has no method pointer", label);
    if (outInfo)
        *outInfo = info;
    return ptr;
}

bool PartLoader_Install(Il2CppClass* db, const std::string& gameDir)
{
    // Before hooking, so a Load on another thread can never run without the list.
    ScanMods(gameDir);

    void* loadPtr = RequireMethod(db, "Load", 0, "PartsDatabase.Load");
    if (!loadPtr)
        return false;

    void* importPtr = RequireMethod(db, "ImportFromHTML", 1, "PartsDatabase.ImportFromHTML", &g_importInfo);
    if (!importPtr)
        return false;

    g_textAssetClass = IL2CPP_FindClass("UnityEngine", "TextAsset");
    if (!g_textAssetClass) {
        Logger::Log("[-] UnityEngine.TextAsset class not found");
        return false;
    }

    g_textAssetCtor = (TextAsset_Ctor_t)RequireMethod(g_textAssetClass, ".ctor", 2,
        "TextAsset .ctor(CreateOptions, string)", &g_textAssetCtorInfo);
    if (!g_textAssetCtor)
        return false;
    Logger::Log("[+] TextAsset .ctor(CreateOptions, string) resolved");

    // Only used to read stock HTML for ID collection.
    g_textAssetGetText = (TextAsset_GetText_t)IL2CPP_ResolveMethod(g_textAssetClass, "get_text", 0,
        &g_textAssetGetTextInfo);
    if (!g_textAssetGetText)
        Logger::Log("[!] TextAsset.get_text not found; stock part IDs won't be collected");

    if (!Hook_AttachLogged(loadPtr, Hook_PDB_Load, &g_loadOrig, "PartsDatabase.Load"))
        return false;

    // The trampoline doubles as the import call for injected mods.
    return Hook_AttachLogged(importPtr, Hook_ImportFromHTML, &g_importFromHTML, "PartsDatabase.ImportFromHTML");
}