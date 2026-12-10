// TruMenu module "Mem" - the game's main heap: free, largest free block, blocks, one line per unit change (MEM1, TruMenu
// 0.23.38); interface: TruMenu_Module.h, README "Modules" and "0.23.38". Read-only: nothing of the game is written.
// Sub-module:
//   Heap - mem.heap: walk the main heap now, one [Mem] line (in use, free, largest free block, room at the top, the
//          largest block the heap can still give); mem.log / [Mem] Log: the same line [Mem] DelayMs after every unit
//          change, a [Mem] WARNING when the largest possible block is below [Mem] WarnMB.
// Facts (static, tru.exe 6905b046, and two full dumps of the "Out of memory requesting" box, 2026-12-09 22:59 /
// 2026-12-10 04:12; ENGINE "Main game heap", workspace docs\Befund-MEM1-1012.md):
//   * the box comes from the main heap only: 0x5997b0 (aligned alloc, heap vtable 0x851a0c slot +0x60) and 0x597430
//     (slot +0x34) call the fatal error 0x596cb0 when the allocation fails and the heap is the manager's +0x4c heap
//     (0x599810 / 0x597452: [0xcd9cac] + 0x4c). "total free" = reserve size - bytes in use (heap +0x20, 0x55db30).
//   * the heap (RTTI OSHeapWithSmallPoolAllocator, vtable 0x851a0c) keeps its state (RTTI OSHeap, vtable 0x85198c) at
//     heap + 0x2c, pointer [heap + 0x24] (0x59a1ae); the state reserves ONE region of 0x10000000 bytes (256 MB) with
//     VirtualAlloc(0, 0x10000000, MEM_RESERVE, PAGE_NOACCESS) at 0x59a092 and keeps the size at +0x438 (0x59a09f);
//     +0x430 / +0x434 = start and commit end of the region (both = the base in the ctor 0x59a0b1 / 0x59a0b7; in the
//     dumps one of them is the commit end - this module takes the lower as the base, the higher as the commit end).
//   * boundary-tag chunks (dlmalloc-like, trudlcport/tools/heap_walk.py): segment start [S+0x418], top chunk [S+0x0c]
//     (contains 0x5973b0), chunk C: [C+4] = size | bit 0 (the PREVIOUS chunk is in use), user pointer C + 8
//     (0x597411: head at p - 4, size & ~3, the next head's bit 0 = in use).
//   * in both dumps a PCRenderTerrain buffer (ctor 0x511240 -> device vf+0x8c 0x507460 -> 0x5997b0, alignment 16) of
//     17.4 / 17.7 MB did not fit: 45.4 / 30.5 MB free in 171 / 202 blocks, the largest 11.9 MB, room at the top 14.0 /
//     17.1 MB - fragmentation, not an empty heap.
// The walk runs on the game thread; other threads may allocate meanwhile - a head that does not chain ends the walk
// ("walk stopped") and the line says so. About 5 000 chunks, two guarded reads each.
#include "TruMenu_Module.h"
#include <string.h>
#include <stdio.h>

