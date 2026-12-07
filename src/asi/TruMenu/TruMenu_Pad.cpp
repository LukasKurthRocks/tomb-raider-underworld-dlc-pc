// TruMenu module "Pad" - a simulated pad press over TruLink on the same path as the owner's pad (PAD1, TruMenu 0.23.5);
// interface: TruMenu_Module.h, README "Modules" and "0.23.5".
// Sub-modules:
//   Press    - pad.press <button>[+<button>..] [ms] / pad.seq <button>[:ms] .. [gap=<ms>] / pad.stop / pad.state: the
//              buttons are mixed into the state of the real XInputGetState right after the call (g_padMix in PadHook),
//              so TruMenu's own pad code (menu combo, quick bar, the main-menu LB / RB step As3PadTick) and the game see
//              them exactly like a press of the owner's pad; the real input stays. dwPacketNumber is raised on every
//              change because the game's poll 0x484b70 drops a state whose packet number equals the last one
//              (0x484b95: cmp [ebp+0x890], eax / jne / cmp byte [esp+0x20], 0 / je -> return 0).
//   RealLog  - [Pad] LogReal 1 / 2: one line per real press of A (1) or of every button (2) with the same fields as the
//              simulated line (held ms, Present frames, game clock, polls / polls by the game, index) - to compare a
//              real press with pad.press on the same screen.
//   MainMenu - game.mainmenu: from a level back to the main menu the way the pause menu's QUIT GAME -> "yes" does it:
//              the yes/no dialog's accept (switch [0xfae918] - 1 at 0x77e7c2, table 0x77e97c) case 4 = 0x77e7eb:
//              call 0x483810, [0xfae8dc] = 1, [0xfae8da] = 3, call 0x77e460 (= uigamedata f39: binder 0x7af2ef
//              push 0x7a0eb0 / push 0x27, thunk 0x7a0eb0 jmp 0x77e460). 0x77e460 writes GameTracker+0xb8 = 2
//              (0x77e48a) and, when the pause byte 0xe7f143 is 6, the unpause request bit 0x40000000 (0x77e493). Main
//              state 1 serves +0xb8 != 0 / 8 through the level exit 0x5dab40 (0x5e0055); its case 2 (table 0x5dadec
//              entry 0 = 0x5dac93) sets the front-end state 3 (0x77bbc0(3)) and main state 10 (0x5dacb0). Action 4 comes
//              from script 7 (UIPause) f8 (workspace docs\Befund-Hauptmenue-Schwierigkeit-1111.md section 2).
// Not here: game.quit (core, ends the process), the quick bar's own D-pad (it owns the pad while open - pad.press is
// refused then), TruLink (only the "menu" command reaches these items).
#include "TruMenu_Module.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

