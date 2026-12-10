// TruMenu module "Mem" - the game's main heap: free, largest free block, blocks, one line per unit change (MEM1, TruMenu
// 0.23.38); interface: TruMenu_Module.h, README "Modules", "0.23.38", "0.23.40" and "0.23.42". Read-only except two
// writes: the vtable slot 0x851a6c of sub-module BigAlloc (0.23.40), put back at the unload / with mem.bigalloclog 0, and
// the slot 0x851a44 of sub-module BigOutside (0.23.42), put back only while no block of ours is outside.
// Sub-module:
//   Heap - mem.heap: walk the main heap now, one [Mem] line (in use, free, largest free block, room at the top, the
//          largest block the heap can still give); mem.log / [Mem] Log: the same line [Mem] DelayMs after every unit
//          change, a [Mem] WARNING when the largest possible block is below [Mem] WarnMB.
//   BigAlloc (0.23.40, MEM1b) - mem.bigalloclog / [Mem] BigAllocLog: a pass-through in the main heap's aligned
//          allocation (vtable slot 0x851a6c -> 0x5997b0): one [Mem] line before and one after every request of at
//          least [Mem] BigAllocMB (size, alignment, callers, the terrain section, unit, checkpoint, loading screen, the
//          largest block before, the address); mem.bigallocs lists the last 16.
//   BigOutside (0.23.42, MEM1c) - mem.bigoutside / [Mem] BigOutside (default 0): a terrain request (the PCRenderTerrain
//          chain of BigAlloc) of at least BigAllocMB is taken with VirtualAlloc outside the game heap and listed; a
//          pass-through in the heap's free slot 0x851a44 (-> 0x598490) gives a listed pointer back with VirtualFree and
//          passes every other pointer on. The two slots are the module's only writes.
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
// 0.23.42 (MEM1c): the same row after the prepared exe patch A1 (reserve 0x20000000 = 512 MB at 0x59a093 / 0x59a0a5);
// the walk reads the size from +0x438, so it needs no other change
const MmCheck kMmCheckA1 = {0x0059a08d, "6800200000 6800000020 6a00 c7068c198500 c78638040000 00000020"};
bool g_mmOk = false, g_mmA1 = false;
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
    g_mmA1 = HexBytesAt(kMmCheckA1.at, kMmCheckA1.hex);
    for (const MmCheck &c : kMmChecks) {
        if (HexBytesAt(c.at, c.hex) || (c.at == kMmCheckA1.at && g_mmA1)) continue;
        if (!bad) firstBad = c.at;
        ++bad;
    }
    g_mmOk = bad == 0;
    if (bad) Out(g_mmWhy, sizeof(g_mmWhy), "%d of %d rows differ, first 0x%08lx", bad,
                 static_cast<int>(_countof(kMmChecks)), firstBad);
    else Out(g_mmWhy, sizeof(g_mmWhy), "ok");
    Log(bad ? 0 : 1, "[Mem] byte checks %s (8 rows: reserve 0x59a08d, state 0x59a1ae, manager 0x59a27a, contains 0x5973b0, "
        "chunk head 0x597411, in use 0x55db30, total 0x5972c0, box 0x599810)%s; exe reserve %s", bad ? g_mmWhy : "ok",
        bad ? " - mem.heap off" : "", g_mmA1 ? "512 MB (exe patch A1, MEM1c)" : "256 MB (as shipped)");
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
    bool main, walked, walkOk, fits, done, outside;  // outside = 0.23.42 BigOutside took it from VirtualAlloc
    double largestPossible, largestFree, room, usedMb;
    char unit[48], status[96], boWhy[64];            // boWhy = why BigOutside left it to the game heap ("" = off)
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
    const char *verdict = e.fits ? "fits" : "DOES NOT FIT - expect 'Out of memory requesting' (predicted)";
    if (e.outside) verdict = e.fits ? "outside the game heap ([Mem] BigOutside; it would have fit)"
                                    : "outside the game heap ([Mem] BigOutside; the heap could NOT have given it)";
    Out(o, n, "largest possible block before %.2f MB (largest gap %.2f MB, top / uncommitted %.2f MB, in use %.1f MB, walk "
        "%s) -> %s%s%s", e.largestPossible, e.largestFree, e.room, e.usedMb, e.walkOk ? "ok" : "stopped", verdict,
        e.boWhy[0] ? "; BigOutside: " : "", e.boWhy);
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
    Log(e.main && e.walked && !e.fits && !e.outside ? 0 : 1, "[Mem] big alloc #%lu:%.2f MB (%lu bytes, align %lu, flags %lu) - %s; "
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

// ---- sub-module BigOutside (0.23.42, MEM1c; workspace docs\Befund-MEM1c-1012.md) ----
// The free path of a PCRenderTerrain buffer (static, tru.exe): the terrain dtor body 0x510a60 gives [this+0x1c] back at
// 0x510ac4 through the device vf+0x90 (vtable 0x8492cc + 0x90 = 0x507480), which jumps to [[0xcd9cac]+0x48] vf+0x38;
// manager +0x48 = +0x4c = the main heap (0x59a288 copies +0x4c into an empty +0x48; dump 2026-12-10 05:53: both
// 0x00cdb98c) -> heap vtable 0x851a0c slot +0x38 = 0x851a44 = 0x598490, thiscall (p), ret 4 - the only reference to
// 0x598490 in tru.exe (no direct call). 0x598490 asks the two small pools [0xcda0b8] / [0xcda0bc] vf+0x18 (owns p?),
// else counts heap +0x1c / +0x20 down by the chunk head [p - 4] and frees the chunk (0x598210): a foreign pointer would
// be read as a chunk. The buffer field +0x1c is otherwise only read (0x510788 fix-ups, 0x51188f drawing). So a terrain
// request (BaTerrain: the five return addresses and the size) of at least BigAllocMB is taken with VirtualAlloc (64 KB
// aligned >= the asked alignment) and listed; our function in slot 0x851a44 gives a listed pointer back with VirtualFree
// and passes every other pointer to 0x598490. The heap counters stay untouched both ways (the box's "total free" stays
// right). The free slot goes back only while the list is empty (a listed block freed by the game's 0x598490 = a broken
// heap).
const DWORD kBoFreeSlot = 0x00851a44;         // heap vtable 0x851a0c + 0x38
const DWORD kBoFree = 0x00598490;
const DWORD kBoDevFree = 0x0084935c;          // device vtable 0x8492cc + 0x90 = 0x507480
const MmCheck kBoChecks[] = {
    {0x00851a44, "90845900"},                                         // slot +0x38 = 0x598490
    {0x00598490, "53 56 57 8b7c2410 8bd9 33f6"},                      // (p) head
    {0x00598500, "c20400"},                                           // ret 4: one argument
    {0x0084935c, "80745000"},                                         // device vf+0x90 = 0x507480
    {0x00507480, "a1ac9ccd00 8b4848 8b11 8b5238 ffe2"},               // -> manager +0x48 vf+0x38
    {0x00510ac4, "8b4e14 8b11 8b461c 8b9290000000 50 ffd2"},          // terrain dtor: device vf+0x90([this+0x1c])
    {0x0059a288, "83784800 750b 8b484c 894848"},                      // manager +0x48 = +0x4c when empty
};
const int kBoMax = 32;
struct BoBlock { DWORD p, size, n, tick; LONG section; };
typedef void *(__thiscall *BoFreeFn)(void *heap, void *p);
SRWLOCK g_boLock = SRWLOCK_INIT;
BoBlock g_boList[kBoMax];                     // guarded by g_boLock
LONG g_boN = 0;                               // guarded by g_boLock
volatile LONG g_boLive = 0;                   // = g_boN, read without the lock in the free fast path
volatile LONG g_boOn = 0;                     // [Mem] BigOutside
volatile LONG g_boTaken = 0, g_boFreed = 0;
bool g_boOk = false, g_boFreeIn = false, g_boReadOn = false;  // g_boReadOn = [Mem] BigOutside as read
char g_boWhy[96] = "not checked";

void BoChecks() {
    int bad = 0;
    DWORD firstBad = 0;
    for (const MmCheck &c : kBoChecks) {
        if (HexBytesAt(c.at, c.hex)) continue;
        if (!bad) firstBad = c.at;
        ++bad;
    }
    g_boOk = bad == 0 && g_baOk && g_baTerrOk;
    if (bad) Out(g_boWhy, sizeof(g_boWhy), "%d of %d rows differ, first 0x%08lx", bad,
                 static_cast<int>(_countof(kBoChecks)), firstBad);
    else if (!g_boOk) Out(g_boWhy, sizeof(g_boWhy), "BigAlloc %s", g_baOk ? "terrain chain rows differ" : g_baWhy);
    else Out(g_boWhy, sizeof(g_boWhy), "ok");
    Log(g_boOk ? 1 : 0, "[Mem] BigOutside byte checks %s (7 rows: free slot 0x851a44, 0x598490 head / ret 4, device "
        "vf+0x90 0x84935c / 0x507480, terrain dtor 0x510ac4, manager +0x48 0x59a288)%s", g_boWhy,
        g_boOk ? "" : " - mem.bigoutside off");
}

// manager +0x48 (the heap the device frees through) must be a heap with the vtable whose slot +0x38 we hold
bool BoFreeHeapOk() {
    DWORD mgr = 0, heap = 0, vt = 0;
    return ReadDword(kMmManager, &mgr) && mgr && ReadDword(mgr + 0x48, &heap) && heap && ReadDword(heap, &vt) &&
           vt == kMmHeapVt;
}

void *__fastcall BoFreeHook(void *heap, void *, void *p);

// the free slot: ours (on) or the game's 0x598490 (off); anything else in it is left alone
bool BoFreeSlot(bool on) {
    const DWORD ours = reinterpret_cast<DWORD>(&BoFreeHook);
    const DWORD want = on ? ours : kBoFree, other = on ? kBoFree : ours;
    DWORD now = 0;
    if (!ReadDword(kBoFreeSlot, &now)) return false;
    if (now == want) { g_boFreeIn = on; return true; }
    if (now != other) {
        Log(0, "[Mem] free slot 0x851a44 holds 0x%08lx (neither 0x598490 nor ours) - left alone", now);
        return false;
    }
    const bool ok = WriteBytes(kBoFreeSlot, &want, 4);
    if (ok) g_boFreeIn = on;
    Log(ok ? 1 : 0, "[Mem] free slot 0x851a44 %s: %s", ok ? "written" : "NOT written",
        on ? "our pass-through -> 0x598490 (listed outside blocks -> VirtualFree)" : "the game's 0x598490 again");
    return ok;
}

bool BoRemember(DWORD p, const BaEntry &e) {
    AcquireSRWLockExclusive(&g_boLock);
    const bool room = g_boN < kBoMax;
    if (room) {
        g_boList[g_boN] = BoBlock{p, e.size, e.n, GetTickCount(), e.section};
        ++g_boN;
        InterlockedExchange(&g_boLive, g_boN);
    }
    ReleaseSRWLockExclusive(&g_boLock);
    return room;
}

// a listed pointer: out of the list (true + the entry); any other pointer: false
bool BoForget(DWORD p, BoBlock *out) {
    AcquireSRWLockExclusive(&g_boLock);
    bool found = false;
    for (LONG i = 0; i < g_boN; ++i) {
        if (g_boList[i].p != p) continue;
        *out = g_boList[i];
        g_boList[i] = g_boList[g_boN - 1];
        --g_boN;
        InterlockedExchange(&g_boLive, g_boN);
        found = true;
        break;
    }
    ReleaseSRWLockExclusive(&g_boLock);
    return found;
}

double BoLiveMb() {
    double bytes = 0.0;
    AcquireSRWLockShared(&g_boLock);
    for (LONG i = 0; i < g_boN; ++i) bytes += g_boList[i].size;
    ReleaseSRWLockShared(&g_boLock);
    return Mb(bytes);
}

void BoText(char *o, size_t n) {
    Out(o, n, "BigOutside %s (%s), free slot %s, %ld taken outside, %ld freed, %ld outside now (%.2f MB)",
        g_boOn ? "on" : "off", g_boOk ? "checks ok" : g_boWhy, g_boFreeIn ? "ours" : "the game's",
        static_cast<LONG>(g_boTaken), static_cast<LONG>(g_boFreed), static_cast<LONG>(g_boLive), BoLiveMb());
}

// why a big request stays in the game heap ("" = it may go outside)
void BoRefusal(const BaEntry &e, char *o, size_t n) {
    o[0] = 0;
    if (e.section < 0) { Out(o, n, "not the terrain chain - left to the game heap"); return; }
    if (!e.main) { Out(o, n, "not the main heap - left to it"); return; }
    if (e.flags || !e.align || e.align > 0x10000 || (e.align & (e.align - 1)))
        { Out(o, n, "align %lu / flags %lu not handled - left to the game heap", e.align, e.flags); return; }
    if (!g_boFreeIn) { Out(o, n, "free slot not ours - left to the game heap"); return; }
    if (!BoFreeHeapOk()) Out(o, n, "manager +0x48 is not the hooked heap - left to the game heap");
}

// 0.23.42: a terrain piece from VirtualAlloc when [Mem] BigOutside is on (nullptr = the game heap as before)
void *BoTake(BaEntry *e) {
    if (!g_boOn || !g_boOk) return nullptr;
    BoRefusal(*e, e->boWhy, sizeof(e->boWhy));
    if (e->boWhy[0]) return nullptr;
    void *p = VirtualAlloc(nullptr, e->size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!p) {
        Out(e->boWhy, sizeof(e->boWhy), "VirtualAlloc error %lu - left to the game heap", GetLastError());
        return nullptr;
    }
    if (!BoRemember(reinterpret_cast<DWORD>(p), *e)) {
        VirtualFree(p, 0, MEM_RELEASE);
        Out(e->boWhy, sizeof(e->boWhy), "list full (%d) - left to the game heap", kBoMax);
        return nullptr;
    }
    e->outside = true;
    InterlockedIncrement(&g_boTaken);
    return p;
}

// the free slot's function: any thread, every free of every heap with vtable 0x851a0c - one compare while nothing is
// outside
void *__fastcall BoFreeHook(void *heap, void *, void *p) {
    BoBlock b;
    if (!g_boLive || !p || !BoForget(reinterpret_cast<DWORD>(p), &b))
        return reinterpret_cast<BoFreeFn>(kBoFree)(heap, p);
    const BOOL ok = VirtualFree(p, 0, MEM_RELEASE);
    InterlockedIncrement(&g_boFreed);
    char unit[48];
    CurrentUnit(unit, sizeof(unit));
    Log(ok ? 1 : 0, "[Mem] outside block of big alloc #%lu freed: 0x%08lx, %.2f MB, section %ld, %.1f s after the request, "
        "unit %s - VirtualFree %s; %ld still outside", b.n, b.p, Mb(b.size), b.section, (GetTickCount() - b.tick) / 1000.0,
        unit[0] ? unit : "-", ok ? "ok" : "FAILED", static_cast<LONG>(g_boLive));
    return nullptr;
}

// the slot's function: any thread, every aligned allocation of every heap with vtable 0x851a0c - only a counter and a
// compare for the small ones
void *__fastcall BaHook(void *heap, void *, DWORD align, DWORD size, DWORD flags) {
    InterlockedIncrement(&g_baCalls);
    const BaAllocFn alloc = reinterpret_cast<BaAllocFn>(kBaAlloc);
    if ((!g_baLog && !g_boOn) || size < static_cast<DWORD>(g_baMb) * 1048576UL) return alloc(heap, align, size, flags);
    BaEntry e;
    BaBefore(&e, reinterpret_cast<DWORD>(heap), align, size, flags, reinterpret_cast<DWORD>(_AddressOfReturnAddress()));
    void *outside = BoTake(&e);               // 0.23.42 (MEM1c): nullptr = the game heap as before
    BaLogBefore(e);
    const LONG slot = BaKeep(e);
    if (outside) {
        Log(1, "[Mem] big alloc #%lu -> 0x%08lx (outside: VirtualAlloc, %.2f MB, %ld outside now, %.2f MB)", e.n,
            reinterpret_cast<DWORD>(outside), Mb(e.size), static_cast<LONG>(g_boLive), BoLiveMb());
        BaDone(slot, e.n, reinterpret_cast<DWORD>(outside));
        return outside;
    }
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
    if (e.done) Out(res, sizeof(res), "%s0x%08lx", e.outside ? "outside " : "", e.result);
    Out(o, n, "#%lu %.1f s ago: %.2f MB, %s; unit %s, checkpoint %s, %s; before %.2f MB (%s) -> %s%s%s", e.n,
        (now - e.tick) / 1000.0, Mb(e.size), what, e.unit[0] ? e.unit : "-", cp, e.status, e.largestPossible,
        e.walked ? (e.fits ? "fits" : "does not fit") : "not walked", res, e.boWhy[0] ? "; BigOutside: " : "", e.boWhy);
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
    char outside[160];
    BoText(outside, sizeof(outside));
    Log(1, "[Mem] mem.bigallocs outside: %s", outside);
    Out(o, n, "mem.bigallocs: %ld big requests (>= %ld MB) in %ld calls through the slot, hook %s, %ld listed in the log; "
        "%s; newest: %s", static_cast<LONG>(g_baBig), static_cast<LONG>(g_baMb), static_cast<LONG>(g_baCalls),
        g_baIn ? "in" : "out", shown, outside, line);
    return true;
}
void ValBaList(char *o, size_t n) {
    Out(o, n, "%ld big (>= %ld MB) of %ld calls, hook %s, %ld outside", static_cast<LONG>(g_baBig),
        static_cast<LONG>(g_baMb), static_cast<LONG>(g_baCalls), g_baIn ? "in" : "out", static_cast<LONG>(g_boLive));
}
bool RunBaLog(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_baLog != 0);
    InterlockedExchange(&g_baLog, on ? 1 : 0);
    IniKeepInt("Mem", "BigAllocLog", on ? 1 : 0);
    const bool slotOk = BaSlot(on || g_boOn);    // 0.23.42: BigOutside needs the slot, too
    Out(o, n, "mem.bigalloclog %d: %s%s", on ? 1 : 0, on ? "a [Mem] line before / after every request" : "slot back to the game",
        slotOk ? "" : " - slot NOT changed (see the log)");
    return slotOk;
}
void ValBaLog(char *o, size_t n) { Out(o, n, "%d", g_baLog ? 1 : 0); }
// 0.23.42 (MEM1c): on = both slots ours (free first, so no listed block can reach the game's free); off = no new block
// outside, the free slot stays ours until the last listed block came back
bool BoSwitch(bool on) {
    if (!on) {
        InterlockedExchange(&g_boOn, 0);
        if (!g_baLog && g_baIn) BaSlot(false);
        if (g_boFreeIn && !g_boLive) BoFreeSlot(false);
        return true;
    }
    if (!BoFreeSlot(true) || !BaSlot(true)) return false;
    InterlockedExchange(&g_boOn, 1);
    return true;
}
bool RunBoOn(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_boOn != 0);
    if (on && !g_boOk) { Out(o, n, "mem.bigoutside: off - byte checks %s", g_boWhy); return false; }
    IniKeepInt("Mem", "BigOutside", on ? 1 : 0);
    const bool ok = BoSwitch(on);
    char state[160];
    BoText(state, sizeof(state));
    Out(o, n, "mem.bigoutside %d: %s%s; %s", on ? 1 : 0, on ? "terrain requests >= [Mem] BigAllocMB from VirtualAlloc"
        : "new requests from the game heap again", ok ? "" : " - slot NOT changed (see the log)", state);
    return ok;
}
void ValBoOn(char *o, size_t n) { Out(o, n, "%d", g_boOn ? 1 : 0); }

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
    g_boReadOn = OptInt(ini, "Mem", "BigOutside") != 0;
    if (!g_baOk) return;                      // settings.reset after the start (before MmStart: g_baOk still false)
    BaSlot(g_baLog != 0 || g_boOn != 0);
    if (g_boOk) BoSwitch(g_boReadOn);
}
void MmStart() {
    MmChecks();
    BaChecks();
    BoChecks();
    BaTextRange();
    if (g_baOk && g_baLog) BaSlot(true);
    if (g_boOk && g_boReadOn) BoSwitch(true);
    char outside[160];
    BoText(outside, sizeof(outside));
    Log(1, "0.23.38 module Mem: mem.heap %s; [Mem] Log %ld, DelayMs %ld, WarnMB %ld; 0.23.40 BigAlloc %s, hook %s, "
        "BigAllocMB %ld, .text 0x%08lx .. 0x%08lx; 0.23.42 %s", g_mmOk ? "ready" : "off (byte checks)",
        static_cast<LONG>(g_mmLog), g_mmDelay, g_mmWarnMb, g_baOk ? "ready" : "off (byte checks)", g_baIn ? "in" : "out",
        g_baMb, g_baTextLo, g_baTextHi, outside);
}
void MmShutdown() {
    if (g_baIn) BaSlot(false);
    InterlockedExchange(&g_boOn, 0);
    if (!g_boFreeIn) return;
    if (!g_boLive) { BoFreeSlot(false); return; }
    Log(1, "[Mem] unload: %ld blocks still outside - the free slot 0x851a44 stays ours (the game's free would read them "
        "as heap chunks)", static_cast<LONG>(g_boLive));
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
    if (!strcmp(id, "mem.bigoutside")) {
        if (g_boOk) return false;
        Out(why, n, "sub-module BigOutside: byte checks %s", g_boWhy);
        return true;
    }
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
    char outside[160];
    BoText(outside, sizeof(outside));
    Out(o, n, "Heap %s (log %s, delay %ld ms, warn < %ld MB); BigAlloc %s (hook %s, >= %ld MB, %ld big of %ld calls); %s",
        g_mmOk ? "ok" : g_mmWhy, g_mmLog ? "on" : "off", g_mmDelay, g_mmWarnMb, g_baOk ? "ok" : g_baWhy,
        g_baIn ? "in" : "out", g_baMb, static_cast<LONG>(g_baBig), static_cast<LONG>(g_baCalls), outside);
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
    {"Mem", "BigOutside", "0", "0.23.42 (MEM1c, mem.bigoutside): 1 = terrain requests (PCRenderTerrain) of at least "
                               "BigAllocMB come from VirtualAlloc outside the game's fixed 256 MB heap, and a pass-through "
                               "in the heap's free slot 0x851a44 gives them back with VirtualFree (a [Mem] line each); 0 = "
                               "every request from the game heap as before"},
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
    {"mem.bigoutside", "bool", "0.23.42: terrain requests >= [Mem] BigAllocMB from VirtualAlloc outside the game heap, given "
                               "back by our pass-through in the free slot 0x851a44 (0 = new requests from the heap; the "
                               "free slot stays ours until the last outside block is back)", false, ValBoOn, RunBoOn},
};
const QbRow kMemRows[] = {   TRUMENU_MODULE_TABLE(Mem, ROWS)
    {"Spiel-Speicher (Heap)", "Game memory (heap)", "-", "mem_heap", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Heap jetzt messen", "Measure the heap now", "mem.heap", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Heap-Zeile je Bereichswechsel", "Heap line per unit change", "mem.log", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Gro\303\237e Anforderungen (letzte 16)", "Big requests (last 16)", "mem.bigallocs", "", kQbAction, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Zeile je gro\303\237er Anforderung", "Line per big request", "mem.bigalloclog", "", kQbBool, -1, kQcNone, 0, kQbWhite,
     0},
    {"Gel\303\244nde au\303\237erhalb des Heaps", "Terrain outside the heap", "mem.bigoutside", "", kQbBool, -1, kQcNone,
     0, kQbWhite, 0},
};
const QbHelp kMemHelp[] = {   TRUMENU_MODULE_TABLE(Mem, HELP)
    // (help rows hold at most 60 characters per language)
    {"mem.heap", "", "Spiel-Heap: frei, gr\303\266\303\237ter Block, Bl\303\266cke|Game heap: free, largest block, blocks"},
    {"mem.log", "", "Heap-Zeile bei jedem Bereichswechsel|Heap line on every unit change"},
    {"mem.bigallocs", "", "Letzte 16 Anforderungen ab BigAllocMB (Log)|Last 16 requests >= BigAllocMB (log)"},
    {"mem.bigalloclog", "", "Logzeile je Anforderung ab BigAllocMB|Log line per request >= BigAllocMB"},
    {"mem.bigoutside", "", "Gro\303\237es Gel\303\244nde au\303\237erhalb des Heaps|Big terrain outside the game heap"},
};
const TmSub kMemSubs[] = {
    {"Heap", "Spiel-Heap messen (mem.heap, mem.log)", "Measure the game heap (mem.heap, mem.log)"},
    {"BigAlloc", "Gro\303\237e Anforderungen loggen (mem.bigallocs, mem.bigalloclog)",
     "Log big requests (mem.bigallocs, mem.bigalloclog)"},
    {"BigOutside", "Gro\303\237es Gel\303\244nde au\303\237erhalb des Heaps (mem.bigoutside)",
     "Big terrain outside the game heap (mem.bigoutside)"},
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
