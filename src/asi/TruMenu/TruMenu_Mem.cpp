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
//   View (0.23.46, MEMO1) - mem.view / [Mem] View: a window "Memory / graphics" like the log / sound overlays (read only):
//          stream units with state, main unit, Lara here, neighbours and "not entered yet", the heap and the largest
//          possible block (traffic light), outside blocks, big requests, process memory, Lara's cell, the loaded stream
//          groups, texture memory (D3D9 GetAvailableTextureMem), the load state (module Loading), the last unit changes.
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
#include <d3d9.h>                             // 0.23.46 (MEMO1): GetAvailableTextureMem (sub-module View, read only)
#include <psapi.h>                            // 0.23.46: PROCESS_MEMORY_COUNTERS_EX (K32GetProcessMemoryInfo by name)
#include <intrin.h>
#include <ctype.h>
#include <stdlib.h>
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

// 0.23.59 (PERF1): g_memHeapBrief - the header only (in use = heap +0x20, room at the top, reserve), no walk; any thread
bool MmBrief(double *usedMb, double *roomMb, double *reserveMb) {
    if (!g_mmOk) return false;
    MmStat s;
    char why[160];
    if (!MmHeader(&s, why, sizeof(why))) return false;
    *usedMb = Mb(s.usedCtr);
    *roomMb = Mb(s.room);
    *reserveMb = Mb(static_cast<double>(s.resEnd - s.base));
    return true;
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
// 0.23.46 (MEMO1): + group (the stream group's name) and mb (the terrain piece) for sub-module View
struct BaKnown { DWORD id; const char *group; double mb; const char *what; };
const BaKnown kBaKnown[] = {
    {25113, "goo_room_all", 17.39, "dlc2_goo_room stream group goo_room_all (17.39 MB, dump 2026-12-10 04:12)"},
    {26684, "machine_room_all", 17.72, "dlc2_machine_room stream group machine_room_all (17.72 MB, dump 2026-12-09 22:59)"},
    {25795, "ceremony_room_all", 11.45, "dlc2_ceremony_room stream group ceremony_room_all (11.45 MB)"},
    {22735, "ceremony_goo_end", 7.93, "dlc2_hall_ceremony_goo stream group ceremony_goo_end (7.93 MB)"},
    {22769, "machine_ceremony_end", 7.01, "dlc2_hall_machine_ceremony stream group machine_ceremony_end (7.01 MB)"},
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

// ---- sub-module View (0.23.46, MEMO1; workspace docs\Befund-MEMO1-1012.md) ----
// The window "Speicher / Grafik" / "Memory / graphics" (mem.view, [Mem] View): read only. The game thread (MmTick) builds
// a snapshot every [Mem] ViewRefreshMs - the stream unit table, the main unit's portal targets (core TmPortals), the
// unit Lara stands in (core TmUnitHere, the position overlay's "(here: ...)") and her own unit (+0xe0, TmInstUnit), the
// heap walk of sub-module Heap, BigOutside, the last big requests of BigAlloc, Lara's cell and the loaded stream groups,
// the load state of module Loading; the process address space is walked with VirtualQuery in steps of 256 regions a
// game frame (no hitch). The render thread draws the last snapshot and asks the device for GetAvailableTextureMem.
// Facts (static, tru.exe 6905b046; ENGINE 4.1 "Stream unit table", "Cell stream lists", "Textures follow the MAIN
// unit's cell"):
//   * unit table 0xdbab40, 32 x 0xd8: +0 id, +4 state (0 free, 1 loading, 2 loaded, 4 dumping), +5 overlay, +6 flags
//     (bit 0 resident), +0xc name; the main unit's id [0xe7f148] (game loop 0x5dfc88 compares it with player +0xe0).
//   * loaded stream groups: vector {count [0x8aa5cc], entries [0x8aa5d4]} of 12-byte entries {record, scene, keep}
//     (0x5b8e54); record +0xc = the group's name (0x5b8dc0). A unit's records: Level [e+8] +0x90 = T, [T+8] = records
//     of 0x14 bytes, [[T]+0xc] = their count incl. record 0 (0x5b8f3e .. 0x5b8f6b) - a record's unit is the loaded unit
//     whose range holds it.
//   * Lara's cell [0xcdcc80] (written at 0x5b909c, only in the main unit's scene): SceneCell vtable 0x84df64, its record
//     [[[cell+0x98]] + 0x50] (vf+0x14 = 0x559d00), its name [record] (0x5b9014 .. 0x5b901f).
const DWORD kMvMainId = 0x00e7f148;           // GameTracker +0xc0: the main unit's id
const DWORD kMvUnits = 0x00dbab40, kMvUnitsEnd = 0x00dbc640, kMvUnitStride = 0xd8;
const DWORD kMvCell = 0x00cdcc80, kMvCellVt = 0x0084df64;
const DWORD kMvSgCount = 0x008aa5cc, kMvSgEntries = 0x008aa5d4;
const MmCheck kMvUnitChecks[] = {
    {0x005c1b50, "56 8b742408 33c0 33d2 b940abdb00 8bff 80790402 7504 3931 7413 81c1d8000000 83c201 81f940c6db00"},
    {0x005dfc88, "8b1548f1e700 3b90e0000000"},                // [0xe7f148] (main unit id) vs player +0xe0
};
const MmCheck kMvGroupChecks[] = {
    {0x005b8ddc, "8b35d4a58a00 8b0dcca58a00"},                // vector entries [0x8aa5d4], count [0x8aa5cc]
    {0x005b8e54, "8938 894804 895008"},                       // entry {record, scene, keep}, 12 bytes
    {0x005b8dc0, "8b470c"},                                   // record +0xc = the group's name
    {0x005b8f3e, "8b9790000000 85d2 7455 8b6a08"},            // Level +0x90 = T, [T+8] = records
    {0x005b8f5a, "8b12 3b4a0c"},                              // [T] = header, +0xc = record count
    {0x005b8f67, "8d4c8905 8d7c8d00"},                        // record = [T+8] + 0x14 * (index + 1)
    {0x005b909c, "893580cccd00 e8d9fdffff"},                  // [0xcdcc80] = the cell, then collect 0x5b8e80
    {0x0084df78, "009d5500"},                                 // SceneCell vtable 0x84df64 +0x14 = 0x559d00
    {0x00559d00, "8b8198000000 85c0 7406 8b00 83c050"},       // its record [[[cell+0x98]] + 0x50]
    {0x005b9014, "8b06 8b5014 8bce ffd2 8b00 8b00"},          // the cell's name = [record]
};
const int kMvUnitMax = 32, kMvMissMax = 8, kMvGroupMax = 48, kMvBigMax = 3, kMvHistMax = 8, kMvSeenMax = 128;
const int kMvPortalMax = 256, kMvFileMax = 64, kMvVaStep = 256, kMvGroupLines = 12;
struct MvUnit {
    DWORD id;
    int state, overlay;
    WORD flags;
    bool main, lara, here, neighbour, seenLevel, seenSession;
    char name[48];
};
struct MvGroup { char name[64], unit[48]; double terrMb, fileMb; bool keep; };
struct MvBig { DWORD n, tick, size; LONG section; bool walked, fits, outside, done; double before; };
struct MvProc { bool ok; double vaFree, vaLargest, ws, priv, physFree; };
struct MvSnap {
    DWORD tick;
    bool inLevel, unitsOk, hereOk, heapOk, walkOk, boOn, groupsOk, levelKnown, loadKnown;
    MvUnit units[kMvUnitMax];
    int unitN, freeN, missN, groupN, groupAll, bigN, loadOn;
    char miss[kMvMissMax][48], mainName[48], here[48], lara[48], heapWhy[96], groupWhy[96];
    double reserveMb, usedMb, freeMb, largestFree, room, possible, outsideMb, walkMs;
    DWORD freeBlocks, blocks;
    LONG outsideN, loads;
    MvBig big[kMvBigMax];
    MvProc proc;
    DWORD cell, cellVt, loadEnd;
    char cellName[64], cellUnit[48], cellGroup[64], loadKind[32];
    MvGroup groups[kMvGroupMax];
};
struct MvHist { DWORD tick; char at[12], from[48], to[48]; double before, after; bool done; };
struct MvSeen { char name[48]; bool level; };
struct MvFile { char name[64]; double mb; };

SRWLOCK g_mvLock = SRWLOCK_INIT;
MvSnap g_mvSnap = {};                         // guarded by g_mvLock (game thread writes, render thread / items read)
MvHist g_mvHist[kMvHistMax];                  // guarded by g_mvLock
LONG g_mvHistN = 0;                           // guarded by g_mvLock
volatile LONG g_mvOn = 0, g_mvPos = 2, g_mvRefresh = 500, g_mvParts = 15;   // [Mem] View / ViewPosition / ...
bool g_mvUnitsOk = false, g_mvGroupsOk = false;
char g_mvUnitsWhy[96] = "not checked", g_mvGroupsWhy[96] = "not checked";
// game thread only
MvSnap g_mvWork = {};
DWORD g_mvAt = 0;
MvSeen g_mvSeen[kMvSeenMax];
int g_mvSeenN = 0;
LONG g_mvLoadsSeen = -1;
MvFile g_mvFiles[kMvFileMax];
int g_mvFileN = 0;
char g_mvExeDir[MAX_PATH] = "";
DWORD g_mvVaAt = 0, g_mvVaDone = 0, g_mvVaMin = 0, g_mvVaMax = 0;
double g_mvVaFree = 0.0, g_mvVaLargest = 0.0;
MvProc g_mvProc = {};
typedef BOOL (WINAPI *MvPmiFn)(HANDLE, PROCESS_MEMORY_COUNTERS *, DWORD);
MvPmiFn g_mvPmi = nullptr;
// statistics (build: game thread; draw / texture: render thread; read by mem.viewstate without a lock)
volatile LONG g_mvBuilds = 0, g_mvDraws = 0;
double g_mvBuildLast = 0.0, g_mvBuildMax = 0.0, g_mvBuildSum = 0.0, g_mvDrawLast = 0.0, g_mvDrawMax = 0.0;
double g_mvTexMb = -1.0, g_mvTexMin = -1.0;
DWORD g_mvTexAt = 0;
LARGE_INTEGER g_mvFreq = {};

double MvMsSince(const LARGE_INTEGER &t0) {
    LARGE_INTEGER t1;
    QueryPerformanceCounter(&t1);
    return g_mvFreq.QuadPart ? 1000.0 * static_cast<double>(t1.QuadPart - t0.QuadPart) /
                               static_cast<double>(g_mvFreq.QuadPart) : 0.0;
}

bool MvRowsOk(const MmCheck *rows, int n, char *why, size_t wn) {
    int bad = 0;
    DWORD firstBad = 0;
    for (int i = 0; i < n; ++i) {
        if (HexBytesAt(rows[i].at, rows[i].hex)) continue;
        if (!bad) firstBad = rows[i].at;
        ++bad;
    }
    if (bad) Out(why, wn, "%d of %d rows differ, first 0x%08lx", bad, n, firstBad);
    else Out(why, wn, "ok");
    return bad == 0;
}

void MvChecks() {
    g_mvUnitsOk = MvRowsOk(kMvUnitChecks, static_cast<int>(_countof(kMvUnitChecks)), g_mvUnitsWhy, sizeof(g_mvUnitsWhy));
    g_mvGroupsOk = MvRowsOk(kMvGroupChecks, static_cast<int>(_countof(kMvGroupChecks)), g_mvGroupsWhy,
                            sizeof(g_mvGroupsWhy));
    Log(g_mvUnitsOk && g_mvGroupsOk ? 1 : 0, "[Mem] View byte checks: units %s (unit table 0x5c1b50, main id 0x5dfc88), "
        "stream groups / cell %s (10 rows: vector 0x5b8ddc / 0x5b8e54, name 0x5b8dc0, unit records 0x5b8f3e .. 0x5b8f67, "
        "cell 0x5b909c, SceneCell 0x84df78 / 0x559d00, cell name 0x5b9014)", g_mvUnitsWhy, g_mvGroupsWhy);
}

// a name for the window: printable ASCII only
void MvClean(char *s) {
    for (; *s; ++s)
        if (static_cast<unsigned char>(*s) < 32 || static_cast<unsigned char>(*s) > 126) *s = '?';
}

// ---- "entered" lists (game thread) ----
int MvSeenFind(const char *name) {
    for (int i = 0; i < g_mvSeenN; ++i)
        if (!_stricmp(g_mvSeen[i].name, name)) return i;
    return -1;
}
void MvSeenAdd(const char *name) {
    if (!name || !name[0]) return;
    int i = MvSeenFind(name);
    if (i < 0) {
        if (g_mvSeenN >= kMvSeenMax) return;
        i = g_mvSeenN++;
        strncpy_s(g_mvSeen[i].name, sizeof(g_mvSeen[i].name), name, _TRUNCATE);
    }
    g_mvSeen[i].level = true;
}
// a finished level load (module Loading) starts a new "entered in this level" list; false = module Loading is off
bool MvLevelTick() {
    int (*const state)(LONG *, DWORD *, char *, size_t) = g_loadState;
    if (!state) return false;
    LONG loads = 0;
    DWORD endAt = 0;
    char kind[32] = "";
    if (state(&loads, &endAt, kind, sizeof(kind)) || loads == g_mvLoadsSeen) return true;
    g_mvLoadsSeen = loads;
    if (strcmp(kind, "level load")) return true;
    for (int i = 0; i < g_mvSeenN; ++i) g_mvSeen[i].level = false;
    return true;
}

// ---- units ----
int MvUnitFind(const MvSnap &s, const char *name) {
    for (int i = 0; i < s.unitN; ++i)
        if (!_stricmp(s.units[i].name, name)) return i;
    return -1;
}
void MvMissAdd(MvSnap *s, const char *name) {
    for (int i = 0; i < s->missN; ++i)
        if (!_stricmp(s->miss[i], name)) return;
    if (s->missN < kMvMissMax) strncpy_s(s->miss[s->missN++], sizeof(s->miss[0]), name, _TRUNCATE);
}
// the main unit's stream portals: a loaded / loading target = neighbour, any other = listed as not loaded
void MvNeighbours(MvSnap *s) {
    static TmPortal ps[kMvPortalMax];
    char why[96];
    const int n = s->mainName[0] ? TmPortals(ps, kMvPortalMax, why, sizeof(why)) : -1;
    for (int i = 0; i < n; ++i) {
        if (_stricmp(ps[i].owner, s->mainName)) continue;
        const int k = MvUnitFind(*s, ps[i].target);
        if (k >= 0) s->units[k].neighbour = true;
        else MvMissAdd(s, ps[i].target);
    }
}
void MvMarks(MvSnap *s) {
    if (s->inLevel) {
        MvSeenAdd(s->mainName);
        MvSeenAdd(s->lara);
        if (s->hereOk) MvSeenAdd(s->here);
    }
    for (int i = 0; i < s->unitN; ++i) {
        MvUnit &u = s->units[i];
        u.lara = s->lara[0] && !_stricmp(u.name, s->lara);
        u.here = s->hereOk && !_stricmp(u.name, s->here);
        const int k = MvSeenFind(u.name);
        u.seenSession = k >= 0;
        u.seenLevel = k >= 0 && g_mvSeen[k].level;
    }
}
void MvUnitsRead(MvSnap *s) {
    s->unitsOk = g_mvUnitsOk;
    if (!g_mvUnitsOk) return;
    DWORD mainId = 0xffffffff, player = 0;
    ReadDword(kMvMainId, &mainId);
    if (s->inLevel && ReadDword(kPlayerPtr, &player) && player) TmInstUnit(player, s->lara, sizeof(s->lara));
    char hereMain[48];
    s->hereOk = s->inLevel && TmUnitHere(hereMain, sizeof(hereMain), s->here, sizeof(s->here)) && s->here[0];
    for (DWORD e = kMvUnits; e < kMvUnitsEnd && s->unitN < kMvUnitMax; e += kMvUnitStride) {
        DWORD id = 0, w = 0;
        if (!ReadDword(e, &id) || !ReadDword(e + 4, &w)) continue;
        const int state = static_cast<int>(w & 0xff);
        if (!state) { ++s->freeN; continue; }
        MvUnit &u = s->units[s->unitN++];
        u.id = id;
        u.state = state;
        u.overlay = static_cast<int>((w >> 8) & 0xff);
        u.flags = static_cast<WORD>(w >> 16);
        if (!ReadString(e + 0xc, u.name, sizeof(u.name)) || !u.name[0]) Out(u.name, sizeof(u.name), "#%lu", id);
        MvClean(u.name);
        u.main = state == 2 && id == mainId;
        if (u.main) strncpy_s(s->mainName, sizeof(s->mainName), u.name, _TRUNCATE);
    }
    MvNeighbours(s);
    MvMarks(s);
}

// ---- heap, outside blocks, big requests (sub-modules Heap / BigOutside / BigAlloc) ----
void MvHeapRead(MvSnap *s) {
    s->boOn = g_boOn != 0;
    s->outsideN = g_boLive;
    s->outsideMb = BoLiveMb();
    if (!g_mmOk) { Out(s->heapWhy, sizeof(s->heapWhy), "sub-module Heap: byte checks %s", g_mmWhy); return; }
    MmStat st;
    if (!MmHeader(&st, s->heapWhy, sizeof(s->heapWhy))) return;
    MmWalk(&st);
    s->heapOk = true;
    s->walkOk = st.walkOk;
    s->walkMs = st.ms;
    s->reserveMb = Mb(static_cast<double>(st.resEnd - st.base));
    s->usedMb = Mb(st.usedCtr);
    s->freeMb = Mb(st.freeB);
    s->freeBlocks = st.freeN;
    s->blocks = st.blocks;
    s->largestFree = Mb(st.largestFree);
    s->room = Mb(st.room);
    s->possible = s->largestFree > s->room ? s->largestFree : s->room;
}
void MvBigRead(MvSnap *s) {
    AcquireSRWLockShared(&g_baLock);
    const LONG count = g_baCount;
    for (LONG k = 0; k < kMvBigMax && k < count && k < kBaRing; ++k) {
        const BaEntry &e = g_baRing[(count - 1 - k) % kBaRing];
        MvBig &b = s->big[s->bigN++];
        b = MvBig{e.n, e.tick, e.size, e.section, e.walked, e.fits, e.outside, e.done, e.largestPossible};
    }
    ReleaseSRWLockShared(&g_baLock);
}
double MvPossibleNow() {                      // the largest block the heap can give now, MB; -1 = not readable
    MmStat st;
    char why[160];
    if (!g_mmOk || !MmHeader(&st, why, sizeof(why))) return -1.0;
    MmWalk(&st);
    return Mb(st.largestFree > st.room ? st.largestFree : st.room);
}

// ---- process: address space in steps (VirtualQuery never faults), working set ----
void MvVaPublish(DWORD now) {
    MEMORYSTATUSEX ms = {};
    ms.dwLength = sizeof(ms);
    PROCESS_MEMORY_COUNTERS_EX pc = {};
    pc.cb = sizeof(pc);
    const bool pmi = g_mvPmi && g_mvPmi(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pc), sizeof(pc));
    g_mvProc.ok = true;
    g_mvProc.vaFree = Mb(g_mvVaFree);
    g_mvProc.vaLargest = Mb(g_mvVaLargest);
    g_mvProc.ws = pmi ? Mb(static_cast<double>(pc.WorkingSetSize)) : -1.0;
    g_mvProc.priv = pmi ? Mb(static_cast<double>(pc.PrivateUsage)) : -1.0;
    g_mvProc.physFree = GlobalMemoryStatusEx(&ms) ? Mb(static_cast<double>(ms.ullAvailPhys)) : -1.0;
    g_mvVaAt = 0;
    g_mvVaDone = now | 1;
}
void MvVaStep(DWORD now) {
    if (!g_mvVaAt) {
        if (g_mvVaDone && now - g_mvVaDone < 2000) return;
        g_mvVaAt = g_mvVaMin;
        g_mvVaFree = g_mvVaLargest = 0.0;
    }
    for (int k = 0; k < kMvVaStep; ++k) {
        MEMORY_BASIC_INFORMATION mbi;
        if (g_mvVaAt >= g_mvVaMax || !VirtualQuery(reinterpret_cast<void *>(g_mvVaAt), &mbi, sizeof(mbi))) {
            MvVaPublish(now);
            return;
        }
        const DWORD next = reinterpret_cast<DWORD>(mbi.BaseAddress) + static_cast<DWORD>(mbi.RegionSize);
        if (mbi.State == MEM_FREE) {
            const double size = static_cast<double>(mbi.RegionSize);
            g_mvVaFree += size;
            if (size > g_mvVaLargest) g_mvVaLargest = size;
        }
        if (next <= g_mvVaAt) { MvVaPublish(now); return; }   // the top of the address space
        g_mvVaAt = next;
    }
}

// ---- cell and stream groups ----
// the stream-group records of every loaded unit: [T+8] + 0x14 x k, k = 0 .. [[T]+0xc] (read once per snapshot)
struct MvRange { DWORD recs, count; char name[48]; };
MvRange g_mvRanges[kMvUnitMax];               // game thread only
int g_mvRangeN = 0;
void MvRangesRead() {
    g_mvRangeN = 0;
    for (DWORD e = kMvUnits; e < kMvUnitsEnd && g_mvRangeN < kMvUnitMax; e += kMvUnitStride) {
        DWORD w = 0, level = 0, t = 0, recs = 0, hdr = 0, count = 0;
        if (!ReadDword(e + 4, &w) || (w & 0xff) != 2 || !ReadDword(e + 8, &level) || !level ||
            !ReadDword(level + 0x90, &t) || !t || !ReadDword(t + 8, &recs) || !recs || !ReadDword(t, &hdr) || !hdr ||
            !ReadDword(hdr + 0xc, &count) || count > 4096)
            continue;
        MvRange &r = g_mvRanges[g_mvRangeN];
        r.recs = recs;
        r.count = count;
        if (!ReadString(e + 0xc, r.name, sizeof(r.name))) continue;
        MvClean(r.name);
        ++g_mvRangeN;
    }
}
// the loaded unit whose stream-group records hold rec ("" = none)
void MvRecordUnit(DWORD rec, char *o, size_t n) {
    o[0] = 0;
    for (int i = 0; i < g_mvRangeN; ++i) {
        const MvRange &r = g_mvRanges[i];
        if (rec < r.recs || (rec - r.recs) % 0x14 || (rec - r.recs) / 0x14 > r.count) continue;
        strncpy_s(o, n, r.name, _TRUNCATE);
        return;
    }
}
void MvCellRead(MvSnap *s) {
    if (!g_mvGroupsOk) return;
    MvRangesRead();
    if (!ReadDword(kMvCell, &s->cell) || !s->cell) return;
    DWORD p = 0, q = 0, rec = 0, np = 0, gp = 0;
    if (!ReadDword(s->cell, &s->cellVt) || s->cellVt != kMvCellVt) return;
    if (!ReadDword(s->cell + 0x98, &p) || !p || !ReadDword(p, &q) || !q || !ReadDword(q + 0x50, &rec) || !rec) return;
    if (ReadDword(rec, &np) && np && ReadString(np, s->cellName, sizeof(s->cellName))) MvClean(s->cellName);
    if (ReadDword(rec + 0xc, &gp) && gp && ReadString(gp, s->cellGroup, sizeof(s->cellGroup))) MvClean(s->cellGroup);
    MvRecordUnit(rec, s->cellUnit, sizeof(s->cellUnit));
}
// a stream group's terrain piece (kBaKnown, the DLC 2 halls), 0 = not known
double MvTerrainMb(const char *group) {
    for (const BaKnown &k : kBaKnown)
        if (strstr(group, k.group)) return k.mb;
    return 0.0;
}
// the DRM of a loose stream group (mods\streamgroups\<name>.drm next to tru.exe), MB; -1 = no file (bigfile / other
// path); asked once per name
double MvFileMb(const char *group) {
    for (int i = 0; i < g_mvFileN; ++i)
        if (!_stricmp(g_mvFiles[i].name, group)) return g_mvFiles[i].mb;
    double mb = -1.0;
    bool plain = group[0] != 0;
    for (const char *c = group; *c; ++c)
        if (!isalnum(static_cast<unsigned char>(*c)) && *c != '_' && *c != '-') plain = false;
    char path[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    Out(path, sizeof(path), "%smods\\streamgroups\\%s.drm", g_mvExeDir, group);
    if (plain && g_mvExeDir[0] && GetFileAttributesExA(path, GetFileExInfoStandard, &fa))
        mb = Mb(static_cast<double>(fa.nFileSizeLow) + 4294967296.0 * fa.nFileSizeHigh);
    if (g_mvFileN < kMvFileMax) {
        strncpy_s(g_mvFiles[g_mvFileN].name, sizeof(g_mvFiles[0].name), group, _TRUNCATE);
        g_mvFiles[g_mvFileN++].mb = mb;
    }
    return mb;
}
void MvGroupsRead(MvSnap *s) {
    s->groupsOk = g_mvGroupsOk;
    if (!g_mvGroupsOk) { Out(s->groupWhy, sizeof(s->groupWhy), "byte checks %s", g_mvGroupsWhy); return; }
    DWORD count = 0, entries = 0;
    if (!ReadDword(kMvSgCount, &count) || count > 512 || !ReadDword(kMvSgEntries, &entries) || (count && !entries)) {
        Out(s->groupWhy, sizeof(s->groupWhy), "vector not readable (count %lu)", count);
        s->groupsOk = false;
        return;
    }
    s->groupAll = static_cast<int>(count);
    for (DWORD i = 0; i < count && s->groupN < kMvGroupMax; ++i) {
        DWORD rec = 0, np = 0;
        BYTE keep = 0;
        MvGroup &g = s->groups[s->groupN];
        if (!ReadDword(entries + 12 * i, &rec) || !rec || !ReadDword(rec + 0xc, &np) || !np ||
            !ReadString(np, g.name, sizeof(g.name)) || !g.name[0])
            continue;
        MvClean(g.name);
        g.keep = ReadByte(entries + 12 * i + 8, &keep) && keep;
        MvRecordUnit(rec, g.unit, sizeof(g.unit));
        g.terrMb = MvTerrainMb(g.name);
        g.fileMb = MvFileMb(g.name);
        ++s->groupN;
    }
}
void MvLoadRead(MvSnap *s) {
    int (*const state)(LONG *, DWORD *, char *, size_t) = g_loadState;
    s->loadKnown = state != nullptr;
    if (state) s->loadOn = state(&s->loads, &s->loadEnd, s->loadKind, sizeof(s->loadKind));
}

// ---- the snapshot (game thread) ----
void MvBuild(DWORD now) {
    LARGE_INTEGER t0;
    QueryPerformanceCounter(&t0);
    MvSnap &s = g_mvWork;
    memset(&s, 0, sizeof(s));
    s.tick = now;
    s.inLevel = InLevel();
    s.levelKnown = MvLevelTick();
    MvUnitsRead(&s);
    MvHeapRead(&s);
    MvBigRead(&s);
    s.proc = g_mvProc;
    MvCellRead(&s);
    MvGroupsRead(&s);
    MvLoadRead(&s);
    AcquireSRWLockExclusive(&g_mvLock);
    g_mvSnap = s;
    ReleaseSRWLockExclusive(&g_mvLock);
    const double ms = MvMsSince(t0);
    g_mvBuildLast = ms;
    g_mvBuildSum += ms;
    if (ms > g_mvBuildMax) g_mvBuildMax = ms;
    InterlockedIncrement(&g_mvBuilds);
}

// ---- unit change history (game thread, from MmTick) ----
void MvHistAdd(const char *from, const char *to, DWORD now) {
    double before = -1.0;
    AcquireSRWLockShared(&g_mvLock);
    if (g_mvOn && g_mvSnap.heapOk && now - g_mvSnap.tick < 1500) before = g_mvSnap.possible;
    ReleaseSRWLockShared(&g_mvLock);
    if (before < 0.0) before = MvPossibleNow();
    SYSTEMTIME t;
    GetLocalTime(&t);
    MvHist h = {};
    h.tick = now;
    Out(h.at, sizeof(h.at), "%02u:%02u:%02u", t.wHour, t.wMinute, t.wSecond);
    strncpy_s(h.from, sizeof(h.from), from[0] ? from : "-", _TRUNCATE);
    strncpy_s(h.to, sizeof(h.to), to, _TRUNCATE);
    h.before = before;
    h.after = -1.0;
    AcquireSRWLockExclusive(&g_mvLock);
    g_mvHist[g_mvHistN % kMvHistMax] = h;
    ++g_mvHistN;
    ReleaseSRWLockExclusive(&g_mvLock);
}
// [Mem] DelayMs after a change: the value "after" (the new unit and its neighbours have loaded meanwhile)
void MvHistTick(DWORD now) {
    int open = -1;
    AcquireSRWLockShared(&g_mvLock);
    for (LONG k = 0; k < kMvHistMax && k < g_mvHistN; ++k) {
        const MvHist &h = g_mvHist[(g_mvHistN - 1 - k) % kMvHistMax];
        if (!h.done && now - h.tick >= static_cast<DWORD>(g_mmDelay)) open = (g_mvHistN - 1 - k) % kMvHistMax;
    }
    ReleaseSRWLockShared(&g_mvLock);
    if (open < 0) return;
    const double after = MvPossibleNow();
    AcquireSRWLockExclusive(&g_mvLock);
    g_mvHist[open].after = after;
    g_mvHist[open].done = true;
    ReleaseSRWLockExclusive(&g_mvLock);
}

void MvTick(DWORD now) {
    if (!g_mvOn) return;
    MvVaStep(now);
    if (g_mvAt && now - g_mvAt < static_cast<DWORD>(g_mvRefresh)) return;
    g_mvAt = now | 1;
    MvBuild(now);
}

// ---- drawing (render thread) ----
const ImVec4 kMvWhite(0.95f, 0.95f, 0.95f, 1.0f), kMvGrey(0.65f, 0.65f, 0.65f, 1.0f), kMvHead(1.0f, 0.85f, 0.55f, 1.0f);
const ImVec4 kMvRed(1.0f, 0.38f, 0.32f, 1.0f), kMvYellow(1.0f, 0.85f, 0.30f, 1.0f), kMvGreen(0.45f, 0.90f, 0.45f, 1.0f);
const ImVec4 kMvOrange(1.0f, 0.6f, 0.2f, 1.0f), kMvCyan(0.50f, 0.85f, 1.0f, 1.0f), kMvViolet(0.80f, 0.60f, 1.0f, 1.0f);

double MvRedMb() {                            // the largest known terrain piece (17.72 MB): below = red
    double mb = 0.0;
    for (const BaKnown &k : kBaKnown)
        if (k.mb > mb) mb = k.mb;
    return mb;
}
ImVec4 MvLight(double mb) {
    if (mb < MvRedMb()) return kMvRed;
    return mb < static_cast<double>(g_mmWarnMb) ? kMvYellow : kMvGreen;
}
const char *MvStateName(int state, bool de) {
    switch (state) {
    case 1: return de ? "l\303\244dt" : "loading";
    case 2: return de ? "geladen" : "loaded";
    case 4: return de ? "wird entladen" : "dumping";
    default: return "?";
    }
}
int MvRank(const MvUnit &u) {
    if (u.main) return 0;
    if (u.here || u.lara) return 1;
    if (u.neighbour) return 2;
    return u.state == 1 ? 3 : 4;
}
ImVec4 MvUnitColour(const MvUnit &u) {
    if (u.here && !u.main) return kMvOrange;
    if (u.main) return kMvWhite;
    if (u.state == 1) return kMvYellow;
    if (u.state == 4 || u.overlay || (u.flags & 1)) return kMvGrey;
    return u.neighbour ? kMvCyan : kMvWhite;
}
void MvTagAdd(char *o, size_t n, const char *tag) {
    const size_t len = strlen(o);
    Out(o + len, n - len, "%s%s", len ? ", " : "", tag);
}
void MvUnitTags(const MvUnit &u, bool de, char *o, size_t n) {
    o[0] = 0;
    if (u.main) MvTagAdd(o, n, de ? "Haupt" : "main");
    if (u.here) MvTagAdd(o, n, de ? "Lara hier" : "Lara here");
    if (u.lara && !u.main) MvTagAdd(o, n, "Lara +0xe0");
    if (u.neighbour) MvTagAdd(o, n, de ? "Nachbar" : "neighbour");
    if (u.overlay) MvTagAdd(o, n, "Overlay");
    if (u.flags & 1) MvTagAdd(o, n, "resident");
}
void MvDrawUnit(const MvSnap &v, const MvUnit &u, bool de) {
    char tags[96];
    MvUnitTags(u, de, tags, sizeof(tags));
    ImGui::TextColored(MvUnitColour(u), "%s  %s%s%s%s", u.name, MvStateName(u.state, de), tags[0] ? "  (" : "", tags,
                       tags[0] ? ")" : "");
    if (u.state != 2 || u.overlay || (u.flags & 1) || u.seenLevel || !v.inLevel) return;
    ImGui::SameLine(0.0f, 6.0f);
    if (!u.seenSession) ImGui::TextColored(kMvViolet, de ? "nie betreten" : "never entered");
    else ImGui::TextColored(kMvViolet, de ? "in diesem Level nicht betreten" : "not entered in this level");
}
void MvDrawUnits(const MvSnap &v, bool de) {
    if (!v.unitsOk) { ImGui::TextColored(kMvGrey, de ? "Bereiche: aus (%s)" : "Units: off (%s)", g_mvUnitsWhy); return; }
    int loaded = 0, loading = 0;
    for (int i = 0; i < v.unitN; ++i) {
        if (v.units[i].state == 2) ++loaded;
        if (v.units[i].state == 1) ++loading;
    }
    ImGui::TextColored(kMvHead, de ? "Bereiche: %d geladen, %d laden, %d frei (von 32)%s" :
                       "Units: %d loaded, %d loading, %d free (of 32)%s", loaded, loading, v.freeN,
                       v.levelKnown ? "" : (de ? "  [Level-Start unbekannt: Modul Loading aus]" :
                                                 "  [level start unknown: module Loading off]"));
    for (int rank = 0; rank <= 4; ++rank)
        for (int i = 0; i < v.unitN; ++i)
            if (MvRank(v.units[i]) == rank) MvDrawUnit(v, v.units[i], de);
    if (!v.missN) return;
    char list[400] = "";
    for (int i = 0; i < v.missN; ++i) MvTagAdd(list, sizeof(list), v.miss[i]);
    ImGui::TextColored(kMvGrey, de ? "Portal-Ziele nicht geladen: %s" : "Portal targets not loaded: %s", list);
}
void MvDrawBig(const MvBig &b, bool de) {
    char what[64] = "";
    for (const BaKnown &k : kBaKnown)
        if (b.section >= 0 && k.id == static_cast<DWORD>(b.section)) Out(what, sizeof(what), " %s", k.group);
    if (!what[0] && b.section >= 0) Out(what, sizeof(what), de ? " Gel\303\244nde %ld" : " terrain %ld", b.section);
    const char *verdict = !b.done ? (de ? "offen / Fehler" : "pending / box") :
                          b.outside ? (de ? "au\303\237erhalb" : "outside") :
                          !b.walked ? (de ? "gegeben" : "given") :
                          b.fits ? (de ? "passte" : "fitted") : (de ? "passte NICHT" : "did NOT fit");
    ImGui::TextColored(b.walked && !b.fits && !b.outside ? kMvRed : kMvWhite, de ?
                       "  #%lu vor %.0f s: %.2f MB%s, davor %.2f MB -> %s" : "  #%lu %.0f s ago: %.2f MB%s, before %.2f MB -> %s",
                       b.n, (GetTickCount() - b.tick) / 1000.0, Mb(b.size), what, b.before, verdict);
}
void MvDrawProc(const MvProc &p, bool de) {
    if (!p.ok) { ImGui::TextColored(kMvGrey, de ? "Prozess: Adressraum wird gelesen ..." : "Process: reading the address space ..."); return; }
    ImGui::TextColored(kMvWhite, de ? "Prozess: Adressraum frei %.0f MB, gr\303\266\303\237ter Bereich %.0f MB; Arbeitsspeicher "
                       "%.0f MB (privat %.0f MB); System frei %.0f MB" : "Process: address space free %.0f MB, largest range "
                       "%.0f MB; working set %.0f MB (private %.0f MB); system free %.0f MB", p.vaFree, p.vaLargest, p.ws,
                       p.priv, p.physFree);
}
void MvDrawMemory(const MvSnap &v, bool de) {
    if (!v.heapOk) {
        ImGui::TextColored(kMvGrey, de ? "Spiel-Heap: %s" : "Game heap: %s", v.heapWhy);
    } else {
        ImGui::TextColored(kMvHead, de ? "Spiel-Heap %.0f MB: belegt %.1f MB in %lu Bl\303\266cken, frei %.1f MB in %lu L\303\274cken%s"
                           : "Game heap %.0f MB: in use %.1f MB in %lu blocks, free %.1f MB in %lu gaps%s", v.reserveMb,
                           v.usedMb, v.blocks, v.freeMb, v.freeBlocks, v.walkOk ? "" : (de ? " (Lauf gestoppt)" : " (walk stopped)"));
        ImGui::TextColored(MvLight(v.possible), de ? "gr\303\266\303\237ter m\303\266glicher Block %.2f MB (L\303\274cke %.2f, oben "
                           "frei %.2f) - DLC-2-Hallen brauchen bis %.2f MB" : "largest possible block %.2f MB (gap %.2f, top "
                           "%.2f) - the DLC 2 halls need up to %.2f MB", v.possible, v.largestFree, v.room, MvRedMb());
    }
    if (v.boOn || v.outsideN)
        ImGui::TextColored(kMvWhite, de ? "au\303\237erhalb des Heaps (BigOutside %s): %ld Bl\303\266cke, %.2f MB" :
                           "outside the heap (BigOutside %s): %ld blocks, %.2f MB", v.boOn ? (de ? "an" : "on") :
                           (de ? "aus" : "off"), v.outsideN, v.outsideMb);
    if (v.bigN) ImGui::TextColored(kMvGrey, de ? "letzte gro\303\237e Anforderungen:" : "last big requests:");
    for (int i = 0; i < v.bigN; ++i) MvDrawBig(v.big[i], de);
    MvDrawProc(v.proc, de);
}
void MvDrawGroup(const MvGroup &g, bool de) {
    char size[80] = "";
    if (g.terrMb > 0.0) Out(size, sizeof(size), de ? "  Gel\303\244nde %.2f MB" : "  terrain %.2f MB", g.terrMb);
    if (g.fileMb >= 0.0) {
        const size_t len = strlen(size);
        Out(size + len, sizeof(size) - len, de ? "  Datei %.2f MB" : "  file %.2f MB", g.fileMb);
    }
    ImGui::TextColored(g.terrMb >= MvRedMb() ? kMvYellow : kMvWhite, "  %s  [%s]%s", g.name, g.unit[0] ? g.unit : "?", size);
}
void MvDrawLoad(const MvSnap &v, bool de) {
    if (!v.loadKnown) { ImGui::TextColored(kMvGrey, de ? "Laden: Modul Loading aus" : "Loading: module Loading off"); return; }
    if (v.loadOn) { ImGui::TextColored(kMvYellow, de ? "Laden: l\303\244uft (#%ld)" : "Loading: running (#%ld)", v.loads); return; }
    if (!v.loads) { ImGui::TextColored(kMvGrey, de ? "Laden: noch keins" : "Loading: none yet"); return; }
    ImGui::TextColored(kMvGrey, de ? "Laden: zuletzt #%ld %s, vor %.0f s" : "Loading: last #%ld %s, %.0f s ago", v.loads,
                       v.loadKind, (GetTickCount() - v.loadEnd) / 1000.0);
}
void MvDrawGraphics(const MvSnap &v, bool de) {
    if (!v.cell) ImGui::TextColored(kMvHead, de ? "Laras Zelle: keine" : "Lara's cell: none");
    else if (v.cellVt != kMvCellVt) ImGui::TextColored(kMvHead, de ? "Laras Zelle: 0x%08lx (Klasse 0x%08lx)" :
                                                       "Lara's cell: 0x%08lx (class 0x%08lx)", v.cell, v.cellVt);
    else ImGui::TextColored(kMvHead, de ? "Laras Zelle: %s  [%s]%s%s" : "Lara's cell: %s  [%s]%s%s",
                            v.cellName[0] ? v.cellName : "?", v.cellUnit[0] ? v.cellUnit : "?", v.cellGroup[0] ? "  -> " : "",
                            v.cellGroup);
    if (!v.groupsOk) {
        ImGui::TextColored(kMvGrey, de ? "Stream-Groups: %s" : "Stream groups: %s", v.groupWhy);
    } else {
        ImGui::TextColored(kMvHead, de ? "Stream-Groups geladen: %d" : "Stream groups loaded: %d", v.groupAll);
        for (int i = 0; i < v.groupN && i < kMvGroupLines; ++i) MvDrawGroup(v.groups[i], de);
        if (v.groupAll > kMvGroupLines) ImGui::TextColored(kMvGrey, de ? "  ... %d weitere (mem.viewlog)" :
                                                            "  ... %d more (mem.viewlog)", v.groupAll - kMvGroupLines);
    }
    if (g_mvTexMb >= 0.0)
        ImGui::TextColored(kMvWhite, de ? "Texturspeicher frei (D3D9-Sch\303\244tzung): %.0f MB (kleinster %.0f MB)" :
                           "Texture memory free (D3D9 estimate): %.0f MB (lowest %.0f MB)", g_mvTexMb, g_mvTexMin);
    MvDrawLoad(v, de);
}
void MvDrawHistory(const MvHist *h, LONG count, bool de) {
    ImGui::TextColored(kMvHead, de ? "Verlauf Bereichswechsel (gr\303\266\303\237ter m\303\266glicher Block davor -> danach):" :
                       "Unit changes (largest possible block before -> after):");
    if (!count) { ImGui::TextColored(kMvGrey, de ? "  noch keiner" : "  none yet"); return; }
    for (LONG k = 0; k < kMvHistMax && k < count; ++k) {
        const MvHist &e = h[(count - 1 - k) % kMvHistMax];
        char after[24] = "...";
        if (e.done) Out(after, sizeof(after), "%.2f MB", e.after);
        ImGui::TextColored(e.done ? MvLight(e.after) : kMvGrey, "  %s %s -> %s: %.2f MB -> %s", e.at, e.from, e.to, e.before,
                           after);
    }
}
// render thread, every RefreshMs: the device's estimate (read only)
void MvTexTick(void *device) {
    const DWORD now = GetTickCount();
    if (!device || (g_mvTexAt && now - g_mvTexAt < static_cast<DWORD>(g_mvRefresh))) return;
    g_mvTexAt = now | 1;
    const double mb = static_cast<IDirect3DDevice9 *>(device)->GetAvailableTextureMem() / 1048576.0;
    g_mvTexMb = mb;
    if (g_mvTexMin < 0.0 || mb < g_mvTexMin) g_mvTexMin = mb;
}
bool MvWant() { return g_mvOn != 0; }
void MvDraw(void *device) {
    LARGE_INTEGER t0;
    QueryPerformanceCounter(&t0);
    MvTexTick(device);
    static MvSnap v;
    static MvHist hist[kMvHistMax];
    AcquireSRWLockShared(&g_mvLock);
    v = g_mvSnap;
    memcpy(hist, g_mvHist, sizeof(hist));
    const LONG histN = g_mvHistN;
    ReleaseSRWLockShared(&g_mvLock);
    const bool de = g_qbLang == 0;
    const LONG pos = g_mvPos, parts = g_mvParts;
    ImGuiViewport *vp = ImGui::GetMainViewport();
    const bool right = pos == 2 || pos == 3, bottom = pos == 0 || pos == 3;
    ImGui::SetNextWindowPos(ImVec2(right ? vp->WorkPos.x + vp->WorkSize.x - 10.0f : vp->WorkPos.x + 10.0f,
                                   bottom ? vp->WorkPos.y + vp->WorkSize.y - 10.0f : vp->WorkPos.y + 10.0f),
                            ImGuiCond_Always, ImVec2(right ? 1.0f : 0.0f, bottom ? 1.0f : 0.0f));
    ImGui::SetNextWindowBgAlpha(0.45f);
    ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(vp->WorkSize.x * 0.6f, vp->WorkSize.y * 0.95f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("##TruMemView", nullptr, flags)) {
        const DWORD age = v.tick ? (GetTickCount() - v.tick) / 1000 : 0;
        if (!v.tick) ImGui::TextColored(kMvGrey, de ? "Speicher / Grafik - noch keine Daten (Spiel-Faden)" :
                                        "Memory / graphics - no data yet (game thread)");
        else if (age >= 2) ImGui::TextColored(kMvYellow, de ? "Stand vor %lu s (Spiel-Faden steht, z. B. Ladebild)" :
                                              "%lu s old (game thread stands, e.g. loading screen)", age);
        if (v.tick && (parts & 1)) MvDrawUnits(v, de);
        if (v.tick && (parts & 2)) MvDrawMemory(v, de);
        if (v.tick && (parts & 4)) MvDrawGraphics(v, de);
        if (parts & 8) MvDrawHistory(hist, histN, de);
        ImGui::TextColored(kMvGrey, de ? "Aktualisierung %.2f ms (max %.2f) alle %ld ms, Zeichnen %.2f ms" :
                           "update %.2f ms (max %.2f) every %ld ms, drawing %.2f ms", g_mvBuildLast, g_mvBuildMax,
                           static_cast<LONG>(g_mvRefresh), g_mvDrawLast);
    }
    ImGui::End();
    const double ms = MvMsSince(t0);
    g_mvDrawLast = ms;
    if (ms > g_mvDrawMax) g_mvDrawMax = ms;
    InterlockedIncrement(&g_mvDraws);
}

// ---- the same as [Mem] view lines (mem.viewlog) ----
void MvLogUnits(const MvSnap &v) {
    char line[1600] = "";
    for (int i = 0; i < v.unitN; ++i) {
        const MvUnit &u = v.units[i];
        char tags[96], one[200];
        MvUnitTags(u, false, tags, sizeof(tags));
        Out(one, sizeof(one), "%s %s%s%s%s%s", u.name, MvStateName(u.state, false), tags[0] ? " (" : "", tags,
            tags[0] ? ")" : "", u.state == 2 && !u.overlay && !(u.flags & 1) && !u.seenLevel && v.inLevel ?
            (u.seenSession ? " not entered in this level" : " never entered") : "");
        MvTagAdd(line, sizeof(line), one);
    }
    Log(1, "[Mem] view units (%d, %d free; units %s): %s", v.unitN, v.freeN, g_mvUnitsWhy, line[0] ? line : "-");
    line[0] = 0;
    for (int i = 0; i < v.missN; ++i) MvTagAdd(line, sizeof(line), v.miss[i]);
    if (v.missN) Log(1, "[Mem] view portal targets of the main unit not loaded: %s", line);
}
void MvLogGroups(const MvSnap &v) {
    char line[2400] = "";
    for (int i = 0; i < v.groupN; ++i) {
        const MvGroup &g = v.groups[i];
        char one[160];
        Out(one, sizeof(one), "%s [%s] terrain %.2f MB file %.2f MB%s", g.name, g.unit[0] ? g.unit : "?", g.terrMb,
            g.fileMb, g.keep ? "" : " (not kept)");
        MvTagAdd(line, sizeof(line), one);
    }
    Log(1, "[Mem] view cell 0x%08lx (class 0x%08lx) %s [%s] group %s; stream groups %d (%s): %s", v.cell, v.cellVt,
        v.cellName[0] ? v.cellName : "-", v.cellUnit[0] ? v.cellUnit : "-", v.cellGroup[0] ? v.cellGroup : "-", v.groupAll,
        v.groupsOk ? "ok" : v.groupWhy, line[0] ? line : "-");
}
void MvLogAll(const MvSnap &v, const MvHist *h, LONG histN) {
    MvLogUnits(v);
    if (v.heapOk)
        Log(1, "[Mem] view heap %.0f MB: in use %.1f MB in %lu blocks, free %.1f MB in %lu gaps, largest gap %.2f MB, top "
            "%.2f MB, largest possible %.2f MB (walk %s, %.2f ms); outside %ld blocks %.2f MB (BigOutside %s)", v.reserveMb,
            v.usedMb, v.blocks, v.freeMb, v.freeBlocks, v.largestFree, v.room, v.possible, v.walkOk ? "ok" : "stopped",
            v.walkMs, v.outsideN, v.outsideMb, v.boOn ? "on" : "off");
    else Log(1, "[Mem] view heap: %s", v.heapWhy);
    Log(1, "[Mem] view process: address space free %.0f MB, largest range %.0f MB, working set %.0f MB, private %.0f MB, "
        "system free %.0f MB (%s); texture memory free %.0f MB (D3D9 estimate, lowest %.0f MB)", v.proc.vaFree,
        v.proc.vaLargest, v.proc.ws, v.proc.priv, v.proc.physFree, v.proc.ok ? "read" : "not read yet", g_mvTexMb, g_mvTexMin);
    MvLogGroups(v);
    for (LONG k = 0; k < kMvHistMax && k < histN; ++k) {
        const MvHist &e = h[(histN - 1 - k) % kMvHistMax];
        Log(1, "[Mem] view unit change %s %s -> %s: largest possible %.2f MB before -> %.2f MB after%s", e.at, e.from, e.to,
            e.before, e.after, e.done ? "" : " (pending)");
    }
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
// 0.23.46 (MEMO1): sub-module View
const char *const kMvPosNames[] = {"bottom left", "top left", "top right", "bottom right"};
void ValMvView(char *o, size_t n) { Out(o, n, "%d", g_mvOn ? 1 : 0); }
bool RunMvView(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_mvOn != 0);
    if (on && !g_mvOn) {                      // fresh numbers for every switch-on
        g_mvAt = 0;
        g_mvBuildMax = g_mvDrawMax = 0.0;
    }
    InterlockedExchange(&g_mvOn, on ? 1 : 0);
    IniKeepInt("Mem", "View", on ? 1 : 0);
    Out(o, n, "mem.view %d: %s", on ? 1 : 0, on ? "the window Memory / graphics (read only)" : "window off");
    return true;
}
void ValMvPos(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_mvPos)); }
bool RunMvPos(const char *arg, char *o, size_t n) {
    const LONG v = arg && *arg ? strtol(arg, nullptr, 10) : (g_mvPos + 1) % 4;
    if (v < 0 || v > 3) { Out(o, n, "err mem.viewpos: 0 bottom left, 1 top left, 2 top right, 3 bottom right"); return false; }
    InterlockedExchange(&g_mvPos, v);
    IniKeepInt("Mem", "ViewPosition", v);
    Out(o, n, "mem.viewpos %ld: %s", v, kMvPosNames[v]);
    return true;
}
void ValMvParts(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_mvParts)); }
// no argument: all -> units -> memory -> graphics -> history -> all (any other mix -> all)
LONG MvNextParts(LONG now) {
    if (now == 15) return 1;
    return now == 1 || now == 2 || now == 4 ? now * 2 : 15;
}
bool RunMvParts(const char *arg, char *o, size_t n) {
    const LONG v = arg && *arg ? strtol(arg, nullptr, 10) : MvNextParts(g_mvParts);
    if (v < 1 || v > 15) { Out(o, n, "err mem.viewparts: 1 .. 15 (1 units, 2 memory, 4 graphics, 8 history)"); return false; }
    InterlockedExchange(&g_mvParts, v);
    IniKeepInt("Mem", "ViewParts", v);
    Out(o, n, "mem.viewparts %ld:%s%s%s%s", v, v & 1 ? " units" : "", v & 2 ? " memory" : "", v & 4 ? " graphics" : "",
        v & 8 ? " history" : "");
    return true;
}
void ValMvState(char *o, size_t n) {
    const LONG builds = g_mvBuilds;
    Out(o, n, "window %s (%s, parts %ld, every %ld ms); update %.2f ms (mean %.2f, max %.2f, %ld updates), drawing %.2f ms "
        "(max %.2f); checks units %s, stream groups / cell %s; texture memory free %.0f MB (lowest %.0f)",
        g_mvOn ? "on" : "off", kMvPosNames[g_mvPos & 3], static_cast<LONG>(g_mvParts), static_cast<LONG>(g_mvRefresh),
        g_mvBuildLast, builds ? g_mvBuildSum / builds : 0.0, g_mvBuildMax, builds, g_mvDrawLast, g_mvDrawMax, g_mvUnitsWhy,
        g_mvGroupsWhy, g_mvTexMb, g_mvTexMin);
}
bool RunMvLog(const char *arg, char *o, size_t n) {
    (void)arg;
    static MvSnap v;
    static MvHist hist[kMvHistMax];
    AcquireSRWLockShared(&g_mvLock);
    v = g_mvSnap;
    memcpy(hist, g_mvHist, sizeof(hist));
    const LONG histN = g_mvHistN;
    ReleaseSRWLockShared(&g_mvLock);
    if (!v.tick) { Out(o, n, "mem.viewlog: no snapshot yet (mem.view 1 first)"); return false; }
    MvLogAll(v, hist, histN);
    char state[400];
    ValMvState(state, sizeof(state));
    Out(o, n, "mem.viewlog: [Mem] view lines written (snapshot %.1f s old); %s", (GetTickCount() - v.tick) / 1000.0, state);
    return true;
}

