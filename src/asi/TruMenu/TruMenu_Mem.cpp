// TruMenu module "Mem" - the game's main heap: free, largest free block, blocks, one line per unit change (MEM1, TruMenu
// 0.23.38); interface: TruMenu_Module.h, README "Modules", "0.23.38" and "0.23.40". Read-only except one write: the
// vtable slot 0x851a6c of sub-module BigAlloc (0.23.40), put back at the unload / with mem.bigalloclog 0.
// Sub-module:
//   Heap - mem.heap: walk the main heap now, one [Mem] line (in use, free, largest free block, room at the top, the
//          largest block the heap can still give); mem.log / [Mem] Log: the same line [Mem] DelayMs after every unit
//          change, a [Mem] WARNING when the largest possible block is below [Mem] WarnMB.
//   BigAlloc (0.23.40, MEM1b) - mem.bigalloclog / [Mem] BigAllocLog: a pass-through in the main heap's aligned
//          allocation (vtable slot 0x851a6c -> 0x5997b0): one [Mem] line before and one after every request of at
//          least [Mem] BigAllocMB (size, alignment, callers, the terrain section, unit, checkpoint, loading screen, the
//          largest block before, the address); mem.bigallocs lists the last 16. The slot is the module's only write.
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
#include <intrin.h>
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

// ---- sub-module BigAlloc (0.23.40, MEM1b; workspace docs\Befund-MEM1b-1012.md) ----
// 0x5997b0 = aligned allocation, thiscall (alignment, size, flags), ret 0xc (0x5997b0: arg 1 and 2 go to 0x5995f0, arg 2
// is the size in the box 0x5998a3); reached only through the heap vtable 0x851a0c slot +0x60 = 0x851a6c (no direct call
// in tru.exe, tools/exe_xref.py call 0x5997b0). Our function in the slot calls 0x5997b0 itself with the same arguments
// and returns its result. The main heap's failure ends in the fatal box inside 0x5997b0, so the line with everything is
// written BEFORE the call; the address follows in a second line.
// Terrain chain (both dumps, the same stack layout; R = the slot call's return address slot): [R] 0x50747b (device
// vf+0x8c 0x507460), [R+0x10] 0x5112a0 (PCRenderTerrain ctor 0x511240), [R+0x2c] 0x50735a (device vf+0xb4 0x507330),
// [R+0x3c] 0x551f98 (resolver 0x551f30: type 5 -> vf+0xa4, 24 -> vf+0xb4, 26 -> vf+0xac), [R+0x58] 0x54fedc (section
// loader: resolver vf+8(id [hdr+0xc], type ([hdr+8] >> 1) & 0x7f, word [hdr+6], size [hdr+0], &flag)); the resolver's
// arguments: R+0x5c section id, R+0x60 type, R+0x68 size (dumps: 25113 / 26684, type 24, = the request).
const DWORD kBaSlot = 0x00851a6c;             // heap vtable 0x851a0c + 0x60
const DWORD kBaAlloc = 0x005997b0;
const DWORD kBaGameData = 0x00c59264;         // game block: checkpoint +0x90, +0x114 when word +0x1f4 is set (Pad rule)
const int kBaRing = 16, kBaChain = 5;
const MmCheck kBaChecks[] = {
    {0x00851a6c, "b0975900"},                                                        // slot +0x60 = 0x5997b0
    {0x005997b0, "8b442404 53 8b5c240c 56 57 8bf1 8b4e24 53 50 e829feffff"},         // (alignment, size) -> 0x5995f0
    {0x005997eb, "c20c00"},                                                          // ret 0xc: three arguments
    {0x005998a3, "53 68f0168500 e802d4ffff"},                                        // the box: size, text, 0x596cb0
    // the terrain chain (only for naming the section; the hook itself needs the four rows above)
    {0x00507460, "a1ac9ccd00 8b484c 8b442404 8b11 8b5260 6a00 50 8b442410 50 ffd2"}, // device vf+0x8c -> slot +0x60
    {0x00511293, "6a10 50 8b828c000000 8bcf ffd0 89461c"},                           // terrain ctor: (size, 16)
    {0x00551f58, "8b44241c 83e805 8b0d7c40a100 8b5c2424 7422 83e813 7413"},           // resolver: type 5 / 24 / 26
    {0x0054fec5, "8b5708 8b4f0c 8b4500 d1ea 83e27f 52 8b5008 51 8bcd ffd2"},           // section loader -> resolver
};
const int kBaHookRows = 4;
// terrain sections of the DLC 2 stream groups (converted PC DRMs, type 12 terrain; ids as in both dumps)
struct BaKnown { DWORD id; const char *what; };
const BaKnown kBaKnown[] = {
    {25113, "dlc2_goo_room stream group goo_room_all (17.39 MB, dump 2026-12-10 04:12)"},
    {26684, "dlc2_machine_room stream group machine_room_all (17.72 MB, dump 2026-12-09 22:59)"},
    {25795, "dlc2_ceremony_room stream group ceremony_room_all (11.45 MB)"},
    {22735, "dlc2_hall_ceremony_goo stream group ceremony_goo_end (7.93 MB)"},
    {22769, "dlc2_hall_machine_ceremony stream group machine_ceremony_end (7.01 MB)"},
};
struct BaEntry {
    DWORD n, tick, heap, align, size, flags, result, cp, mainState;
    DWORD chain[kBaChain];
    int chainN;
    LONG section, type;                       // -1 = not the terrain chain
    bool main, walked, walkOk, fits, done;
    double largestPossible, largestFree, room, usedMb;
    char unit[48], status[96];
};
typedef void *(__thiscall *BaAllocFn)(void *heap, DWORD align, DWORD size, DWORD flags);
SRWLOCK g_baLock = SRWLOCK_INIT;
BaEntry g_baRing[kBaRing];                    // guarded by g_baLock
LONG g_baCount = 0;                           // guarded by g_baLock
volatile LONG g_baCalls = 0, g_baBig = 0;     // calls through the slot, requests >= BigAllocMB
volatile LONG g_baLog = 1;                    // [Mem] BigAllocLog
LONG g_baMb = 8;                              // [Mem] BigAllocMB
bool g_baOk = false, g_baTerrOk = false, g_baIn = false;
char g_baWhy[96] = "not checked";
DWORD g_baTextLo = 0, g_baTextHi = 0;

