// TruMenu module "Perf" - live performance numbers while the game runs (PERF1, TruMenu 0.23.59); interface:
// TruMenu_Module.h, README "Modules" and "0.23.59". Read-only except one write: perf.purge <name> apply sets the kill
// flag 0x20 in instance +0x14 of the matching instances (the game's own sweep removes them).
// Sub-modules:
//   Meter - perf.snap (one line), perf.watch <s> and [Perf] Broadcast (a [Perf] line once a second; TruLink's broadcast
//           passes every TruMenu.log line on), perf.overlay / [Perf] Overlay (one overlay row), perf.draws / [Perf]
//           Draws (count device draws while the meter is in use).
//   Purge - perf.purge [list] (instances by object name, flagged / hidden, chunkdolls, bodies), perf.purge <name> (dry
//           run), perf.purge <name> apply (kill flag 0x20), perf.purge enemies (= ai.remove all, the despawn path).
// Fields and their sources (static, tru.exe of the port and the upstream chain stage 42; workspace
// docs\Befund-PERF1-1112.md):
//   * frame: the core's counters (TmPerfRead) - Present-to-Present gap, the time inside the game's Present call (d3d9,
//     driver, a vsync wait), TruMenu's own Render (+ shot hooks) and PadHook work (the real XInputGetState taken out);
//     "rest" = frame - those = the game's own CPU work for update and draw submit when PadHook and Present run on the
//     same thread (perf.snap names both thread ids).
//   * draws: the render mode's pass-through in the device slots 82 / 81 (DrawIndexedPrimitive / DrawPrimitive) counts
//     calls and primitives, in a loaded level only; *UP draws (slots 83 / 84) are not counted.
//   * texture memory: IDirect3DDevice9::GetAvailableTextureMem of the presented device (render thread, once a second).
//   * instances: live count [0xd98d50] (+1 in the allocator 0x5b2ef0 at 0x5b2f34, -1 in the free path at 0x5bc6f1),
//     the game's spawn budget 0x3fc (0x696fe9), the pool of 1024 slots of 0x2f0 bytes (0xcdcd50 .. 0xd98d50 = 0xbc000;
//     0.23.79: was "1023" - the crash dump of 13.12. 00:58 had all 1024 stamped; init loop 0x5b2e4c .. 0x5b2e7f),
//     allocations so far [0xd98d58] (also the next handle stamp +0x44, 0x5b2f2b).
//   * physics bodies / chunkdolls: the core's PhRead ([[0xa037f4]+0x20a8] / [0xa037f4]+0, [0xecfc70]).
//   * stream requests: the MultiFS list +0x580 (0x473631) behind the resolver [0x9ce278] (vtable 0x84cd74, inner fs
//     +8, 0x472aa7 / 0x55317a / 0x553183): requests not done / cancelled at the last fs Update.
//   * heap: module Mem's header read (in use = heap +0x20, room at the top) - no walk.
//   * camera / Lara: TmCamText, TmLaraPos, the unit: CurrentUnit.
//   * 0.23.60 (PERF2) pad parts: the core's PadHook marks (TmPadParts) - ms per frame of every tick / module gameTick /
//     the queued items, top 5 in the line, all over 0.05 ms every 10th watched second; access violations of the process
//     and of each part from a vectored handler that only counts (TmFaultCount, on while the module runs).
//   * 0.23.61 (PERF3) sound: the core's sound tick counters this second (TmSndPerfText) after the pad parts and in the
//     all-parts line; SnTick's own parts are pad parts "SnTick: W6VoiceTick" etc.
//   Not built (no proven source): particles / effects, sound voices (only while the sound list is on), other plugins'
//   hook time, TruMenu's other hooks (Mem / Loading slots, 0x78bb0a ...).
// Purge: the sweep INSTANCE_CleanUpInstanceList 0x5bcbb0 (called twice per game frame from the level update 0x5d4520 at
// 0x5d4618 / 0x5d46a4 and from GAMELOOP_Process 0x5dfdc8 / 0x5dfecc) removes every listed instance with +0x14 & 0x20
// through ReallyRemoveInstance 0x5bc4e0, unless +0x14 & 0x400 (then it clears 0x20). The game sets the flag itself on
// unit unload (0x5c1c70), weight-break (0x6d5e88) and at the end of the enemy despawn (ai.remove). Never Lara, never a
// child of Lara (+0x54 = parent, 0x5bd37b), nothing already flagged (0x20 / 0x20000 / 0x400), at most 64 per call.
#include "TruMenu_Module.h"
#include <d3d9.h>
#include <ctype.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

extern "C" IMAGE_DOS_HEADER __ImageBase;       // 0.23.60 (PERF2): fault code addresses as TruMenu+rva

