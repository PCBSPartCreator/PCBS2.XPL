#include "savefix.h"
#include "hooking.h"
#include "il2cpp.h"
#include "logger.h"
#include "partloader.h"
#include <atomic>
#include <set>
#include <string>
#include <vector>

// Orphan = PartInstance.m_partId that is not in the part-ID whitelist.

// --- Offsets ------------------------------------------------------------------------

struct CSOff {
    int caseID, motherboardID, cpuID, cpuCoolerID, psuID;            // scalar PartInstance
    int psuSplitterIDs, storageSlots, caseFanSlots, radiatorSlots;   // PartInstance[]
    int reservoirSlots, pciSlots, ramSlots, usbSlots, m2Slots, powerAdapterIDs;
    int m_loops, pipesInstalled;
};

static CSOff g_cs{};
static int  g_off_partId = -1;          // PartInstance.m_partId
static int  g_off_partFans = -1;        // PartInstance.m_caseFanSlots
static int  g_off_loopComps = -1;       // WaterLoopSave.m_components
static int  g_off_pipeFrom = -1;        // WaterPipeSave.m_from (ConnectorId.m_component is its first field)
static int  g_off_pipeTo = -1;          // WaterPipeSave.m_to
static int  g_cs_status = -1;           // ComputerSave.m_status (ComputerCareerStatus)
static int  g_ccs_preloadedWb = -1;     // ComputerCareerStatus.preloadedWaterblocks
static int  g_ccs_brokenParts = -1;     // ComputerCareerStatus.brokenParts
static int  g_job_startComputer = -1;   // Job.m_startComputer (serialized)
static int  g_job_finishComputer = -1;  // Job.m_finishComputer (NonSerialized)
static int  g_sg_inStorage = -1;        // SaveGame.computersInStorage
static int  g_sg_onBenches = -1;        // SaveGame.computersOnBenches
static int  g_sg_carrying = -1;         // SaveGame.carryingComputer
static int  g_sg_pkg = -1;              // SaveGame.carryingPackageContents
static int  g_sg_careerState = -1;      // SaveGame.careerState
static bool g_fixReady = false;

static Il2CppClass* g_partInstanceClass = nullptr;
static Il2CppClass* g_waterPipeSaveClass = nullptr;

// Deserialize-phase prunes come in bursts of dozens of callbacks; tally them
// and flush one summary at the next load entry. Atomics because
// OnAfterDeserialize may run on a worker thread; a lost increment in the
// read/reset window only affects the log.
static std::atomic<int> g_deserParts{ 0 };
static std::atomic<int> g_deserPCs{ 0 };
static std::atomic<int> g_deserJobs{ 0 };

static void FlushDeserTally()
{
    const int parts = g_deserParts.exchange(0);
    const int pcs = g_deserPCs.exchange(0);
    const int jobs = g_deserJobs.exchange(0);
    if (parts > 0)
        Logger::Logf("[=] SaveFix: removed %d orphaned part(s) during deserialize (%d PCs, %d jobs)",
            parts, pcs, jobs);
}

// --- Managed containers -------------------------------------------------------------

// Direct view into a List<T>'s backing array (_items/_size).
struct ManagedList {
    void* list = nullptr;
    void** items = nullptr;
    int    size = 0;
    int    sizeOff = -1;
    bool valid() const { return items != nullptr; }
};

static ManagedList OpenList(void* list)
{
    ManagedList v;
    if (!list)
        return v;
    Il2CppClass* klass = *(Il2CppClass**)list;
    const int itemsOff = FieldOff(klass, "_items");
    const int sizeOff = FieldOff(klass, "_size");
    if (itemsOff < 0 || sizeOff < 0)
        return v;
    void* items = GetRef(list, itemsOff);
    const int size = *(int*)((uint8_t*)list + sizeOff);
    if (!items || size <= 0)
        return v;
    v.list = list;
    v.items = ArrData(items);
    v.size = size;
    v.sizeOff = sizeOff;
    return v;
}