void BaChecks() {
    int bad = 0, badTerr = 0;
    DWORD firstBad = 0;
    for (int i = 0; i < static_cast<int>(_countof(kBaChecks)); ++i) {
        if (HexBytesAt(kBaChecks[i].at, kBaChecks[i].hex)) continue;
        if (i >= kBaHookRows) { ++badTerr; continue; }
        if (!bad) firstBad = kBaChecks[i].at;
        ++bad;
    }
    g_baOk = bad == 0;
    g_baTerrOk = g_baOk && badTerr == 0;
    if (bad) Out(g_baWhy, sizeof(g_baWhy), "%d of %d rows differ, first 0x%08lx", bad, kBaHookRows, firstBad);
    else Out(g_baWhy, sizeof(g_baWhy), "ok");
    Log(bad ? 0 : 1, "[Mem] BigAlloc byte checks %s (slot 0x851a6c, 0x5997b0 head / ret 0xc / box); terrain chain %d of %d "
        "rows ok%s", bad ? g_baWhy : "ok", static_cast<int>(_countof(kBaChecks)) - kBaHookRows - badTerr,
        static_cast<int>(_countof(kBaChecks)) - kBaHookRows, bad ? " - mem.bigalloclog off" : "");
}

void BaTextRange() {
    const BYTE *base = reinterpret_cast<const BYTE *>(GetModuleHandleW(nullptr));
    const IMAGE_DOS_HEADER *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    const IMAGE_NT_HEADERS *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++s) {
        if (strncmp(reinterpret_cast<const char *>(s->Name), ".text", 5)) continue;
        g_baTextLo = reinterpret_cast<DWORD>(base) + s->VirtualAddress;
        g_baTextHi = g_baTextLo + s->Misc.VirtualSize;
        return;
    }
}