namespace trumenu {
namespace {

// ---- sub-module Press ----
struct PadKey { const char *name; WORD mask; int trigger; };   // trigger 1 = LT, 2 = RT (0 = a button bit)
const PadKey kPadKeys[] = {
    {"A", 0x1000, 0}, {"B", 0x2000, 0}, {"X", 0x4000, 0}, {"Y", 0x8000, 0}, {"LB", 0x0100, 0}, {"RB", 0x0200, 0},
    {"LT", 0, 1}, {"RT", 0, 2}, {"Back", 0x0020, 0}, {"View", 0x0020, 0}, {"Start", 0x0010, 0}, {"L3", 0x0040, 0},
    {"R3", 0x0080, 0}, {"DpadUp", 0x0001, 0}, {"Up", 0x0001, 0}, {"DpadDown", 0x0002, 0}, {"Down", 0x0002, 0},
    {"DpadLeft", 0x0004, 0}, {"Left", 0x0004, 0}, {"DpadRight", 0x0008, 0}, {"Right", 0x0008, 0},
};
// the names of the 14 XInput button bits (the real-press log, the answers)
struct PadBit { WORD mask; const char *name; };
const PadBit kPadBitNames[] = {{0x1000, "A"}, {0x2000, "B"}, {0x4000, "X"}, {0x8000, "Y"}, {0x0100, "LB"}, {0x0200, "RB"},
                               {0x0020, "Back"}, {0x0010, "Start"}, {0x0040, "L3"}, {0x0080, "R3"}, {0x0001, "DpadUp"},
                               {0x0002, "DpadDown"}, {0x0004, "DpadLeft"}, {0x0008, "DpadRight"}};
const int kPadBitN = static_cast<int>(_countof(kPadBitNames));
const DWORD kMsDefault = 100, kMsMax = 2000, kGapDefault = 250, kGapMin = 50, kGapMax = 2000;
const DWORD kNoPollMs = 3000;                // no poll of the chosen index within this time: the press ends unseen
const DWORD kRecentPollMs = 2000;            // an index counts as connected when its last poll succeeded this recently
const int kStepMax = 16;
const DWORD kGameClockAddr = 0x00e7f15c;     // the game clock (TruMenu.cpp kGameClock)
const DWORD kErrSuccess = 0;                 // ERROR_SUCCESS of XInputGetState

struct PadStep { WORD mask; BYTE lt, rt; DWORD ms; char name[40]; };
enum PadPhase { kPhIdle = 0, kPhWait, kPhDown, kPhGap };
struct PadRun {
    PadStep steps[kStepMax];
    int n, step, phase;
    DWORD gap, index, published, phaseStart;
    char what[8];                             // "press" / "seq"
    LONG frameFirst, frameLast;
    DWORD clockFirst, clockLast;
    int polls, pollsGame;                     // the current step's polls (down phase)
    DWORD packetFirst;                        // the packet offset when the run began
};
SRWLOCK g_padLockSim = SRWLOCK_INIT;
PadRun g_run = {};                            // guarded by g_padLockSim
volatile LONG g_runActive = 0;                // 1 = g_run holds a run (cheap test in the mixer)
DWORD g_pktAdd[4] = {};                       // game thread only: the packet offset per index (never goes down)
WORD g_lastMix[4] = {};                       // game thread only: the buttons added in the last poll per index
BYTE g_lastMixLt[4] = {}, g_lastMixRt[4] = {};
volatile LONG g_pollOkTick[4] = {};           // GetTickCount of the last successful poll per index (0 = none)
volatile LONG g_pollAnyTick = 0;              // the last poll of any index
char g_padLast[400] = "none yet";             // the last finished simulation (guarded by g_padLockSim)
LONG g_padRuns = 0;

DWORD GameClock() {
    DWORD clock = 0;
    ReadDword(kGameClockAddr, &clock);
    return clock;
}
// "LB+RB" -> mask / triggers; false + why = an unknown name
bool PadParseKeys(const char *text, PadStep *s, char *why, size_t n) {
    memset(s, 0, sizeof(*s));
    char buf[64];
    strncpy_s(buf, sizeof(buf), text, _TRUNCATE);
    char *next = nullptr;
    for (char *tok = strtok_s(buf, "+", &next); tok; tok = strtok_s(nullptr, "+", &next)) {
        const PadKey *key = nullptr;
        for (const PadKey &k : kPadKeys)
            if (!_stricmp(k.name, tok)) key = &k;
        if (!key) {
            Out(why, n, "unknown button '%s' (A B X Y LB RB LT RT Back Start L3 R3 DpadUp DpadDown DpadLeft DpadRight, "
                        "several with +)", tok);
            return false;
        }
        s->mask = static_cast<WORD>(s->mask | key->mask);
        if (key->trigger == 1) s->lt = 255;
        if (key->trigger == 2) s->rt = 255;
    }
    if (!s->mask && !s->lt && !s->rt) { Out(why, n, "no button given"); return false; }
    strncpy_s(s->name, sizeof(s->name), text, _TRUNCATE);
    return true;
}
// "100" -> ms (1 .. 2000); false + why = out of range
bool PadParseMs(const char *text, DWORD *ms, char *why, size_t n) {
    const long v = atol(text);
    if (v < 1 || v > static_cast<long>(kMsMax)) {
        Out(why, n, "duration '%s' out of range (1 .. %lu ms)", text, kMsMax);
        return false;
    }
    *ms = static_cast<DWORD>(v);
    return true;
}
// the lowest index whose last poll succeeded within kRecentPollMs; -1 = none
int PadPickIndex(DWORD now) {
    for (int i = 0; i < 4; ++i) {
        const DWORD t = static_cast<DWORD>(g_pollOkTick[i]);
        if (t && now - t <= kRecentPollMs) return i;
    }
    return -1;
}
// the guards of a new simulation; true + why = refused
bool PadRefused(char *why, size_t n) {
    if (g_qbOpen) { Out(why, n, "not now - TruMenu bar open"); return true; }
    if (g_menuOpen) { Out(why, n, "not now - TruMenu menu open"); return true; }
    if (g_radOpen) { Out(why, n, "not now - TruMenu ring open"); return true; }
    DWORD state = 0;
    if (!ReadDword(kMainState, &state)) { Out(why, n, "not now - main state [0xe7ed60] not readable"); return true; }
    if (state == 2) { Out(why, n, "not now - loading screen (main state 2)"); return true; }
    return false;
}
void PadFinishLocked(const char *how);
// a run whose index was not polled for kNoPollMs ends unseen (also when the game polls no pad at all)
void PadTimeoutLocked(DWORD now) {
    if (!g_runActive || g_run.phase != kPhWait || now - g_run.published < kNoPollMs) return;
    PadFinishLocked("ended unseen: the game did not poll this pad index");
}
// one line per step (the same fields as the real-press line)
void PadStepLine(const PadStep &s, DWORD heldMs) {
    const LONG pkt = static_cast<LONG>(g_pktAdd[g_run.index & 3]);
    Log(1, "[Pad] simulated %s: %lu ms (asked %lu), frames %ld - %ld, game clock %lu - %lu, polls %d (game %d), index %lu, "
        "packet +%ld (%s %d/%d)%s", s.name, heldMs, s.ms, g_run.frameFirst, g_run.frameLast, g_run.clockFirst,
        g_run.clockLast, g_run.polls, g_run.pollsGame, g_run.index, pkt, g_run.what, g_run.step + 1, g_run.n,
        g_run.pollsGame ? "" : " - PadHook was called through another pad hook (TruShadowPower / TruLink outside), "
                                "the game still reads this state");
    Out(g_padLast, sizeof(g_padLast), "%s %s: %lu ms (asked %lu), frames %ld - %ld, polls %d (game %d), index %lu", g_run.what,
        s.name, heldMs, s.ms, g_run.frameFirst, g_run.frameLast, g_run.polls, g_run.pollsGame, g_run.index);
}
void PadFinishLocked(const char *how) {
    if (!g_runActive) return;
    if (how) {
        Log(1, "[Pad] %s %s %s at step %d/%d", g_run.what, g_run.steps[g_run.step].name, how, g_run.step + 1, g_run.n);
        Out(g_padLast, sizeof(g_padLast), "%s %s: %s (step %d/%d)", g_run.what, g_run.steps[g_run.step].name, how,
            g_run.step + 1, g_run.n);
    }
    g_run.phase = kPhIdle;
    InterlockedExchange(&g_runActive, 0);
}
void PadStepDown(DWORD now) {
    g_run.phase = kPhDown;
    g_run.phaseStart = now;
    g_run.frameFirst = g_dpFrame;
    g_run.clockFirst = GameClock();
    g_run.polls = 0;
    g_run.pollsGame = 0;
}
// the step's buttons into the state, one poll counted
void PadApply(PadState *state, bool byGame) {
    const PadStep &s = g_run.steps[g_run.step];
    state->wButtons = static_cast<WORD>(state->wButtons | s.mask);
    if (s.lt > state->bLeftTrigger) state->bLeftTrigger = s.lt;
    if (s.rt > state->bRightTrigger) state->bRightTrigger = s.rt;
    ++g_run.polls;
    if (byGame) ++g_run.pollsGame;
    g_run.frameLast = g_dpFrame;
    g_run.clockLast = GameClock();
}
// the step is over: its line, then the gap or the end
void PadStepUp(DWORD now) {
    PadStepLine(g_run.steps[g_run.step], now - g_run.phaseStart);
    if (g_run.step + 1 >= g_run.n) { PadFinishLocked(nullptr); return; }
    g_run.phase = kPhGap;
    g_run.phaseStart = now;
}
// game thread, the chosen index, a successful poll: the state machine of the run
void PadMixRun(DWORD index, PadState *state, bool byGame, DWORD now) {
    if (index != g_run.index) return;
    if (g_run.phase != kPhWait && (g_qbOpen || g_menuOpen || g_radOpen)) {   // TruMenu took the pad (e.g. L3 + R3)
        PadFinishLocked("stopped: TruMenu bar / menu / ring opened");
        return;
    }
    if (g_run.phase == kPhWait) PadStepDown(now);
    if (g_run.phase == kPhGap) {
        if (now - g_run.phaseStart < g_run.gap) return;
        ++g_run.step;
        PadStepDown(now);
    }
    if (g_run.phase != kPhDown) return;
    const PadStep &s = g_run.steps[g_run.step];
    if (g_run.polls >= 1 && now - g_run.phaseStart >= s.ms) {   // held long enough and seen at least once: release
        PadStepUp(now);
        return;
    }
    PadApply(state, byGame);
}
// the packet offset: raised whenever the added buttons change (press and release), applied to every poll of the index
void PadPacket(DWORD index, PadState *state, WORD before, BYTE ltBefore, BYTE rtBefore, WORD realButtons, BYTE realLt,
               BYTE realRt) {
    const WORD added = static_cast<WORD>(state->wButtons & ~realButtons);
    const BYTE lt = state->bLeftTrigger != realLt ? state->bLeftTrigger : 0;
    const BYTE rt = state->bRightTrigger != realRt ? state->bRightTrigger : 0;
    if (added != before || lt != ltBefore || rt != rtBefore) ++g_pktAdd[index];
    g_lastMix[index] = added;
    g_lastMixLt[index] = lt;
    g_lastMixRt[index] = rt;
    state->dwPacketNumber += g_pktAdd[index];
}

// ---- sub-module RealLog ----
volatile LONG g_logReal = 0;                  // [Pad] LogReal: 0 off, 1 real A, 2 every button
struct RealHold { DWORD start, clockFirst, clockLast; LONG frameFirst, frameLast; int polls, pollsGame; bool down; };
RealHold g_real[4][14] = {};                  // game thread only
void RealLine(int bit, DWORD index, const RealHold &h, DWORD now) {
    Log(1, "[Pad] real %s: %lu ms, frames %ld - %ld, game clock %lu - %lu, polls %d (game %d), index %lu",
        kPadBitNames[bit].name, now - h.start, h.frameFirst, h.frameLast, h.clockFirst, h.clockLast, h.polls, h.pollsGame,
        index);
}
// the real buttons (before the mix): one line at each release
void RealTrack(DWORD index, WORD buttons, bool byGame, DWORD now) {
    const LONG mode = g_logReal;
    for (int b = 0; b < kPadBitN; ++b) {
        if (mode == 1 && kPadBitNames[b].mask != 0x1000) continue;
        RealHold &h = g_real[index][b];
        const bool down = (buttons & kPadBitNames[b].mask) != 0;
        if (down && !h.down) {
            h = RealHold{now, GameClock(), 0, g_dpFrame, 0, 0, 0, true};
        }
        if (down) {
            ++h.polls;
            if (byGame) ++h.pollsGame;
            h.frameLast = g_dpFrame;
            h.clockLast = GameClock();
            continue;
        }
        if (!h.down) continue;
        RealLine(b, index, h, now);
        h.down = false;
    }
}

// ---- sub-module MainMenu ----
typedef void(__cdecl *VoidFn)();
const DWORD kInputReset = 0x00483810;        // dialog case 4, first call (PC only)
const DWORD kBackToMenu = 0x0077e460;        // uigamedata f39
const DWORD kFeEnter = 0x00fae8dc, kFeState = 0x00fae8da;   // case 4 writes 1 / 3 (TU 0x829ca6d9 / 6d3)
const DWORD kPauseByte = 0x00e7f143, kDoneType = 0x00e7f140, kDoneReq = 0x00e7f141, kPauseBits = 0x00e7f0b4;
struct MmCheck { DWORD at; const char *hex; };
const MmCheck kMmChecks[] = {
    // the dialog accept's case 4 up to its call of 0x77e460 (0x77e7fe itself may be redirected by TruDlc2Player
    // [Mission] DialogHoldClear, so it is not checked)
    {0x0077e7eb, "e82050d0ff c605dce8fa0001 c605dae8fa0003"},
    {0x0077e7c2, "83f80a 0f877a010000 ff24857ce97700"},                         // switch [0xfae918] - 1 on table 0x77e97c
    {0x0077e988, "ebe77700"},                                                    // .. entry 3 (action 4) = 0x77e7eb
    {0x0077e460, "e81b01d4ff e8f600d4ff 8b0d20e9fa00 8b01 8b5010 ffd2 e844fcd3ff 8bc8 e81d1fd5ff "
                 "803d43f1e70006 c60540f1e70002 750a 810db4f0e70000000040 c3"},  // f39: stops, +0xb8 = 2, unpause bit
    {0x0077e450, "c605d9e8fa0000 e96405e6ff cccccccc"},                         // .. the function before it ends here
    {0x007a0eb0, "e9abd5fdff"},                                                  // thunk of uigamedata f39 -> 0x77e460
    {0x007af2ef, "68b00e7a00 6a27"},                                             // binder: f39 = 0x7a0eb0
    {0x00483810, "803d782ba00000 7422 803d792ba00000 7519 56 be682ba000"},       // input reset (two objects 0xa02b68..)
    {0x005e0055, "8a86b8000000 84c0 7414 3c08 7410 8b442408 56 50 e8d2aaffff"},  // main state 1 serves +0xb8 (0x5dab40)
    {0x005dac79, "0fbe86b8000000 83c0fe 83f80a 0f8752010000 ff2485ecad5d00"},    // level exit: switch doneType - 2
    {0x005dadec, "93ac5d00"},                                                    // .. doneType 2 -> 0x5dac93
    {0x005dac93, "e8b8a7ffff e8430f1a00 3c02 740a 6a03 e8180f1a00 83c404 8b4c240c 5e c7010a000000"},   // fe 3, state 10
};
bool g_mmOk = false;
char g_mmWhy[96] = "not checked yet";
struct MmWatch { volatile LONG active; DWORD start; BYTE feBefore, pauseBefore; char result[240]; };
MmWatch g_mm = {0, 0, 0, 0, "never requested"};
const DWORD kMmWatchMs = 30000;

void MmChecks() {
    g_mmOk = true;
    Out(g_mmWhy, sizeof(g_mmWhy), "ok (%d byte checks)", static_cast<int>(_countof(kMmChecks)));
    for (const MmCheck &c : kMmChecks) {
        if (HexBytesAt(c.at, c.hex)) continue;
        g_mmOk = false;
        Out(g_mmWhy, sizeof(g_mmWhy), "code differs at 0x%08lx", c.at);
        break;
    }
    Log(g_mmOk ? 1 : 0, "0.23.5 game.mainmenu: byte checks %s", g_mmWhy);
}
// the dialog's case 4 (0x77e7eb) step by step; false = an exception (caught, counted)
bool MmCall() {
    __try {
        reinterpret_cast<VoidFn>(kInputReset)();
        *reinterpret_cast<volatile BYTE *>(kFeEnter) = 1;
        *reinterpret_cast<volatile BYTE *>(kFeState) = 3;
        reinterpret_cast<VoidFn>(kBackToMenu)();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        return false;
    }
    return true;
}
BYTE ByteAt(DWORD address) {
    BYTE v = 0xff;
    ReadByte(address, &v);
    return v;
}
DWORD DwordAt(DWORD address) {
    DWORD v = 0xffffffff;
    ReadDword(address, &v);
    return v;
}
// game thread (gameTick and every poll): one line when the main menu is reached, or after kMmWatchMs
void MmWatchTick() {
    if (!g_mm.active) return;
    const DWORD now = GetTickCount(), state = DwordAt(kMainState);
    const BYTE fe = ByteAt(kFeState);
    const bool reached = state == 10 && fe == 3;
    if (!reached && now - g_mm.start < kMmWatchMs) return;
    InterlockedExchange(&g_mm.active, 0);
    Out(g_mm.result, sizeof(g_mm.result), "%s after %lu ms: main state [0xe7ed60] = %lu, front end [0xfae8da] = %u, "
        "pause bits [0xe7f0b4] = 0x%08lx", reached ? "main menu reached" : "NOT reached", now - g_mm.start, state, fe,
        DwordAt(kPauseBits));
    Log(reached ? 1 : 0, "[MainMenu] game.mainmenu: %s (asked with front end %u, pause byte %u)", g_mm.result, g_mm.feBefore,
        g_mm.pauseBefore);
}
// true + why = refused (the guards of game.mainmenu)
bool MmRefused(DWORD state, char *why, size_t n) {
    if (!g_mmOk) { Out(why, n, "refused: byte checks %s", g_mmWhy); return true; }
    if (state == 2) { Out(why, n, "not now - loading screen (main state 2)"); return true; }
    if (state == 6 || state == 10) {
        Out(why, n, "already in the front end (main state %lu, front end %u)", state, ByteAt(kFeState));
        return true;
    }
    if (state != 1) { Out(why, n, "not in a level (main state %lu)", state); return true; }
    if (!InLevel()) { Out(why, n, "not in a level (no player)"); return true; }
    if (CinematicNow()) { Out(why, n, "not now - a cinematic plays"); return true; }
    const BYTE done = ByteAt(kDoneType), req = ByteAt(kDoneReq);
    if (done || req) {
        Out(why, n, "not now - a level change is pending (GameTracker+0xb8 = %u, +0xb9 = %u)", done, req);
        return true;
    }
    if (g_mm.active) { Out(why, n, "already requested %lu ms ago", GetTickCount() - g_mm.start); return true; }
    return false;
}

// ---- the mixer (PadHook, game thread) ----
void PadMix(DWORD index, PadState *state, DWORD result, bool byGame) {
    if (index > 3) return;
    const DWORD now = GetTickCount();
    InterlockedExchange(&g_pollAnyTick, static_cast<LONG>(now ? now : 1));
    MmWatchTick();
    if (result != kErrSuccess) return;
    InterlockedExchange(&g_pollOkTick[index], static_cast<LONG>(now ? now : 1));
    const WORD realButtons = state->wButtons;
    const BYTE realLt = state->bLeftTrigger, realRt = state->bRightTrigger;
    if (g_logReal) RealTrack(index, realButtons, byGame, now);
    if (g_runActive) {
        AcquireSRWLockExclusive(&g_padLockSim);
        PadTimeoutLocked(now);
        if (g_runActive) PadMixRun(index, state, byGame, now);
        ReleaseSRWLockExclusive(&g_padLockSim);
    }
    if (!g_pktAdd[index] && !g_lastMix[index] && !g_lastMixLt[index] && !g_lastMixRt[index] &&
        state->wButtons == realButtons && state->bLeftTrigger == realLt && state->bRightTrigger == realRt)
        return;                               // nothing simulated on this index yet: the state as it came
    PadPacket(index, state, g_lastMix[index], g_lastMixLt[index], g_lastMixRt[index], realButtons, realLt, realRt);
}

// ---- items ----
// publish a run (TruLink thread); false + why = refused / busy
bool PadPublish(const PadStep *steps, int n, DWORD gap, const char *what, int *picked, char *o, size_t size) {
    if (PadRefused(o, size)) return false;
    const DWORD now = GetTickCount();
    const int index = PadPickIndex(now);
    *picked = index;
    if (index < 0) {
        const DWORD any = static_cast<DWORD>(g_pollAnyTick);
        Out(o, size, "not now - no pad index polled successfully in the last %lu ms (%s)", kRecentPollMs,
            any ? "the game polls, but XInput reports no pad" : "the game polls no pad (PadHook not called yet)");
        return false;
    }
    AcquireSRWLockExclusive(&g_padLockSim);
    PadTimeoutLocked(now);
    if (g_runActive) {
        Out(o, size, "busy - %s %s step %d/%d runs (pad.stop ends it)", g_run.what, g_run.steps[g_run.step].name,
            g_run.step + 1, g_run.n);
        ReleaseSRWLockExclusive(&g_padLockSim);
        return false;
    }
    memset(&g_run, 0, sizeof(g_run));
    memcpy(g_run.steps, steps, sizeof(PadStep) * static_cast<size_t>(n));
    g_run.n = n;
    g_run.gap = gap;
    g_run.index = static_cast<DWORD>(index);
    g_run.published = now;
    g_run.phase = kPhWait;
    strncpy_s(g_run.what, sizeof(g_run.what), what, _TRUNCATE);
    ++g_padRuns;
    InterlockedExchange(&g_runActive, 1);
    ReleaseSRWLockExclusive(&g_padLockSim);
    return true;
}
bool RunPadPress(const char *arg, char *o, size_t n) {
    char buf[96] = "", keys[64] = "", ms[32] = "";
    strncpy_s(buf, sizeof(buf), arg ? arg : "", _TRUNCATE);
    if (sscanf_s(buf, "%63s %31s", keys, static_cast<unsigned>(sizeof(keys)), ms, static_cast<unsigned>(sizeof(ms))) < 1) {
        Out(o, n, "usage: pad.press <button>[+<button>..] [ms 1 .. %lu, default %lu]", kMsMax, kMsDefault);
        return false;
    }
    PadStep step;
    if (!PadParseKeys(keys, &step, o, n)) return false;
    step.ms = kMsDefault;
    if (ms[0] && !PadParseMs(ms, &step.ms, o, n)) return false;
    int index = -1;
    if (!PadPublish(&step, 1, 0, "press", &index, o, n)) return false;
    Log(1, "[Pad] pad.press %s %lu ms queued on index %d", step.name, step.ms, index);
    Out(o, n, "pressing %s for %lu ms on pad index %d (line [Pad] simulated in TruMenu.log; pad.state)", step.name,
        step.ms, index);
    return true;
}
// "RB:150" -> one step; "gap=300" -> the gap
bool PadSeqToken(char *tok, PadStep *steps, int *count, DWORD *gap, char *o, size_t n) {
    if (!_strnicmp(tok, "gap=", 4)) {
        const long v = atol(tok + 4);
        if (v < static_cast<long>(kGapMin) || v > static_cast<long>(kGapMax)) {
            Out(o, n, "gap '%s' out of range (%lu .. %lu ms)", tok + 4, kGapMin, kGapMax);
            return false;
        }
        *gap = static_cast<DWORD>(v);
        return true;
    }
    if (*count >= kStepMax) { Out(o, n, "at most %d steps", kStepMax); return false; }
    char *colon = strchr(tok, ':');
    if (colon) *colon = 0;
    PadStep &s = steps[*count];
    if (!PadParseKeys(tok, &s, o, n)) return false;
    s.ms = kMsDefault;
    if (colon && !PadParseMs(colon + 1, &s.ms, o, n)) return false;
    ++*count;
    return true;
}
bool RunPadSeq(const char *arg, char *o, size_t n) {
    char buf[400];
    strncpy_s(buf, sizeof(buf), arg ? arg : "", _TRUNCATE);
    PadStep steps[kStepMax];
    int count = 0;
    DWORD gap = kGapDefault;
    char *next = nullptr;
    for (char *tok = strtok_s(buf, " \t", &next); tok; tok = strtok_s(nullptr, " \t", &next))
        if (!PadSeqToken(tok, steps, &count, &gap, o, n)) return false;
    if (!count) {
        Out(o, n, "usage: pad.seq <button>[+<button>][:ms] .. (at most %d) [gap=<ms> %lu .. %lu, default %lu]", kStepMax,
            kGapMin, kGapMax, kGapDefault);
        return false;
    }
    int index = -1;
    if (!PadPublish(steps, count, gap, "seq", &index, o, n)) return false;
    Log(1, "[Pad] pad.seq %d steps, gap %lu ms, queued on index %d (%s ..)", count, gap, index, steps[0].name);
    Out(o, n, "sequence of %d presses, %lu ms apart, on pad index %d (lines [Pad] simulated in TruMenu.log; pad.state)",
        count, gap, index);
    return true;
}
bool RunPadStop(const char *, char *o, size_t n) {
    AcquireSRWLockExclusive(&g_padLockSim);
    const bool was = g_runActive != 0;
    if (was) PadFinishLocked("stopped by pad.stop");
    ReleaseSRWLockExclusive(&g_padLockSim);
    Out(o, n, "%s", was ? "stopped (the buttons are released at the next poll)" : "nothing runs");
    return true;
}
void ValPadState(char *o, size_t n) {
    const DWORD now = GetTickCount();
    char run[200] = "idle", polls[120] = "";
    AcquireSRWLockExclusive(&g_padLockSim);
    PadTimeoutLocked(now);
    if (g_runActive && g_run.phase == kPhWait)
        Out(run, sizeof(run), "%s %s waits for a poll of index %lu (%lu ms)", g_run.what, g_run.steps[0].name, g_run.index,
            now - g_run.published);
    else if (g_runActive)
        Out(run, sizeof(run), "%s step %d/%d %s %s (%lu ms), index %lu", g_run.what, g_run.step + 1, g_run.n,
            g_run.steps[g_run.step].name, g_run.phase == kPhDown ? "down" : "gap", now - g_run.phaseStart, g_run.index);
    char last[400];
    strncpy_s(last, sizeof(last), g_padLast, _TRUNCATE);
    ReleaseSRWLockExclusive(&g_padLockSim);
    size_t used = 0;
    for (int i = 0; i < 4; ++i) {
        const DWORD t = static_cast<DWORD>(g_pollOkTick[i]);
        if (!t) continue;
        int w = _snprintf_s(polls + used, sizeof(polls) - used, _TRUNCATE, "%s%d %lu ms ago", used ? ", " : "", i, now - t);
        if (w > 0) used += static_cast<size_t>(w);
    }
    Out(o, n, "%s; last: %s; pad polls ok: %s; LogReal %ld; runs %ld; game.mainmenu: %s", run, last,
        used ? polls : "none yet", static_cast<LONG>(g_logReal), g_padRuns, g_mm.result);
}
void ValPadLast(char *o, size_t n) {
    AcquireSRWLockExclusive(&g_padLockSim);
    strncpy_s(o, n, g_padLast, _TRUNCATE);
    ReleaseSRWLockExclusive(&g_padLockSim);
}
void ValPadLogReal(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_logReal)); }
bool RunPadLogReal(const char *arg, char *o, size_t n) {
    LONG v = g_logReal ? 0 : 1;               // no argument: off <-> A
    if (arg && arg[0]) v = atol(arg);
    if (v < 0 || v > 2) { Out(o, n, "pad.logreal 0 | 1 | 2 (0 off, 1 real A, 2 every button)"); return false; }
    InterlockedExchange(&g_logReal, v);
    IniKeepInt("Pad", "LogReal", v);
    Log(1, "[Pad] LogReal = %ld (%s)", v, v == 2 ? "every real button" : v == 1 ? "real A" : "off");
    Out(o, n, "[Pad] LogReal = %ld (%s)", v, v == 2 ? "every real button" : v == 1 ? "real A" : "off");
    return true;
}
void ValMainMenu(char *o, size_t n) {
    Out(o, n, "checks %s; last: %s%s", g_mmWhy, g_mm.result, g_mm.active ? " (watching)" : "");
}
// game thread (queued item)
bool RunMainMenu(const char *, char *o, size_t n) {
    const DWORD state = DwordAt(kMainState);
    if (MmRefused(state, o, n)) {
        Log(1, "[MainMenu] game.mainmenu refused: %s", o);
        return false;
    }
    g_mm.feBefore = ByteAt(kFeState);
    g_mm.pauseBefore = ByteAt(kPauseByte);
    if (!MmCall()) {
        Out(o, n, "failed: exception in the game's back-to-menu path (caught)");
        Log(0, "[MainMenu] game.mainmenu: exception in 0x483810 / 0x77e460 (caught)");
        return false;
    }
    g_mm.start = GetTickCount();
    Out(g_mm.result, sizeof(g_mm.result), "requested, waiting for main state 10");
    InterlockedExchange(&g_mm.active, 1);
    const DWORD stateNow = DwordAt(kMainState);
    const BYTE feNow = ByteAt(kFeState), doneNow = ByteAt(kDoneType);
    Log(1, "[MainMenu] game.mainmenu: the pause menu's QUIT GAME -> yes path (dialog case 4 0x77e7eb: 0x483810, [0xfae8dc] = 1, "
        "[0xfae8da] = 3, uigamedata f39 0x77e460); before: main state %lu, front end %u, pause byte %u; now: main state "
        "%lu, front end %u, GameTracker+0xb8 = %u", state, g_mm.feBefore, g_mm.pauseBefore, stateNow, feNow, doneNow);
    Out(o, n, "back to the main menu requested (pause menu QUIT GAME -> yes path); before: main state %lu, front end %u, "
        "pause byte %u; now: main state %lu, front end %u, GameTracker+0xb8 = %u - main state 10 follows (line [MainMenu], "
        "menu get game.mainmenu)", state, g_mm.feBefore, g_mm.pauseBefore, stateNow, feNow, doneNow);
    return true;
}