// Replaces the list content with `keep`, nulls the tail and fixes _size.
static void ShrinkList(const ManagedList& v, const std::vector<void*>& keep)
{
    void* array = (uint8_t*)v.items - sizeof(Il2CppArrayHeader);
    for (size_t i = 0; i < keep.size(); i++)
        StoreRef(array, &v.items[i], keep[i]);
    for (int i = (int)keep.size(); i < v.size; i++)
        v.items[i] = nullptr;
    *(int*)((uint8_t*)v.list + v.sizeOff) = (int)keep.size();
}

static void* NewArrayFrom(Il2CppClass* elemClass, const std::vector<void*>& items)
{
    void* array = il2cpp_array_new(elemClass, items.size());
    if (!array)
        return nullptr;
    void** data = ArrData(array);
    for (size_t i = 0; i < items.size(); i++)
        StoreRef(array, &data[i], items[i]);
    return array;
}

// --- Orphan detection ---------------------------------------------------------------

static bool IsOrphan(void* pi)
{
    if (!pi)
        return false;
    const std::string id = Utf16ToUtf8((Il2CppString*)GetRef(pi, g_off_partId));
    return !id.empty() && !PartLoader_IsKnownId(id);   // empty = empty slot
}

static void CollectFromArray(void* arr, std::set<void*>& orphans, std::set<void*>& seen)
{
    const uintptr_t n = ArrLen(arr);
    void** d = ArrData(arr);
    for (uintptr_t i = 0; i < n; i++) {
        void* pi = d[i];
        if (!pi || !seen.insert(pi).second)
            continue;
        if (IsOrphan(pi))
            orphans.insert(pi);
        CollectFromArray(GetRef(pi, g_off_partFans), orphans, seen);   // nested case fans
    }
}

static void CollectScalar(void* cs, int off, std::set<void*>& orphans, std::set<void*>& seen)
{
    void* pi = GetRef(cs, off);
    if (!pi || !seen.insert(pi).second)
        return;
    if (IsOrphan(pi))
        orphans.insert(pi);
    CollectFromArray(GetRef(pi, g_off_partFans), orphans, seen);
}

// Slot arrays are positional, so orphans are nulled in place.
static void NullOrphansInArray(void* arr, const std::set<void*>& orphans)
{
    const uintptr_t n = ArrLen(arr);
    void** d = ArrData(arr);
    for (uintptr_t i = 0; i < n; i++) {
        void* pi = d[i];
        if (!pi)
            continue;
        if (orphans.count(pi))
            d[i] = nullptr;
        else
            NullOrphansInArray(GetRef(pi, g_off_partFans), orphans);
    }
}

// --- Pruning ------------------------------------------------------------------------

// Drops orphaned components per loop and the loop itself once empty. Open
// loops that survive are fine, the game tolerates them.
static void PruneLoops(void* cs, const std::set<void*>& orphans)
{
    if (g_off_loopComps < 0)
        return;
    ManagedList loops = OpenList(GetRef(cs, g_cs.m_loops));
    if (!loops.valid())
        return;

    std::vector<void*> keptLoops;
    for (int i = 0; i < loops.size; i++) {
        void* loop = loops.items[i];
        if (!loop)
            continue;
        void* comps = GetRef(loop, g_off_loopComps);
        const uintptr_t n = ArrLen(comps);
        void** d = ArrData(comps);
        std::vector<void*> survivors;
        for (uintptr_t j = 0; j < n; j++) {
            if (d[j] && !orphans.count(d[j]))
                survivors.push_back(d[j]);
        }
        if (survivors.size() != n) {
            if (void* shrunk = NewArrayFrom(g_partInstanceClass, survivors))
                SetRef(loop, g_off_loopComps, shrunk);
        }
        if (!survivors.empty())
            keptLoops.push_back(loop);
    }
    ShrinkList(loops, keptLoops);
}