// a stack value that is a return address into tru.exe: in .text with a call instruction right before it
bool BaIsReturn(DWORD v) {
    if (v < g_baTextLo + 6 || v >= g_baTextHi) return false;
    BYTE b[6];                                // b[i] = the byte at v - 6 + i
    for (int i = 0; i < 6; ++i)
        if (!ReadByte(v - 6 + i, &b[i])) return false;
    if (b[1] == 0xe8) return true;                                                      // call rel32
    if (b[4] == 0xff && ((b[5] & 0xf8) == 0xd0 || (b[5] & 0xf8) == 0x10)) return true;  // call reg / [reg]
    if (b[3] == 0xff && (b[4] & 0xf8) == 0x50) return true;                             // call [reg + disp8]
    return b[0] == 0xff && (b[1] == 0x15 || (b[1] & 0xf8) == 0x90);                     // call [abs] / [reg + disp32]
}

// [R] and the next return addresses above it (up to 128 stack words)
void BaChain(BaEntry *e, DWORD r) {
    DWORD v = 0;
    if (ReadDword(r, &v)) e->chain[e->chainN++] = v;
    for (DWORD k = 1; k < 128 && e->chainN < kBaChain; ++k) {
        if (!ReadDword(r + 4 * k, &v) || !BaIsReturn(v)) continue;
        e->chain[e->chainN++] = v;
    }
}

bool BaAt(DWORD at, DWORD want) {
    DWORD v = 0;
    return ReadDword(at, &v) && v == want;
}

// the terrain chain of both dumps: the section id and type the loader asked for
void BaTerrain(BaEntry *e, DWORD r) {
    e->section = e->type = -1;
    if (!g_baTerrOk) return;
    if (!BaAt(r, 0x0050747b) || !BaAt(r + 0x10, 0x005112a0) || !BaAt(r + 0x2c, 0x0050735a) ||
        !BaAt(r + 0x3c, 0x00551f98) || !BaAt(r + 0x58, 0x0054fedc) || !BaAt(r + 0x68, e->size))
        return;
    DWORD id = 0, type = 0;
    if (!ReadDword(r + 0x5c, &id) || !ReadDword(r + 0x60, &type)) return;
    e->section = static_cast<LONG>(id);
    e->type = static_cast<LONG>(type);
}

DWORD BaCheckpoint() {
    DWORD data = 0, cp = 0xffffffff;
    WORD mode = 0;
    if (ReadDword(kBaGameData, &data) && data && ReadWord(data + 0x1f4, &mode)) ReadDword(data + (mode ? 0x114 : 0x90), &cp);
    return cp;
}

// the main heap before the request: the same walk as mem.heap
void BaHeap(BaEntry *e) {
    DWORD mgr = 0, mainHeap = 0;
    e->main = ReadDword(kMmManager, &mgr) && mgr && ReadDword(mgr + 0x4c, &mainHeap) && mainHeap == e->heap;
    if (!e->main || !g_mmOk) return;
    MmStat s;
    char why[160];
    if (!MmHeader(&s, why, sizeof(why))) return;
    MmWalk(&s);
    const DWORD largest = s.largestFree > s.room ? s.largestFree : s.room;
    e->walked = true;
    e->walkOk = s.walkOk;
    e->largestFree = Mb(s.largestFree);
    e->room = Mb(s.room);
    e->largestPossible = Mb(largest);
    e->usedMb = Mb(s.usedCtr);
    e->fits = static_cast<double>(largest) >= static_cast<double>(e->size) + e->align + 32.0;
}