namespace trumenu {
namespace {

struct PfCheck { DWORD at; const char *hex; };
const PfCheck kPfPoolChecks[] = {
    {0x005b2f20, "8b15588dd900 b901000000 895044 010d588dd900 010d508dd900"},   // allocator: stamp, allocs + 1, live + 1
    {0x005bc6ec, "a15c8dd900 832d508dd90001"},                                    // free path: live - 1
    {0x00696fe9, "b8fc030000 2b05508dd900"},                                       // spawn budget 0x3fc - live
    {0x005b2e4c, "b8f0020000"},                                                    // pool init: slot 0x2f0 ..
    {0x005b2e7a, "3d10bd0b00"},                                                    // .. up to 0xbbd10 (+ one slot = 0xbc000: 1024)
    {0x005b2ec0, "890d508dd900 890d548dd900"},                                     // live = 0, list head = 0
};
const PfCheck kPfStreamChecks[] = {
    {0x00472aa7, "8b0d78e29c00 51 8bc8 e8ab060e00 a378e29c00"},                   // [0x9ce278] = the resolver
    {0x0055317a, "c70674cd8400"},                                                  // resolver vtable 0x84cd74
    {0x00553183, "894608"},                                                        // .. inner fs at +8
    {0x00473631, "8db780050000"},                                                  // MultiFS list +0x580 (count)
};
const PfCheck kPfPurgeChecks[] = {
    {0x005bcbb0, "8b0d548dd900 56 33f6 85c9 746d"},                               // INSTANCE_CleanUpInstanceList
    {0x005bcbd9, "8b4114 a900040000 740c a820 7411 83e0df 894114 eb09 a820 7405 be01000000"},   // 0x400 cancels 0x20
    {0x005bcc10, "f6401420 8b7008 740b 6a00 50 e8bff8ffff"},                       // .. ReallyRemoveInstance 0x5bc4e0
    {0x005d4618, "e89385feff"},                                                    // level update 0x5d4520 calls it
    {0x005d46a4, "e80785feff"},
    {0x005bd37b, "8996e4000000 897e54"},                                           // BirthObject: +0x54 = parent
};
const DWORD kPfLive = 0x00d98d50, kPfFirst = 0x00d98d54, kPfAllocs = 0x00d98d58;
const LONG kPfBudget = 0x3fc, kPfSlots = 1024;   // 0.23.79 (MRB2, CRS1 dump): 1024 slots in use at the crash (was 1023)
const DWORD kPfFs = 0x009ce278, kPfResolverVt = 0x0084cd74, kPfMultiVt = 0x008440ec, kPfQueue = 0x580;
const DWORD kPfKill = 0x20, kPfSkip = 0x20 | 0x20000 | 0x400;
const int kPfWalkMax = 1100, kPfMarkMax = 64, kPfKinds = 256;

bool g_pfPoolOk = false, g_pfStreamOk = false, g_pfPurgeOk = false;
char g_pfPoolWhy[96] = "not checked", g_pfStreamWhy[96] = "not checked", g_pfPurgeWhy[96] = "not checked";
volatile LONG g_pfBroadcast = 0, g_pfOverlay = 0, g_pfPos = 4, g_pfDrawsOn = 1;   // [Perf] Broadcast / Overlay / ...
volatile LONG g_pfWatchEnd = 0;               // perf.watch: GetTickCount when it ends (0 = off)
volatile LONG g_pfSnapAt = 0;                 // the last perf.snap (keeps the draw count on for 5 s)
volatile LONG g_pfGameFrames = 0;             // game thread: module ticks (once per game frame)
volatile DWORD g_pfGameThread = 0;
volatile LONG g_pfLines = 0;                  // [Perf] lines written this session

struct PfWin {
    DWORD tick;
    double secs, fps, frameMs, maxMs, presentMs, renderMs, padMs, restMs, texMb;
    LONG frames, gameFrames, draws, prims;
    bool drawsOk, liveOk, physOk, queueOk, heapOk, laraOk, sameThread;
    LONG live, allocs, used, cap, chunk, queue;
    double heapUsed, heapRoom, heapRes;
    float lara[3];
    char drawWhy[120], unit[48], cam[160];
    // 0.23.60 (PERF2): PadHook's parts - the top 5 by time per frame, access violations in the window
    char parts[400], topPart[48];
    double topMs;
    LONG faultsAll, faultsPad;
    char snd[480];                            // 0.23.61 (PERF3): the sound tick's counters this second (TmSndPerfText)
};
SRWLOCK g_pfLock = SRWLOCK_INIT;
PfWin g_pfLast = {};                          // guarded by g_pfLock (render thread writes, items read)
TmPerfCounters g_pfPrev = {};                 // render thread only
DWORD g_pfWinTick = 0;
LONG g_pfPrevGame = 0;
double g_pfTexMb = -1.0;

// purge result check (game thread)
struct PfMark { DWORD inst, stamp; };
PfMark g_pfMarks[kPfMarkMax];
int g_pfMarkN = 0;
DWORD g_pfMarkAt = 0;
char g_pfMarkWhat[48] = "";
char g_pfPurgeLast[400] = "no purge yet";

bool PfRowsOk(const PfCheck *rows, int n, char *why, size_t wn) {
    int bad = 0;
    DWORD first = 0;
    for (int i = 0; i < n; ++i) {
        if (HexBytesAt(rows[i].at, rows[i].hex)) continue;
        if (!bad) first = rows[i].at;
        ++bad;
    }
    if (bad) Out(why, wn, "%d of %d rows differ, first 0x%08lx", bad, n, first);
    else Out(why, wn, "ok");
    return bad == 0;
}
void PfChecks() {
    g_pfPoolOk = PfRowsOk(kPfPoolChecks, static_cast<int>(_countof(kPfPoolChecks)), g_pfPoolWhy, sizeof(g_pfPoolWhy));
    g_pfStreamOk = PfRowsOk(kPfStreamChecks, static_cast<int>(_countof(kPfStreamChecks)), g_pfStreamWhy,
                            sizeof(g_pfStreamWhy));
    g_pfPurgeOk = g_pfPoolOk &&
                  PfRowsOk(kPfPurgeChecks, static_cast<int>(_countof(kPfPurgeChecks)), g_pfPurgeWhy, sizeof(g_pfPurgeWhy));
    if (!g_pfPoolOk) Out(g_pfPurgeWhy, sizeof(g_pfPurgeWhy), "instance pool rows: %s", g_pfPoolWhy);
}

// ---- sub-module Meter ----
bool PfActive(DWORD now) {
    const LONG end = g_pfWatchEnd, snap = g_pfSnapAt;
    if (end && static_cast<LONG>(static_cast<DWORD>(end) - now) > 0) return true;
    if (snap && now - static_cast<DWORD>(snap) < 5000) return true;
    return g_pfBroadcast || g_pfOverlay;
}
bool PfWatching(DWORD now) {
    const LONG end = g_pfWatchEnd;
    return g_pfBroadcast || (end && static_cast<LONG>(static_cast<DWORD>(end) - now) > 0);
}
double PfMs(LONG64 ticks, LONG64 freq) { return static_cast<double>(ticks) * 1000.0 / static_cast<double>(freq); }
LONG PfDelta(LONG now, LONG before) { return static_cast<LONG>(static_cast<DWORD>(now) - static_cast<DWORD>(before)); }

void PfFrame(PfWin *w, const TmPerfCounters &c, DWORD now) {
    const TmPerfCounters &p = g_pfPrev;
    w->secs = (now - g_pfWinTick) / 1000.0;
    w->frames = PfDelta(c.presents, p.presents);
    const LONG game = g_pfGameFrames;
    w->gameFrames = PfDelta(game, g_pfPrevGame);
    g_pfPrevGame = game;
    w->maxMs = PfMs(c.maxGap, c.freq);
    if (w->frames <= 0) return;
    const double f = static_cast<double>(w->frames);
    w->fps = f / (w->secs > 0.0 ? w->secs : 1.0);
    w->frameMs = w->secs * 1000.0 / f;
    w->presentMs = PfMs(c.qpcPresent - p.qpcPresent, c.freq) / f;
    w->renderMs = PfMs(c.qpcRender - p.qpcRender, c.freq) / f;
    w->padMs = PfMs(c.qpcPad - p.qpcPad, c.freq) / f;
    w->restMs = w->frameMs - w->presentMs - w->renderMs - w->padMs;
    if (w->restMs < 0.0) w->restMs = 0.0;
    w->draws = PfDelta(c.draws, p.draws) / w->frames;
    w->prims = PfDelta(c.prims, p.prims) / w->frames;
}
bool PfQueue(LONG *queue) {
    DWORD r = 0, vt = 0, fs = 0, n = 0;
    if (!g_pfStreamOk || !ReadDword(kPfFs, &r) || !r || !ReadDword(r, &vt) || vt != kPfResolverVt) return false;
    if (!ReadDword(r + 8, &fs) || !fs || !ReadDword(fs, &vt) || vt != kPfMultiVt || !ReadDword(fs + kPfQueue, &n))
        return false;
    *queue = static_cast<LONG>(n);
    return true;
}
void PfFields(PfWin *w) {
    DWORD live = 0, allocs = 0;
    w->liveOk = g_pfPoolOk && ReadDword(kPfLive, &live) && ReadDword(kPfAllocs, &allocs);
    w->live = static_cast<LONG>(live);
    w->allocs = static_cast<LONG>(allocs);
    w->physOk = TmPhysCounts(&w->used, &w->cap, &w->chunk);
    w->queueOk = PfQueue(&w->queue);
    bool (*const heap)(double *, double *, double *) = g_memHeapBrief;
    w->heapOk = heap && heap(&w->heapUsed, &w->heapRoom, &w->heapRes);
    w->laraOk = InLevel() && TmLaraPos(w->lara);
    CurrentUnit(w->unit, sizeof(w->unit));
    TmCamText(w->cam, sizeof(w->cam));
    w->sameThread = g_pfGameThread && g_pfGameThread == g_renderThread;
    TmPerfDrawState(w->drawWhy, sizeof(w->drawWhy));
    w->drawsOk = !w->drawWhy[0];
    w->texMb = g_pfTexMb;
}

// ---- 0.23.60 (PERF2): PadHook's parts (the core's slots, TmPadParts) ----
// Live 2026-12-11: PadHook's own time 33 - 72 ms per frame after a death (1.5 - 2.5 ms before) - each part of PadHook
// now has its own time; the [Perf] line names the top 5 by ms per frame, every 10th watched second one line lists every
// part over 0.05 ms or with access violations (marks, faults, the last fault's code / data address).
const int kPfPartsMax = 160;
struct PfPartDelta { int k; double ms; LONG calls, faults; DWORD lastCode, lastAddr; };
TmPadPart g_pfPartsPrev[kPfPartsMax];          // render thread
TmPadPart g_pfPartsNow[kPfPartsMax];
PfPartDelta g_pfPartsD[kPfPartsMax];
int g_pfPartsPrevN = 0, g_pfPartsDN = 0;
LONG g_pfFaultsPrev = 0, g_pfWatchSecs = 0;
int PfPartCmp(const void *a, const void *b) {
    const double d = static_cast<const PfPartDelta *>(b)->ms - static_cast<const PfPartDelta *>(a)->ms;
    return d > 0.0 ? 1 : (d < 0.0 ? -1 : 0);
}
// "module Golden", "ChTick" (a call text ends at its bracket; "RunPending (queued items)" stays whole)
void PfPartName(const TmPadPart &p, char *o, size_t n) {
    const char *paren = strchr(p.name, '(');
    const bool call = paren && paren > p.name && isalnum(static_cast<unsigned char>(paren[-1]));
    const int len = call ? static_cast<int>(paren - p.name) : static_cast<int>(strlen(p.name));
    Out(o, n, "%s%.*s", p.kind ? p.kind : "", len, p.name);
}
// the deltas of one window (render thread, every second - also while idle, so the next window is one second)
void PfPartsWindow(PfWin *w, const TmPerfCounters &c) {
    const int n = TmPadParts(g_pfPartsNow, kPfPartsMax);
    const LONG faults = TmFaultsAll();
    w->faultsAll = PfDelta(faults, g_pfFaultsPrev);
    g_pfFaultsPrev = faults;
    const double frames = w->frames > 0 ? static_cast<double>(w->frames) : 1.0;
    int dn = 0;
    for (int k = 0; k < n; ++k) {
        const TmPadPart &p = g_pfPartsNow[k];
        if (!p.name) continue;
        const bool had = k < g_pfPartsPrevN && g_pfPartsPrev[k].name;
        const TmPadPart before = had ? g_pfPartsPrev[k] : TmPadPart{};
        const LONG64 dq = p.qpc - before.qpc;
        const LONG faultsHere = PfDelta(p.faults, before.faults);
        w->faultsPad += faultsHere;
        if (dq <= 0 && !faultsHere) continue;
        g_pfPartsD[dn++] = {k, PfMs(dq, c.freq) / frames, PfDelta(p.calls, before.calls), faultsHere, p.lastCode,
                            p.lastAddr};
    }
    memcpy(g_pfPartsPrev, g_pfPartsNow, sizeof(TmPadPart) * static_cast<size_t>(n));
    g_pfPartsPrevN = n;
    TmSndPerfText(w->snd, sizeof(w->snd));   // 0.23.61 (PERF3): every second like the parts (one-second windows)
    qsort(g_pfPartsD, static_cast<size_t>(dn), sizeof(PfPartDelta), PfPartCmp);
    g_pfPartsDN = dn;
    w->parts[0] = 0;
    size_t used = 0;
    for (int i = 0; i < dn && i < 5; ++i) {
        const PfPartDelta &d = g_pfPartsD[i];
        char name[48];
        PfPartName(g_pfPartsNow[d.k], name, sizeof(name));
        if (!i) {
            Out(w->topPart, sizeof(w->topPart), "%s", name);
            w->topMs = d.ms;
        }
        char faultsText[40] = "";
        if (d.faults) Out(faultsText, sizeof(faultsText), " (%ld faults)", d.faults);
        Out(w->parts + used, sizeof(w->parts) - used, "%s%s %.2f%s", i ? ", " : "", name, d.ms, faultsText);
        used = strlen(w->parts);
    }
    if (!dn) Out(w->parts, sizeof(w->parts), "%s", g_perfParts ? "none timed yet" : "not timed (meter idle)");
}
// a code address as TruMenu+rva when it lies in this module
void PfCodeText(DWORD code, char *o, size_t n) {
    const DWORD base = reinterpret_cast<DWORD>(&__ImageBase);
    const IMAGE_NT_HEADERS *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(reinterpret_cast<const BYTE *>(&__ImageBase) +
                                                                            __ImageBase.e_lfanew);
    if (code >= base && code - base < nt->OptionalHeader.SizeOfImage) Out(o, n, "TruMenu+0x%lx", code - base);
    else Out(o, n, "0x%08lx", code);
}
// every 10th watched second: every part over 0.05 ms per frame or with faults (this second)
void PfPartsAllLine(const PfWin &w) {
    char all[1300] = "";                     // 0.23.61 (PERF3): was 1800 - the sound counters follow (Log holds 2048)
    size_t used = 0;
    for (int i = 0; i < g_pfPartsDN && used + 160 < sizeof(all); ++i) {
        const PfPartDelta &d = g_pfPartsD[i];
        if (d.ms < 0.05 && !d.faults) continue;
        char name[48], fault[120] = "", code[40];
        PfPartName(g_pfPartsNow[d.k], name, sizeof(name));
        if (d.faults) {
            PfCodeText(d.lastCode, code, sizeof(code));
            Out(fault, sizeof(fault), ", %ld faults (last at %s reading 0x%08lx)", d.faults, code, d.lastAddr);
        }
        Out(all + used, sizeof(all) - used, "%s%s %.3f ms / %ld marks%s", used ? "; " : "", name, d.ms, d.calls, fault);
        used = strlen(all);
    }
    Log(1, "[Perf] pad parts (this second, ms per frame / marks%s): %s; access violations %ld in PadHook, %ld in the "
        "process%s; sound (this second): %s", TmFaultCounting() ? " / faults" : "", all[0] ? all : "none over 0.05 ms",
        w.faultsPad, w.faultsAll, TmPadPartsFull() ? " (part table full: some sites not counted)" : "", w.snd);
}

void PfText(const PfWin &w, char *o, size_t n) {
    char draws[160], live[96], phys[64], queue[40], heap[96], lara[64];
    if (w.drawsOk) Out(draws, sizeof(draws), "%ld draws / %ld prims per frame", w.draws, w.prims);
    else Out(draws, sizeof(draws), "draws - (%s)", w.drawWhy);
    if (w.liveOk) Out(live, sizeof(live), "instances %ld / %ld budget (%ld slots, %ld allocs)", w.live, kPfBudget, kPfSlots,
                      w.allocs);
    else Out(live, sizeof(live), "instances - (%s)", g_pfPoolWhy);
    if (w.physOk) Out(phys, sizeof(phys), "bodies %ld / %ld, chunkdolls %ld", w.used, w.cap, w.chunk);
    else Out(phys, sizeof(phys), "bodies -");
    if (w.queueOk) Out(queue, sizeof(queue), "stream requests %ld", w.queue);
    else Out(queue, sizeof(queue), "stream requests -");
    if (w.heapOk) Out(heap, sizeof(heap), "heap %.1f MB in use, %.1f MB top free (of %.0f)", w.heapUsed, w.heapRoom,
                      w.heapRes);
    else Out(heap, sizeof(heap), "heap - (module Mem)");
    if (w.laraOk) Out(lara, sizeof(lara), "Lara %.0f %.0f %.0f", w.lara[0], w.lara[1], w.lara[2]);
    else Out(lara, sizeof(lara), "Lara -");
    char faults[96];                         // 0.23.60 (PERF2)
    if (TmFaultCounting()) Out(faults, sizeof(faults), "access violations %ld (%ld in PadHook)", w.faultsAll, w.faultsPad);
    else Out(faults, sizeof(faults), "access violations - (counting handler off)");
    Out(o, n, "%.1f fps (%ld frames in %.2f s, %ld game frames), frame %.1f ms (max %.1f): Present call %.2f, TruMenu "
        "render %.2f + pad %.2f, rest %.1f%s; pad parts: %s; sound: %s; %s; %s; texture free %.0f MB; %s; %s; %s; %s; unit "
        "'%s'; %s; %s", w.fps, w.frames, w.secs, w.gameFrames, w.frameMs, w.maxMs, w.presentMs, w.renderMs, w.padMs,
        w.restMs, w.sameThread ? "" : " (pad and Present on two threads)", w.parts, w.snd, faults, draws, w.texMb, live,
        phys, queue, heap, w.unit, lara, w.cam);
}
// ---- 0.23.67 (BCS1): [PerfWarn] - always on, from the numbers this window computes every second anyway ----
// Owner 2026-12-11 ~23:00 ("4511 logs a minute nobody can read, but something like that should show up in some form"):
// 22:45 - 22:48 a steady 10 fps in dlc2_ceremony_room after ~90 death reloads (TruMenu 0.23.58, no module Perf), the only
// trace the minute line "[SndUp] total ... +2000 - 3500". PfSecond runs every second also while the meter is idle and has
// the frame mean, TruMenu's own PadHook time per frame and the sound counters (TmSndPerfLast) at hand; the check adds
// three compares a second and a line only while something stays over its [Perf] Warn* threshold for WarnSeconds in a
// level: one [PerfWarn] line, then at most one every 10 s while it lasts, and "back to normal after ..." when every value
// is below for 3 s. SnTick's own time is a pad part, timed only while the meter is in use - the PadHook time bounds it.
volatile LONG g_pwOn = 1;                      // [Perf] Warn
LONG g_pwFrameMs = 50, g_pwPadMs = 10, g_pwVqMs = 100, g_pwSecs = 5;   // [Perf] WarnFrameMs / WarnPadMs / WarnVqMs / WarnSeconds
const int kPwGoodSecs = 3;
const DWORD kPwEveryMs = 10000;
int g_pwBad = 0, g_pwGood = 0;                 // render thread only
bool g_pwActive = false;
DWORD g_pwSince = 0, g_pwLineAt = 0;
double g_pwWorstFrame = 0.0, g_pwWorstPad = 0.0, g_pwWorstVq = 0.0;
volatile LONG g_pwLines = 0;
void PfDurText(DWORD ms, char *o, size_t n) {
    const DWORD s = ms / 1000;
    if (s < 60) Out(o, n, "%lu s", s);
    else Out(o, n, "%lu min %lu s", s / 60, s % 60);
}
void PfWarnLine(const PfWin &w, const TmSndPerf &s, DWORD now, const char *over) {
    char unit[48] = "", dur[32], parts[120];
    CurrentUnit(unit, sizeof(unit));
    PfDurText(now - g_pwSince, dur, sizeof(dur));
    if (g_perfParts && w.topPart[0]) Out(parts, sizeof(parts), "top pad part %s %.2f ms", w.topPart, w.topMs);
    else Out(parts, sizeof(parts), "pad parts not timed (meter idle) - perf.watch 10 names them");
    g_pwLineAt = now;
    InterlockedIncrement(&g_pwLines);
    Log(1, "[PerfWarn] %.1f fps, frame %.1f ms, TruMenu PadHook %.2f ms/frame (%s) - VirtualQuery %ld/s (%.0f ms/s), SnTick "
        "%ld/s, voices %.0f per walk, refused links %ld/s, for %s (unit %s); over: %s", w.fps, w.frameMs, w.padMs, parts,
        s.vq, s.vqMs, s.ticks, s.voicesPerWalk, s.refused, dur, unit[0] ? unit : "-", over);
}
void PfWarnSecond(const PfWin &w, DWORD now) {
    if (!g_pwOn) { g_pwBad = g_pwGood = 0; g_pwActive = false; return; }
    TmSndPerf s = {};
    TmSndPerfLast(&s);
    const bool frameBad = w.frames > 0 && w.frameMs > g_pwFrameMs, padBad = w.padMs > g_pwPadMs, vqBad = s.vqMs > g_pwVqMs;
    const bool bad = InLevel() && (frameBad || padBad || vqBad);
    if (bad) { ++g_pwBad; g_pwGood = 0; } else { ++g_pwGood; g_pwBad = 0; }
    if (bad) {
        if (w.frameMs > g_pwWorstFrame) g_pwWorstFrame = w.frameMs;
        if (w.padMs > g_pwWorstPad) g_pwWorstPad = w.padMs;
        if (s.vqMs > g_pwWorstVq) g_pwWorstVq = s.vqMs;
    }
    char over[160];
    Out(over, sizeof(over), "%s%s%s", frameBad ? "frame > [Perf] WarnFrameMs; " : "", padBad ? "PadHook > WarnPadMs; " : "",
        vqBad ? "VirtualQuery > WarnVqMs" : "");
    if (!g_pwActive) {
        if (g_pwBad < g_pwSecs) return;
        g_pwActive = true;
        g_pwSince = now - static_cast<DWORD>(g_pwBad) * 1000;
        PfWarnLine(w, s, now, over);
        return;
    }
    if (bad) {
        if (now - g_pwLineAt >= kPwEveryMs) PfWarnLine(w, s, now, over);
        return;
    }
    if (g_pwGood < kPwGoodSecs) return;
    char dur[32];
    PfDurText(now - g_pwSince - kPwGoodSecs * 1000, dur, sizeof(dur));
    Log(1, "[PerfWarn] back to normal after %s (now frame %.1f ms, PadHook %.2f ms, VirtualQuery %.0f ms/s; worst frame %.1f ms, "
        "PadHook %.2f ms, VirtualQuery %.0f ms/s)", dur, w.frameMs, w.padMs, s.vqMs, g_pwWorstFrame, g_pwWorstPad, g_pwWorstVq);
    g_pwActive = false;
    g_pwWorstFrame = g_pwWorstPad = g_pwWorstVq = 0.0;
}
// render thread, once a second: the window, the fields while in use, the [Perf] line while watched
void PfSecond(void *device, DWORD now) {
    TmPerfCounters c;
    TmPerfRead(&c);
    const bool active = PfActive(now);
    PfWin w = {};
    w.tick = now;
    PfFrame(&w, c, now);
    PfPartsWindow(&w, c);                    // 0.23.60 (PERF2): every second, so a window is one second
    g_pfPrev = c;
    g_pfWinTick = now;
    PfWarnSecond(w, now);                    // 0.23.67 (BCS1): [PerfWarn], also while the meter is idle
    if (!active) {
        g_pfWatchSecs = 0;
        return;
    }
    if (device) g_pfTexMb = static_cast<IDirect3DDevice9 *>(device)->GetAvailableTextureMem() / 1048576.0;
    PfFields(&w);
    AcquireSRWLockExclusive(&g_pfLock);
    g_pfLast = w;
    ReleaseSRWLockExclusive(&g_pfLock);
    if (!PfWatching(now)) return;
    char line[2000];                         // 0.23.61 (PERF3): was 1600 - the sound counters joined the line
    PfText(w, line, sizeof(line));
    InterlockedIncrement(&g_pfLines);
    Log(1, "[Perf] %s", line);
    if (g_pfWatchSecs++ % 10 == 1) PfPartsAllLine(w);   // the 2nd watched second (the 1st may be partly untimed), 12th ..
}
void PfWatchEndTick(DWORD now) {
    const LONG end = g_pfWatchEnd;
    if (!end || static_cast<LONG>(static_cast<DWORD>(end) - now) > 0) return;
    InterlockedExchange(&g_pfWatchEnd, 0);
    Log(1, "[Perf] perf.watch ended (%ld [Perf] line(s) this session)", static_cast<LONG>(g_pfLines));
}
bool PfPresent(void *device) {
    const DWORD now = GetTickCount();
    const bool active = PfActive(now);
    InterlockedExchange(&g_perfDraws, active && g_pfDrawsOn ? 1 : 0);
    InterlockedExchange(&g_perfParts, active ? 1 : 0);   // 0.23.60 (PERF2): PadHook's parts timed while in use
    if (!g_pfWinTick) {
        g_pfWinTick = now;
        TmPerfRead(&g_pfPrev);
    } else if (now - g_pfWinTick >= 1000) {
        PfSecond(device, now);
        PfWatchEndTick(now);
    }
    return g_pfOverlay != 0;
}
void PfDraw() {
    PfWin w;
    AcquireSRWLockShared(&g_pfLock);
    w = g_pfLast;
    ReleaseSRWLockShared(&g_pfLock);
    char line[380];
    if (!w.tick) Out(line, sizeof(line), "PERF - (first second)");
    else Out(line, sizeof(line), "PERF %.0f fps  %.1f ms (max %.0f)  Present %.1f  own %.2f  rest %.1f  |  draws %ld  |  "
             "inst %ld/%ld  |  bodies %ld/%ld  chunk %ld  |  stream %ld  |  pad top %s %.1f", w.fps, w.frameMs, w.maxMs,
             w.presentMs, w.renderMs + w.padMs, w.restMs, w.drawsOk ? w.draws : -1L, w.liveOk ? w.live : -1L, kPfBudget,
             w.physOk ? w.used : -1L, w.physOk ? w.cap : -1L, w.physOk ? w.chunk : -1L, w.queueOk ? w.queue : -1L,
             w.topPart[0] ? w.topPart : "-", w.topMs);   // 0.23.60 (PERF2): PadHook's most expensive part
    const LONG pos = g_pfPos;
    ImGuiViewport *vp = ImGui::GetMainViewport();
    const bool right = pos == 2 || pos == 3, bottom = pos == 0 || pos == 3, centre = pos == 4;
    const float x = centre ? vp->WorkPos.x + vp->WorkSize.x * 0.5f
                  : right ? vp->WorkPos.x + vp->WorkSize.x - 10.0f : vp->WorkPos.x + 10.0f;
    const float y = bottom ? vp->WorkPos.y + vp->WorkSize.y - 10.0f : vp->WorkPos.y + 10.0f;
    ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always,
                            ImVec2(centre ? 0.5f : right ? 1.0f : 0.0f, bottom ? 1.0f : 0.0f));
    ImGui::SetNextWindowBgAlpha(0.45f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("##TruPerfLine", nullptr, flags)) {
        const bool slow = w.tick && w.fps > 0.0 && w.fps < 20.0;
        ImGui::TextColored(slow ? ImVec4(1.0f, 0.55f, 0.35f, 1.0f) : ImVec4(0.95f, 0.95f, 0.95f, 1.0f), "%s", line);
    }
    ImGui::End();
}

// ---- sub-module Purge (game thread) ----
struct PfInst { DWORD inst, flags, parent, stamp; LONG intro; int id; };
// one instance of the list; false = the walk stops (not readable)
bool PfReadInst(DWORD inst, PfInst *x) {
    DWORD object = 0, oid = 0, intro = 0;
    x->inst = inst;
    if (!ReadDword(inst + 0x14, &x->flags) || !ReadDword(inst + 0x54, &x->parent) || !ReadDword(inst + 0x44, &x->stamp) ||
        !ReadDword(inst + 0x58, &intro) || !ReadDword(inst + 0x10, &object))
        return false;
    x->intro = static_cast<LONG>(intro);
    x->id = object && ReadDword(object + 0x14, &oid) ? static_cast<int>(oid & 0xffff) : 0;
    return true;
}
template <typename F> int PfWalk(F fn) {
    DWORD inst = 0;
    if (!ReadDword(kPfFirst, &inst)) return 0;
    int count = 0;
    while (inst && count < kPfWalkMax) {
        PfInst x;
        if (!PfReadInst(inst, &x)) break;
        ++count;
        fn(x);
        if (!ReadDword(inst + 8, &inst)) break;
    }
    return count;
}
bool PfNameHas(int id, const char *part) {
    char name[64];
    if (!TmObjectName(id, name, sizeof(name))) return false;
    _strlwr_s(name, sizeof(name));
    return strstr(name, part) != nullptr;
}
struct PfKind { int id; LONG count, flagged, hidden; };
int PfKindAdd(PfKind *k, int n, const PfInst &x) {
    int i = 0;
    while (i < n && k[i].id != x.id) ++i;
    if (i == n) {
        if (n >= kPfKinds) return n;
        k[n] = {x.id, 0, 0, 0};
        ++n;
    }
    ++k[i].count;
    if (x.flags & kPfKill) ++k[i].flagged;
    if (x.flags & 0x800) ++k[i].hidden;
    return n;
}
int PfKindCmp(const void *a, const void *b) {
    return static_cast<int>(static_cast<const PfKind *>(b)->count - static_cast<const PfKind *>(a)->count);
}
bool PfList(char *o, size_t n) {
    static PfKind kinds[kPfKinds];
    int kn = 0;
    LONG flagged = 0, hidden = 0;
    const int total = PfWalk([&](const PfInst &x) {
        kn = PfKindAdd(kinds, kn, x);
        if (x.flags & kPfKill) ++flagged;
        if (x.flags & 0x800) ++hidden;
    });
    qsort(kinds, static_cast<size_t>(kn), sizeof(PfKind), PfKindCmp);
    char top[900] = "";
    size_t used = 0;
    for (int i = 0; i < kn && used < sizeof(top) - 80; ++i) {
        char name[64];
        if (!TmObjectName(kinds[i].id, name, sizeof(name))) Out(name, sizeof(name), "obj %d", kinds[i].id);
        char one[120];
        Out(one, sizeof(one), "%s%s %ld%s", used ? ", " : "", name, kinds[i].count,
            kinds[i].flagged || kinds[i].hidden ? " (flagged / hidden)" : "");
        strncat_s(top, sizeof(top), one, _TRUNCATE);
        used = strlen(top);
    }
    LONG bodies = 0, cap = 0, chunk = 0;
    const bool phys = TmPhysCounts(&bodies, &cap, &chunk);
    Log(1, "[Perf] purge list: %d instance(s) in %d object kind(s), %ld flagged 0x20 (the sweep takes them), %ld hidden "
        "0x800; bodies %ld / %ld, chunkdolls %ld%s; by count: %s", total, kn, flagged, hidden, bodies, cap, chunk,
        phys ? "" : " (not read)", top);
    Out(o, n, "perf.purge list: %d instances in %d kinds, %ld flagged, %ld hidden; chunkdolls %ld; top: %.300s", total, kn,
        flagged, hidden, chunk, top);
    return true;
}
bool PfTakes(const PfInst &x, DWORD player, const char *part) {
    if (!x.id || x.inst == player || (player && x.parent == player) || (x.flags & kPfSkip)) return false;
    return PfNameHas(x.id, part);
}
bool PfMarkOne(const PfInst &x) {
    const DWORD flags = x.flags | kPfKill;
    if (!WriteBytes(x.inst + 0x14, &flags, sizeof(flags))) return false;
    if (g_pfMarkN < kPfMarkMax) g_pfMarks[g_pfMarkN++] = {x.inst, x.stamp};
    char name[64];
    if (!TmObjectName(x.id, name, sizeof(name))) Out(name, sizeof(name), "obj %d", x.id);
    Log(1, "[Perf] purge: %s intro %ld instance 0x%08lx flags 0x%08lx -> 0x%08lx (kill flag 0x20; the sweep 0x5bcbb0 "
        "removes it with the next game frame)", name, x.intro, x.inst, x.flags, flags);
    return true;
}
bool PfPurgeName(const char *part, bool apply, char *o, size_t n) {
    DWORD player = 0;
    ReadDword(kPlayerPtr, &player);
    PfInst hits[kPfMarkMax];
    int hn = 0, more = 0;
    PfWalk([&](const PfInst &x) {
        if (!PfTakes(x, player, part)) return;
        if (hn < kPfMarkMax) hits[hn++] = x;
        else ++more;
    });
    if (!apply) {
        Out(o, n, "perf.purge %s (dry run): %d instance(s)%s match (not Lara, not her children, not flagged) - add 'apply' "
            "to flag them", part, hn + more, more ? " (64 per call)" : "");
        return true;
    }
    DWORD state = 0;
    ReadDword(kMainState, &state);
    if (state != 1 || CinematicNow()) {
        Out(o, n, "perf.purge refused: main state %lu, cinematic %s (needs play)", state, CinematicNow() ? "yes" : "no");
        return false;
    }
    g_pfMarkN = 0;
    int marked = 0;
    for (int i = 0; i < hn; ++i) marked += PfMarkOne(hits[i]) ? 1 : 0;
    g_pfMarkAt = GetTickCount() | 1;
    strncpy_s(g_pfMarkWhat, sizeof(g_pfMarkWhat), part, _TRUNCATE);
    Out(g_pfPurgeLast, sizeof(g_pfPurgeLast), "perf.purge %s apply: %d of %d flagged (%d over 64 left)", part, marked, hn,
        more);
    Log(1, "[Perf] %s", g_pfPurgeLast);
    Out(o, n, "%s - '[Perf] purge result' follows in 1 s", g_pfPurgeLast);
    return marked == hn;
}
// game thread, 1 s after an apply: how many of the flagged instances are gone (not in the list with their stamp)
void PfMarkTick() {
    if (!g_pfMarkAt || GetTickCount() - g_pfMarkAt < 1000) return;
    g_pfMarkAt = 0;
    int stay = 0;
    PfWalk([&](const PfInst &x) {
        for (int i = 0; i < g_pfMarkN; ++i)
            if (g_pfMarks[i].inst == x.inst && g_pfMarks[i].stamp == x.stamp) ++stay;
    });
    DWORD live = 0;
    ReadDword(kPfLive, &live);
    Log(1, "[Perf] purge result '%s': %d of %d flagged instance(s) gone after 1 s, %d still in the list; live instances "
        "now %lu", g_pfMarkWhat, g_pfMarkN - stay, g_pfMarkN, stay, live);
}

// ---- items ----
void ValPfSnap(char *o, size_t n) {
    PfWin w;
    AcquireSRWLockShared(&g_pfLock);
    w = g_pfLast;
    ReleaseSRWLockShared(&g_pfLock);
    if (!w.tick) { Out(o, n, "no window yet (perf.snap starts the meter; ask again in 2 s)"); return; }
    char text[1600];
    PfText(w, text, sizeof(text));
    Out(o, n, "%.1f s old: %s", (GetTickCount() - w.tick) / 1000.0, text);
}
bool RunPfSnap(const char *arg, char *o, size_t n) {
    (void)arg;
    const DWORD now = GetTickCount();
    const bool was = PfActive(now);
    InterlockedExchange(&g_pfSnapAt, static_cast<LONG>(now | 1));
    ValPfSnap(o, n);
    if (!was) {
        const size_t len = strlen(o);
        if (len + 80 < n) Out(o + len, n - len, " (meter was idle: draws / fields of the next window - ask again in 2 s)");
    }
    Log(1, "[Perf] snap: %s", o);
    return true;
}
void ValPfWatch(char *o, size_t n) {
    const LONG end = g_pfWatchEnd;
    const LONG left = end ? static_cast<LONG>(static_cast<DWORD>(end) - GetTickCount()) : 0;
    if (left > 0) Out(o, n, "%ld s left", (left + 999) / 1000);
    else Out(o, n, "off");
}
bool RunPfWatch(const char *arg, char *o, size_t n) {
    const long s = arg && isdigit(static_cast<unsigned char>(arg[0])) ? atol(arg) : (arg && arg[0] ? -1 : 60);
    if (s < 0 || s > 3600) { Out(o, n, "usage: perf.watch <seconds 0 .. 3600> (0 = stop; no argument = 60)"); return false; }
    InterlockedExchange(&g_pfWatchEnd, s ? static_cast<LONG>((GetTickCount() + static_cast<DWORD>(s) * 1000) | 1) : 0);
    Log(1, "perf.watch %ld: %s", s, s ? "a [Perf] line once a second" : "stopped");
    Out(o, n, "perf.watch %ld: %s", s, s ? "a [Perf] line once a second (TruLink broadcast: wait.event [Perf])" : "stopped");
    return true;
}
bool PfBoolKey(const char *arg, volatile LONG *v, const char *key, const char *id, const char *what, char *o, size_t n) {
    const bool on = BoolArg(arg, *v != 0);
    InterlockedExchange(v, on ? 1 : 0);
    IniKeepInt("Perf", key, on ? 1 : 0);
    Out(o, n, "%s %d: %s", id, on ? 1 : 0, on ? what : "off");
    return true;
}
void ValPfBroadcast(char *o, size_t n) { Out(o, n, "%d", g_pfBroadcast ? 1 : 0); }
bool RunPfBroadcast(const char *arg, char *o, size_t n) {
    return PfBoolKey(arg, &g_pfBroadcast, "Broadcast", "perf.broadcast", "a [Perf] line once a second", o, n);
}
void ValPfOverlay(char *o, size_t n) { Out(o, n, "%d", g_pfOverlay ? 1 : 0); }
bool RunPfOverlay(const char *arg, char *o, size_t n) {
    return PfBoolKey(arg, &g_pfOverlay, "Overlay", "perf.overlay", "one overlay row (fps, ms, draws, instances)", o, n);
}
void ValPfDraws(char *o, size_t n) { Out(o, n, "%d", g_pfDrawsOn ? 1 : 0); }
bool RunPfDraws(const char *arg, char *o, size_t n) {
    return PfBoolKey(arg, &g_pfDrawsOn, "Draws", "perf.draws", "device draws counted while the meter is in use", o, n);
}
void ValPfWarn(char *o, size_t n) {           // 0.23.67 (BCS1)
    Out(o, n, "%ld (frame > %ld ms, PadHook > %ld ms, VirtualQuery > %ld ms/s for %ld s; %s; %ld line(s))",
        static_cast<LONG>(g_pwOn), g_pwFrameMs, g_pwPadMs, g_pwVqMs, g_pwSecs, g_pwActive ? "warning now" : "quiet",
        static_cast<LONG>(g_pwLines));
}
bool RunPfWarn(const char *arg, char *o, size_t n) {
    return PfBoolKey(arg, &g_pwOn, "Warn", "perf.warn", "a [PerfWarn] line when the game stays slow", o, n);
}
const char *const kPfPosNames[] = {"bottom left", "top left", "top right", "bottom right", "top centre"};
void ValPfPos(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_pfPos)); }
bool RunPfPos(const char *arg, char *o, size_t n) {
    const LONG v = arg && *arg ? strtol(arg, nullptr, 10) : (g_pfPos + 1) % 5;
    if (v < 0 || v > 4) { Out(o, n, "err perf.overlaypos: 0 bottom left, 1 top left, 2 top right, 3 bottom right, 4 top centre"); return false; }
    InterlockedExchange(&g_pfPos, v);
    IniKeepInt("Perf", "OverlayPosition", v);
    Out(o, n, "perf.overlaypos %ld: %s", v, kPfPosNames[v]);
    return true;
}
void ValPfPurge(char *o, size_t n) { Out(o, n, "%s", g_pfPurgeLast); }
bool RunPfPurge(const char *arg, char *o, size_t n) {
    char a[96];
    strncpy_s(a, sizeof(a), arg ? arg : "", _TRUNCATE);
    _strlwr_s(a, sizeof(a));
    char *context = nullptr;
    const char *what = strtok_s(a, " \t", &context);
    const char *mode = strtok_s(nullptr, " \t", &context);
    if (!InLevel()) { Out(o, n, "perf.purge: needs a level"); return false; }
    if (!what || !strcmp(what, "list")) return PfList(o, n);
    if (!strcmp(what, "enemies")) return ItemRunNow("ai.remove", "all", o, n);   // the despawn path (core ai.remove)
    const bool apply = mode && !strcmp(mode, "apply");
    if (strlen(what) < 3 || (mode && !apply)) {
        Out(o, n, "usage: perf.purge [list] | enemies | <object name part, 3+ letters> [apply]");
        return false;
    }
    return PfPurgeName(what, apply, o, n);
}
void ValPfState(char *o, size_t n) {
    char draws[160];
    TmPerfDrawState(draws, sizeof(draws));
    Out(o, n, "meter %s (watch %s, broadcast %d, overlay %d at %s, draws %d%s%s); %ld [Perf] line(s); render thread %lu, game "
        "thread %lu; checks: instances %s, stream %s, purge %s; heap %s", PfActive(GetTickCount()) ? "in use" : "idle",
        g_pfWatchEnd ? "on" : "off", g_pfBroadcast ? 1 : 0, g_pfOverlay ? 1 : 0, kPfPosNames[g_pfPos % 5],
        g_pfDrawsOn ? 1 : 0, draws[0] ? " - " : "", draws, static_cast<LONG>(g_pfLines), static_cast<DWORD>(g_renderThread),
        static_cast<DWORD>(g_pfGameThread), g_pfPoolWhy, g_pfStreamWhy, g_pfPurgeWhy,
        g_memHeapBrief ? "from module Mem" : "left out (module Mem off)");
}