// Drops every pipe with an orphaned endpoint.
static void PrunePipes(void* cs, const std::set<void*>& orphans)
{
    void* pipes = GetRef(cs, g_cs.pipesInstalled);
    const uintptr_t n = ArrLen(pipes);
    if (n == 0)
        return;
    void** d = ArrData(pipes);
    std::vector<void*> keep;
    for (uintptr_t i = 0; i < n; i++) {
        void* pipe = d[i];
        if (!pipe)
            continue;
        if (orphans.count(GetRef(pipe, g_off_pipeFrom)) || orphans.count(GetRef(pipe, g_off_pipeTo)))
            continue;
        keep.push_back(pipe);
    }
    if (keep.size() != n) {
        if (void* shrunk = NewArrayFrom(g_waterPipeSaveClass, keep))
            SetRef(cs, g_cs.pipesInstalled, shrunk);
    }
}

// Flat PartInstance[] that the game iterates as a list (m_status arrays):
// compacted instead of nulled, a null hole could NRE.
static int PrunePartArray(void* owner, int off)
{
    if (!owner || off < 0)
        return 0;
    void* arr = GetRef(owner, off);
    const uintptr_t n = ArrLen(arr);
    if (n == 0)
        return 0;
    void** d = ArrData(arr);
    std::vector<void*> keep;
    int removed = 0;
    for (uintptr_t i = 0; i < n; i++) {
        void* pi = d[i];
        if (!pi)
            continue;
        if (IsOrphan(pi))
            removed++;
        else
            keep.push_back(pi);
    }
    if (removed) {
        if (void* shrunk = NewArrayFrom(g_partInstanceClass, keep))
            SetRef(owner, off, shrunk);
    }
    return removed;
}

// List<PartInstance>, e.g. the carried package or the career inventory.
static int PrunePartList(void* list)
{
    ManagedList v = OpenList(list);
    if (!v.valid())
        return 0;
    std::vector<void*> keep;
    int removed = 0;
    for (int i = 0; i < v.size; i++) {
        void* pi = v.items[i];
        if (!pi)
            continue;
        if (IsOrphan(pi))
            removed++;
        else
            keep.push_back(pi);
    }
    if (removed)
        ShrinkList(v, keep);
    return removed;
}

static int FixComputerSave(void* cs)
{
    if (!cs || !g_fixReady || !PartLoader_WhitelistUsable())
        return 0;

    const int scalarOffs[] = { g_cs.caseID, g_cs.motherboardID, g_cs.cpuID,
        g_cs.cpuCoolerID, g_cs.psuID };
    const int arrayOffs[] = { g_cs.psuSplitterIDs, g_cs.storageSlots, g_cs.caseFanSlots,
        g_cs.radiatorSlots, g_cs.reservoirSlots, g_cs.pciSlots, g_cs.ramSlots,
        g_cs.usbSlots, g_cs.m2Slots, g_cs.powerAdapterIDs };

    std::set<void*> orphans, seen;
    for (int off : scalarOffs)
        CollectScalar(cs, off, orphans, seen);
    for (int off : arrayOffs)
        CollectFromArray(GetRef(cs, off), orphans, seen);
    if (g_off_loopComps >= 0) {   // parts that live only in a loop
        ManagedList loops = OpenList(GetRef(cs, g_cs.m_loops));
        for (int i = 0; i < loops.size; i++)
            CollectFromArray(GetRef(loops.items[i], g_off_loopComps), orphans, seen);
    }

    int removed = (int)orphans.size();
    if (removed) {
        for (int off : scalarOffs) {
            if (orphans.count(GetRef(cs, off)))
                SetRef(cs, off, nullptr);
        }
        for (int off : arrayOffs)
            NullOrphansInArray(GetRef(cs, off), orphans);
        PruneLoops(cs, orphans);
        PrunePipes(cs, orphans);
    }

    // Not reachable from the slot/loop walk; a deleted waterblock or broken
    // part may live only here.
    if (void* status = GetRef(cs, g_cs_status)) {
        removed += PrunePartArray(status, g_ccs_preloadedWb);
        removed += PrunePartArray(status, g_ccs_brokenParts);
    }
    return removed;
}