void BaWhat(const BaEntry &e, char *o, size_t n) {
    if (e.section < 0) { Out(o, n, "not the terrain chain"); return; }
    for (const BaKnown &k : kBaKnown) {
        if (k.id != static_cast<DWORD>(e.section)) continue;
        Out(o, n, "PCRenderTerrain section %ld type %ld = %s", e.section, e.type, k.what);
        return;
    }
    Out(o, n, "PCRenderTerrain section %ld type %ld (not in the known list)", e.section, e.type);
}

void BaHeapText(const BaEntry &e, char *o, size_t n) {
    if (!e.main) { Out(o, n, "heap 0x%08lx (not the main heap, not walked)", e.heap); return; }
    if (!e.walked) { Out(o, n, "main heap (not walked: sub-module Heap %s)", g_mmOk ? "header not readable" : g_mmWhy); return; }
    Out(o, n, "largest possible block before %.2f MB (largest gap %.2f MB, top / uncommitted %.2f MB, in use %.1f MB, walk "
        "%s) -> %s", e.largestPossible, e.largestFree, e.room, e.usedMb, e.walkOk ? "ok" : "stopped",
        e.fits ? "fits" : "DOES NOT FIT - expect 'Out of memory requesting' (predicted)");
}

void BaChainText(const BaEntry &e, char *o, size_t n) {
    o[0] = 0;
    for (int i = 0; i < e.chainN; ++i) {
        const size_t len = strlen(o);
        Out(o + len, n - len, "%s0x%08lx", i ? " < " : "", e.chain[i]);
    }
    if (!e.chainN) Out(o, n, "-");
}

void BaLogBefore(const BaEntry &e) {
    char what[160], chain[96], heap[240], cp[16] = "-";
    BaWhat(e, what, sizeof(what));
    BaChainText(e, chain, sizeof(chain));
    BaHeapText(e, heap, sizeof(heap));
    if (e.cp != 0xffffffff) Out(cp, sizeof(cp), "%lu", e.cp);
    Log(e.main && e.walked && !e.fits ? 0 : 1, "[Mem] big alloc #%lu: %.2f MB (%lu bytes, align %lu, flags %lu) - %s; "
        "callers %s; unit %s, checkpoint %s, main state %lu, %s; %s", e.n, Mb(e.size), e.size, e.align, e.flags, what,
        chain, e.unit[0] ? e.unit : "-", cp, e.mainState, e.status, heap);
}

void BaBefore(BaEntry *e, DWORD heap, DWORD align, DWORD size, DWORD flags, DWORD r) {
    memset(e, 0, sizeof(*e));
    e->n = static_cast<DWORD>(InterlockedIncrement(&g_baBig));
    e->tick = GetTickCount();
    e->heap = heap;
    e->align = align;
    e->size = size;
    e->flags = flags;
    BaChain(e, r);
    BaTerrain(e, r);
    CurrentUnit(e->unit, sizeof(e->unit));
    e->cp = BaCheckpoint();
    if (!ReadDword(kMainState, &e->mainState)) e->mainState = 0xffffffff;
    if (g_frameStatus) g_frameStatus(e->status, sizeof(e->status));
    else Out(e->status, sizeof(e->status), "loading screen ? (module Pad off)");
    BaHeap(e);
}

LONG BaKeep(const BaEntry &e) {
    AcquireSRWLockExclusive(&g_baLock);
    const LONG slot = g_baCount % kBaRing;
    g_baRing[slot] = e;
    ++g_baCount;
    ReleaseSRWLockExclusive(&g_baLock);
    return slot;
}

void BaDone(LONG slot, DWORD n, DWORD result) {
    AcquireSRWLockExclusive(&g_baLock);
    if (g_baRing[slot].n == n) {
        g_baRing[slot].result = result;
        g_baRing[slot].done = true;
    }
    ReleaseSRWLockExclusive(&g_baLock);
}