namespace trumenu {
namespace {

// ---- sub-module Heap ----
const DWORD kMmManager = 0x00cd9cac;          // [0xcd9cac] = the memory manager (set by 0x59a204)
const DWORD kMmHeapVt = 0x00851a0c;           // OSHeapWithSmallPoolAllocator (RTTI) - the main heap
const DWORD kMmStateVt = 0x0085198c;          // OSHeap (RTTI) - its state
const DWORD kMmMaxChunks = 400000;
struct MmCheck { DWORD at; const char *hex; };
const MmCheck kMmChecks[] = {
    {0x0059a08d, "6800200000 6800000010 6a00 c7068c198500 c78638040000 00000010"},   // VirtualAlloc 256 MB, +0x438
    {0x0059a1ae, "e89dfeffff 897e24"},                                                // state = heap + 0x2c -> +0x24
    {0x0059a27a, "8b15ac9ccd00 89724c"},                                              // manager +0x4c = the main heap
    {0x005973b0, "8b4124 8b4c2404 3b8818040000 720d 3b480c"},                         // [S+0x418] <= p < [S+0x0c]
    {0x00597411, "8b42fc 56 8bf0 83e6fc f64416fc01"},                                 // head p - 4, next head bit 0
    {0x0055db30, "8b4120 c3"},                                                        // bytes in use = heap + 0x20
    {0x005972c0, "8b8138040000 c3"},                                                  // total = [S+0x438]
    {0x00599810, "a1ac9ccd00 3b704c"},                                                // the box only for +0x4c
};
bool g_mmOk = false;
char g_mmWhy[96] = "not checked";
volatile LONG g_mmLog = 1;                    // [Mem] Log
LONG g_mmDelay = 3000;                        // [Mem] DelayMs
LONG g_mmWarnMb = 20;                         // [Mem] WarnMB

struct MmStat {
    DWORD heap, state, seg, top, base, commitEnd, resEnd, blocks, usedCtr;
    DWORD chunks, usedN, freeN, big1N, largestFree, topSize, room;
    double usedB, freeB, ms;
    bool walkOk;
    DWORD stopAt;
};
char g_mmLast[400] = "not measured yet";
char g_mmUnit[64] = "";
DWORD g_mmPendAt = 0, g_mmPollAt = 0;
char g_mmPendWhy[160] = "";
double g_mmLastUsed = -1.0;

void MmChecks() {
    int bad = 0;
    DWORD firstBad = 0;
    for (const MmCheck &c : kMmChecks) {
        if (HexBytesAt(c.at, c.hex)) continue;
        if (!bad) firstBad = c.at;
        ++bad;
    }
    g_mmOk = bad == 0;
    if (bad) Out(g_mmWhy, sizeof(g_mmWhy), "%d of %d rows differ, first 0x%08lx", bad,
                 static_cast<int>(_countof(kMmChecks)), firstBad);
    else Out(g_mmWhy, sizeof(g_mmWhy), "ok");
    Log(bad ? 0 : 1, "[Mem] byte checks %s (8 rows: reserve 0x59a08d, state 0x59a1ae, manager 0x59a27a, contains 0x5973b0, "
        "chunk head 0x597411, in use 0x55db30, total 0x5972c0, box 0x599810)%s", bad ? g_mmWhy : "ok",
        bad ? " - mem.heap off" : "");
}

double Mb(double bytes) { return bytes / 1048576.0; }

// the heap's fixed fields; false + why when a pointer or a vtable is not the one the checks describe
bool MmHeader(MmStat *s, char *why, size_t n) {
    memset(s, 0, sizeof(*s));
    DWORD mgr = 0, vt = 0, a = 0, b = 0, size = 0;
    if (!ReadDword(kMmManager, &mgr) || !mgr) { Out(why, n, "no memory manager at 0x%08lx", kMmManager); return false; }
    if (!ReadDword(mgr + 0x4c, &s->heap) || !s->heap) { Out(why, n, "no main heap at manager +0x4c"); return false; }
    if (!ReadDword(s->heap, &vt) || vt != kMmHeapVt) { Out(why, n, "heap vtable 0x%08lx, not 0x%08lx", vt, kMmHeapVt); return false; }
    if (!ReadDword(s->heap + 0x24, &s->state) || !ReadDword(s->state, &vt) || vt != kMmStateVt) {
        Out(why, n, "state vtable 0x%08lx, not 0x%08lx", vt, kMmStateVt);
        return false;
    }
    const DWORD st = s->state;
    if (!ReadDword(st + 0x0c, &s->top) || !ReadDword(st + 0x418, &s->seg) || !ReadDword(st + 0x430, &a) ||
        !ReadDword(st + 0x434, &b) || !ReadDword(st + 0x438, &size) || !ReadDword(s->heap + 0x1c, &s->blocks) ||
        !ReadDword(s->heap + 0x20, &s->usedCtr)) {
        Out(why, n, "state fields not readable");
        return false;
    }
    s->base = a < b ? a : b;
    s->commitEnd = a < b ? b : a;
    s->resEnd = s->base + size;
    if (s->seg < s->base || s->top <= s->seg || s->top >= s->resEnd) {
        Out(why, n, "segment 0x%08lx .. top 0x%08lx outside the reserve 0x%08lx .. 0x%08lx", s->seg, s->top, s->base,
            s->resEnd);
        return false;
    }
    s->room = s->resEnd - s->top;
    return true;
}

// the first chunk: the segment start or up to 0x18 behind it (alignment pad; the dumps: +8)
DWORD MmFirst(const MmStat &s) {
    for (DWORD c = s.seg; c <= s.seg + 0x18; c += 8) {
        DWORD h = 0;
        if (!ReadDword(c + 4, &h)) continue;
        const DWORD size = h & ~3UL;
        if (size >= 16 && !(size % 8) && c + size <= s.top) return c;
    }
    return 0;
}

void MmCount(MmStat *s, DWORD size, bool inUse) {
    if (inUse) { ++s->usedN; s->usedB += size; return; }
    ++s->freeN;
    s->freeB += size;
    if (size > s->largestFree) s->largestFree = size;
    if (size >= 0x100000) ++s->big1N;
}

void MmWalk(MmStat *s) {
    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    DWORD c = MmFirst(*s), prevSize = 0, head = 0;
    s->walkOk = c != 0;
    s->stopAt = c ? 0 : s->seg;
    while (c && c < s->top && s->chunks < kMmMaxChunks) {
        if (!ReadDword(c + 4, &head)) { s->walkOk = false; s->stopAt = c; break; }
        const DWORD size = head & ~3UL;
        if (prevSize) MmCount(s, prevSize, (head & 1) != 0);
        if (size < 16 || size % 8 || c + size > s->top) { s->walkOk = false; s->stopAt = c; prevSize = 0; break; }
        ++s->chunks;
        prevSize = size;
        c += size;
    }
    if (prevSize && ReadDword(s->top + 4, &head)) {
        MmCount(s, prevSize, (head & 1) != 0);
        s->topSize = head & ~3UL;
    }
    QueryPerformanceCounter(&t1);
    s->ms = f.QuadPart ? 1000.0 * static_cast<double>(t1.QuadPart - t0.QuadPart) / static_cast<double>(f.QuadPart) : 0.0;
}

// one [Mem] line (and the warning); o = the same line for the caller
bool MmMeasure(const char *why, char *o, size_t n) {
    MmStat s;
    char err[160];
    if (!MmHeader(&s, err, sizeof(err))) {
        Log(0, "[Mem] %s: %s", why, err);
        Out(o, n, "err mem.heap: %s", err);
        return false;
    }
    MmWalk(&s);
    char unit[64];
    CurrentUnit(unit, sizeof(unit));
    const double largestPossible = s.largestFree > s.room ? s.largestFree : s.room;
    char delta[48] = "";
    if (g_mmLastUsed >= 0.0) Out(delta, sizeof(delta), " (%+.1f MB since the last line)", Mb(s.usedCtr) - g_mmLastUsed);
    g_mmLastUsed = Mb(s.usedCtr);
    Out(g_mmLast, sizeof(g_mmLast), "unit %s; reserve %.1f MB, in use %.1f MB in %lu blocks%s; free %.1f MB in %lu blocks "
        "(largest %.2f MB, >= 1 MB: %lu) + top / uncommitted %.2f MB; largest possible block %.2f MB; walk %s (%lu chunks, "
        "%.1f ms)", unit[0] ? unit : "-", Mb(static_cast<double>(s.resEnd - s.base)), Mb(s.usedCtr), s.blocks, delta,
        Mb(s.freeB), s.freeN, Mb(s.largestFree), s.big1N, Mb(s.room), Mb(largestPossible),
        s.walkOk ? "ok" : "stopped", s.chunks, s.ms);
    Log(1, "[Mem] %s: %s%s", why, g_mmLast, s.walkOk ? "" : " - a head did not chain (the heap changed meanwhile?)");
    if (!s.walkOk) Log(1, "[Mem] walk stopped at 0x%08lx (segment 0x%08lx .. top 0x%08lx)", s.stopAt, s.seg, s.top);
    const double warn = static_cast<double>(g_mmWarnMb) * 1048576.0;
    if (g_mmWarnMb > 0 && largestPossible < warn)
        Log(0, "[Mem] WARNING: the largest block the game heap can still give is %.2f MB (< [Mem] WarnMB %ld): a unit "
               "asking more at once ends in 'Out of memory requesting' (DLC 2 halls: 17.4 - 17.7 MB) - save and restart "
               "the game", Mb(largestPossible), static_cast<LONG>(g_mmWarnMb));
    Out(o, n, "%s", g_mmLast);
    return true;
}

// ---- items ----
bool RunMmHeap(const char *arg, char *o, size_t n) {
    (void)arg;
    if (!g_mmOk) { Out(o, n, "module Mem off: byte checks %s", g_mmWhy); return false; }
    return MmMeasure("mem.heap", o, n);
}
void ValMmHeap(char *o, size_t n) { Out(o, n, "%s", g_mmLast); }
bool RunMmLog(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_mmLog != 0);
    InterlockedExchange(&g_mmLog, on ? 1 : 0);
    IniKeepInt("Mem", "Log", on ? 1 : 0);
    Out(o, n, "mem.log %d: %s", on ? 1 : 0, on ? "a [Mem] line after every unit change" : "only mem.heap");
    return true;
}
void ValMmLog(char *o, size_t n) { Out(o, n, "%d", g_mmLog ? 1 : 0); }

// ---- module hooks ----
void MmReadOptions(const char *ini) {
    InterlockedExchange(&g_mmLog, OptInt(ini, "Mem", "Log") ? 1 : 0);
    LONG v = OptInt(ini, "Mem", "DelayMs");
    g_mmDelay = v < 0 || v > 30000 ? 3000 : v;
    v = OptInt(ini, "Mem", "WarnMB");
    g_mmWarnMb = v < 0 || v > 256 ? 20 : v;
}
void MmStart() {
    MmChecks();
    Log(1, "0.23.38 module Mem: mem.heap %s; [Mem] Log %ld, DelayMs %ld, WarnMB %ld", g_mmOk ? "ready" : "off (byte checks)",
        static_cast<LONG>(g_mmLog), g_mmDelay, g_mmWarnMb);
}
// game thread: the unit name twice a second; a change arms one line g_mmDelay later
void MmTick() {
    if (!g_mmOk) return;
    const DWORD now = GetTickCount();
    if (g_mmPendAt && static_cast<LONG>(now - g_mmPendAt) >= 0) {
        g_mmPendAt = 0;
        char o[400];
        if (g_mmLog && InLevel()) MmMeasure(g_mmPendWhy, o, sizeof(o));
    }
    if (g_mmPollAt && now - g_mmPollAt < 500) return;
    g_mmPollAt = now ? now : 1;
    if (!InLevel()) return;
    char unit[64];
    CurrentUnit(unit, sizeof(unit));
    if (!unit[0] || !strcmp(unit, g_mmUnit)) return;
    Out(g_mmPendWhy, sizeof(g_mmPendWhy), "unit %s -> %s", g_mmUnit[0] ? g_mmUnit : "-", unit);
    strncpy_s(g_mmUnit, sizeof(g_mmUnit), unit, _TRUNCATE);
    g_mmPendAt = (now + static_cast<DWORD>(g_mmDelay)) | 1;
}
bool MmItemWhy(const char *id, char *why, size_t n) {
    (void)id;
    if (g_mmOk) return false;
    Out(why, n, "sub-module Heap: byte checks %s", g_mmWhy);
    return true;
}
void MmModuleState(char *o, size_t n) {
    Out(o, n, "Heap %s (log %s, delay %ld ms, warn < %ld MB)", g_mmOk ? "ok" : g_mmWhy, g_mmLog ? "on" : "off", g_mmDelay,
        g_mmWarnMb);
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kMemOpts[] = {   TRUMENU_MODULE_TABLE(Mem, OPTS)
    {"Mem", "Log", "1", "0.23.38 (MEM1, mem.log): 1 = one [Mem] line with the game heap (in use, free, largest free block, "
                        "room at the top) DelayMs after every unit change; 0 = only mem.heap"},
    {"Mem", "DelayMs", "3000", "0.23.38 (MEM1): ms after a unit change before the [Mem] line (0 .. 30000; the new unit "
                               "loads meanwhile)"},
    {"Mem", "WarnMB", "20", "0.23.38 (MEM1): a [Mem] WARNING when the largest block the heap can still give is below this "
                            "many MB (0 = never, at most 256; the DLC 2 halls ask 17.4 - 17.7 MB at once)"},
};
const Item kMemItems[] = {   TRUMENU_MODULE_TABLE(Mem, ITEMS)
    {"mem.heap", "action", "0.23.38: walk the game's main heap now (read-only): in use, free, largest free block, room at "
                           "the top, the largest block it can still give; [Mem] line", true, ValMmHeap, RunMmHeap,
     kTmReading},
    {"mem.log", "bool", "0.23.38: a [Mem] heap line [Mem] DelayMs after every unit change (and a WARNING below [Mem] "
                        "WarnMB)", false, ValMmLog, RunMmLog},
};
const QbRow kMemRows[] = {   TRUMENU_MODULE_TABLE(Mem, ROWS)
    {"Spiel-Speicher (Heap)", "Game memory (heap)", "-", "mem_heap", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Heap jetzt messen", "Measure the heap now", "mem.heap", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Heap-Zeile je Bereichswechsel", "Heap line per unit change", "mem.log", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kMemHelp[] = {   TRUMENU_MODULE_TABLE(Mem, HELP)
    // (help rows hold at most 60 characters per language)
    {"mem.heap", "", "Spiel-Heap: frei, gr\303\266\303\237ter Block, Bl\303\266cke|Game heap: free, largest block, blocks"},
    {"mem.log", "", "Heap-Zeile bei jedem Bereichswechsel|Heap line on every unit change"},
};
const TmSub kMemSubs[] = {
    {"Heap", "Spiel-Heap messen (mem.heap, mem.log)", "Measure the game heap (mem.heap, mem.log)"},
};
const TmModule kMemModule = {
    "Mem", "Speicher", "Memory",
    kMemSubs, static_cast<int>(_countof(kMemSubs)),
    kMemOpts, static_cast<int>(_countof(kMemOpts)),
    kMemItems, static_cast<int>(_countof(kMemItems)),
    kMemRows, static_cast<int>(_countof(kMemRows)),
    kMemHelp, static_cast<int>(_countof(kMemHelp)),
    MmReadOptions, MmStart, MmTick, nullptr, nullptr, MmItemWhy, MmModuleState,
};
TmRegistrar g_memRegistrar(kMemModule);

}  // namespace trumenu