// -1 on exception (bad offset/AV), else the orphan count.
static int SafeFixComputerSave(void* cs)
{
    __try { return FixComputerSave(cs); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

static int FixComputerList(void* list)
{
    ManagedList v = OpenList(list);
    int total = 0;
    for (int i = 0; i < v.size; i++)
        total += FixComputerSave(v.items[i]);
    return total;
}

// Jobs hold a serialized m_startComputer that never goes through LoadPC or
// OnAfterDeserialize, so an orphan there survives until the calendar rebuild
// (CalendarDay.UpdateEvents) NREs on it during CareerStatus.SetState.
static int FixJobList(void* list)
{
    if (g_job_startComputer < 0)
        return 0;
    ManagedList v = OpenList(list);
    int total = 0;
    for (int i = 0; i < v.size; i++) {
        void* job = v.items[i];
        if (!job)
            continue;
        total += FixComputerSave(GetRef(job, g_job_startComputer));
        total += FixComputerSave(GetRef(job, g_job_finishComputer));
    }
    return total;
}

// Dictionary<string, ComputerSave> (e.g. State.m_persistentPCs). Entries live
// inline in Entry[] ("_entries" on .NET Core BCL, "entries" on .NET Framework);
// Entry = { hashCode:4, next:4, key:ptr, value:ptr }, so the value sits at 0x10
// with a 0x18 stride on x64. Removed entries have a null value, so a flat walk
// over the first _count entries is safe without the free list.
static int FixComputerDict(void* dict)
{
    if (!dict)
        return 0;
    Il2CppClass* klass = *(Il2CppClass**)dict;
    int entriesOff = FieldOff(klass, "_entries");
    if (entriesOff < 0)
        entriesOff = FieldOff(klass, "entries");
    int countOff = FieldOff(klass, "_count");
    if (countOff < 0)
        countOff = FieldOff(klass, "count");
    if (entriesOff < 0 || countOff < 0)
        return 0;

    void* entries = GetRef(dict, entriesOff);
    int count = *(int*)((uint8_t*)dict + countOff);
    if (!entries || count <= 0)
        return 0;
    if ((uintptr_t)count > ArrLen(entries))
        count = (int)ArrLen(entries);

    const size_t kEntryStride = 0x18;
    const size_t kValueOff = 0x10;
    const uint8_t* data = (const uint8_t*)ArrData(entries);
    int total = 0;
    for (int i = 0; i < count; i++)
        total += FixComputerSave(*(void* const*)(data + (size_t)i * kEntryStride + kValueOff));
    return total;
}

// Per-source breakdown, so a crash log shows which path removed parts.
struct SaveFixStats {
    int pcs = 0;            // storage/bench/carried/career PCs
    int inventory = 0;      // career inventory/peripherals/deliveries + carried package
    int jobs = 0;           // job-embedded PCs
    int persistentPCs = 0;  // named/saved PCs dictionary
    int total() const { return pcs + inventory + jobs + persistentPCs; }
};

// The career State hangs off SaveGame.careerState, outside any ComputerSave.
// State.FixForVersion (1-arg, not the hooked PartInstance one) and
// Inventory.GetEligibleParts both walk it and NRE on an orphan's null PartDesc.
static void PruneCareerState(void* sg, SaveFixStats& st)
{
    void* state = GetRef(sg, g_sg_careerState);
    if (!state)
        return;   // freebuild
    Il2CppClass* klass = *(Il2CppClass**)state;

    static const char* const kPartLists[] = { "m_inventory", "m_peripheralInventory", "m_deliveries" };
    for (const char* name : kPartLists)
        st.inventory += PrunePartList(GetRef(state, FieldOff(klass, name)));

    static const char* const kComputerSaves[] = { "m_FirstPCBayComputerSave", "m_tabletComputerSave" };
    for (const char* name : kComputerSaves)
        st.pcs += FixComputerSave(GetRef(state, FieldOff(klass, name)));

    // Saved PCs not on a bench are not slot-loaded every session, so
    // OnAfterDeserialize may never see them.
    st.persistentPCs += FixComputerDict(GetRef(state, FieldOff(klass, "m_persistentPCs")));

    static const char* const kJobLists[] = { "m_jobs", "m_todaysJobs", "m_doneJobs",
        "m_acceptedJobs", "m_deletedJobs", "m_rejectedJobs", "m_flaggedJobs" };
    for (const char* name : kJobLists)
        st.jobs += FixJobList(GetRef(state, FieldOff(klass, name)));
}

static int FixSaveGame(void* sg, SaveFixStats& st)
{
    if (!sg || !g_fixReady || !PartLoader_WhitelistUsable())
        return 0;
    st.pcs += FixComputerList(GetRef(sg, g_sg_inStorage));
    st.pcs += FixComputerList(GetRef(sg, g_sg_onBenches));
    st.pcs += FixComputerSave(GetRef(sg, g_sg_carrying));
    st.inventory += PrunePartList(GetRef(sg, g_sg_pkg));
    PruneCareerState(sg, st);
    return st.total();
}

static int SafeFixSaveGame(void* sg, SaveFixStats& st)
{
    __try { return FixSaveGame(sg, st); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// --- Prune hooks --------------------------------------------------------------------

typedef void (*SaveLoadSystem_LoadPC_t)(void* self, void* save, void* header,
    void* compSave, void* slot, bool powered, void* mi);
static SaveLoadSystem_LoadPC_t g_loadPCOrig = nullptr;

// Runs before the game resolves part IDs (it would NRE on an orphan).
static void Hook_LoadPC(void* self, void* save, void* header,
    void* compSave, void* slot, bool powered, void* mi)
{
    GcThreadGuard guard;
    FlushDeserTally();
    const int removed = SafeFixComputerSave(compSave);
    if (removed > 0)
        Logger::Logf("[=] SaveFix: removed %d orphaned part(s)", removed);
    else if (removed < 0)
        Logger::Log("[-] SaveFix: exception; save may be partially pruned");
    g_loadPCOrig(self, save, header, compSave, slot, powered, mi);
}

typedef void (*SaveLoadSystem_LoadGame_t)(void* self, void* name, void* header, void* saveGame, void* mi);
static SaveLoadSystem_LoadGame_t g_loadGameOrig = nullptr;

// LoadGame runs before LoadPC: prune the whole SaveGame at its entry, before
// FixForVersion/GetPart NRE on an orphaned ID.
static void Hook_LoadGame(void* self, void* name, void* header, void* saveGame, void* mi)
{
    GcThreadGuard guard;
    FlushDeserTally();   // deserialize summary first, then the save summary
    SaveFixStats st;
    const int removed = SafeFixSaveGame(saveGame, st);
    if (removed > 0)
        Logger::Logf("[=] SaveFix: removed %d orphaned part(s) from save (PCs=%d inventory=%d jobs=%d persistentPCs=%d)",
            removed, st.pcs, st.inventory, st.jobs, st.persistentPCs);
    else if (removed < 0)
        Logger::Log("[-] SaveFix: exception in LoadGame; save may be partially pruned");
    g_loadGameOrig(self, name, header, saveGame, mi);
}

typedef void (*CS_OnAfterDeserialize_t)(void* self, void* mi);
static CS_OnAfterDeserialize_t g_onAfterDeserOrig = nullptr;

// Runs on every ComputerSave on every load path, before any BIOS/boot logic,
// including the main-menu showcase PC (FreebuildConfig -> LoadComputerToSlot)
// that LoadGame/LoadPC never reach. Covers menu, freebuild, career and
// PCFileSharing imports at once.
static void Hook_OnAfterDeserialize(void* self, void* mi)
{
    GcThreadGuard guard;
    const int removed = SafeFixComputerSave(self);
    if (removed > 0) {
        g_deserParts += removed;
        ++g_deserPCs;
    }
    g_onAfterDeserOrig(self, mi);
}

typedef void (*Job_OnDeserialization_t)(void* self, void* sender, void* mi);
static Job_OnDeserialization_t g_jobOnDeserOrig = nullptr;

static void SafeCallJobOnDeser(void* self, void* sender, void* mi)
{
    __try { g_jobOnDeserOrig(self, sender, mi); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// Called by the BinaryFormatter itself, before LoadGame, and evaluates the
// job's objectives against the job PC. SEH around the original catches
// objectives that reference an ID by string.
static void Hook_JobOnDeserialization(void* self, void* sender, void* mi)
{
    GcThreadGuard guard;
    if (self && g_job_startComputer >= 0) {
        int removed = SafeFixComputerSave(GetRef(self, g_job_startComputer));
        removed += SafeFixComputerSave(GetRef(self, g_job_finishComputer));
        if (removed > 0) {
            g_deserParts += removed;
            ++g_deserJobs;
        }
    }
    SafeCallJobOnDeser(self, sender, mi);
}

// --- SEH nets -------------------------------------------------------------------------
// Each one swallows an NRE the game raises on an orphan (or on a PC left
// incomplete by pruning) at a point where skipping the call is a valid state.

typedef bool (*PartInstance_FixForVersion_t)(void* self, int version, bool csOnly, void* mi);
static PartInstance_FixForVersion_t g_fixForVersionOrig = nullptr;

// Skips the fix-up for orphans (the LoadGame prune already removed them from
// the build). SEH also covers a custom part whose ID was whitelisted from an
// HTML row that then failed to import (e.g. CPU_Custom_*): GetPart returns null.
static bool Hook_FixForVersion(void* self, int version, bool csOnly, void* mi)
{
    if (self && g_fixReady && PartLoader_WhitelistUsable() && IsOrphan(self))
        return false;
    __try { return g_fixForVersionOrig(self, version, csOnly, mi); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

typedef void (*Inventory_OnInventoryUpdated_t)(void* self, void* mi);
static Inventory_OnInventoryUpdated_t g_onInventoryUpdatedOrig = nullptr;
static void Hook_OnInventoryUpdated(void* self, void* mi)
{
    __try { g_onInventoryUpdatedOrig(self, mi); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// Empty slot / null m_expectedBios after pruning would abort the load
// coroutine and the bench boot; report "no BIOS error" instead.
typedef bool (*VC_CheckBiosError_t)(void* self, void* mi);
static VC_CheckBiosError_t g_checkBiosErrorOrig = nullptr;
static bool Hook_CheckBiosError(void* self, void* mi)
{
    __try { return g_checkBiosErrorOrig(self, mi); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Deepest common frame of the orphan NREs reached via BiosConfig.Update; null
// is already treated as "no base RAM" there.
typedef void* (*CS_GetBaseRAMInstance_t)(void* self, void* mi);
static CS_GetBaseRAMInstance_t g_getBaseRAMOrig = nullptr;
static void* Hook_GetBaseRAMInstance(void* self, void* mi)
{
    __try { return g_getBaseRAMOrig(self, mi); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

// A radiator whose loop lost a neighbour can't be piped; skipping that hookup
// lets the rest of the PC load. Chosen over InstantiatePreloadedPart, whose
// null return could re-NRE upstream.
typedef void (*Slot_HandleRadiator_t)(void* self, void* comp, void* radiator,
    bool isPlaceholder, bool connectPipe, void* mi);
static Slot_HandleRadiator_t g_handleRadiatorOrig = nullptr;
static void Hook_HandleRadiator(void* self, void* comp, void* radiator,
    bool isPlaceholder, bool connectPipe, void* mi)
{
    __try { g_handleRadiatorOrig(self, comp, radiator, isPlaceholder, connectPipe, mi); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// Every frame while a PC is on; the apps just don't refresh.
typedef void (*VC_UpdateTabletApps_t)(void* self, void* mi);
static VC_UpdateTabletApps_t g_updateTabletAppsOrig = nullptr;
static void Hook_UpdateTabletApps(void* self, void* mi)
{
    __try { g_updateTabletAppsOrig(self, mi); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// Boots the player PC inside the LoadGame coroutine; a PC without a usable GPU
// would abort the whole load ("savegame error"). The OS just doesn't boot.
typedef void (*OS_OnStartup_t)(void* self, void* computer, bool skipAchievements, void* mi);
static OS_OnStartup_t g_osOnStartupOrig = nullptr;
static void Hook_OSOnStartup(void* self, void* computer, bool skipAchievements, void* mi)
{
    __try { g_osOnStartupOrig(self, computer, skipAchievements, mi); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// BenchSlot.GetInteractions NREs every frame the player aims at a bench with a
// broken PC. Guarded at the void caller, a null from GetInteractions would re-NRE.
typedef void (*WS_SetSelected_t)(void* self, void* selected, void* mi);
static WS_SetSelected_t g_setSelectedOrig = nullptr;
static void Hook_SetSelected(void* self, void* selected, void* mi)
{
    __try { g_setSelectedOrig(self, selected, mi); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// A job/delivery event can still reference a removed part by string; a
// skipped day just renders without its event icons.
typedef void (*CalendarDay_UpdateEvents_t)(void* self, void* cal, int day, void* mi);
static CalendarDay_UpdateEvents_t g_updateEventsOrig = nullptr;
static void Hook_UpdateEvents(void* self, void* cal, int day, void* mi)
{
    __try { g_updateEventsOrig(self, cal, day, mi); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// --- Install --------------------------------------------------------------------------

static void InitOffsets(Il2CppClass* cs, Il2CppClass* job)
{
    Il2CppClass* waterLoop = IL2CPP_FindClass("", "WaterLoopSave");
    if (!cs || !g_partInstanceClass || !g_waterPipeSaveClass || !waterLoop) {
        Logger::Log("[!] SaveFix disabled: a save class was not found");
        return;
    }

    static const struct { const char* name; int CSOff::* off; } kCsFields[] = {
        { "caseID", &CSOff::caseID }, { "motherboardID", &CSOff::motherboardID },
        { "cpuID", &CSOff::cpuID }, { "cpuCoolerID", &CSOff::cpuCoolerID },
        { "psuID", &CSOff::psuID }, { "psuSplitterIDs", &CSOff::psuSplitterIDs },
        { "storageSlots", &CSOff::storageSlots }, { "caseFanSlots", &CSOff::caseFanSlots },
        { "radiatorSlots", &CSOff::radiatorSlots }, { "reservoirSlots", &CSOff::reservoirSlots },
        { "pciSlots", &CSOff::pciSlots }, { "ramSlots", &CSOff::ramSlots },
        { "usbSlots", &CSOff::usbSlots }, { "m2Slots", &CSOff::m2Slots },
        { "powerAdapterIDs", &CSOff::powerAdapterIDs }, { "m_loops", &CSOff::m_loops },
        { "pipesInstalled", &CSOff::pipesInstalled },
    };
    for (const auto& f : kCsFields)
        g_cs.*f.off = FieldOff(cs, f.name);

    g_off_partId = FieldOff(g_partInstanceClass, "m_partId");
    g_off_partFans = FieldOff(g_partInstanceClass, "m_caseFanSlots");
    g_off_loopComps = FieldOff(waterLoop, "m_components");
    g_off_pipeFrom = FieldOff(g_waterPipeSaveClass, "m_from");
    g_off_pipeTo = FieldOff(g_waterPipeSaveClass, "m_to");

    Il2CppClass* sg = IL2CPP_FindClass("", "SaveGame");
    g_sg_inStorage = FieldOff(sg, "computersInStorage");
    g_sg_onBenches = FieldOff(sg, "computersOnBenches");
    g_sg_carrying = FieldOff(sg, "carryingComputer");
    g_sg_pkg = FieldOff(sg, "carryingPackageContents");
    g_sg_careerState = FieldOff(sg, "careerState");

    g_cs_status = FieldOff(cs, "m_status");
    Il2CppClass* ccs = IL2CPP_FindClass("", "ComputerCareerStatus");
    g_ccs_preloadedWb = FieldOff(ccs, "preloadedWaterblocks");
    g_ccs_brokenParts = FieldOff(ccs, "brokenParts");

    g_job_startComputer = FieldOff(job, "m_startComputer");
    g_job_finishComputer = FieldOff(job, "m_finishComputer");

    g_fixReady = (g_off_partId >= 0 && g_cs.pciSlots >= 0 && g_cs.cpuID >= 0);
    Logger::Log(g_fixReady ? "[+] SaveFix ready" : "[!] SaveFix disabled: required offsets missing");
}

// Prune hooks need the offsets; skip with a notice otherwise.
template <class Fn>
static void HookPrune(bool ready, Il2CppClass* klass, const char* method, int argc,
    Fn detour, Fn* original, const char* label, const char* skipNotice)
{
    void* target = ready ? IL2CPP_ResolveMethod(klass, method, argc) : nullptr;
    if (target)
        Hook_AttachLogged(target, detour, original, label);
    else
        Logger::Log(skipNotice);
}

template <class Fn>
static void HookNet(Il2CppClass* klass, const char* method, int argc,
    Fn detour, Fn* original, const char* label)
{
    if (void* target = IL2CPP_ResolveMethod(klass, method, argc))
        Hook_AttachLogged(target, detour, original, label);
    else
        Logger::Logf("[!] %s not found", label);
}

void SaveFix_Install()
{
    Il2CppClass* cs = IL2CPP_FindClass("", "ComputerSave");
    Il2CppClass* job = IL2CPP_FindClass("", "Job");
    g_partInstanceClass = IL2CPP_FindClass("", "PartInstance");
    g_waterPipeSaveClass = IL2CPP_FindClass("", "WaterPipeSave");
    InitOffsets(cs, job);

    Il2CppClass* sls = IL2CPP_FindClass("", "SaveLoadSystem");
    Il2CppClass* vc = IL2CPP_FindClass("", "VirtualComputer");

    HookPrune(g_fixReady, sls, "LoadPC", 5, Hook_LoadPC, &g_loadPCOrig,
        "SaveLoadSystem.LoadPC", "[!] SaveFix not hooked (offsets missing or LoadPC not found)");
    HookPrune(g_fixReady && (g_sg_inStorage >= 0 || g_sg_onBenches >= 0), sls, "LoadGame", 3,
        Hook_LoadGame, &g_loadGameOrig, "SaveLoadSystem.LoadGame",
        "[!] LoadGame not hooked (SaveGame offsets missing or method not found)");
    HookPrune(g_fixReady, g_partInstanceClass, "FixForVersion", 2, Hook_FixForVersion, &g_fixForVersionOrig,
        "PartInstance.FixForVersion", "[!] FixForVersion not hooked");

    HookNet(IL2CPP_FindClass("", "Inventory"), "OnInventoryUpdated", 0,
        Hook_OnInventoryUpdated, &g_onInventoryUpdatedOrig, "Inventory.OnInventoryUpdated");
    HookNet(vc, "CheckBiosError", 0, Hook_CheckBiosError, &g_checkBiosErrorOrig,
        "VirtualComputer.CheckBiosError");
    HookNet(vc, "UpdateTabletApps", 0, Hook_UpdateTabletApps, &g_updateTabletAppsOrig,
        "VirtualComputer.UpdateTabletApps");
    HookNet(IL2CPP_FindClass("", "OS"), "OnStartup", 2, Hook_OSOnStartup, &g_osOnStartupOrig,
        "OS.OnStartup");
    HookNet(IL2CPP_FindClass("", "WalkingState"), "SetSelected", 1, Hook_SetSelected, &g_setSelectedOrig,
        "WalkingState.SetSelected");
    HookNet(cs, "GetBaseRAMInstance", 0, Hook_GetBaseRAMInstance, &g_getBaseRAMOrig,
        "ComputerSave.GetBaseRAMInstance");
    HookNet(IL2CPP_FindClass("", "Slot"), "HandleRadiator", 4, Hook_HandleRadiator, &g_handleRadiatorOrig,
        "Slot.HandleRadiator");

    HookPrune(g_fixReady, cs, "OnAfterDeserialize", 0, Hook_OnAfterDeserialize, &g_onAfterDeserOrig,
        "ComputerSave.OnAfterDeserialize",
        "[!] OnAfterDeserialize not hooked (offsets missing or method not found)");
    HookNet(IL2CPP_FindClass("", "CalendarDay"), "UpdateEvents", 2, Hook_UpdateEvents, &g_updateEventsOrig,
        "CalendarDay.UpdateEvents");
    HookPrune(g_fixReady, job, "OnDeserialization", 1, Hook_JobOnDeserialization, &g_jobOnDeserOrig,
        "Job.OnDeserialization",
        "[!] Job.OnDeserialization not hooked (offsets missing or method not found)");
}