// the slot's function: any thread, every aligned allocation of every heap with vtable 0x851a0c - only a counter and a
// compare for the small ones
void *__fastcall BaHook(void *heap, void *, DWORD align, DWORD size, DWORD flags) {
    InterlockedIncrement(&g_baCalls);
    const BaAllocFn alloc = reinterpret_cast<BaAllocFn>(kBaAlloc);
    if (!g_baLog || size < static_cast<DWORD>(g_baMb) * 1048576UL) return alloc(heap, align, size, flags);
    BaEntry e;
    BaBefore(&e, reinterpret_cast<DWORD>(heap), align, size, flags, reinterpret_cast<DWORD>(_AddressOfReturnAddress()));
    BaLogBefore(e);
    const LONG slot = BaKeep(e);
    const DWORD t0 = GetTickCount();
    void *p = alloc(heap, align, size, flags);
    const DWORD result = reinterpret_cast<DWORD>(p);
    Log(p ? 1 : 0, "[Mem] big alloc #%lu -> 0x%08lx (%s, %lu ms in the game's allocator)", e.n, result,
        p ? "given" : "NOT given", GetTickCount() - t0);
    BaDone(slot, e.n, result);
    return p;
}

// the slot: ours (on) or the game's 0x5997b0 (off); anything else in it is left alone
bool BaSlot(bool on) {
    const DWORD ours = reinterpret_cast<DWORD>(&BaHook);
    const DWORD want = on ? ours : kBaAlloc, other = on ? kBaAlloc : ours;
    DWORD now = 0;
    if (!ReadDword(kBaSlot, &now)) return false;
    if (now == want) { g_baIn = on; return true; }
    if (now != other) {
        Log(0, "[Mem] slot 0x851a6c holds 0x%08lx (neither 0x5997b0 nor ours) - left alone", now);
        return false;
    }
    const bool ok = WriteBytes(kBaSlot, &want, 4);
    if (ok) g_baIn = on;
    Log(ok ? 1 : 0, "[Mem] slot 0x851a6c %s: %s (requests >= %ld MB get a [Mem] line)", ok ? "written" : "NOT written",
        on ? "our pass-through -> 0x5997b0" : "the game's 0x5997b0 again", static_cast<LONG>(g_baMb));
    return ok;
}

void BaShort(const BaEntry &e, DWORD now, char *o, size_t n) {
    char what[160], cp[16] = "-";
    BaWhat(e, what, sizeof(what));
    if (e.cp != 0xffffffff) Out(cp, sizeof(cp), "%lu", e.cp);
    char res[24] = "pending / box";
    if (e.done) Out(res, sizeof(res), "0x%08lx", e.result);
    Out(o, n, "#%lu %.1f s ago: %.2f MB, %s; unit %s, checkpoint %s, %s; before %.2f MB (%s) -> %s", e.n,
        (now - e.tick) / 1000.0, Mb(e.size), what, e.unit[0] ? e.unit : "-", cp, e.status, e.largestPossible,
        e.walked ? (e.fits ? "fits" : "does not fit") : "not walked", res);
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
// 0.23.40 (MEM1b): the last 16 big requests, one [Mem] line each (newest last); the answer = the count and the newest
bool RunBaList(const char *arg, char *o, size_t n) {
    (void)arg;
    BaEntry copy[kBaRing];
    AcquireSRWLockShared(&g_baLock);
    const LONG count = g_baCount;
    memcpy(copy, g_baRing, sizeof(copy));
    ReleaseSRWLockShared(&g_baLock);
    const LONG shown = count < kBaRing ? count : kBaRing;
    const DWORD now = GetTickCount();
    char line[600] = "none yet";
    for (LONG i = 0; i < shown; ++i) {
        BaShort(copy[(count - shown + i) % kBaRing], now, line, sizeof(line));
        Log(1, "[Mem] mem.bigallocs %ld/%ld: %s", i + 1, shown, line);
    }
    Out(o, n, "mem.bigallocs: %ld big requests (>= %ld MB) in %ld calls through the slot, hook %s, %ld listed in the log; "
        "newest: %s", static_cast<LONG>(g_baBig), static_cast<LONG>(g_baMb), static_cast<LONG>(g_baCalls),
        g_baIn ? "in" : "out", shown, line);
    return true;
}
void ValBaList(char *o, size_t n) {
    Out(o, n, "%ld big (>= %ld MB) of %ld calls, hook %s", static_cast<LONG>(g_baBig), static_cast<LONG>(g_baMb),
        static_cast<LONG>(g_baCalls), g_baIn ? "in" : "out");
}
bool RunBaLog(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_baLog != 0);
    InterlockedExchange(&g_baLog, on ? 1 : 0);
    IniKeepInt("Mem", "BigAllocLog", on ? 1 : 0);
    const bool slotOk = BaSlot(on);
    Out(o, n, "mem.bigalloclog %d: %s%s", on ? 1 : 0, on ? "a [Mem] line before / after every request" : "slot back to the game",
        slotOk ? "" : " - slot NOT changed (see the log)");
    return slotOk;
}
void ValBaLog(char *o, size_t n) { Out(o, n, "%d", g_baLog ? 1 : 0); }