// ---- module hooks ----
// 0.23.46 (MEMO1): sub-module View - checks, the address-space range, the working-set call, the window hooks
void MvStart() {
    QueryPerformanceFrequency(&g_mvFreq);
    MvChecks();
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    g_mvVaMin = reinterpret_cast<DWORD>(si.lpMinimumApplicationAddress);
    g_mvVaMax = reinterpret_cast<DWORD>(si.lpMaximumApplicationAddress);
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    g_mvPmi = k32 ? reinterpret_cast<MvPmiFn>(GetProcAddress(k32, "K32GetProcessMemoryInfo")) : nullptr;
    char path[MAX_PATH];
    const DWORD len = GetModuleFileNameA(nullptr, path, MAX_PATH);
    char *slash = len && len < MAX_PATH ? strrchr(path, '\\') : nullptr;
    if (slash) {
        slash[1] = 0;
        strncpy_s(g_mvExeDir, sizeof(g_mvExeDir), path, _TRUNCATE);
    }
    g_memViewWant = MvWant;
    g_memViewDraw = MvDraw;
    Log(1, "0.23.46 module Mem: View %s (mem.view, [Mem] ViewPosition %ld, ViewRefreshMs %ld, ViewParts %ld); address "
        "space 0x%08lx .. 0x%08lx, working set %s", g_mvOn ? "on" : "off", static_cast<LONG>(g_mvPos),
        static_cast<LONG>(g_mvRefresh), static_cast<LONG>(g_mvParts), g_mvVaMin, g_mvVaMax,
        g_mvPmi ? "K32GetProcessMemoryInfo" : "not available");
}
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
    InterlockedExchange(&g_mvOn, OptInt(ini, "Mem", "View") ? 1 : 0);   // 0.23.46 (MEMO1): sub-module View
    v = OptInt(ini, "Mem", "ViewPosition");
    InterlockedExchange(&g_mvPos, v < 0 || v > 3 ? 2 : v);
    v = OptInt(ini, "Mem", "ViewRefreshMs");
    InterlockedExchange(&g_mvRefresh, v < 100 || v > 5000 ? 500 : v);
    v = OptInt(ini, "Mem", "ViewParts");
    InterlockedExchange(&g_mvParts, v < 1 || v > 15 ? 15 : v);
    if (!g_baOk) return;                     // settings.reset after the start (before MmStart: g_baOk still false)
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
    MvStart();                                // 0.23.46 (MEMO1): sub-module View
    g_memHeapBrief = MmBrief;                 // 0.23.59 (PERF1): module Perf's heap numbers (header only)
    char outside[160];
    BoText(outside, sizeof(outside));
    Log(1, "0.23.38 module Mem: mem.heap %s; [Mem] Log %ld, DelayMs %ld, WarnMB %ld; 0.23.40 BigAlloc %s, hook %s, "
        "BigAllocMB %ld, .text 0x%08lx .. 0x%08lx; 0.23.42 %s", g_mmOk ? "ready" : "off (byte checks)",
        static_cast<LONG>(g_mmLog), g_mmDelay, g_mmWarnMb, g_baOk ? "ready" : "off (byte checks)", g_baIn ? "in" : "out",
        g_baMb, g_baTextLo, g_baTextHi, outside);
}
void MmShutdown() {
    g_memViewWant = nullptr;                  // 0.23.46 (MEMO1): no window after the unload
    g_memViewDraw = nullptr;
    g_memHeapBrief = nullptr;                 // 0.23.59 (PERF1)
    if (g_baIn) BaSlot(false);
    InterlockedExchange(&g_boOn, 0);
    if (!g_boFreeIn) return;
    if (!g_boLive) { BoFreeSlot(false); return; }
    Log(1, "[Mem] unload: %ld blocks still outside - the free slot 0x851a44 stays ours (the game's free would read them "
        "as heap chunks)", static_cast<LONG>(g_boLive));
}
// game thread: the unit name twice a second; a change arms one line g_mmDelay later
void MmTick() {
    const DWORD now = GetTickCount();
    MvTick(now);                              // 0.23.46 (MEMO1): sub-module View, also without the heap checks
    if (!g_mmOk) return;
    MvHistTick(now);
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
    MvHistAdd(g_mmUnit, unit, now);           // 0.23.46 (MEMO1): the window's history (largest possible block)
    strncpy_s(g_mmUnit, sizeof(g_mmUnit), unit, _TRUNCATE);
    g_mmPendAt = (now + static_cast<DWORD>(g_mmDelay)) | 1;
}
bool MmItemWhy(const char *id, char *why, size_t n) {
    if (!strncmp(id, "mem.view", 8)) return false;   // 0.23.46 (MEMO1): each part of the window names its own state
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
    Out(o, n, "Heap %s (log %s, delay %ld ms, warn < %ld MB); BigAlloc %s (hook %s, >= %ld MB, %ld big of %ld calls); %s; "
        "View %s (units %s, stream groups %s)", g_mmOk ? "ok" : g_mmWhy, g_mmLog ? "on" : "off", g_mmDelay, g_mmWarnMb,
        g_baOk ? "ok" : g_baWhy, g_baIn ? "in" : "out", g_baMb, static_cast<LONG>(g_baBig), static_cast<LONG>(g_baCalls),
        outside, g_mvOn ? "on" : "off", g_mvUnitsWhy, g_mvGroupsWhy);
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
    {"Mem", "View", "0", "0.23.46 (MEMO1, mem.view): 1 = the window Memory / graphics (read only): stream units (loaded / "
                         "loading, main, Lara here, neighbours, not entered yet),\ngame heap and the largest possible block "
                         "(traffic light against the DLC 2 halls), outside blocks, big requests, process memory, Lara's "
                         "cell,\nthe loaded stream groups, texture memory (D3D9 estimate), the load state, the last unit "
                         "changes; 0 = off"},
    {"Mem", "ViewPosition", "2", "0.23.46 (MEMO1, mem.viewpos): corner of the window - 0 bottom left, 1 top left, 2 top "
                                 "right, 3 bottom right"},
    {"Mem", "ViewRefreshMs", "500", "0.23.46 (MEMO1): ms between two snapshots of the window (100 .. 5000; one heap walk "
                                    "each, about 0.6 - 0.8 ms)"},
    {"Mem", "ViewParts", "15", "0.23.46 (MEMO1, mem.viewparts): parts of the window, added up - 1 units, 2 memory, 4 "
                               "graphics, 8 history (15 = all)"},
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
    {"mem.view", "bool", "0.23.46: the window Memory / graphics - units, heap, largest possible block, stream groups, "
                         "texture memory, unit changes (read only; [Mem] View)", false, ValMvView, RunMvView},
    {"mem.viewpos", "action", "0.23.46 [Mem] ViewPosition <0 .. 3>: corner of the window - 0 bottom left, 1 top left, 2 top "
                              "right, 3 bottom right (no argument: the next one)", false, ValMvPos, RunMvPos},
    {"mem.viewparts", "action", "0.23.46 [Mem] ViewParts <1 .. 15>: 1 units, 2 memory, 4 graphics, 8 history, added up (no "
                                "argument: all, units, memory, graphics, history in turn)", false, ValMvParts, RunMvParts},
    {"mem.viewlog", "action", "0.23.46: the window's last snapshot as [Mem] view lines (every unit, the heap, the process, "
                              "every stream group, the unit changes)", false, nullptr, RunMvLog, kTmReading},
    {"mem.viewstate", "info", "0.23.46: the window - on / off, corner, parts, update and drawing ms (mean / max), byte "
                              "checks, texture memory", false, ValMvState, nullptr, kTmReading},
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
    {"Fenster Speicher / Grafik", "Window memory / graphics", "-", "mem_view", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Fenster zeigen", "Show the window", "mem.view", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Fenster-Ecke (n\303\244chste)", "Window corner (next)", "mem.viewpos", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Fenster-Teile (n\303\244chste)", "Window parts (next)", "mem.viewparts", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Fenster ins Log", "Window to the log", "mem.viewlog", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Fenster-Stand", "Window state", "mem.viewstate", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kMemHelp[] = {   TRUMENU_MODULE_TABLE(Mem, HELP)
    // (help rows hold at most 60 characters per language)
    {"mem.heap", "", "Spiel-Heap: frei, gr\303\266\303\237ter Block, Bl\303\266cke|Game heap: free, largest block, blocks"},
    {"mem.log", "", "Heap-Zeile bei jedem Bereichswechsel|Heap line on every unit change"},
    {"mem.bigallocs", "", "Letzte 16 Anforderungen ab BigAllocMB (Log)|Last 16 requests >= BigAllocMB (log)"},
    {"mem.bigalloclog", "", "Logzeile je Anforderung ab BigAllocMB|Log line per request >= BigAllocMB"},
    {"mem.bigoutside", "", "Gro\303\237es Gel\303\244nde au\303\237erhalb des Heaps|Big terrain outside the game heap"},
    {"mem.view", "", "Bereiche, Heap, Stream-Groups, Texturen live|Units, heap, stream groups, textures live"},
    {"mem.viewpos", "", "Ecke: 0 unten li, 1 oben li, 2 oben re, 3 unten re|Corner: 0 bottom l, 1 top l, 2 top r, 3 bottom r"},
    {"mem.viewparts", "", "1 Bereiche, 2 Speicher, 4 Grafik, 8 Verlauf|1 units, 2 memory, 4 graphics, 8 history"},
    {"mem.viewlog", "", "Alles aus dem Fenster ins Log ([Mem] view)|All of the window into the log ([Mem] view)"},
};
const TmSub kMemSubs[] = {
    {"Heap", "Spiel-Heap messen (mem.heap, mem.log)", "Measure the game heap (mem.heap, mem.log)"},
    {"BigAlloc", "Gro\303\237e Anforderungen loggen (mem.bigallocs, mem.bigalloclog)",
     "Log big requests (mem.bigallocs, mem.bigalloclog)"},
    {"BigOutside", "Gro\303\237es Gel\303\244nde au\303\237erhalb des Heaps (mem.bigoutside)",
     "Big terrain outside the game heap (mem.bigoutside)"},
    {"View", "Fenster Speicher / Grafik (mem.view*)", "Window memory / graphics (mem.view*)"},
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