// ---- module hooks ----
void PfReadOptions(const char *ini) {
    InterlockedExchange(&g_pfBroadcast, OptInt(ini, "Perf", "Broadcast") ? 1 : 0);
    InterlockedExchange(&g_pfOverlay, OptInt(ini, "Perf", "Overlay") ? 1 : 0);
    const LONG pos = OptInt(ini, "Perf", "OverlayPosition");
    InterlockedExchange(&g_pfPos, pos < 0 || pos > 4 ? 4 : pos);
    InterlockedExchange(&g_pfDrawsOn, OptInt(ini, "Perf", "Draws") ? 1 : 0);
    InterlockedExchange(&g_pwOn, OptInt(ini, "Perf", "Warn") ? 1 : 0);   // 0.23.67 (BCS1): [PerfWarn]
    const LONG frameMs = OptInt(ini, "Perf", "WarnFrameMs"), padMs = OptInt(ini, "Perf", "WarnPadMs");
    const LONG vqMs = OptInt(ini, "Perf", "WarnVqMs"), secs = OptInt(ini, "Perf", "WarnSeconds");
    g_pwFrameMs = frameMs < 20 ? 20 : frameMs > 1000 ? 1000 : frameMs;
    g_pwPadMs = padMs < 1 ? 1 : padMs > 1000 ? 1000 : padMs;
    g_pwVqMs = vqMs < 10 ? 10 : vqMs > 1000 ? 1000 : vqMs;
    g_pwSecs = secs < 2 ? 2 : secs > 60 ? 60 : secs;
}
void PfStart() {
    PfChecks();
    g_perfPresent = PfPresent;
    g_perfDraw = PfDraw;
    TmFaultCount(true);                      // 0.23.60 (PERF2): counting only, nothing handled
    Log(1, "0.23.59 module Perf: meter ready ([Perf] Broadcast %ld, Overlay %ld, OverlayPosition %ld, Draws %ld); checks: "
        "instances %s, stream requests %s, purge %s; heap %s", static_cast<LONG>(g_pfBroadcast),
        static_cast<LONG>(g_pfOverlay), static_cast<LONG>(g_pfPos), static_cast<LONG>(g_pfDrawsOn), g_pfPoolWhy,
        g_pfStreamWhy, g_pfPurgeWhy, g_memHeapBrief ? "from module Mem" : "left out (module Mem off)");
    Log(1, "0.23.60 module Perf: PadHook part timing while the meter is in use (\"pad parts\" in the [Perf] line); access "
        "violation counter %s (a vectored handler that only counts)", TmFaultCounting() ? "on" : "NOT placed");
    char snd[480];                           // 0.23.61 (PERF3): the counters so far (the first window starts here)
    TmSndPerfText(snd, sizeof(snd));
    Log(1, "0.23.61 module Perf: SnTick's parts as pad parts, the sound counters after them (\"sound:\" in the [Perf] "
        "line); so far: %s", snd);
    Log(1, "0.23.67 module Perf: [PerfWarn] %s ([Perf] Warn %ld: frame > %ld ms, PadHook > %ld ms or VirtualQuery > %ld ms/s "
        "for %ld s in a level - checked every second also while the meter is idle)", g_pwOn ? "on" : "off",
        static_cast<LONG>(g_pwOn), g_pwFrameMs, g_pwPadMs, g_pwVqMs, g_pwSecs);
}
void PfShutdown() {
    g_perfPresent = nullptr;
    g_perfDraw = nullptr;
    InterlockedExchange(&g_perfDraws, 0);
    InterlockedExchange(&g_perfParts, 0);
    TmFaultCount(false);
}
void PfTick() {
    g_pfGameThread = GetCurrentThreadId();
    InterlockedIncrement(&g_pfGameFrames);
    PfMarkTick();
}
bool PfItemWhy(const char *id, char *why, size_t n) {
    if (strcmp(id, "perf.purge") || g_pfPurgeOk) return false;
    Out(why, n, "sub-module Purge: byte checks %s", g_pfPurgeWhy);
    return true;
}
void PfModuleState(char *o, size_t n) {
    Out(o, n, "Meter (instances %s, stream %s, %ld [Perf] lines); Purge %s", g_pfPoolWhy, g_pfStreamWhy,
        static_cast<LONG>(g_pfLines), g_pfPurgeOk ? "ok" : g_pfPurgeWhy);
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kPerfOpts[] = {   TRUMENU_MODULE_TABLE(Perf, OPTS)
    {"Perf", "Broadcast", "0", "0.23.59 (PERF1, perf.broadcast): 1 = a [Perf] line once a second all the time (fps, frame "
                               "ms split, draws, texture memory, instances, bodies,\nchunkdolls, stream requests, heap, "
                               "unit, Lara, camera; TruLink passes it on with [TruLink] Broadcast=1); 0 = only perf.watch"},
    {"Perf", "Overlay", "0", "0.23.59 (PERF1, perf.overlay): 1 = one overlay row with fps, frame ms, Present / own / rest "
                             "ms, draws, instances, bodies, chunkdolls, stream requests"},
    {"Perf", "OverlayPosition", "4", "0.23.59 (PERF1, perf.overlaypos): 0 bottom left, 1 top left, 2 top right, 3 bottom "
                                     "right, 4 top centre"},
    {"Perf", "Draws", "1", "0.23.59 (PERF1, perf.draws): 1 = while the meter is in use (watch, broadcast, overlay, 5 s "
                           "after perf.snap) a pass-through in the device slots\n82 / 81 counts draw calls and primitives "
                           "(in a level); 0 = no draw count"},
    {"Perf", "Warn", "1", "0.23.67 (BCS1, perf.warn): 1 = a [PerfWarn] line when in a level the frame, TruMenu's PadHook time "
                          "or the VirtualQuery time\nstays over its Warn* threshold for WarnSeconds (checked every second, "
                          "also while the meter is idle; then at most one\nline per 10 s and one 'back to normal' line); "
                          "0 = none"},
    {"Perf", "WarnFrameMs", "50", "0.23.67 (BCS1): [PerfWarn] when the mean frame is longer (20 .. 1000 ms; 50 = below 20 fps, "
                                  "as [Frame] SlowMs; the game runs 33 ms)"},
    {"Perf", "WarnPadMs", "10", "0.23.67 (BCS1): [PerfWarn] when TruMenu's own PadHook work per frame is longer (1 .. 1000 "
                                "ms; normal about 1 ms,\n39 ms in the PERF3 death case)"},
    {"Perf", "WarnVqMs", "100", "0.23.67 (BCS1): [PerfWarn] when the sound tick's VirtualQuery calls take longer per second "
                                "(10 .. 1000 ms; normal about 7 ms,\n680 ms in the PERF3 death case)"},
    {"Perf", "WarnSeconds", "5", "0.23.67 (BCS1): seconds a value must stay over its threshold before the first [PerfWarn] "
                                 "line (2 .. 60)"},
};
const Item kPerfItems[] = {   TRUMENU_MODULE_TABLE(Perf, ITEMS)
    {"perf.snap", "action", "0.23.59: one line - fps, frame ms (Present call / TruMenu / rest), draws, texture memory, "
                            "instances, bodies, chunkdolls, stream requests, heap, camera (starts the meter for 5 s)", false,
     ValPfSnap, RunPfSnap, kTmReading},
    {"perf.watch", "action", "0.23.59 <seconds 0 .. 3600>: a [Perf] line once a second for that long (0 = stop, no argument "
                             "= 60)", false, ValPfWatch, RunPfWatch, kTmSession},
    {"perf.broadcast", "bool", "0.23.59: a [Perf] line once a second all the time ([Perf] Broadcast)", false, ValPfBroadcast,
     RunPfBroadcast},
    {"perf.overlay", "bool", "0.23.59: one overlay row with fps, ms, draws, instances, bodies ([Perf] Overlay)", false,
     ValPfOverlay, RunPfOverlay},
    {"perf.overlaypos", "action", "0.23.59 [Perf] OverlayPosition <0 .. 4>: 0 bottom left, 1 top left, 2 top right, 3 "
                                  "bottom right, 4 top centre (no argument: the next one)", false, ValPfPos, RunPfPos},
    {"perf.draws", "bool", "0.23.59: count device draw calls while the meter is in use ([Perf] Draws)", false, ValPfDraws,
     RunPfDraws},
    {"perf.purge", "action", "0.23.59 [list] | enemies | <name part> [apply]: list the instances by object; a name part "
                             "lists the matches (dry run), apply sets the kill flag 0x20 the game's sweep 0x5bcbb0 removes "
                             "(test switch; never Lara or her children); enemies = ai.remove all", true, ValPfPurge,
     RunPfPurge, kTmSession},
    {"perf.state", "info", "0.23.59: the meter - in use / idle, watch, broadcast, overlay, draws, threads, byte checks", false,
     ValPfState, nullptr, kTmReading},
    {"perf.warn", "bool", "0.23.67 (BCS1): [Perf] Warn - a [PerfWarn] line when the game stays slow in a level (frame / "
                          "PadHook / VirtualQuery over the [Perf] Warn* thresholds)", false, ValPfWarn, RunPfWarn},
};
const QbRow kPerfRows[] = {   TRUMENU_MODULE_TABLE(Perf, ROWS)
    {"Leistung (perf)", "Performance (perf)", "-", "perf_meter", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Leistung jetzt (eine Zeile)", "Performance now (one line)", "perf.snap", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Leistungszeile einblenden", "Show the performance row", "perf.overlay", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"[Perf]-Zeile jede Sekunde", "[Perf] line every second", "perf.broadcast", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"60 s beobachten", "Watch 60 s", "perf.watch", "60", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Zeilen-Ecke (n\303\244chste)", "Row corner (next)", "perf.overlaypos", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Zeichenaufrufe z\303\244hlen", "Count draw calls", "perf.draws", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Warnung bei Ruckeln ([PerfWarn])", "Warn when slow ([PerfWarn])", "perf.warn", "", kQbBool, -1, kQcNone, 0, kQbWhite,
     0},                                      // 0.23.67 (BCS1)
    {"Objekte: Liste (Purge)", "Objects: list (purge)", "perf.purge", "list", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Objekte entfernen ... (Name [apply])", "Purge objects ... (name [apply])", "perf.purge", "", kQbAction, -1, kQcNone,
     0, kQbCheat, kQfLine},
    {"Leistung: Stand", "Performance state", "perf.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kPerfHelp[] = {   TRUMENU_MODULE_TABLE(Perf, HELP)
    // (help rows hold at most 60 characters per language)
    {"perf.snap", "", "fps, ms, Zeichnen, Objekte, Heap: eine Zeile|fps, ms, draws, objects, heap: one line"},
    {"perf.overlay", "", "Eine Zeile mit fps / ms / Objekten im Bild|One row with fps / ms / objects on screen"},
    {"perf.broadcast", "", "[Perf]-Zeile jede Sekunde ins Log|[Perf] line into the log every second"},
    {"perf.watch", "*", "[Perf]-Zeilen f\303\274r n Sekunden|[Perf] lines for n seconds"},
    {"perf.overlaypos", "", "Ecke der Zeile (0 - 4)|Corner of the row (0 - 4)"},
    {"perf.draws", "", "Zeichenaufrufe je Bild z\303\244hlen|Count draw calls per frame"},
    {"perf.warn", "", "Zeile, wenn das Spiel dauerhaft ruckelt|A line when the game stays slow"},
    {"perf.purge", "list", "Objekte nach Art z\303\244hlen (Log)|Count objects by kind (log)"},
    {"perf.purge", "*", "Name [apply]: Objekte entfernen (Test)|Name [apply]: remove objects (test)"},
};
const TmSub kPerfSubs[] = {
    {"Meter", "Leistung messen (perf.snap, perf.watch, perf.overlay)", "Measure performance (perf.snap, perf.watch, "
     "perf.overlay)"},
    {"Purge", "Objekte entfernen (perf.purge)", "Remove objects (perf.purge)"},
};
const TmModule kPerfModule = {
    "Perf", "Leistung", "Performance",
    kPerfSubs, static_cast<int>(_countof(kPerfSubs)),
    kPerfOpts, static_cast<int>(_countof(kPerfOpts)),
    kPerfItems, static_cast<int>(_countof(kPerfItems)),
    kPerfRows, static_cast<int>(_countof(kPerfRows)),
    kPerfHelp, static_cast<int>(_countof(kPerfHelp)),
    PfReadOptions, PfStart, PfTick, PfShutdown, nullptr, PfItemWhy, PfModuleState,
};
TmRegistrar g_perfRegistrar(kPerfModule);

}  // namespace trumenu