// ---- module hooks ----
void MmReadOptions(const char *ini) {
    InterlockedExchange(&g_mmLog, OptInt(ini, "Mem", "Log") ? 1 : 0);
    LONG v = OptInt(ini, "Mem", "DelayMs");
    g_mmDelay = v < 0 || v > 30000 ? 3000 : v;
    v = OptInt(ini, "Mem", "WarnMB");
    g_mmWarnMb = v < 0 || v > 256 ? 20 : v;
    InterlockedExchange(&g_baLog, OptInt(ini, "Mem", "BigAllocLog") ? 1 : 0);
    v = OptInt(ini, "Mem", "BigAllocMB");
    g_baMb = v < 1 || v > 256 ? 8 : v;
    if (g_baOk) BaSlot(g_baLog != 0);         // settings.reset after the start
}
void MmStart() {
    MmChecks();
    BaChecks();
    BaTextRange();
    if (g_baOk && g_baLog) BaSlot(true);
    Log(1, "0.23.38 module Mem: mem.heap %s; [Mem] Log %ld, DelayMs %ld, WarnMB %ld; 0.23.40 BigAlloc %s, hook %s, "
        "BigAllocMB %ld, .text 0x%08lx .. 0x%08lx", g_mmOk ? "ready" : "off (byte checks)", static_cast<LONG>(g_mmLog),
        g_mmDelay, g_mmWarnMb, g_baOk ? "ready" : "off (byte checks)", g_baIn ? "in" : "out", g_baMb, g_baTextLo,
        g_baTextHi);
}
void MmShutdown() {
    if (g_baIn) BaSlot(false);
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
    if (!strncmp(id, "mem.bigalloc", 12)) {
        if (g_baOk) return false;
        Out(why, n, "sub-module BigAlloc: byte checks %s", g_baWhy);
        return true;
    }
    if (g_mmOk) return false;
    Out(why, n, "sub-module Heap: byte checks %s", g_mmWhy);
    return true;
}
void MmModuleState(char *o, size_t n) {
    Out(o, n, "Heap %s (log %s, delay %ld ms, warn < %ld MB); BigAlloc %s (hook %s, >= %ld MB, %ld big of %ld calls)",
        g_mmOk ? "ok" : g_mmWhy, g_mmLog ? "on" : "off", g_mmDelay, g_mmWarnMb, g_baOk ? "ok" : g_baWhy,
        g_baIn ? "in" : "out", g_baMb, static_cast<LONG>(g_baBig), static_cast<LONG>(g_baCalls));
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
    {"Mem", "BigAllocLog", "1", "0.23.40 (MEM1b, mem.bigalloclog): 1 = a pass-through in the main heap's aligned "
                                "allocation (vtable slot 0x851a6c -> 0x5997b0) writes a [Mem] line before and after every "
                                "request of at least BigAllocMB (size, callers, terrain section, unit, checkpoint, loading "
                                "screen, the largest block before, the address); 0 = the slot stays the game's"},
    {"Mem", "BigAllocMB", "8", "0.23.40 (MEM1b): the smallest request in MB that gets the [Mem] lines (1 .. 256; the DLC "
                               "2 terrain pieces are 7.0 - 17.7 MB)"},
};
const Item kMemItems[] = {   TRUMENU_MODULE_TABLE(Mem, ITEMS)
    {"mem.heap", "action", "0.23.38: walk the game's main heap now (read-only): in use, free, largest free block, room at "
                           "the top, the largest block it can still give; [Mem] line", true, ValMmHeap, RunMmHeap,
     kTmReading},
    {"mem.log", "bool", "0.23.38: a [Mem] heap line [Mem] DelayMs after every unit change (and a WARNING below [Mem] "
                        "WarnMB)", false, ValMmLog, RunMmLog},
    {"mem.bigallocs", "action", "0.23.40: the last 16 requests >= [Mem] BigAllocMB of the main heap's aligned allocation, "
                                "one [Mem] line each (terrain section, unit, checkpoint, loading screen, largest block "
                                "before, address)", false, ValBaList, RunBaList, kTmReading},
    {"mem.bigalloclog", "bool", "0.23.40: a [Mem] line before / after every request >= [Mem] BigAllocMB (the pass-through "
                                "in slot 0x851a6c; 0 = the game's function back in the slot)", false, ValBaLog, RunBaLog},
};
const QbRow kMemRows[] = {   TRUMENU_MODULE_TABLE(Mem, ROWS)
    {"Spiel-Speicher (Heap)", "Game memory (heap)", "-", "mem_heap", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Heap jetzt messen", "Measure the heap now", "mem.heap", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Heap-Zeile je Bereichswechsel", "Heap line per unit change", "mem.log", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Gro\303\237e Anforderungen (letzte 16)", "Big requests (last 16)", "mem.bigallocs", "", kQbAction, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Zeile je gro\303\237er Anforderung", "Line per big request", "mem.bigalloclog", "", kQbBool, -1, kQcNone, 0, kQbWhite,
     0},
};
const QbHelp kMemHelp[] = {   TRUMENU_MODULE_TABLE(Mem, HELP)
    // (help rows hold at most 60 characters per language)
    {"mem.heap", "", "Spiel-Heap: frei, gr\303\266\303\237ter Block, Bl\303\266cke|Game heap: free, largest block, blocks"},
    {"mem.log", "", "Heap-Zeile bei jedem Bereichswechsel|Heap line on every unit change"},
    {"mem.bigallocs", "", "Letzte 16 Anforderungen ab BigAllocMB (Log)|Last 16 requests >= BigAllocMB (log)"},
    {"mem.bigalloclog", "", "Logzeile je Anforderung ab BigAllocMB|Log line per request >= BigAllocMB"},
};
const TmSub kMemSubs[] = {
    {"Heap", "Spiel-Heap messen (mem.heap, mem.log)", "Measure the game heap (mem.heap, mem.log)"},
    {"BigAlloc", "Gro\303\237e Anforderungen loggen (mem.bigallocs, mem.bigalloclog)",
     "Log big requests (mem.bigallocs, mem.bigalloclog)"},
};
const TmModule kMemModule = {
    "Mem", "Speicher", "Memory",
    kMemSubs, static_cast<int>(_countof(kMemSubs)),
    kMemOpts, static_cast<int>(_countof(kMemOpts)),
    kMemItems, static_cast<int>(_countof(kMemItems)),
    kMemRows, static_cast<int>(_countof(kMemRows)),
    kMemHelp, static_cast<int>(_countof(kMemHelp)),
    MmReadOptions, MmStart, MmTick, MmShutdown, nullptr, MmItemWhy, MmModuleState,
};
TmRegistrar g_memRegistrar(kMemModule);

}  // namespace trumenu