// ---- module calls ----
void PadReadOptions(const char *ini) {
    LONG v = OptInt(ini, "Pad", "LogReal");
    if (v < 0 || v > 2) v = 0;
    InterlockedExchange(&g_logReal, v);
}
void PadStart() {
    MmChecks();
    g_padMix = PadMix;
    Log(1, "0.23.5 module Pad: pad.press / pad.seq mix into PadHook after the real XInputGetState; [Pad] LogReal %ld; "
        "game.mainmenu %s", static_cast<LONG>(g_logReal), g_mmOk ? "ready" : "off (byte checks)");
}
void PadTick() { MmWatchTick(); }
void PadShutdown() {
    g_padMix = nullptr;
    InterlockedExchange(&g_runActive, 0);
}
bool PadItemWhy(const char *id, char *why, size_t n) {
    if (_stricmp(id, "game.mainmenu") || g_mmOk) return false;
    Out(why, n, "sub-module MainMenu: byte checks %s", g_mmWhy);
    return true;
}
void PadModuleState(char *o, size_t n) {
    Out(o, n, "Press %s, RealLog %ld, MainMenu %s", g_runActive ? "runs" : "idle", static_cast<LONG>(g_logReal),
        g_mmOk ? "ok" : g_mmWhy);
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kPadOpts[] = {   TRUMENU_MODULE_TABLE(Pad, OPTS)
    {"Pad", "LogReal", "0", "0.23.5 (PAD1, pad.logreal): 1 = one line [Pad] real A per real press of A, 2 = per press of "
                            "every button (held ms, frames, game clock,\npolls) - the same fields as [Pad] simulated, to "
                            "compare a real press with pad.press; 0 = off"},
};
const Item kPadItems[] = {   TRUMENU_MODULE_TABLE(Pad, ITEMS)
    {"pad.press", "action", "0.23.5 <button>[+<button>..] [ms 1 .. 2000, default 100]: a simulated press of A B X Y LB RB "
                            "LT RT Back Start L3 R3 DpadUp DpadDown DpadLeft DpadRight, mixed into the real pad state in "
                            "PadHook (the game and TruMenu see it like the owner's pad); refused while the TruMenu bar / "
                            "menu / ring is open and on the loading screen", false, ValPadLast, RunPadPress},
    {"pad.seq", "action", "0.23.5 <button>[+<button>][:ms] .. [gap=<ms>]: up to 16 presses one after the other (default "
                          "100 ms each, 250 ms apart), e.g. RB RB RB", false, ValPadLast, RunPadSeq},
    {"pad.stop", "action", "0.23.5: ends pad.press / pad.seq (the buttons are released at the next poll)", false, ValPadLast,
     RunPadStop},
    {"pad.state", "info", "0.23.5: simulation running / idle, the last simulated press (ms, frames, polls by the game), the "
                          "polled pad indexes, [Pad] LogReal, the last game.mainmenu", false, ValPadState, nullptr},
    {"pad.logreal", "int", "0.23.5 [Pad] LogReal <0 | 1 | 2>: 1 = a line per real press of A, 2 = of every button (the same "
                           "fields as the simulated line); no argument = off <-> A", false, ValPadLogReal, RunPadLogReal},
    {"game.mainmenu", "action", "0.23.5: from a level back to the main menu the way the pause menu's QUIT GAME -> yes does "
                                "it (dialog case 4: 0x483810, front end 1 / 3, uigamedata f39 0x77e460 -> GameTracker+0xb8 "
                                "= 2); refused on the loading screen, in a cinematic, in the front end and while a level "
                                "change is pending", true, ValMainMenu, RunMainMenu},
};
const QbRow kPadRows[] = {   TRUMENU_MODULE_TABLE(Pad, ROWS)
    // pad.press / pad.seq have no row: the bar is open while a row runs, and an open bar refuses them (TruLink only)
    {"Pad-Simulation (Claude)", "Pad simulation (Claude)", "-", "pad", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Stand", "State", "pad.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"Simulation abbrechen", "Stop the simulation", "pad.stop", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Echte Tasten ins Log (0 / 1 A / 2 alle)", "Real buttons to the log (0 / 1 A / 2 all)", "pad.logreal", "", kQbAction,
     -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Zur\303\274ck ins Hauptmen\303\274", "Back to the main menu", "game.mainmenu", "", kQbAction, -1, kQcNone, 0, kQbCheat,
     kQfConfirm},
};
const QbHelp kPadHelp[] = {   TRUMENU_MODULE_TABLE(Pad, HELP)
    // (help rows hold at most 60 characters per language)
    {"pad.state", "", "Nur lesen: Simulation, letzter Druck, LogReal|Read only: simulation, last press, LogReal"},
    {"pad.stop", "", "Bricht pad.press / pad.seq ab, Tasten los|Ends pad.press / pad.seq, buttons released"},
    {"pad.logreal", "", "0 aus, 1 echtes A, 2 alle Tasten ins Log|0 off, 1 real A, 2 every button to the log"},
    {"game.mainmenu", "", "Wie Pause > Spiel beenden > Ja: ins Hauptmen\303\274|As pause > quit game > yes: to the main "
                          "menu"},
};
const TmSub kPadSubs[] = {
    {"Press", "Tastendruck simulieren (pad.press, pad.seq)", "Simulated press (pad.press, pad.seq)"},
    {"RealLog", "Echte Tasten ins Log ([Pad] LogReal)", "Real buttons to the log ([Pad] LogReal)"},
    {"MainMenu", "Zur\303\274ck ins Hauptmen\303\274 (game.mainmenu)", "Back to the main menu (game.mainmenu)"},
};
const TmModule kPadModule = {
    "Pad", "Pad-Simulation", "Pad simulation",
    kPadSubs, static_cast<int>(_countof(kPadSubs)),
    kPadOpts, static_cast<int>(_countof(kPadOpts)),
    kPadItems, static_cast<int>(_countof(kPadItems)),
    kPadRows, static_cast<int>(_countof(kPadRows)),
    kPadHelp, static_cast<int>(_countof(kPadHelp)),
    PadReadOptions, PadStart, PadTick, PadShutdown, nullptr, PadItemWhy, PadModuleState,
};
TmRegistrar g_padRegistrar(kPadModule);

}  // namespace trumenu
