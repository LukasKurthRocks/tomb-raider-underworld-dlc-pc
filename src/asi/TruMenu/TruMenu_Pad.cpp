// TruMenu module "Pad" - a simulated pad press over TruLink on the same path as the owner's pad (PAD1, TruMenu 0.23.5);
// interface: TruMenu_Module.h, README "Modules" and "0.23.5".
// Sub-modules:
//   Press    - pad.press <button>[+<button>..] [ms] / pad.seq <button>[:ms] .. [gap=<ms>] / pad.stop / pad.state: the
//              buttons are mixed into the state of the real XInputGetState right after the call (g_padMix in PadHook),
//              so TruMenu's own pad code (menu combo, quick bar, the main-menu LB / RB step As3PadTick) and the game see
//              them exactly like a press of the owner's pad; the real input stays. dwPacketNumber is raised on every
//              change because the game's poll 0x484b70 drops a state whose packet number equals the last one
//              (0x484b95: cmp [ebp+0x890], eax / jne / cmp byte [esp+0x20], 0 / je -> return 0).
//   Stick    - 0.23.6 (PAD2) pad.stick <L|R> <direction|degrees> [ms] [strength %] [+<button>]: a held thumbstick on the
//              same path (sThumbLX / LY or RX / RY replaced while it runs, XInput sign: y > 0 = up), its own slot beside
//              pad.press, so pad.press A works while the stick is held; "+A" presses A from half the hold time for 100 ms
//              while the stick stays. pad.seq knows LS=<dir|deg>[@pct] / RS=.. / LS=off: the stick stays held through
//              the following steps until the next LS= / RS= or the end of the sequence. Why held: the ring (generalbank
//              script 7 "uipause", func 18 +0x397c) reads the left stick of pad 0 every frame (uiscreen f58(0, 1, 0.6, 0)
//              = 0x4b2250: x^2 + y^2 >= 0.6^2 of the scaled stick), turns it into a slot with func 36 (angle
//              atan2(-x, y) of the game's channels 8 / 9; the game negates y, 0x484c9f / 0x484cd1) and, when the stick is
//              back inside 0.6 and no mouse / D-pad move is pending, puts the focus back to the centre (+0x3b14 ..
//              +0x3bb4: m0xa80 = -1, func 23(-1)) - an A after the stick is released hits the centre. The game's D-pad
//              events are ignored in the front end (func 15 +0x2700 "Ignoring default DPAD/Stick behaviour.").
//              pad.state shows the ring's selection m0xa80 ("ring sel"), read from the script data of the screen of
//              script 7 on the UI stack (checked by m0xa70 = 14.0 and m0xa38 = 7.0). 0.23.8 (PAD3): those members are
//              uifloatproperty / uiintproperty objects - read through their value object [[data+X]+4], data =
//              [NsUIScreen+0xc]; pad.stick .. +A! presses A only when ring sel is the slot of the stick's angle.
//   Hold     - 0.23.73 (PADH1) pad.hold <button>[+<button>..] <seconds 1 .. 60> | off: one hold without a release in its
//              own slot (pad.press stops at 2 s, pad.seq's gaps are releases); ends at the time, pad.hold off, pad.stop,
//              TruMenu's bar / menu / ring, a level change / the loading screen; a [Pad] hold line every 5 s.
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
//              0.23.6 (PAD2): the main menu first opens the player-status screen ("Opening Initial Settings screen...",
//              as on the owner's own way); when that script line comes within 3 s of the request, TruMenu presses B once
//              on the pad path (500 ms after the line, as the owner does) and waits for "Closing UIInitialSettings Menu,
//              NOT starting the game..." - then the ring main menu is up. Never A (A on that screen starts a new game).
//              Needs log.script (the script lines); without the line nothing is pressed.
// Not here: game.quit (core, ends the process), the quick bar's own D-pad (it owns the pad while open - pad.press is
// refused then), TruLink (only the "menu" command reaches these items).
#include "TruMenu_Module.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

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

// 0.23.6 (PAD2): a thumbstick held by pad.stick or by a pad.seq step LS= / RS=
struct StickSet {
    BYTE side;                                // 0 = no stick, 1 = left, 2 = right
    BYTE off;                                 // pad.seq LS=off / RS=off: release that side
    SHORT x, y;                               // the XInput values (y > 0 = up)
    short deg, pct;                           // 0 = up, clockwise; 1 .. 100 %
};
struct StickDir { const char *name; int deg; };
const StickDir kStickDirs[] = {{"up", 0},     {"upright", 45},   {"right", 90}, {"downright", 135},
                               {"down", 180}, {"downleft", 225}, {"left", 270}, {"upleft", 315}};
const DWORD kStickMsDefault = 300, kStickMsMax = 3000, kStickBtnMinMs = 250;
const int kStickPctDefault = 100;

struct PadStep { WORD mask; BYTE lt, rt; DWORD ms; char name[40]; StickSet stick; };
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
    StickSet latch[2];                        // 0.23.6: the sticks a pad.seq holds (left, right) until the run ends
};
// 0.23.6 (PAD2): pad.stick - its own slot, so pad.press can run while the stick is held
enum StickBtn { kSbNone = 0, kSbWaits, kSbDown, kSbDone };
struct StickRun {
    StickSet set;
    DWORD ms, index, published, phaseStart;
    int phase;                                // kPhIdle / kPhWait / kPhDown
    PadStep btn;                              // "+A": pressed from ms / 2 for kMsDefault while the stick stays
    int btnState, btnPolls, btnRing;          // StickBtn, polls with the button, ring selection when it went down
    int btnGuard, btnWant, btnChecks;         // 0.23.8 "+A!": only when ring sel == btnWant (the angle's slot); checks
    DWORD btnDown, btnUp;                     // ms after the stick went down
    LONG frameFirst, frameLast;
    DWORD clockFirst, clockLast;
    int polls, pollsGame, ringFirst, ringLast;   // ring selection at the first / last held poll (-2 = no ring)
};
SRWLOCK g_padLockSim = SRWLOCK_INIT;
PadRun g_run = {};                            // guarded by g_padLockSim
volatile LONG g_runActive = 0;                // 1 = g_run holds a run (cheap test in the mixer)
StickRun g_stk = {};                          // 0.23.6: guarded by g_padLockSim
volatile LONG g_stkActive = 0;                // 1 = g_stk holds a run
DWORD g_pktAdd[4] = {};                       // game thread only: the packet offset per index (never goes down)
WORD g_lastMix[4] = {};                       // game thread only: the buttons added in the last poll per index
BYTE g_lastMixLt[4] = {}, g_lastMixRt[4] = {};
ULONGLONG g_lastStk[4] = {};                  // game thread only: the sticks set in the last poll (left low, right high)
ULONGLONG g_pollStk = 0;                      // game thread only: the sticks set in this poll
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
// "100" -> ms (1 .. max: 2000 for buttons, 3000 for a stick); false + why = out of range
bool PadParseMs(const char *text, DWORD max, DWORD *ms, char *why, size_t n) {
    const long v = atol(text);
    if (v < 1 || v > static_cast<long>(max)) {
        Out(why, n, "duration '%s' out of range (1 .. %lu ms)", text, max);
        return false;
    }
    *ms = static_cast<DWORD>(v);
    return true;
}

// ---- sub-module Stick (0.23.6, PAD2) ----
// "L" / "LS" -> 1, "R" / "RS" -> 2, else 0
int StickSide(const char *text) {
    if (!_stricmp(text, "L") || !_stricmp(text, "LS")) return 1;
    if (!_stricmp(text, "R") || !_stricmp(text, "RS")) return 2;
    return 0;
}
// "down" / "167" -> 0 .. 359 degrees (0 = up, clockwise); false + why
bool StickParseDir(const char *text, int *deg, char *why, size_t n) {
    for (const StickDir &d : kStickDirs) {
        if (_stricmp(d.name, text)) continue;
        *deg = d.deg;
        return true;
    }
    char *end = nullptr;
    const long v = strtol(text, &end, 10);
    if (!text[0] || !end || *end || v < -360 || v > 360) {
        Out(why, n, "unknown direction '%s' (up down left right upleft upright downleft downright, or degrees 0 .. 359: "
                    "0 = up, clockwise)", text);
        return false;
    }
    *deg = static_cast<int>((v % 360 + 360) % 360);
    return true;
}
// "80" / "80%" -> 1 .. 100; false + why
bool StickParsePct(const char *text, int *pct, char *why, size_t n) {
    char *end = nullptr;
    const long v = strtol(text, &end, 10);
    if (!text[0] || !end || (*end && strcmp(end, "%")) || v < 1 || v > 100) {
        Out(why, n, "strength '%s' out of range (1 .. 100 %%)", text);
        return false;
    }
    *pct = static_cast<int>(v);
    return true;
}
// degrees + strength -> the XInput values (x > 0 = right, y > 0 = up; never both 0 for 1 % or more)
void StickValues(StickSet *s, int side, int deg, int pct) {
    const double rad = deg * 3.14159265358979323846 / 180.0, r = 32767.0 * pct / 100.0;
    s->side = static_cast<BYTE>(side);
    s->off = 0;
    s->deg = static_cast<short>(deg);
    s->pct = static_cast<short>(pct);
    s->x = static_cast<SHORT>(floor(sin(rad) * r + 0.5));
    s->y = static_cast<SHORT>(floor(cos(rad) * r + 0.5));
}
// "LS=down" / "RS=167@80" / "LS=off" -> a pad.seq stick step (held until the next LS= / RS= or the end of the sequence)
bool PadParseStickToken(char *tok, PadStep *s, char *why, size_t n) {
    memset(s, 0, sizeof(*s));
    const int side = StickSide(tok[0] == 'L' || tok[0] == 'l' ? "L" : "R");
    char *value = tok + 3, *at = strchr(value, '@');
    if (at) *at = 0;
    if (!_stricmp(value, "off")) {
        s->stick.side = static_cast<BYTE>(side);
        s->stick.off = 1;
        Out(s->name, sizeof(s->name), "%cS=off", side == 1 ? 'L' : 'R');
        return true;
    }
    int deg = 0, pct = kStickPctDefault;
    if (!StickParseDir(value, &deg, why, n)) return false;
    if (at && !StickParsePct(at + 1, &pct, why, n)) return false;
    StickValues(&s->stick, side, deg, pct);
    Out(s->name, sizeof(s->name), "%cS=%d@%d", side == 1 ? 'L' : 'R', deg, pct);
    return true;
}
bool IsStickToken(const char *tok) { return !_strnicmp(tok, "LS=", 3) || !_strnicmp(tok, "RS=", 3); }
DWORD StickPack(const StickSet &s) {
    return static_cast<DWORD>(static_cast<WORD>(s.x)) | (static_cast<DWORD>(static_cast<WORD>(s.y)) << 16);
}
// a held stick into the state (replaces the real stick of that side) and into this poll's packet signature
void StickPut(PadState *state, const StickSet &s) {
    if (!s.side || s.off) return;
    const ULONGLONG pack = StickPack(s);
    if (s.side == 1) {
        state->sThumbLX = s.x;
        state->sThumbLY = s.y;
        g_pollStk = (g_pollStk & 0xffffffff00000000ull) | pack;
        return;
    }
    state->sThumbRX = s.x;
    state->sThumbRY = s.y;
    g_pollStk = (g_pollStk & 0xffffffffull) | (pack << 32);
}

// ---- the ring's selection (generalbank script 7 "uipause", main menu and pause menu) ----
const DWORD kUiStackHead = 0x00cdc9fc, kUiListEnd = 0x00cdcc3c;   // the UI stack (core UiStackHas, 0x5a9ba0)
const WORD kRingScript = 7;
const DWORD kRingSel = 0xa80, kRingSub = 0xa88;   // m0xa80 = the stick's / focus index (func 18), m0xa88 = sub-ring
const DWORD kRingHalf = 0xa38, kRingAll = 0xa70;  // m0xa38 = 7.0 (slots), m0xa70 = 14.0 (positions), set by func 0
const DWORD kFloat7 = 0x40e00000, kFloat14 = 0x41600000;
// 0.23.8 (PAD3, static; live 2026-12-08 02:32:15 "layout check failed" with the right screen): the four members are not
// plain words. Script 7's member table types them 8:139 uifloatproperty (m0xa38, m0xa70) and 8:138 uiintproperty
// (m0xa80, m0xa88), 8 bytes each (registered 0x7aa9f9 / 0x7aab48: size 8, align 4). Such a member is {+0 value object
// (0 until the first get / set), +4 byte}; the value object is {+0 vtable, +4 value}: get 0x4bf940 = fld [[member]+4],
// 0x4c0170 = mov eax, [[member]+4]; value ctors 0x5ac600 (vtable 0x851e58, float) / 0x5ac630 (0x851e84, int). The
// member data itself is [NsUIScreen+0xc]: the interpreter 0x57ce50 takes self data = [[frame+4]+0xc] (0x57ce76) for
// op0c .. op10 (0x57cf6b: [esp+0x18] + operand), the same object whose +8 is the ScriptType.
const DWORD kPropFloatVt = 0x00851e58, kPropIntVt = 0x00851e84;
// 0.23.7 (GR3, live 2026-12-08 01:31:49 "no screen of script 7 on the UI stack" while the ring was up): 0.23.6 read the
// script id as WORD [[[screen+0x240]+8]+8] + 0x14 - the ScriptType ctor overwrites that word with the type itself
// (0x57850f, workspace docs\Befund-HN2-0612.md), so it never matched. Now: the screen's ScriptType (core
// ScreenIsScript) against the resident script 7; the NsUIScreen +0x240 then holds the data block at [so+0xc].
const DWORD kUiVisibleHead = 0x00cdc9e0;          // the visible list (0x5a9b40 walks it first; nodes {next, screen})
DWORD RingScreenObj(DWORD screen) {
    DWORD so = 0;
    if (!ScreenIsScript(screen, kRingScript) || !ReadDword(screen + 0x240, &so)) return 0;
    return so;
}
// 0.23.8 (PAD3): one uifloatproperty / uiintproperty member at data + off: its value object (checked by vtable) and value
bool RingProp(DWORD data, DWORD off, DWORD vt, DWORD *obj, DWORD *value) {
    DWORD v = 0;
    *obj = 0;
    *value = 0;
    if (!data || !ReadDword(data + off, obj) || !*obj) return false;
    return ReadDword(*obj, &v) && v == vt && ReadDword(*obj + 4, value);
}
// one list {next, screen} up to the end node: the first ring screen (0 = none); *count = screens seen
DWORD RingFindIn(DWORD head, int *count) {
    DWORD node = 0, end = 0;
    *count = 0;
    if (!ReadDword(head, &node) || !ReadDword(kUiListEnd, &end)) return 0;
    for (int i = 0; node && node != end && i < 256; ++i) {
        DWORD screen = 0, next = 0;
        if (!ReadDword(node + 4, &screen) || !ReadDword(node, &next)) return 0;
        node = next;
        ++*count;
        if (screen && RingScreenObj(screen)) return screen;
    }
    return 0;
}
// 0.23.8 (PAD3): everything one lookup saw - the check line logs all of it
struct RingLook {
    DWORD screen, so, data;                   // ScriptUIScreen, its NsUIScreen (+0x240), the member data [so+0xc]
    DWORD allObj, all, halfObj, half;         // m0xa70 / m0xa38: value object and raw float bits
    DWORD selObj, sel, subObj, sub;           // m0xa80 / m0xa88: value object and int
    bool layout, selOk, subOk;                // layout = 14.0 / 7.0 found; selOk / subOk = the int value objects
    const char *where, *base;
    int onStack, visible;
};
float RingFloat(DWORD bits) {
    float f = 0.0f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}
// the check line (0.23.7, all values 0.23.8): once per change of what the lookup found
struct RingSeen { DWORD screen, type, data; const char *base; };
RingSeen g_ringSeen = {1, 0, 0, nullptr};         // screen 1 = nothing logged yet
void RingNote(const RingLook &r) {
    const DWORD type = S5ScriptObject(kRingScript);
    if (r.screen == g_ringSeen.screen && type == g_ringSeen.type && r.data == g_ringSeen.data && r.base == g_ringSeen.base)
        return;
    g_ringSeen = {r.screen, type, r.data, r.base};
    Log(1, "[Pad] ring lookup: script %u = ScriptType 0x%08lx; %s screen 0x%08lx (%s; UI stack %d screens, visible list %d), "
           "NsUIScreen 0x%08lx, data [so+0xc] 0x%08lx, m0xa70 obj 0x%08lx = %.2f (0x%08lx), m0xa38 obj 0x%08lx = %.2f "
           "(0x%08lx), m0xa80 obj 0x%08lx = %ld, m0xa88 obj 0x%08lx = %ld; %s, ring sel %ld", kRingScript, type,
        r.screen ? "found" : "no", r.screen, r.where, r.onStack, r.visible, r.so, r.data, r.allObj,
        static_cast<double>(RingFloat(r.all)), r.all, r.halfObj, static_cast<double>(RingFloat(r.half)), r.half, r.selObj,
        static_cast<LONG>(r.sel), r.subObj, static_cast<LONG>(r.sub), r.base, r.selOk ? static_cast<LONG>(r.sel) : -2L);
}
// the ring screen: on the UI stack, else on the visible list; member data [so+0xc]; m0xa70 = 14.0 and m0xa38 = 7.0
// through their value objects, then m0xa80 / m0xa88 the same way (0.23.8)
void RingLookup(RingLook *r) {
    memset(r, 0, sizeof(*r));
    r->where = "UI stack";
    r->screen = RingFindIn(kUiStackHead, &r->onStack);
    if (!r->screen) {
        r->where = "visible list, not on the UI stack";
        r->screen = RingFindIn(kUiVisibleHead, &r->visible);
    }
    r->so = r->screen ? RingScreenObj(r->screen) : 0;
    if (!r->so) {
        r->base = S5ScriptObject(kRingScript) ? "no screen of script 7 on the UI stack / visible list" :
                                                "script 7 not resident";
        r->where = "-";
    } else if (!ReadDword(r->so + 0xc, &r->data) || !r->data) {
        r->base = "no member data ([so+0xc] = 0)";
    } else {
        const bool all = RingProp(r->data, kRingAll, kPropFloatVt, &r->allObj, &r->all) && r->all == kFloat14;
        const bool half = RingProp(r->data, kRingHalf, kPropFloatVt, &r->halfObj, &r->half) && r->half == kFloat7;
        r->layout = all && half;
        r->base = r->layout ? "[so+0xc] layout ok (m0xa70 = 14.0, m0xa38 = 7.0)" :
                              "layout check failed (m0xa70 / m0xa38 value objects)";
    }
    if (r->layout) {
        r->selOk = RingProp(r->data, kRingSel, kPropIntVt, &r->selObj, &r->sel);
        r->subOk = RingProp(r->data, kRingSub, kPropIntVt, &r->subObj, &r->sub);
    }
    RingNote(*r);
}
// the selection m0xa80 (-1 = centre), -2 = no ring
int RingSel() {
    RingLook r;
    RingLookup(&r);
    return r.selOk ? static_cast<int>(r.sel) : -2;
}
// 0.23.8 (PAD3): the slot func 36 (script 7 +0xa194 .. +0xa610) picks for a stick angle. XInput degrees (0 = up,
// clockwise) -> the game's angle a = atan2(-x, y) with y down = deg - 180 (180 = up, positive = left, 0 = down);
// s = 180 / 7 (m0xa48 = pi / m0xa38). a >= 0: a > 180 - s/2 -> 1, a <= s/2 -> 7, else k (2 .. 7) with
// 180 - k*s + s/2 < a <= 180 - (k-1)*s + s/2; a < 0: a <= -180 + s/2 -> 1, else the first k with a < -180 + k*s -> k + 7
int RingSlotOfDeg(int deg) {
    const double s = 180.0 / 7.0, a = (deg % 360 + 360) % 360 - 180.0;
    if (a >= 0) {
        if (a > 180.0 - s / 2) return 1;
        if (a <= s / 2) return 7;
        for (int k = 2; k <= 7; ++k)
            if (180.0 - k * s + s / 2 < a && a <= 180.0 - (k - 1) * s + s / 2) return k;
        return -1;
    }
    if (a <= -180.0 + s / 2) return 1;
    for (int k = 1; k <= 7; ++k)
        if (a < -180.0 + k * s) return k + 7;
    return -1;
}
// 0.23.20 (TL1, pad.ring): the stick angle for each position = the middle of the sector func 36 gives it (RingSlotOfDeg).
// The 14 symbols stand on k x 360 / 14 (live 2026-12-09, references\2026-12-09_Ring), but the sectors of the right half
// (8 .. 13) and 14 lie half a slot before their symbols: position 7 + k takes (k - 1) x s .. k x s (k = 1: s / 2 .. s),
// so the symbol angle itself already selects the next position (live 2026-12-09 12:32 - 12:33: 18 deg -> 8, 26 deg -> 9,
// 51 deg -> 9, 77 deg -> 10, 10 deg -> 1, all as RingSlotOfDeg). Positions 1 .. 6 are centred on their symbols, 7
// takes 180 .. 218.6 (symbol 205.7). Index = position (0 unused).
const int kRingDeg[15] = {-1, 0, 334, 309, 283, 257, 231, 206, 19, 39, 64, 90, 116, 141, 167};
// every pad.ring angle lies in its position's sector (RingSlotOfDeg); the count of misses (0 = ok, start line)
int RingDegMisses() {
    int misses = 0;
    for (int pos = 1; pos <= 14; ++pos) misses += RingSlotOfDeg(kRingDeg[pos]) == pos ? 0 : 1;
    return misses;
}
const char *RingName(int sel) {
    switch (sel) {
    case -2: return "no ring";
    case -1: return "centre";
    case 1: return "slot 1 top (Lara)";
    case 2: return "slot 2 (options)";
    case 3: return "slot 3 (load)";
    case 4: return "slot 4 (save)";
    case 5: return "slot 5 (audio / video)";
    case 6: return "slot 6 (extras)";
    case 7: return "slot 7 (DLC)";
    case 14: return "position 14 bottom (quit)";
    default: return sel >= 8 && sel <= 13 ? "sub-ring position" : "?";
    }
}
void RingText(char *o, size_t n) {
    RingLook r;
    RingLookup(&r);
    if (!r.selOk) {
        Out(o, n, "ring sel - (%s; screen 0x%08lx, data 0x%08lx, m0xa80 obj 0x%08lx)", r.base, r.screen, r.data, r.selObj);
        return;
    }
    Out(o, n, "ring sel %ld (%s), sub-ring %ld, data 0x%08lx %s", static_cast<LONG>(r.sel),
        RingName(static_cast<int>(r.sel)), r.subOk ? static_cast<LONG>(r.sub) : -2L, r.data, r.base);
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
    const StickSet &stick = g_run.steps[g_run.step].stick;
    if (stick.side) g_run.latch[stick.side - 1] = stick;   // 0.23.6: LS= / RS= holds from here on (LS=off releases)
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
// the down phase of a step: held long enough and seen at least once -> release, else the buttons into the state
void PadDownPoll(PadState *state, bool byGame, DWORD now) {
    const PadStep &s = g_run.steps[g_run.step];
    if (g_run.polls >= 1 && now - g_run.phaseStart >= s.ms) {
        PadStepUp(now);
        return;
    }
    PadApply(state, byGame);
}
// game thread, the chosen index, a successful poll: the state machine of the run
void PadMixRun(DWORD index, PadState *state, bool byGame, DWORD now) {
    if (index != g_run.index) return;
    if (g_run.phase != kPhWait && (g_qbOpen || g_menuOpen || g_radOpen)) {   // TruMenu took the pad (e.g. L3 + R3)
        PadFinishLocked("stopped: TruMenu bar / menu / ring opened");
        return;
    }
    if (g_run.phase == kPhWait) PadStepDown(now);
    if (g_run.phase == kPhGap && now - g_run.phaseStart >= g_run.gap) {
        ++g_run.step;
        PadStepDown(now);
    }
    if (g_run.phase == kPhDown) PadDownPoll(state, byGame, now);
    if (!g_runActive) return;                 // the last step ended: buttons and sticks are released in this poll
    StickPut(state, g_run.latch[0]);          // 0.23.6: a pad.seq stick stays held through gaps and later steps
    StickPut(state, g_run.latch[1]);
}
// the packet offset: raised whenever the added buttons change (press and release), applied to every poll of the index
void PadPacket(DWORD index, PadState *state, WORD before, BYTE ltBefore, BYTE rtBefore, WORD realButtons, BYTE realLt,
               BYTE realRt) {
    const WORD added = static_cast<WORD>(state->wButtons & ~realButtons);
    const BYTE lt = state->bLeftTrigger != realLt ? state->bLeftTrigger : 0;
    const BYTE rt = state->bRightTrigger != realRt ? state->bRightTrigger : 0;
    if (added != before || lt != ltBefore || rt != rtBefore || g_pollStk != g_lastStk[index]) ++g_pktAdd[index];
    g_lastMix[index] = added;
    g_lastMixLt[index] = lt;
    g_lastMixRt[index] = rt;
    g_lastStk[index] = g_pollStk;             // 0.23.6: a stick set / changed / released raises it too
    state->dwPacketNumber += g_pktAdd[index];
}

// ---- pad.stick's run (0.23.6, PAD2; game thread under g_padLockSim) ----
void StickFinishLocked(const char *how) {
    if (!g_stkActive) return;
    if (how) {
        Log(1, "[Pad] stick %c %d\xc2\xb0 %s", g_stk.set.side == 1 ? 'L' : 'R', g_stk.set.deg, how);
        Out(g_padLast, sizeof(g_padLast), "stick %c %d deg: %s", g_stk.set.side == 1 ? 'L' : 'R', g_stk.set.deg, how);
    }
    g_stk.phase = kPhIdle;
    InterlockedExchange(&g_stkActive, 0);
}
void StickTimeoutLocked(DWORD now) {
    if (!g_stkActive || g_stk.phase != kPhWait || now - g_stk.published < kNoPollMs) return;
    StickFinishLocked("ended unseen: the game did not poll this pad index");
}
void StickDown(DWORD now) {
    g_stk.phase = kPhDown;
    g_stk.phaseStart = now;
    g_stk.frameFirst = g_dpFrame;
    g_stk.clockFirst = GameClock();
    g_stk.ringFirst = RingSel();
}
// "+A": down from ms / 2 (the stick has been held for a while), up after kMsDefault and at least one poll
void StickButton(PadState *state, DWORD held) {
    if (g_stk.btnState == kSbNone || g_stk.btnState == kSbDone) return;
    if (g_stk.btnState == kSbWaits && held < g_stk.ms / 2) return;
    if (g_stk.btnState == kSbWaits) {
        g_stk.btnRing = RingSel();
        if (g_stk.btnGuard) ++g_stk.btnChecks;
        if (g_stk.btnGuard && g_stk.btnRing != g_stk.btnWant) return;   // 0.23.8 "+A!": wait for the ring
        g_stk.btnState = kSbDown;
        g_stk.btnDown = held;
    }
    if (g_stk.btnPolls >= 1 && held - g_stk.btnDown >= kMsDefault) {
        g_stk.btnState = kSbDone;
        g_stk.btnUp = held;
        return;
    }
    const PadStep &b = g_stk.btn;
    state->wButtons = static_cast<WORD>(state->wButtons | b.mask);
    if (b.lt > state->bLeftTrigger) state->bLeftTrigger = b.lt;
    if (b.rt > state->bRightTrigger) state->bRightTrigger = b.rt;
    ++g_stk.btnPolls;
}
// the stick is released: one line with the same fields as [Pad] simulated, plus the values and the ring selection
void StickUp(DWORD now) {
    char btn[160] = "";
    if (g_stk.btnState == kSbWaits && !g_stk.btnGuard)
        Out(btn, sizeof(btn), ", +%s NOT pressed (no poll after half the hold time)", g_stk.btn.name);
    if (g_stk.btnState == kSbWaits && g_stk.btnGuard)   // 0.23.8 (PAD3)
        Out(btn, sizeof(btn), ", +%s! NOT pressed: ring sel %d, wanted %d (%d checks from half the hold time)",
            g_stk.btn.name, g_stk.btnRing, g_stk.btnWant, g_stk.btnChecks);
    if (g_stk.btnState == kSbDone)
        Out(btn, sizeof(btn), ", +%s%s at %lu - %lu ms (ring sel %d when it went down%s), %d polls", g_stk.btn.name,
            g_stk.btnGuard ? "!" : "", g_stk.btnDown, g_stk.btnUp, g_stk.btnRing,
            g_stk.btnGuard ? ", wanted it" : "", g_stk.btnPolls);
    const LONG pkt = static_cast<LONG>(g_pktAdd[g_stk.index & 3]);
    Log(1, "[Pad] simulated stick %c %d\xc2\xb0 %d%%: %lu ms (asked %lu), x %d y %d, frames %ld - %ld, game clock %lu - %lu, "
        "polls %d (game %d), index %lu, packet +%ld (stick 1/1), ring sel %d -> %d%s", g_stk.set.side == 1 ? 'L' : 'R',
        g_stk.set.deg, g_stk.set.pct, now - g_stk.phaseStart, g_stk.ms, g_stk.set.x, g_stk.set.y, g_stk.frameFirst,
        g_stk.frameLast, g_stk.clockFirst, g_stk.clockLast, g_stk.polls, g_stk.pollsGame, g_stk.index, pkt, g_stk.ringFirst,
        g_stk.ringLast, btn);
    Out(g_padLast, sizeof(g_padLast), "stick %c %d deg %d%%: %lu ms (asked %lu), polls %d (game %d), index %lu, ring sel "
        "%d -> %d%s", g_stk.set.side == 1 ? 'L' : 'R', g_stk.set.deg, g_stk.set.pct, now - g_stk.phaseStart, g_stk.ms,
        g_stk.polls, g_stk.pollsGame, g_stk.index, g_stk.ringFirst, g_stk.ringLast, btn);
    StickFinishLocked(nullptr);
}
// game thread, the chosen index, a successful poll: hold the stick (and the "+" button) for g_stk.ms
void StickMixRun(DWORD index, PadState *state, bool byGame, DWORD now) {
    if (index != g_stk.index) return;
    if (g_stk.phase != kPhWait && (g_qbOpen || g_menuOpen || g_radOpen)) {
        StickFinishLocked("stopped: TruMenu bar / menu / ring opened");
        return;
    }
    if (g_stk.phase == kPhWait) StickDown(now);
    const DWORD held = now - g_stk.phaseStart;
    if (g_stk.polls >= 1 && held >= g_stk.ms && g_stk.btnState != kSbDown) {
        StickUp(now);
        return;
    }
    StickPut(state, g_stk.set);
    StickButton(state, held);
    ++g_stk.polls;
    if (byGame) ++g_stk.pollsGame;
    g_stk.frameLast = g_dpFrame;
    g_stk.clockLast = GameClock();
    g_stk.ringLast = RingSel();
}

// ---- 0.23.37 (TRV1c): the left stick held for module Story's walk (core g_padSteer) ----
// portal.go / trigger.go walk Lara with the stick (a position write is no movement for the engine, TRV1b). The caller
// turns the angle every frame; the stick stays on the index picked at the start until the caller releases it (pct 0),
// pad.stop, TruMenu's bar / menu / ring opens, or no call came for kSteerStaleMs (job ended, module Story off) - then
// it is released in that poll. pad.seq / pad.stick are mixed after it (theirs win). One [Pad] line at the start and
// one at the end.
const DWORD kSteerStaleMs = 400;
struct SteerRun { StickSet set; DWORD index, start, last; LONG polls, pollsGame; };
SteerRun g_steer = {};                        // guarded by g_padLockSim
volatile LONG g_steerActive = 0;
void SteerEndLocked(const char *how, DWORD now) {
    if (!g_steerActive) return;
    Log(1, "[Pad] steer (module Story) ended: %s - %lu ms, polls %ld (game %ld), last left stick %d\xc2\xb0 %d%%, index %lu",
        how, now - g_steer.start, g_steer.polls, g_steer.pollsGame, g_steer.set.deg, g_steer.set.pct, g_steer.index);
    InterlockedExchange(&g_steerActive, 0);
}
void SteerMixRun(DWORD index, PadState *state, bool byGame, DWORD now) {
    if (now - g_steer.last > kSteerStaleMs) {
        SteerEndLocked("no call from module Story for 400 ms", now);
        return;
    }
    if (g_qbOpen || g_menuOpen || g_radOpen) {
        SteerEndLocked("stopped: TruMenu bar / menu / ring opened", now);
        return;
    }
    if (index != g_steer.index) return;
    StickPut(state, g_steer.set);
    ++g_steer.polls;
    if (byGame) ++g_steer.pollsGame;
}

// ---- sub-module Hold (0.23.73, PADH1): pad.hold <button>[+<button>..] <seconds 1 .. 60> | off ----
// One continuous hold for long scenes (M10: the shadow power held while its blur runs, videos with the power): pad.press
// stops at 2 s and every gap of pad.seq is a release (TMF1 live 2026-12-12 06:26: [Power] ON / off every ~2 s). Own slot
// beside pad.press / pad.seq / pad.stick, so pad.press A works while LB+RB are held (the buttons are ORed: the set that
// TruShadowPower sees through TruMenuPadSim changes, it never drops to 0). From the first poll of the picked index the
// buttons go into every successful poll of it, so g_lastMix (TruMenuPadSim) carries them the whole time and the packet
// number moves only at the start and at the end. Ends: the time, pad.hold off, pad.stop, TruMenu's bar / menu / ring
// opening, a level change (TmLevelChange: GameTracker+0xb9 request, main state 9 / 2, save.load), the main state leaving
// the one at the request (game.mainmenu: 1 -> 10), the loading screen coming up (StLoadScreen 0 / -1 -> 1, also the
// death reload in main state 1), a new load begun by module Loading (its counter; module off = not checked), no poll of
// the index for 3 s. One [Pad] line at the request, one at the first poll, one every 5 s, one at the end with the reason;
// a refused pad.hold logs one line.
const DWORD kHoldSecMax = 60, kHoldLineMs = 5000;
struct HoldRun {
    PadStep btn;                              // the buttons (mask, triggers, name); btn.ms = the hold time
    DWORD index, published, start, lastPoll, nextLine;   // start = the first poll with the buttons
    DWORD stateAt;                            // the main state at the request
    int loadAt;                               // StLoadScreen at the request (1 shown, 0 off, -1 unknown)
    LONG loadsAt;                             // module Loading's load counter at the request (-1 = no module)
    LONG serial;                              // one per request (a scene check never ends a newer hold)
    int phase;                                // kPhIdle / kPhWait / kPhDown
    LONG polls, pollsGame;
};
HoldRun g_hold = {};                          // guarded by g_padLockSim
volatile LONG g_holdActive = 0;               // 1 = g_hold holds a run (cheap test in the mixer)
LONG g_holdSerial = 0;                        // guarded by g_padLockSim
volatile LONG g_holdMissing = 0;              // polls whose TruMenuPadSim lacked a held button the real pad did not hold
char g_holdLast[240] = "none yet";            // the last ended hold (guarded by g_padLockSim)
int StLoadScreen();                           // sub-module Status, below
double HoldSec(DWORD ms) { return static_cast<double>(ms) / 1000.0; }
// module Loading's count of loads begun; -1 = module Loading not there / off
LONG HoldLoads() {
    if (!g_loadState) return -1;
    LONG loads = 0;
    DWORD endAt = 0;
    char kind[64] = "";
    g_loadState(&loads, &endAt, kind, sizeof(kind));
    return loads;
}
void HoldEndLocked(const char *how, DWORD now) {
    if (!g_holdActive) return;
    const DWORD held = g_hold.phase == kPhDown ? now - g_hold.start : 0;
    const LONG missing = g_holdMissing;
    Log(1, "[Pad] hold %s ended after %.1f s of %lu s: %s - polls %ld (game %ld), polls without the buttons in "
        "TruMenuPadSim %ld, index %lu (released in this poll)", g_hold.btn.name, HoldSec(held), g_hold.btn.ms / 1000, how,
        g_hold.polls, g_hold.pollsGame, missing, g_hold.index);
    Out(g_holdLast, sizeof(g_holdLast), "hold %s: %.1f s of %lu s, %s (polls %ld, game %ld, without the buttons %ld)",
        g_hold.btn.name, HoldSec(held), g_hold.btn.ms / 1000, how, g_hold.polls, g_hold.pollsGame, missing);
    g_hold.phase = kPhIdle;
    InterlockedExchange(&g_holdActive, 0);
}
// a hold that waits for its first poll ends unseen after kNoPollMs; a held one ends when its index was not polled for
// kNoPollMs (the game stopped polling, e.g. while it loads)
void HoldTimeoutLocked(DWORD now) {
    if (!g_holdActive) return;
    if (g_hold.phase == kPhWait && now - g_hold.published >= kNoPollMs)
        HoldEndLocked("ended unseen: the game did not poll this pad index", now);
    else if (g_hold.phase == kPhDown && now - g_hold.lastPoll >= kNoPollMs)
        HoldEndLocked("ended: no poll of this pad index for 3 s (loading?)", now);
}
// why the game left the scene of the request (true + why); game thread, outside g_padLockSim (StLoadScreen and
// g_loadState take their own locks)
bool HoldSceneEnds(const HoldRun &h, char *why, size_t n) {
    char lc[160] = "";
    if (TmLevelChange(lc, sizeof(lc))) { Out(why, n, "level change (%s)", lc); return true; }
    DWORD state = 0;
    if (ReadDword(kMainState, &state) && state != h.stateAt) {
        Out(why, n, "level change (main state %lu -> %lu)", h.stateAt, state);
        return true;
    }
    if (StLoadScreen() == 1 && h.loadAt != 1) { Out(why, n, "loading screen shown"); return true; }
    const LONG loads = HoldLoads();
    if (loads < 0 || h.loadsAt < 0 || loads == h.loadsAt) return false;
    Out(why, n, "level change (module Loading: load %ld began)", loads);
    return true;
}
// the scene check of the running hold: its serial + why, or why = "" (goes on)
void HoldSceneCheck(char *why, size_t n, LONG *serial) {
    why[0] = 0;
    AcquireSRWLockExclusive(&g_padLockSim);
    const HoldRun h = g_hold;
    const bool active = g_holdActive != 0;
    ReleaseSRWLockExclusive(&g_padLockSim);
    if (!active) return;
    *serial = h.serial;
    if (!HoldSceneEnds(h, why, n)) why[0] = 0;
}
// the first poll of the index: the buttons go down
void HoldDown(bool byGame, DWORD now) {
    g_hold.phase = kPhDown;
    g_hold.start = now;
    g_hold.lastPoll = now;
    g_hold.nextLine = kHoldLineMs;
    Log(1, "[Pad] hold %s %lu s: down at the first poll of index %lu (%s, %lu ms after the request), main state %lu, "
        "loading screen %d, loads %ld - ends at the time, pad.hold off / pad.stop, a level change / loading screen, "
        "TruMenu's bar / menu / ring", g_hold.btn.name, g_hold.btn.ms / 1000, g_hold.index,
        byGame ? "called by the game" : "PadHook called through another pad hook", now - g_hold.published, g_hold.stateAt,
        g_hold.loadAt, g_hold.loadsAt);
}
// every 5 s while held: one short state line
void HoldStateLine(DWORD held) {
    const DWORD index = g_hold.index & 3;
    Log(1, "[Pad] hold %s: %.1f s of %lu s, polls %ld (game %ld), TruMenuPadSim 0x%04x, polls without the buttons %ld, "
        "packet +%lu, index %lu", g_hold.btn.name, HoldSec(held), g_hold.btn.ms / 1000, g_hold.polls, g_hold.pollsGame,
        g_lastMix[index], static_cast<LONG>(g_holdMissing), g_pktAdd[index], g_hold.index);
}
// game thread, a successful poll: the hold's buttons into the state; returns the buttons put in (0 = none this poll)
WORD HoldMixRun(DWORD index, PadState *state, bool byGame, DWORD now) {
    if (index != g_hold.index) return 0;
    if (g_qbOpen || g_menuOpen || g_radOpen) {   // TruMenu took the pad (e.g. L3 + R3)
        HoldEndLocked("stopped: TruMenu bar / menu / ring opened", now);
        return 0;
    }
    if (g_hold.phase == kPhWait) HoldDown(byGame, now);
    const DWORD held = now - g_hold.start;
    if (held >= g_hold.btn.ms) {
        HoldEndLocked("time is up", now);
        return 0;
    }
    const PadStep &b = g_hold.btn;
    state->wButtons = static_cast<WORD>(state->wButtons | b.mask);
    if (b.lt > state->bLeftTrigger) state->bLeftTrigger = b.lt;
    if (b.rt > state->bRightTrigger) state->bRightTrigger = b.rt;
    ++g_hold.polls;
    if (byGame) ++g_hold.pollsGame;
    g_hold.lastPoll = now;
    if (held >= g_hold.nextLine) {
        HoldStateLine(held);
        g_hold.nextLine += kHoldLineMs;
    }
    return b.mask;
}
// after PadPacket: TruMenuPadSim (g_lastMix) must carry every held button the real pad does not hold itself
void HoldVerify(DWORD index, WORD mask, WORD realButtons) {
    if (!mask || ((g_lastMix[index] | realButtons) & mask) == mask) return;
    InterlockedIncrement(&g_holdMissing);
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

// 0.23.6 (PAD2): the player-status screen after game.mainmenu - B once, as the owner closes it (never A)
enum MbPhase { kMbIdle = 0, kMbWaitOpen, kMbPressSoon, kMbWaitClose };
struct MbWatch { volatile LONG phase; DWORD start; char result[200]; };
MbWatch g_mb = {kMbIdle, 0, "not requested"};
const DWORD kMbOpenMs = 3000;                 // the opening line must come this soon after game.mainmenu
const DWORD kMbDelayMs = 500;                 // B this long after the opening line (the owner: ~900 ms)
const DWORD kMbTryMs = 3000;                  // a refused B ("not now") is tried again this long
const DWORD kMbCloseMs = 5000;                // the closing line must come this soon after B
const char kMbOpenLine[] = "Opening Initial Settings screen...";
const char kMbCloseLine[] = "Closing UIInitialSettings Menu, NOT starting the game...";
bool PadPublish(const PadStep *steps, int n, DWORD gap, const char *what, int *picked, char *o, size_t size);
// the watch is over: g_mb.result holds the outcome
void MbEnd(int level) {
    InterlockedExchange(&g_mb.phase, kMbIdle);
    Log(level, "[MainMenu] game.mainmenu: %s", g_mb.result);
}
// B on the pad path; "not now" / "busy" are tried again until kMbTryMs after the delay
void MbPressB(DWORD now) {
    PadStep step;
    char why[200];
    PadParseKeys("B", &step, why, sizeof(why));
    step.ms = kMsDefault;
    int index = -1;
    if (PadPublish(&step, 1, 0, "press", &index, why, sizeof(why))) {
        g_mb.start = now;
        InterlockedExchange(&g_mb.phase, kMbWaitClose);
        Out(g_mb.result, sizeof(g_mb.result), "player-status screen open - B pressed on pad index %d, waiting for the "
            "closing line", index);
        Log(1, "[MainMenu] game.mainmenu: %s", g_mb.result);
        return;
    }
    if (now - g_mb.start < kMbDelayMs + kMbTryMs) return;
    Out(g_mb.result, sizeof(g_mb.result), "player-status screen open, but B was refused for 3 s (%s) - nothing pressed", why);
    MbEnd(0);
}
// game thread (every poll and the module tick): the delay before B and the time limits
void MbTick() {
    const LONG phase = g_mb.phase;
    if (phase == kMbIdle) return;
    const DWORD now = GetTickCount(), since = now - g_mb.start;
    if (phase == kMbWaitOpen && since >= kMbOpenMs) {
        Out(g_mb.result, sizeof(g_mb.result), "no player-status screen: no line '%s' within 3 s%s - nothing pressed",
            kMbOpenLine, g_scriptLog ? "" : " (log.script is off: script lines are not seen)");
        MbEnd(1);
    }
    if (phase == kMbPressSoon && since >= kMbDelayMs) MbPressB(now);
    if (phase == kMbWaitClose && since >= kMbCloseMs) {
        Out(g_mb.result, sizeof(g_mb.result), "B pressed, but no line '%s' within 5 s", kMbCloseLine);
        MbEnd(0);
    }
}
void StScriptLine(const char *line);         // 0.23.20 (TL1): sub-module Status, below
// game thread (core g_scriptLine: every script print line while log.script is on)
void PadScriptLine(const char *line) {
    StScriptLine(line);                       // 0.23.20 (TL1): the loading screen for game.status
    const LONG phase = g_mb.phase;
    if (phase == kMbWaitOpen && strstr(line, kMbOpenLine)) {
        g_mb.start = GetTickCount();
        InterlockedExchange(&g_mb.phase, kMbPressSoon);
        Log(1, "[MainMenu] game.mainmenu: player-status screen opened (script line) - B in %lu ms", kMbDelayMs);
        return;
    }
    if (phase != kMbWaitClose || !strstr(line, kMbCloseLine)) return;
    Out(g_mb.result, sizeof(g_mb.result), "ring main menu reached (settings screen closed with B) %lu ms after B",
        GetTickCount() - g_mb.start);
    MbEnd(1);
}

void HsPoll(DWORD index, WORD real, DWORD now);   // 0.23.51 (CSK1) sub-module HoldSkip, below the items' PadPublish

// ---- the mixer (PadHook, game thread) ----
void PadMix(DWORD index, PadState *state, DWORD result, bool byGame) {
    if (index > 3) return;
    const DWORD now = GetTickCount();
    InterlockedExchange(&g_pollAnyTick, static_cast<LONG>(now ? now : 1));
    MmWatchTick();
    MbTick();                                 // 0.23.6: game.mainmenu's B on the player-status screen
    if (result != kErrSuccess) return;
    InterlockedExchange(&g_pollOkTick[index], static_cast<LONG>(now ? now : 1));
    const WORD realButtons = state->wButtons;
    const BYTE realLt = state->bLeftTrigger, realRt = state->bRightTrigger;
    if (g_logReal) RealTrack(index, realButtons, byGame, now);
    HsPoll(index, realButtons, now);          // 0.23.51 (CSK1): before the run block - it may publish an A (own lock)
    g_pollStk = 0;
    char holdEnd[200] = "";
    LONG holdSerial = 0;
    WORD holdMask = 0;
    if (g_holdActive) HoldSceneCheck(holdEnd, sizeof(holdEnd), &holdSerial);   // 0.23.73 (PADH1): outside the lock
    if (g_runActive || g_stkActive || g_steerActive || g_holdActive) {
        AcquireSRWLockExclusive(&g_padLockSim);
        PadTimeoutLocked(now);
        StickTimeoutLocked(now);
        HoldTimeoutLocked(now);
        if (holdEnd[0] && g_holdActive && g_hold.serial == holdSerial) HoldEndLocked(holdEnd, now);
        if (g_steerActive) SteerMixRun(index, state, byGame, now);   // 0.23.37 (TRV1c): first - pad.seq / pad.stick win
        if (g_holdActive) holdMask = HoldMixRun(index, state, byGame, now);   // 0.23.73: buttons only, ORed with the rest
        if (g_runActive) PadMixRun(index, state, byGame, now);
        if (g_stkActive) StickMixRun(index, state, byGame, now);   // after the run: pad.stick wins over a pad.seq stick
        ReleaseSRWLockExclusive(&g_padLockSim);
    }
    if (!g_pktAdd[index] && !g_lastMix[index] && !g_lastMixLt[index] && !g_lastMixRt[index] && !g_lastStk[index] &&
        !g_pollStk && state->wButtons == realButtons && state->bLeftTrigger == realLt && state->bRightTrigger == realRt)
        return;                               // nothing simulated on this index yet: the state as it came
    PadPacket(index, state, g_lastMix[index], g_lastMixLt[index], g_lastMixRt[index], realButtons, realLt, realRt);
    HoldVerify(index, holdMask, realButtons);   // 0.23.73: TruMenuPadSim carried the held buttons in this poll
}

// ---- items ----
// publish a run (TruLink thread); false + why = refused / busy
// the guards and the pad index of a new simulation; -1 + why = refused
int PadIndexOrWhy(DWORD now, char *o, size_t size) {
    if (PadRefused(o, size)) return -1;
    const int index = PadPickIndex(now);
    if (index >= 0) return index;
    const DWORD any = static_cast<DWORD>(g_pollAnyTick);
    Out(o, size, "not now - no pad index polled successfully in the last %lu ms (%s)", kRecentPollMs,
        any ? "the game polls, but XInput reports no pad" : "the game polls no pad (PadHook not called yet)");
    return -1;
}
// 0.23.37 (TRV1c): core g_padSteer (module Story's walk) - deg 0 = up (the camera's forward), clockwise; pct 1 .. 100
// holds / turns the left stick, 0 releases it; polls = the polls with it so far. false + why = refused
bool PadSteer(int deg, int pct, LONG *polls, char *why, size_t n) {
    const DWORD now = GetTickCount();
    if (polls) *polls = 0;
    AcquireSRWLockExclusive(&g_padLockSim);
    if (pct <= 0) {
        if (polls && g_steerActive) *polls = g_steer.polls;
        SteerEndLocked("released by module Story", now);
        ReleaseSRWLockExclusive(&g_padLockSim);
        return true;
    }
    if (g_steerActive && PadRefused(why, n)) {
        SteerEndLocked(why, now);
        ReleaseSRWLockExclusive(&g_padLockSim);
        return false;
    }
    if (!g_steerActive) {
        const int index = PadIndexOrWhy(now, why, n);
        if (index < 0) {
            ReleaseSRWLockExclusive(&g_padLockSim);
            return false;
        }
        memset(&g_steer, 0, sizeof(g_steer));
        g_steer.index = static_cast<DWORD>(index);
        g_steer.start = now;
        InterlockedExchange(&g_steerActive, 1);
        Log(1, "[Pad] steer (module Story) starts on pad index %d: left stick %d\xc2\xb0 %d%%, turned by the caller every "
            "frame", index, deg, pct);
    }
    StickValues(&g_steer.set, 1, (deg % 360 + 360) % 360, pct > 100 ? 100 : pct);
    g_steer.last = now;
    if (polls) *polls = g_steer.polls;
    ReleaseSRWLockExclusive(&g_padLockSim);
    return true;
}
bool PadPublish(const PadStep *steps, int n, DWORD gap, const char *what, int *picked, char *o, size_t size) {
    const DWORD now = GetTickCount();
    const int index = PadIndexOrWhy(now, o, size);
    *picked = index;
    if (index < 0) return false;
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

// ---- sub-module HoldSkip (0.23.51, CSK1): hold B in a cutscene - a filling circle, then A on the pad path ----
// The game's own skip is script (generalbank; workspace docs\Befund-IDEA1-0912.md section 1.1, docs\Befund-CSK1-1012.md):
// cinematic_object 3523 f6 reads input action 13 (B) every frame - scene running (+0x3d), its 1.0 s clock done (+0x94),
// not locked (+0x98 == 0), no pause: B opens the dialog script 3581 ("(A) JA - Zwischensequenz ueberspringen? - (B)
// NEIN"); in it action 14 (A) skips (3581 f3: +0x96 = 1, cinematic f5 on the scene) and B closes it (the clock starts
// again with 0.4 s). HoldSkip leaves B alone - the real B opens the dialog as before, "B then A" is unchanged - and,
// when B is still held after [Cine] HoldBMs, presses A once on the pad.press path (PadPublish, the same A as the
// owner's). Released earlier: nothing pressed, the dialog stays as the game opened it. A B edge does not start the
// circle while TruMenu's bar / menu / ring is open, on the loading screen (main state 2) or while another pausing
// screen is up (pause menu, PDA: HaOtherPauses). A B within 1.0 s of the cinematic's start or 0.5 s after a "no" comes
// before the game's clock is done: the circle turns grey ("too early"), nothing is pressed. HoldSkip keeps its own
// model of the dialog (opened by a counted B; closed by the next B = the game's "no", by a real A, by its own A or by
// the end of the cinematic) - one [Cine] line per decision says what it assumed.
const WORD kHsB = 0x2000, kHsA = 0x1000;
const DWORD kHsLockMs = 1000;                 // 3523: the class clock +0x90 (1.0 s) after Cine_Start
const DWORD kHsNoLockMs = 500;                // 3523 f6 after a "no": clock 0.4 s again, + 0.1 s margin
const LONG kHsMsDefault = 1000, kHsMsMin = 300, kHsMsMax = 3000;
const DWORD kHsDialogScript = 3581;           // the skip dialog (diagnosis only: is a screen of it on the UI lists?)
enum HsPhase { kHsIdle = 0, kHsHold, kHsEarly, kHsDone };
volatile LONG g_hsWant = 0, g_hsMs = kHsMsDefault;   // [Cine] HoldBSkip / HoldBMs
volatile LONG g_hsPhase = kHsIdle, g_hsPermille = 0;   // read by the render thread (the circle)
volatile LONG g_hsSkips = 0;                  // A pressed by HoldSkip since the start
struct HsRun {
    DWORD index, start, cineStart, noAt;      // the index whose B started the circle, its B edge, cinematic start, last "no"
    bool cine, dlg;                           // a cinematic runs (last poll); the game's dialog is open (our model)
    WORD prev[4];                             // the real buttons of the last poll per index
};
HsRun g_hs = {};                              // game thread only
char g_hsLast[240] = "none yet";              // the last decision (game thread writes, value text reads)

void HsSet(LONG phase, LONG permille) {
    InterlockedExchange(&g_hsPermille, permille);
    InterlockedExchange(&g_hsPhase, phase);
}
void HsNote(int level, const char *text) {
    strncpy_s(g_hsLast, sizeof(g_hsLast), text, _TRUNCATE);
    Log(level, "[Cine] HoldBSkip: %s", text);
}
// diagnosis: a screen of script 3581 on the UI stack / the visible list ("" = found nowhere)
DWORD HsScreenIn(DWORD head) {
    DWORD node = 0, end = 0;
    if (!ReadDword(head, &node) || !ReadDword(kUiListEnd, &end)) return 0;
    for (int i = 0; node && node != end && i < 256; ++i) {
        DWORD screen = 0, next = 0;
        if (!ReadDword(node + 4, &screen) || !ReadDword(node, &next)) return 0;
        if (screen && ScreenIsScript(screen, kHsDialogScript)) return screen;
        node = next;
    }
    return 0;
}
const char *HsDialogSeen() {
    if (!S5ScriptObject(kHsDialogScript)) return "script 3581 not resident";
    if (HsScreenIn(kUiStackHead)) return "a screen of 3581 on the UI stack";
    if (HsScreenIn(kUiVisibleHead)) return "a screen of 3581 on the visible list";
    return "no screen of 3581 on the UI lists";
}
// why a B edge starts no circle now (nullptr = it may)
const char *HsBlocked() {
    if (g_qbOpen || g_menuOpen || g_radOpen) return "TruMenu bar / menu / ring open";
    DWORD state = 0;
    if (ReadDword(kMainState, &state) && state == 2) return "loading screen (main state 2)";
    if (HaOtherPauses()) return "another pausing screen is up (pause menu / PDA)";
    return nullptr;
}
void HsIdle() { HsSet(kHsIdle, 0); }
// the cinematic's start and end (every poll while HoldBSkip is on); false = none runs
bool HsCineTrack(DWORD now) {
    const bool cine = CinematicNow();
    if (cine && !g_hs.cine) {
        g_hs.cineStart = now;
        g_hs.dlg = false;
        g_hs.noAt = 0;
    }
    if (!cine && g_hs.cine) {
        if (g_hsPhase == kHsHold) HsNote(1, "the cinematic ended while B was held - nothing pressed");
        g_hs.dlg = false;
        HsIdle();
    }
    g_hs.cine = cine;
    return cine;
}
// B went down (any index, no circle running)
void HsBEdge(DWORD index, DWORD now) {
    char line[240];
    if (g_hs.dlg) {                           // the dialog is open: this B is the game's "no"
        g_hs.dlg = false;
        g_hs.noAt = now;
        Out(line, sizeof(line), "B on index %lu with the dialog open (our model) = the game's \"no\" - no circle (%s)",
            index, HsDialogSeen());
        HsNote(1, line);
        return;
    }
    const char *blocked = HsBlocked();
    if (blocked) {
        Out(line, sizeof(line), "B on index %lu - no circle: %s", index, blocked);
        HsNote(1, line);
        return;
    }
    const DWORD age = now - g_hs.cineStart;
    const bool early = age < kHsLockMs || (g_hs.noAt && now - g_hs.noAt < kHsNoLockMs);
    g_hs.index = index;
    g_hs.start = now;
    g_hs.dlg = !early;
    HsSet(early ? kHsEarly : kHsHold, 0);
    Out(line, sizeof(line), "B on index %lu, %lu ms into the cinematic%s: %s (%s)", index, age,
        g_hs.noAt ? " (after a no)" : "", early ? "too early for the game's clock - grey circle, nothing will be pressed" :
                                               "circle runs, the game's dialog should open", HsDialogSeen());
    HsNote(1, line);
}
// the circle is full: A once on the pad path
void HsPressA(DWORD held) {
    PadStep step;
    char why[200], line[240];
    PadParseKeys("A", &step, why, sizeof(why));
    step.ms = kMsDefault;
    int index = -1;
    const char *seen = HsDialogSeen();
    const bool ok = PadPublish(&step, 1, 0, "press", &index, why, sizeof(why));
    g_hs.dlg = false;
    HsSet(kHsDone, 1000);
    if (ok) InterlockedIncrement(&g_hsSkips);
    if (ok) Out(line, sizeof(line), "B held %lu ms - A pressed on pad index %d (the dialog's yes; %s)", held, index, seen);
    else Out(line, sizeof(line), "B held %lu ms - A NOT pressed: %s", held, why);
    HsNote(ok ? 1 : 0, line);
}
// the running circle (polls of its index)
void HsHoldPoll(bool bDown, DWORD now) {
    const LONG phase = g_hsPhase;
    const DWORD held = now - g_hs.start;
    if (phase == kHsDone) {
        if (!bDown) HsIdle();
        return;
    }
    if (!bDown) {
        if (phase == kHsHold) {
            char line[200];
            Out(line, sizeof(line), "B released after %lu ms - nothing pressed (the game's dialog stays: A = skip, B = no)",
                held);
            HsNote(1, line);
        }
        HsIdle();
        return;
    }
    if (g_qbOpen || g_menuOpen || g_radOpen) {
        HsNote(1, "TruMenu bar / menu / ring opened - circle stopped, nothing pressed");
        HsIdle();
        return;
    }
    const DWORD ms = static_cast<DWORD>(g_hsMs);
    InterlockedExchange(&g_hsPermille, held >= ms ? 1000 : static_cast<LONG>(held * 1000 / ms));
    if (held < ms || phase == kHsEarly) return;
    HsPressA(held);
}
// game thread, every successful poll (PadMix, before the simulated buttons): the real buttons of this index
void HsPoll(DWORD index, WORD real, DWORD now) {
    const WORD prev = g_hs.prev[index];
    g_hs.prev[index] = real;
    if (!g_hsWant) {
        if (g_hsPhase != kHsIdle) HsIdle();
        g_hs.cine = false;
        return;
    }
    if (!HsCineTrack(now)) return;
    const bool bDown = (real & kHsB) != 0, bEdge = bDown && !(prev & kHsB);
    const bool aEdge = (real & kHsA) != 0 && !(prev & kHsA);
    if (aEdge && g_hs.dlg && g_hsPhase != kHsHold) g_hs.dlg = false;   // a real A in the dialog = the game's yes
    if (g_hsPhase != kHsIdle) {
        if (index == g_hs.index) HsHoldPoll(bDown, now);
        return;
    }
    if (bEdge) HsBEdge(index, now);
}
// render thread
bool HsWantDraw() { return g_hsWant && g_hsPhase != kHsIdle; }
void HsDraw() {
    const LONG phase = g_hsPhase;
    if (phase == kHsIdle) return;
    const float pi = 3.14159265f;
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    const float r = ds.y / 36.0f, th = r * 0.22f;              // 30 px at 1080 lines
    const ImVec2 c(ds.x - r * 2.4f, ds.y - r * 2.8f);
    const ImU32 blue = IM_COL32(0x63, 0xd1, 0xf7, 255), grey = IM_COL32(150, 150, 150, 230);
    const ImU32 col = phase == kHsEarly ? grey : blue;
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    dl->AddCircleFilled(c, r + th, IM_COL32(0, 0, 0, 120), 48);
    dl->AddCircle(c, r, IM_COL32(255, 255, 255, 60), 48, th);
    const float p = static_cast<float>(g_hsPermille) / 1000.0f;
    if (p > 0.0f) {
        dl->PathArcTo(c, r, -pi / 2.0f, -pi / 2.0f + 2.0f * pi * p, 48);
        dl->PathStroke(col, 0, th);
    }
    const ImVec2 bs = ImGui::CalcTextSize("B");
    dl->AddText(ImVec2(c.x - bs.x / 2.0f, c.y - bs.y / 2.0f), col, "B");
    const bool de = g_qbLang == 0;
    const char *text = phase == kHsEarly ? (de ? "Zu fr\303\274h - B erneut dr\303\274" "cken" : "Too early - press B again") :
                       phase == kHsDone  ? (de ? "Szene wird \303\274" "bersprungen" : "Skipping the cutscene") :
                                           (de ? "B halten: Szene \303\274" "berspringen" : "Hold B: skip the cutscene");
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const ImVec2 at(c.x - r - th - 10.0f - ts.x, c.y - ts.y / 2.0f);
    dl->AddText(ImVec2(at.x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 200), text);
    dl->AddText(at, IM_COL32(255, 255, 255, 235), text);
}
void ValHoldBSkip(char *o, size_t n) {
    Out(o, n, "%ld (hold %ld ms; %ld skips; last: %s)", static_cast<LONG>(g_hsWant), static_cast<LONG>(g_hsMs),
        static_cast<LONG>(g_hsSkips), g_hsLast);
}
bool RunHoldBSkip(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_hsWant != 0);
    InterlockedExchange(&g_hsWant, on ? 1 : 0);
    IniKeepInt("Cine", "HoldBSkip", on ? 1 : 0);
    Log(1, "[Cine] cine.holdbskip %d: [Cine] HoldBSkip=%d written (hold B %ld ms in a cutscene = A on the pad path)",
        on ? 1 : 0, on ? 1 : 0, static_cast<LONG>(g_hsMs));
    Out(o, n, "cine.holdbskip %d (1 = hold B %ld ms in a cutscene: filling circle, then A - the game's skip dialog; "
        "[Cine] HoldBSkip=%d written)", on ? 1 : 0, static_cast<LONG>(g_hsMs), on ? 1 : 0);
    return true;
}
void ValHoldBMs(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_hsMs)); }
bool RunHoldBMs(const char *arg, char *o, size_t n) {
    const long v = arg && *arg ? atol(arg) : 0;
    if (v < kHsMsMin || v > kHsMsMax) {
        Out(o, n, "usage: cine.holdbms <%ld .. %ld ms> (now %ld)", kHsMsMin, kHsMsMax, static_cast<LONG>(g_hsMs));
        return false;
    }
    InterlockedExchange(&g_hsMs, v);
    IniKeepInt("Cine", "HoldBMs", v);
    Out(o, n, "cine.holdbms %ld ([Cine] HoldBMs written)", v);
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
    if (ms[0] && !PadParseMs(ms, kMsMax, &step.ms, o, n)) return false;
    int index = -1;
    if (!PadPublish(&step, 1, 0, "press", &index, o, n)) return false;
    Log(1, "[Pad] pad.press %s %lu ms queued on index %d", step.name, step.ms, index);
    Out(o, n, "pressing %s for %lu ms on pad index %d (line [Pad] simulated in TruMenu.log; pad.state)", step.name,
        step.ms, index);
    return true;
}
// 0.23.6 (PAD2): pad.stick <L|R> <direction|degrees> [ms] [strength] [+<button>] - parse into g_stk's shape
bool StickParseArgs(const char *arg, StickRun *r, char *o, size_t n) {
    char buf[128];
    strncpy_s(buf, sizeof(buf), arg ? arg : "", _TRUNCATE);
    const char *pos[4] = {};
    int count = 0;
    char *next = nullptr;
    for (char *tok = strtok_s(buf, " \t", &next); tok; tok = strtok_s(nullptr, " \t", &next)) {
        if (tok[0] == '+') {
            const size_t len = strlen(tok);
            if (len > 2 && tok[len - 1] == '!') {   // 0.23.8 (PAD3): "+A!" = only when the ring shows the angle's slot
                tok[len - 1] = 0;
                r->btnGuard = 1;
            }
            if (!PadParseKeys(tok + 1, &r->btn, o, n)) return false;
            r->btnState = kSbWaits;
            continue;
        }
        if (count >= 4) { Out(o, n, "too many values ('%s')", tok); return false; }
        pos[count++] = tok;
    }
    const int side = count >= 1 ? StickSide(pos[0]) : 0;
    if (count < 2 || !side) {
        Out(o, n, "usage: pad.stick <L|R> <up|down|left|right|upleft|upright|downleft|downright|degrees 0 = up, clockwise> "
                  "[ms 1 .. %lu, default %lu] [strength 1 .. 100 %%, default %d] [+<button>[!]]", kStickMsMax, kStickMsDefault,
            kStickPctDefault);
        return false;
    }
    int deg = 0, pct = kStickPctDefault;
    r->ms = kStickMsDefault;
    if (!StickParseDir(pos[1], &deg, o, n)) return false;
    if (count >= 3 && !PadParseMs(pos[2], kStickMsMax, &r->ms, o, n)) return false;
    if (count >= 4 && !StickParsePct(pos[3], &pct, o, n)) return false;
    if (r->btnState && r->ms < kStickBtnMinMs) {
        Out(o, n, "+%s needs at least %lu ms (the button comes at half the hold time, 100 ms, while the stick stays)",
            r->btn.name, kStickBtnMinMs);
        return false;
    }
    if (r->btnGuard && side != 1) {
        Out(o, n, "+%s! needs the left stick (the ring reads the left stick of pad 0)", r->btn.name);
        return false;
    }
    r->btnWant = RingSlotOfDeg(deg);
    StickValues(&r->set, side, deg, pct);
    return true;
}
bool RunPadStick(const char *arg, char *o, size_t n) {
    StickRun r = {};
    if (!StickParseArgs(arg, &r, o, n)) return false;
    const DWORD now = GetTickCount();
    const int index = PadIndexOrWhy(now, o, n);
    if (index < 0) return false;
    AcquireSRWLockExclusive(&g_padLockSim);
    StickTimeoutLocked(now);
    if (g_stkActive) {
        Out(o, n, "busy - stick %c %d deg runs (pad.stop ends it)", g_stk.set.side == 1 ? 'L' : 'R', g_stk.set.deg);
        ReleaseSRWLockExclusive(&g_padLockSim);
        return false;
    }
    g_stk = r;
    g_stk.index = static_cast<DWORD>(index);
    g_stk.published = now;
    g_stk.phase = kPhWait;
    g_stk.ringFirst = g_stk.ringLast = g_stk.btnRing = -2;
    ++g_padRuns;
    InterlockedExchange(&g_stkActive, 1);
    ReleaseSRWLockExclusive(&g_padLockSim);
    char guard[80] = "";
    if (r.btnGuard) Out(guard, sizeof(guard), " only at ring sel %d", r.btnWant);   // 0.23.8 (PAD3)
    Log(1, "[Pad] pad.stick %c %d\xc2\xb0 %d%% %lu ms%s%s%s queued on index %d (x %d y %d)", r.set.side == 1 ? 'L' : 'R',
        r.set.deg, r.set.pct, r.ms, r.btnState ? " +" : "", r.btnState ? r.btn.name : "", guard, index, r.set.x, r.set.y);
    Out(o, n, "holding stick %c at %d deg (0 = up, clockwise) %d %% for %lu ms%s%s%s on pad index %d, x %d y %d (line [Pad] "
        "simulated stick in TruMenu.log; pad.state shows the ring selection)", r.set.side == 1 ? 'L' : 'R', r.set.deg,
        r.set.pct, r.ms, r.btnState ? ", + " : "", r.btnState ? r.btn.name : "", guard, index, r.set.x, r.set.y);
    return true;
}
// 0.23.20 (TL1): pad.ring <position 1 .. 14> [ms] [+A|+A!] = pad.stick L <the middle of the position's sector> <ms> 100
bool RunPadRing(const char *arg, char *o, size_t n) {
    char buf[96] = "", pos[16] = "", a2[16] = "", a3[16] = "";
    strncpy_s(buf, sizeof(buf), arg ? arg : "", _TRUNCATE);
    const int got = sscanf_s(buf, "%15s %15s %15s", pos, static_cast<unsigned>(sizeof(pos)), a2,
                             static_cast<unsigned>(sizeof(a2)), a3, static_cast<unsigned>(sizeof(a3)));
    const int p = got >= 1 ? atoi(pos) : 0;
    if (p < 1 || p > 14) {
        Out(o, n, "usage: pad.ring <position 1 .. 14> [ms, default 800] [+A | +A!]: 1 top, 2 .. 7 left half from the top "
                  "(7 = DLC), 8 .. 13 right half (sub-rings) from the top, 14 bottom (quit)");
        return false;
    }
    if (RingDegMisses()) { Out(o, n, "refused: a pad.ring angle lies outside its sector (TruMenu.log start line)"); return false; }
    const char *ms = a2[0] && a2[0] != '+' ? a2 : "800";
    const char *btn = a2[0] == '+' ? a2 : a3[0] == '+' ? a3 : "";
    char stick[96];
    Out(stick, sizeof(stick), "L %d %s 100 %s", kRingDeg[p], ms, btn);
    Log(1, "[Pad] pad.ring %d -> pad.stick %s (sector middle, %s)", p, stick, RingName(p));
    return RunPadStick(stick, o, n);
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
    const bool stick = IsStickToken(tok);     // 0.23.6: LS=<dir|deg>[@pct] / RS=.. / LS=off
    if (stick ? !PadParseStickToken(tok, &s, o, n) : !PadParseKeys(tok, &s, o, n)) return false;
    s.ms = stick ? kStickMsDefault : kMsDefault;
    if (colon && !PadParseMs(colon + 1, stick ? kStickMsMax : kMsMax, &s.ms, o, n)) return false;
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
        Out(o, n, "usage: pad.seq <button>[+<button>][:ms] | LS=<dir|deg>[@pct][:ms] | RS=.. | LS=off .. (at most %d) "
                  "[gap=<ms> %lu .. %lu, default %lu]; a stick stays held until the next LS= / RS= or the end", kStepMax,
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
// 0.23.73 (PADH1): "30" / "30s" -> 30000 ms (1 .. kHoldSecMax s); false + why
bool HoldParseSec(const char *text, DWORD *ms, char *why, size_t n) {
    char *end = nullptr;
    const long v = strtol(text, &end, 10);
    if (!text[0] || !end || (*end && _stricmp(end, "s")) || v < 1 || v > static_cast<long>(kHoldSecMax)) {
        Out(why, n, "seconds '%s' out of range (1 .. %lu s)", text, kHoldSecMax);
        return false;
    }
    *ms = static_cast<DWORD>(v) * 1000;
    return true;
}
// publish a hold (TruLink thread); false + why = refused / busy. The scene values are read here, outside the lock.
bool HoldPublish(const PadStep &step, int *picked, char *o, size_t n) {
    const DWORD now = GetTickCount();
    const int index = PadIndexOrWhy(now, o, n);
    *picked = index;
    if (index < 0) return false;
    char lc[160] = "";
    if (TmLevelChange(lc, sizeof(lc))) { Out(o, n, "not now - %s", lc); return false; }
    DWORD state = 0;
    ReadDword(kMainState, &state);
    const int load = StLoadScreen();
    const LONG loads = HoldLoads();
    AcquireSRWLockExclusive(&g_padLockSim);
    HoldTimeoutLocked(now);
    if (g_holdActive) {
        Out(o, n, "busy - hold %s runs (%.1f s of %lu s; pad.hold off ends it)", g_hold.btn.name,
            HoldSec(g_hold.phase == kPhDown ? now - g_hold.start : 0), g_hold.btn.ms / 1000);
        ReleaseSRWLockExclusive(&g_padLockSim);
        return false;
    }
    memset(&g_hold, 0, sizeof(g_hold));
    g_hold.btn = step;
    g_hold.index = static_cast<DWORD>(index);
    g_hold.published = now;
    g_hold.phase = kPhWait;
    g_hold.stateAt = state;
    g_hold.loadAt = load;
    g_hold.loadsAt = loads;
    g_hold.serial = ++g_holdSerial;
    InterlockedExchange(&g_holdMissing, 0);
    ++g_padRuns;
    Log(1, "[Pad] hold %s %lu s queued on index %d (main state %lu, loading screen %d, loads %ld)", step.name,
        step.ms / 1000, index, state, load, loads);   // before the first poll can log "down"
    InterlockedExchange(&g_holdActive, 1);
    ReleaseSRWLockExclusive(&g_padLockSim);
    return true;
}
// pad.hold off / pad.stop: true = a hold was running
bool HoldStop(const char *how) {
    AcquireSRWLockExclusive(&g_padLockSim);
    const bool was = g_holdActive != 0;
    HoldEndLocked(how, GetTickCount());
    ReleaseSRWLockExclusive(&g_padLockSim);
    return was;
}
// 0.23.73 (PADH1): pad.hold <button>[+<button>..] <seconds 1 .. 60> | off
bool RunPadHold(const char *arg, char *o, size_t n) {
    char buf[96] = "", keys[64] = "", sec[16] = "";
    strncpy_s(buf, sizeof(buf), arg ? arg : "", _TRUNCATE);
    const int got = sscanf_s(buf, "%63s %15s", keys, static_cast<unsigned>(sizeof(keys)), sec,
                             static_cast<unsigned>(sizeof(sec)));
    if (got >= 1 && !_stricmp(keys, "off")) {
        Out(o, n, "%s", HoldStop("stopped by pad.hold off") ? "released (at the next poll)" : "no hold runs");
        return true;
    }
    if (got < 2) {
        Out(o, n, "usage: pad.hold <button>[+<button>..] <seconds 1 .. %lu> | pad.hold off (one hold without a release; "
                  "pad.stop ends it too)", kHoldSecMax);
        return false;
    }
    PadStep step;
    if (!PadParseKeys(keys, &step, o, n)) return false;
    if (!HoldParseSec(sec, &step.ms, o, n)) return false;
    int index = -1;
    if (!HoldPublish(step, &index, o, n)) {
        Log(1, "[Pad] hold %s %lu s refused: %s", step.name, step.ms / 1000, o);
        return false;
    }
    Out(o, n, "holding %s for %lu s on pad index %d without a release (lines [Pad] hold in TruMenu.log every 5 s; "
        "pad.hold off / pad.stop end it)", step.name, step.ms / 1000, index);
    return true;
}
// the hold now, one text (value of pad.hold, a part of pad.state)
void HoldText(char *o, size_t n) {
    const DWORD now = GetTickCount();
    AcquireSRWLockExclusive(&g_padLockSim);
    HoldTimeoutLocked(now);
    if (!g_holdActive) Out(o, n, "hold idle (last: %s)", g_holdLast);
    else if (g_hold.phase == kPhWait)
        Out(o, n, "hold %s %lu s waits for a poll of index %lu (%lu ms)", g_hold.btn.name, g_hold.btn.ms / 1000,
            g_hold.index, now - g_hold.published);
    else
        Out(o, n, "hold %s %.1f s of %lu s, polls %ld (game %ld), without the buttons %ld, index %lu", g_hold.btn.name,
            HoldSec(now - g_hold.start), g_hold.btn.ms / 1000, g_hold.polls, g_hold.pollsGame,
            static_cast<LONG>(g_holdMissing), g_hold.index);
    ReleaseSRWLockExclusive(&g_padLockSim);
}
void ValPadHold(char *o, size_t n) { HoldText(o, n); }
bool RunPadStop(const char *, char *o, size_t n) {
    const bool held = HoldStop("stopped by pad.stop");   // 0.23.73 (PADH1)
    AcquireSRWLockExclusive(&g_padLockSim);
    const bool was = held || g_runActive != 0 || g_stkActive != 0 || g_steerActive != 0;
    if (g_runActive) PadFinishLocked("stopped by pad.stop");
    if (g_stkActive) StickFinishLocked("stopped by pad.stop");   // 0.23.6
    SteerEndLocked("stopped by pad.stop", GetTickCount());       // 0.23.37 (TRV1c): module Story's walk
    ReleaseSRWLockExclusive(&g_padLockSim);
    Out(o, n, "%s", was ? "stopped (buttons and sticks are released at the next poll)" : "nothing runs");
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
    char stick[120] = "stick idle", ring[240];
    StickTimeoutLocked(now);
    if (g_stkActive)
        Out(stick, sizeof(stick), "stick %c %d deg %d %% %s (%lu ms of %lu), index %lu", g_stk.set.side == 1 ? 'L' : 'R',
            g_stk.set.deg, g_stk.set.pct, g_stk.phase == kPhWait ? "waits for a poll" : "held",
            now - (g_stk.phase == kPhWait ? g_stk.published : g_stk.phaseStart), g_stk.ms, g_stk.index);
    char last[400];
    strncpy_s(last, sizeof(last), g_padLast, _TRUNCATE);
    ReleaseSRWLockExclusive(&g_padLockSim);
    char hold[300];
    HoldText(hold, sizeof(hold));             // 0.23.73 (PADH1)
    RingText(ring, sizeof(ring));
    size_t used = 0;
    for (int i = 0; i < 4; ++i) {
        const DWORD t = static_cast<DWORD>(g_pollOkTick[i]);
        if (!t) continue;
        int w = _snprintf_s(polls + used, sizeof(polls) - used, _TRUNCATE, "%s%d %lu ms ago", used ? ", " : "", i, now - t);
        if (w > 0) used += static_cast<size_t>(w);
    }
    Out(o, n, "%s; %s; %s; %s; last: %s; pad polls ok: %s; LogReal %ld; runs %ld; game.mainmenu: %s; player-status screen: "
        "%s", run, stick, hold, ring, last, used ? polls : "none yet", static_cast<LONG>(g_logReal), g_padRuns, g_mm.result,
        g_mb.result);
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
    Out(o, n, "checks %s; last: %s%s; player-status screen: %s%s", g_mmWhy, g_mm.result, g_mm.active ? " (watching)" : "",
        g_mb.result, g_mb.phase != kMbIdle ? " (watching)" : "");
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
    g_mb.start = GetTickCount();              // 0.23.6: watch for the player-status screen from now on (3 s)
    Out(g_mb.result, sizeof(g_mb.result), "waiting up to 3 s for '%s'", kMbOpenLine);
    InterlockedExchange(&g_mb.phase, kMbWaitOpen);
    if (!MmCall()) {
        InterlockedExchange(&g_mb.phase, kMbIdle);
        Out(g_mb.result, sizeof(g_mb.result), "not watched (game.mainmenu failed)");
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
        "pause byte %u; now: main state %lu, front end %u, GameTracker+0xb8 = %u - main state 10 follows, then B on the "
        "player-status screen (lines [MainMenu], menu get game.mainmenu)", state, g_mm.feBefore, g_mm.pauseBefore, stateNow,
        feNow, doneNow);
    return true;
}

// ---- sub-module Status (0.23.20, TL1): game.status / wait.state - what the game does now, read only ----
// Sources (workspace docs\Befund-TL1-0912.md): main state [0xe7ed60] (1 play, 2 level start / loading, 6 / 10 front
// end, 9 outfit / weapon choice), front-end byte [0xfae8da] (3 ring main menu - also in its sub-menus, 4 Continue
// pressed, 5 film, 6 transition, 7 teaser; live 2026-12-09 11:09 - 11:26), Bink film handle [0xa039bc], the ring screen
// of script 7 (RingLookup) with its lock list m0xa90 bool[14] (positions 8 .. 13 all locked = no sub-ring open, any
// free = a sub-ring is open; static Befund-Ring-8-Plaetze-1011 table rows 19 / 20, live unproven), the loading screen
// from the script lines (log.script) "Muting audio during the loading screen" / "ABOUT TO FADE OUT LOADING SCREEN"
// (LT1 P2 2026-12-09 11:40: the fade-out line never came after level.load of the same unit and the loading screen
// stayed over the running level), unit (CurrentUnit), active checkpoint ([0xc59264] +0x90, +0x114 when word +0x1f4 is
// set: the core's dbg.checkpoints rule), cinematic (CinematicNow), the game's pause bit [0xe7f0b4] & 0x10000000, player
// control [0x8ab4e6], the last Present (g_dpTick).
const DWORD kStBink = 0x00a039bc;                // Bink film handle (0 = none; the main menu runs medsea_loop in it)
const DWORD kStGameData = 0x00c59264;            // the running game block (active checkpoint +0x90 / +0x114)
const DWORD kStControl = 0x008ab4e6;             // player control byte, 1 = on (core kPlayerControl)
const DWORD kStPauseBit = 0x10000000;            // [0xe7f0b4]: the game's own pause (core kPmGamePause)
const DWORD kStRingLocks = 0xa90;                // m0xa90 bool[14] in the ring's member data: 1 = position locked
const DWORD kStStuckMs = 10000;                  // loading screen shown while the level runs this long = "stuck"
const DWORD kStWaitDefault = 30, kStWaitMax = 600;   // wait.state seconds
const char kStMuteLine[] = "Muting audio during the loading screen";
const char kStFadeLine[] = "ABOUT TO FADE OUT LOADING SCREEN";
SRWLOCK g_stLock = SRWLOCK_INIT;
struct StTrack {                                 // guarded by g_stLock
    DWORD state, stateAt;                        // the main state seen last and since when (tick)
    int load;                                    // loading screen: 1 shown, 0 faded out, -1 unknown
    DWORD loadAt;
    const char *loadBy;
    char word[16];                               // the state word of the last [Status] line
};
StTrack g_st = {0xffffffff, 0, -1, 0, "nothing seen yet", ""};
volatile LONG g_stOn = 0;                        // the module started (exports answer only then)
volatile DWORD g_stGameThread = 0;               // PadHook's thread (wait.state refuses to block it)
struct StNow {
    bool stateOk, player, cine, pause, control, controlOk, stuck;
    DWORD state, bink, cp, stateMs, loadMs, frameAge;
    BYTE fe;
    int load, sub;                               // sub: 1 = sub-ring open, 0 = closed, -1 = no ring / unread
    LONG frame;
    const char *loadBy, *word;
    char unit[48], locks[16], ring[120];
};
// any thread: the main state's changes and the loading screen as far as the main state tells it
void StSampleLocked(DWORD state, DWORD now) {
    if (state == g_st.state) return;
    const DWORD before = g_st.state;
    g_st.state = state;
    g_st.stateAt = now;
    if (state == 2) { g_st.load = 1; g_st.loadAt = now; g_st.loadBy = "main state 2"; return; }
    if (state == 6 || state == 10) { g_st.load = 0; g_st.loadAt = now; g_st.loadBy = "front end"; return; }
    if (state == 1 && before == 2 && g_st.load == 1 && !g_scriptLog) {
        g_st.load = -1;                          // the fade-out line cannot be seen
        g_st.loadAt = now;
        g_st.loadBy = "main state 2 -> 1, log.script off (fade-out line not seen)";
    }
}
// game thread (core g_scriptLine, only while log.script is on)
void StScriptLine(const char *line) {
    const bool mute = strstr(line, kStMuteLine) != nullptr, fade = strstr(line, kStFadeLine) != nullptr;
    if (!mute && !fade) return;
    AcquireSRWLockExclusive(&g_stLock);
    g_st.load = mute ? 1 : 0;
    g_st.loadAt = GetTickCount();
    g_st.loadBy = mute ? "script line 'Muting audio during the loading screen'" :
                         "script line 'ABOUT TO FADE OUT LOADING SCREEN'";
    ReleaseSRWLockExclusive(&g_stLock);
}
const char *StMainName(DWORD state) {
    switch (state) {
    case 1: return "play";
    case 2: return "level start / loading";
    case 6: return "front end";
    case 9: return "outfit / weapon choice";
    case 10: return "main menu";
    default: return "?";
    }
}
const char *StFeName(BYTE fe) {
    switch (fe) {
    case 3: return "ring menu";
    case 4: return "Continue pressed";
    case 5: return "film";
    case 6: return "transition";
    case 7: return "teaser";
    default: return "?";
    }
}
// the state word wait.state compares (one of: unknown loading outfit film teaser transition mainmenu submenu frontend
// stuck cine pause level other)
const char *StWord(const StNow &s) {
    if (!s.stateOk) return "unknown";
    if (s.state == 2) return "loading";
    if (s.state == 9) return "outfit";
    if (s.state == 6 || s.state == 10) {
        if (s.fe == 5) return "film";
        if (s.fe == 7) return "teaser";
        if (s.fe == 6) return "transition";
        if (s.fe == 3 && s.state == 10) return s.sub == 1 ? "submenu" : "mainmenu";
        return "frontend";
    }
    if (s.state != 1) return "other";
    if (!s.player) return "loading";
    if (s.load == 1) return s.stuck ? "stuck" : "loading";
    if (s.cine) return "cine";
    if (s.pause) return "pause";
    return "level";
}
// the ring part: open / selection / sub-ring from the lock list m0xa90 (bytes 7 .. 12 = positions 8 .. 13)
void StRing(StNow *s) {
    RingLook r;
    RingLookup(&r);
    s->sub = -1;
    s->locks[0] = 0;
    if (!r.layout) { Out(s->ring, sizeof(s->ring), "ring - (%s)", r.base ? r.base : "?"); return; }
    BYTE lock[14] = {};
    bool read = true, plain = true;
    for (int i = 0; i < 14 && read; ++i) read = ReadByte(r.data + kStRingLocks + i, &lock[i]);
    for (int i = 0; i < 14 && read; ++i) {
        plain = plain && lock[i] <= 1;
        s->locks[i] = static_cast<char>(lock[i] <= 1 ? '0' + lock[i] : 'x');
    }
    s->locks[read ? 14 : 0] = 0;
    if (read && plain) {
        s->sub = 0;
        for (int i = 7; i <= 12; ++i)
            if (!lock[i]) s->sub = 1;
    }
    Out(s->ring, sizeof(s->ring), "ring open: sel %ld, sub-ring %s (m0xa88 %ld, locks 1-14 %s)", r.selOk ? static_cast<LONG>(r.sel) :
        -2L, s->sub == 1 ? "open" : s->sub == 0 ? "closed" : "?", r.subOk ? static_cast<LONG>(r.sub) : -2L,
        s->locks[0] ? s->locks : "unread");
}
// any thread: everything game.status shows; ring = false leaves out the ring walk (0.23.22: the [Frame] slow frame line
// in the render thread - "submenu" then reads as "mainmenu")
void StRead(StNow *s, bool ring = true) {
    memset(s, 0, sizeof(*s));
    const DWORD now = GetTickCount();
    s->stateOk = ReadDword(kMainState, &s->state);
    s->fe = ByteAt(kFeState);
    ReadDword(kStBink, &s->bink);
    s->player = InLevel();
    s->cine = s->stateOk && s->state == 1 && CinematicNow();
    DWORD pauseBits = 0;
    s->pause = ReadDword(kPauseBits, &pauseBits) && (pauseBits & kStPauseBit) != 0;
    BYTE control = 0;
    s->controlOk = ReadByte(kStControl, &control);
    s->control = s->controlOk && control != 0;
    CurrentUnit(s->unit, sizeof(s->unit));
    DWORD data = 0;
    WORD mode = 0;
    s->cp = 0xffffffff;
    if (s->player && ReadDword(kStGameData, &data) && data && ReadWord(data + 0x1f4, &mode))
        ReadDword(data + (mode ? 0x114 : 0x90), &s->cp);
    const DWORD present = static_cast<DWORD>(g_dpTick);
    s->frameAge = present ? now - present : 0xffffffff;
    s->frame = g_dpFrame;
    s->sub = -1;
    if (ring) StRing(s);
    else Out(s->ring, sizeof(s->ring), "ring not read");
    AcquireSRWLockExclusive(&g_stLock);
    if (s->stateOk) StSampleLocked(s->state, now);
    s->stateMs = g_st.stateAt ? now - g_st.stateAt : 0;
    s->load = g_st.load;
    s->loadMs = g_st.loadAt ? now - g_st.loadAt : 0;
    s->loadBy = g_st.loadBy;
    ReleaseSRWLockExclusive(&g_stLock);
    s->stuck = s->stateOk && s->state == 1 && s->player && s->load == 1 && s->control && s->stateMs >= kStStuckMs &&
               s->frameAge < 1000;
    s->word = StWord(*s);
}
void StLine(const StNow &s, char *o, size_t n) {
    char cp[24] = "-", frames[64] = "no Present seen yet";
    if (s.cp != 0xffffffff) Out(cp, sizeof(cp), "%lu", s.cp);
    if (s.frameAge != 0xffffffff) Out(frames, sizeof(frames), "last Present %lu ms ago (#%ld)", s.frameAge, s.frame);
    Out(o, n, "%s: main state %lu (%s) for %.1f s, front end %u (%s), film handle 0x%08lx, %s, loading screen %s (%s, %.1f s "
        "ago)%s, unit %s, checkpoint %s, cinematic %s, pause %s%s, Lara control %s, frames: %s", s.word, s.state,
        StMainName(s.state), s.stateMs / 1000.0, s.fe, StFeName(s.fe), s.bink, s.ring,
        s.load == 1 ? "shown" : s.load == 0 ? "off" : "?", s.loadBy, s.loadMs / 1000.0,
        s.stuck ? " - STUCK? the level runs under it (P2 pattern)" : "", s.unit[0] ? s.unit : "-", cp, s.cine ? "yes" : "no",
        s.pause ? "yes" : "no", g_menuOpen ? " (TruMenu menu open)" : "", !s.controlOk ? "?" : s.control ? "yes" : "no",
        frames);
}
// wait.state's names: 1 = this state now, 0 = not yet, -1 = unknown name
int StIs(const char *want, const StNow &s) {
    if (want[0] == '!') {
        const int r = StIs(want + 1, s);
        return r < 0 ? r : !r;
    }
    const char *w = s.word;
    // 0.23.29 (CUR1, from TL1 T-tests: "wait.state level" answers at once when the game is in a level already - a unit
    // change needs the target): unit=<name> = Lara's unit is <name> and the level runs (not loading / stuck)
    if (!_strnicmp(want, "unit=", 5))
        return want[5] && s.player && !_stricmp(s.unit, want + 5) && strcmp(w, "loading") && strcmp(w, "stuck") ? 1 : 0;
    if (!_stricmp(want, "mainmenu") || !_stricmp(want, "menu"))
        return !strcmp(w, "mainmenu") || !strcmp(w, "submenu");
    if (!_stricmp(want, "frontend")) return s.stateOk && (s.state == 6 || s.state == 10);
    if (!_stricmp(want, "loading")) return !strcmp(w, "loading") || !strcmp(w, "stuck");
    if (!_stricmp(want, "play")) return !strcmp(w, "level") && s.control;
    if (!_stricmp(want, "frames")) return s.frameAge < 500;
    const char *const exact[] = {"submenu", "film", "teaser", "transition", "outfit", "level", "cine", "pause", "stuck"};
    for (const char *e : exact)
        if (!_stricmp(want, e)) return !strcmp(w, e);
    return -1;
}
const char kStNames[] = "mainmenu (menu) submenu frontend film teaser transition outfit loading stuck level play cine pause "
                        "frames, unit=<unit> (0.23.29: Lara in that unit, level running), !<name> = not";
void ValGameStatus(char *o, size_t n) {
    StNow s;
    StRead(&s);
    StLine(s, o, n);
}
// 0.23.22 (FRM1): render thread, core g_frameStatus - the state word and the loading screen for a [Frame] slow frame line
void StFrameStatus(char *o, size_t n) {
    StNow s;
    StRead(&s, false);
    Out(o, n, "%s, loading screen %s, pause %s", s.word, s.load == 1 ? "shown" : s.load == 0 ? "off" : "?",
        s.pause ? "yes" : "no");
}
// 0.23.43 (LDB1b): core g_loadScreen, any thread - the loading screen of the [Frame] line for module Loading (the main
// state sampled first, as StRead does; no ring walk, no unit read)
int StLoadScreen() {
    DWORD state = 0;
    const bool stateOk = ReadDword(kMainState, &state);
    AcquireSRWLockExclusive(&g_stLock);
    if (stateOk) StSampleLocked(state, GetTickCount());
    const int load = g_st.load;
    ReleaseSRWLockExclusive(&g_stLock);
    return load;
}
// game thread (module tick): one [Status] line per change of the state word
void StTick() {
    if (!g_stGameThread) g_stGameThread = GetCurrentThreadId();
    static DWORD last = 0;
    const DWORD now = GetTickCount();
    if (now - last < 100) return;             // at most ten looks a second (the ring walk is a list walk)
    last = now;
    StNow s;
    StRead(&s);
    AcquireSRWLockExclusive(&g_stLock);
    const bool changed = strcmp(g_st.word, s.word) != 0;
    char before[16];
    strncpy_s(before, sizeof(before), g_st.word, _TRUNCATE);
    if (changed) strncpy_s(g_st.word, sizeof(g_st.word), s.word, _TRUNCATE);
    ReleaseSRWLockExclusive(&g_stLock);
    if (!changed) return;
    char line[700];
    StLine(s, line, sizeof(line));
    Log(1, "[Status] %s -> %s", before[0] ? before : "(start)", line);
}
// wait.state <state> [seconds]: blocks the calling thread (TruLink's) - never the game / Present thread
bool RunWaitState(const char *arg, char *o, size_t n) {
    const DWORD self = GetCurrentThreadId();
    if (self == g_stGameThread || self == g_renderThread) {
        Out(o, n, "wait.state waits - only over TruLink (menu wait.state, or TruLink's own wait.state), never from the menu "
                  "/ bar / ring");
        return false;
    }
    char want[72] = "", secs[16] = "";       // 0.23.29: room for unit=<unit name>
    if (sscanf_s(arg ? arg : "", "%71s %15s", want, static_cast<unsigned>(sizeof(want)), secs,
                 static_cast<unsigned>(sizeof(secs))) < 1) {
        Out(o, n, "usage: wait.state <state> [seconds 1 .. %lu, default %lu]; states: %s", kStWaitMax, kStWaitDefault,
            kStNames);
        return false;
    }
    long limit = secs[0] ? atol(secs) : static_cast<long>(kStWaitDefault);
    if (limit < 1 || limit > static_cast<long>(kStWaitMax)) {
        Out(o, n, "seconds '%s' out of range (1 .. %lu)", secs, kStWaitMax);
        return false;
    }
    const DWORD start = GetTickCount();
    StNow s;
    for (;;) {
        StRead(&s);
        const int is = StIs(want, s);
        if (is < 0) { Out(o, n, "unknown state '%s' (%s)", want, kStNames); return false; }
        const DWORD took = GetTickCount() - start;
        char line[640];
        if (is) {
            StLine(s, line, sizeof(line));
            Out(o, n, "state %s after %lu ms - %s", want, took, line);
            return true;
        }
        if (took >= static_cast<DWORD>(limit) * 1000) {
            StLine(s, line, sizeof(line));
            Out(o, n, "timeout after %ld s waiting for %s - %s", limit, want, line);
            return false;
        }
        Sleep(100);
    }
}

// ---- sub-module SkipUnlock (0.23.54, CSK3): locked cutscenes get the game's skip once the loading is over ----
// Two scenes of the main game switch the skip off in their data: the subclass bool +0x98 ("no skip", Symbol 5986) of
// cinematic_object 3523 is 1 inline in 12097 (001_pro_corridor, prologue) and 8003 (052_med_shipapproach); the DLCs
// have none (workspace docs\Befund-CSK2-1012.md section 1). 3523 f6 opens the skip dialog 3581 only with +0x98 == 0.
// SkipUnlock finds the running scene (an instance whose script class chain holds 3523 and whose data byte +0x3d "in the
// scene" is 1; class chain as IsA 0x5749e0: type -> root +8 -> base type +0x18) and, when its +0x98 is 1, writes 0
// there (RAM only, this instance) - but only when the loading screen is gone (sub-module Status: the state word is not
// "loading" / "stuck"), module Loading runs no load and no stream unit is loading (table 0xdbab40, state byte 1). Why
// (the owner, 2026-12-10): "Muesste man nicht hoechstens auf den Ladebildschirm warten?" - 001 starts under the loading
// screen; 052 is itself the cover of the l1_ship_exterior load ("hiding L1_seatop, waiting for shipexterior to load.").
// The game's 1.0 s skip clock stays; then B then A (and HoldSkip) work as in any scene (live 2026-12-10 11:55, the byte
// written by hand: "Skipping Cine, A was pressed", terrain and save as without the skip). Back to 1 when +0x3d goes 0
// (Cine_End ran), the cinematic test ends, the unit changes or the switch goes off - only when the instance still has the
// same script object and data. One [Cine] UnlockSkip line per scene for: locked, waiting for loading, unlocked, relocked.
const DWORD kUsInstFirst = 0x00d98d54;        // first instance, +8 next (core kFirstInstance)
const DWORD kUsUnits = 0x00dbab40, kUsUnitsEnd = 0x00dbc640, kUsUnitStride = 0xd8;   // +4 state byte (1 loading, 2
                                                                                     // loaded), +0xc name (ENGINE)
const DWORD kUsScriptTypeVt = 0x0084e4d4;     // runtime ScriptType (core kS5ScrObjVt)
const DWORD kUsCineScript = 3523;             // cinematic_object (generalbank)
const DWORD kUsInScene = 0x3d, kUsLock = 0x98;   // data bytes: 1 from Cine_Start to Cine_End; 1 = the skip is locked
const DWORD kUsPollMs = 250, kUsSlowPollMs = 1000;
const LONG kUsFastScans = 8;                  // instance scans at 250 ms per cinematic, then once a second
volatile LONG g_usWant = 0;                   // [Cine] UnlockSkip
volatile LONG g_usUnlocks = 0;                // scenes unlocked since the start
struct UsScene {
    DWORD inst, so, data, found, waitAt;      // the scene's instance, script object, data block; tick found / waiting since
    LONG intro, scans;                        // its intro id; instance scans in this cinematic
    WORD cls;                                 // its own class Symbol (root +8)
    bool locked, unlocked;                    // +0x98 was 1 when found; TruMenu wrote 0
    char unit[48], why[160];                  // the unit at the find; the last "waiting for loading" reason
};
UsScene g_us = {};                            // game thread only
char g_usLast[240] = "none yet";

void UsNote(int level, const char *text) {
    strncpy_s(g_usLast, sizeof(g_usLast), text, _TRUNCATE);
    Log(level, "[Cine] UnlockSkip: %s", text);
}
// the script class chain of so holds the runtime ScriptType base
bool UsChainHas(DWORD so, DWORD base) {
    DWORD type = 0;
    if (!ReadDword(so + 8, &type)) return false;
    for (int depth = 0; type && depth < 16; ++depth) {
        DWORD vt = 0, root = 0;
        if (!ReadDword(type, &vt) || vt != kUsScriptTypeVt) return false;
        if (type == base) return true;
        if (!ReadDword(type + 8, &root) || !root || !ReadDword(root + 0x18, &type)) return false;
    }
    return false;
}
// the scene's instance still has the same script object and data block
bool UsSame() {
    DWORD so = 0, data = 0;
    return g_us.inst && ReadDword(g_us.inst + 0x60, &so) && so == g_us.so && ReadDword(so + 0xc, &data) &&
           data == g_us.data;
}
// the running scene: an instance of a 3523 class with +0x3d == 1 (false = none)
bool UsFind(DWORD base) {
    DWORD inst = 0;
    ReadDword(kUsInstFirst, &inst);
    for (int guard = 0; inst && guard < 4096; ++guard) {
        DWORD so = 0, data = 0, next = 0;
        BYTE in = 0;
        if (ReadDword(inst + 0x60, &so) && so && ReadDword(so + 0xc, &data) && data &&
            ReadByte(data + kUsInScene, &in) && in == 1 && UsChainHas(so, base)) {
            DWORD intro = 0, type = 0, root = 0;
            WORD cls = 0;
            ReadDword(inst + 0x58, &intro);
            if (ReadDword(so + 8, &type) && type && ReadDword(type + 8, &root) && root) ReadWord(root + 8, &cls);
            g_us.inst = inst;
            g_us.so = so;
            g_us.data = data;
            g_us.intro = static_cast<LONG>(intro);
            g_us.cls = cls;
            return true;
        }
        if (!ReadDword(inst + 8, &next)) return false;
        inst = next;
    }
    return false;
}
// the stream units in state 1 (loading), names into o; the count
int UsUnitsLoading(char *o, size_t n) {
    int count = 0;
    o[0] = 0;
    for (DWORD e = kUsUnits; e < kUsUnitsEnd; e += kUsUnitStride) {
        BYTE state = 0;
        if (!ReadByte(e + 4, &state) || state != 1) continue;
        char name[48];
        if (!ReadString(e + 0xc, name, sizeof(name)) || !name[0]) strncpy_s(name, sizeof(name), "?", _TRUNCATE);
        const size_t used = strlen(o);
        Out(o + used, n - used, "%s%s", count ? ", " : "", name);
        ++count;
    }
    return count;
}
// why the lock stays now ("" = the loading is over); the reuse of game.status and module Loading's load state
void UsLoadingWhy(char *o, size_t n) {
    o[0] = 0;
    StNow s;
    StRead(&s, false);
    if (!strcmp(s.word, "loading") || !strcmp(s.word, "stuck")) {
        Out(o, n, "loading screen (game.status %s: main state %lu, loading screen %s by %s)", s.word, s.state,
            s.load == 1 ? "shown" : s.load == 0 ? "off" : "?", s.loadBy);
        return;
    }
    int (*const loadFn)(LONG *, DWORD *, char *, size_t) = g_loadState;
    LONG loads = 0;
    if (loadFn && loadFn(&loads, nullptr, nullptr, 0) == 1) {
        Out(o, n, "a load runs (module Loading, load %ld)", loads);
        return;
    }
    char names[112];
    const int units = UsUnitsLoading(names, sizeof(names));
    if (units) Out(o, n, "%d stream unit(s) loading: %s", units, names);
}
void UsReset() {
    const LONG scans = g_us.scans;
    g_us = {};
    g_us.scans = scans;
}
// the byte back to 1 (only the same instance, only when it is still 0)
void UsRelock(const char *reason) {
    char line[240];
    BYTE lock = 0xff;
    if (!UsSame() || !ReadByte(g_us.data + kUsLock, &lock)) {
        Out(line, sizeof(line), "intro %ld: relock skipped (%s) - the instance has another script object / data now (unit "
            "gone?)", g_us.intro, reason);
        UsNote(0, line);
        return;
    }
    if (lock != 0) {
        Out(line, sizeof(line), "intro %ld: relock not needed (%s) - +0x98 is %u already", g_us.intro, reason, lock);
        UsNote(1, line);
        return;
    }
    const BYTE one = 1;
    const bool ok = WriteBytes(g_us.data + kUsLock, &one, 1);
    Out(line, sizeof(line), "intro %ld (class sym %u, unit %s) %s (%s) - +0x98 0 -> 1 at 0x%08lx", g_us.intro, g_us.cls,
        g_us.unit[0] ? g_us.unit : "-", ok ? "relocked" : "relock FAILED (write)", reason, g_us.data + kUsLock);
    UsNote(ok ? 1 : 0, line);
}
// a locked scene: wait for the loading, then write 0
void UsGate(DWORD now) {
    char why[160], line[240];
    UsLoadingWhy(why, sizeof(why));
    if (why[0]) {
        if (!strcmp(why, g_us.why)) return;
        strncpy_s(g_us.why, sizeof(g_us.why), why, _TRUNCATE);
        if (!g_us.waitAt) g_us.waitAt = now ? now : 1;
        Out(line, sizeof(line), "intro %ld: waiting for loading - %s (%lu ms after the find)", g_us.intro, why,
            now - g_us.found);
        UsNote(1, line);
        return;
    }
    BYTE lock = 0;
    if (!ReadByte(g_us.data + kUsLock, &lock) || lock != 1) {
        Out(line, sizeof(line), "intro %ld: +0x98 is %u now - not written", g_us.intro, lock);
        UsNote(1, line);
        g_us.locked = false;
        return;
    }
    const BYTE zero = 0;
    const bool ok = WriteBytes(g_us.data + kUsLock, &zero, 1);
    g_us.unlocked = ok;
    if (ok) InterlockedIncrement(&g_usUnlocks);
    Out(line, sizeof(line), "intro %ld (class sym %u, unit %s) %s - +0x98 1 -> 0 at 0x%08lx, %lu ms after the find (%s)",
        g_us.intro, g_us.cls, g_us.unit[0] ? g_us.unit : "-", ok ? "unlocked" : "unlock FAILED (write)",
        g_us.data + kUsLock, now - g_us.found, g_us.waitAt ? "waited for loading" : "no wait");
    UsNote(ok ? 1 : 0, line);
}
// a known scene: its end (relock) or its gate
void UsFollow(DWORD now) {
    BYTE in = 0;
    char unit[48];
    CurrentUnit(unit, sizeof(unit));
    const char *end = !UsSame() ? "instance changed" : !ReadByte(g_us.data + kUsInScene, &in) || in != 1 ?
                      "scene ended (+0x3d 0)" : !CinematicNow() ? "cinematic test false" :
                      _stricmp(unit, g_us.unit) ? "unit changed" : nullptr;
    if (end) {
        if (g_us.unlocked) UsRelock(end);
        else if (g_us.locked) {
            char line[200];
            Out(line, sizeof(line), "intro %ld: %s while waiting for loading - never unlocked", g_us.intro, end);
            UsNote(1, line);
        }
        UsReset();
        return;
    }
    if (g_us.locked && !g_us.unlocked) UsGate(now);
}
// game thread (module tick)
void UsTick() {
    static DWORD last = 0;
    const DWORD now = GetTickCount();
    const DWORD every = g_us.inst || g_us.scans < kUsFastScans ? kUsPollMs : kUsSlowPollMs;
    if (now - last < every) return;
    last = now;
    if (!g_usWant) {
        if (g_us.unlocked) UsRelock("cine.unlockskip 0");
        if (g_us.inst || g_us.scans) g_us = {};
        return;
    }
    if (g_us.inst) { UsFollow(now); return; }
    if (!CinematicNow()) { g_us.scans = 0; return; }
    if (g_us.scans < 0) return;               // this cinematic's scene is decided (not locked)
    const DWORD base = S5ScriptObject(kUsCineScript);
    if (!base) return;
    ++g_us.scans;
    if (!UsFind(base)) return;
    g_us.found = now ? now : 1;
    CurrentUnit(g_us.unit, sizeof(g_us.unit));
    BYTE lock = 0;
    ReadByte(g_us.data + kUsLock, &lock);
    if (lock != 1) {                          // a free scene: nothing to do until the cinematic ends
        g_us = {};
        g_us.scans = -1;
        return;
    }
    g_us.locked = true;
    char line[240];
    Out(line, sizeof(line), "intro %ld (class sym %u, unit %s, data 0x%08lx) is locked (+0x98 = 1)", g_us.intro, g_us.cls,
        g_us.unit[0] ? g_us.unit : "-", g_us.data);
    UsNote(1, line);
    UsGate(now);
}
void ValUnlockSkip(char *o, size_t n) {
    Out(o, n, "%ld (%ld unlocked; last: %s)", static_cast<LONG>(g_usWant), static_cast<LONG>(g_usUnlocks), g_usLast);
}
bool RunUnlockSkip(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_usWant != 0);
    InterlockedExchange(&g_usWant, on ? 1 : 0);
    IniKeepInt("Cine", "UnlockSkip", on ? 1 : 0);
    Log(1, "[Cine] cine.unlockskip %d: [Cine] UnlockSkip=%d written (locked cutscenes get the game's skip after the "
        "loading)", on ? 1 : 0, on ? 1 : 0);
    Out(o, n, "cine.unlockskip %d (1 = a locked cutscene gets the game's skip dialog once the loading screen is gone and no "
        "unit loads; [Cine] UnlockSkip=%d written)", on ? 1 : 0, on ? 1 : 0);
    return true;
}

// ---- module calls ----
void PadReadOptions(const char *ini) {
    LONG v = OptInt(ini, "Pad", "LogReal");
    if (v < 0 || v > 2) v = 0;
    InterlockedExchange(&g_logReal, v);
    InterlockedExchange(&g_hsWant, OptInt(ini, "Cine", "HoldBSkip") ? 1 : 0);   // 0.23.51 (CSK1)
    LONG ms = OptInt(ini, "Cine", "HoldBMs");
    if (ms < kHsMsMin || ms > kHsMsMax) ms = kHsMsDefault;
    InterlockedExchange(&g_hsMs, ms);
    InterlockedExchange(&g_usWant, OptInt(ini, "Cine", "UnlockSkip") ? 1 : 0);   // 0.23.54 (CSK3)
}
void PadStart() {
    MmChecks();
    g_padMix = PadMix;
    g_padSteer = PadSteer;                    // 0.23.37 (TRV1c): module Story's stick walk
    g_scriptLine = PadScriptLine;             // 0.23.6: game.mainmenu's player-status screen
    InterlockedExchange(&g_stOn, 1);          // 0.23.20 (TL1): game.status / wait.state / the status exports
    g_frameStatus = StFrameStatus;            // 0.23.22 (FRM1): the state word in the [Frame] slow frame lines
    g_loadScreen = StLoadScreen;              // 0.23.43 (LDB1b): module Loading's start / end of a load
    g_cineHoldWant = HsWantDraw;              // 0.23.51 (CSK1): the hold-B circle
    g_cineHoldDraw = HsDraw;
    Log(1, "0.23.51 module Pad, sub-module HoldSkip: [Cine] HoldBSkip %ld, HoldBMs %ld (hold B in a cutscene = A on the "
        "pad path after the circle; the game's B then A unchanged)", static_cast<LONG>(g_hsWant), static_cast<LONG>(g_hsMs));
    Log(1, "0.23.54 module Pad, sub-module SkipUnlock: [Cine] UnlockSkip %ld (a cutscene locked by +0x98 gets the game's "
        "skip once the loading screen is gone and no unit loads; relocked at its end)", static_cast<LONG>(g_usWant));
    const int misses = RingDegMisses();
    Log(misses ? 0 : 1, "0.23.6 module Pad: pad.press / pad.seq / pad.stick mix into PadHook after the real XInputGetState; "
        "[Pad] LogReal %ld; game.mainmenu %s (B on the player-status screen needs log.script, now %ld); 0.23.20 game.status / "
        "wait.state (loading screen from the script lines: log.script), pad.ring angles %s", static_cast<LONG>(g_logReal),
        g_mmOk ? "ready" : "off (byte checks)", static_cast<LONG>(g_scriptLog),
        misses ? "NOT all in their sectors (pad.ring refuses)" : "in their sectors (14)");
}
void PadTick() {
    MmWatchTick();
    MbTick();
    StTick();                                 // 0.23.20 (TL1): [Status] line per change of the state word
    UsTick();                                 // 0.23.54 (CSK3): sub-module SkipUnlock
}
void PadShutdown() {
    if (g_us.unlocked) UsRelock("shutdown");  // 0.23.54 (CSK3): the scene's own value back
    InterlockedExchange(&g_stOn, 0);
    g_frameStatus = nullptr;
    g_loadScreen = nullptr;                   // 0.23.43 (LDB1b)
    g_cineHoldWant = nullptr;                 // 0.23.51 (CSK1)
    g_cineHoldDraw = nullptr;
    InterlockedExchange(&g_hsPhase, kHsIdle);
    g_padMix = nullptr;
    g_padSteer = nullptr;
    g_scriptLine = nullptr;
    InterlockedExchange(&g_runActive, 0);
    InterlockedExchange(&g_stkActive, 0);
    InterlockedExchange(&g_steerActive, 0);
    InterlockedExchange(&g_holdActive, 0);    // 0.23.73 (PADH1)
}
bool PadItemWhy(const char *id, char *why, size_t n) {
    if (_stricmp(id, "game.mainmenu") || g_mmOk) return false;
    Out(why, n, "sub-module MainMenu: byte checks %s", g_mmWhy);
    return true;
}
void PadModuleState(char *o, size_t n) {
    Out(o, n, "Press %s, Stick %s, Hold %s, RealLog %ld, MainMenu %s, Status %s, HoldSkip %s (%ld ms, %ld skips), "
        "SkipUnlock %s (%ld unlocked)", g_runActive ? "runs" : "idle", g_stkActive ? "runs" : "idle",
        g_holdActive ? "runs" : "idle", static_cast<LONG>(g_logReal),
        g_mmOk ? "ok" : g_mmWhy, g_stOn ? (g_scriptLog ? "ok" : "ok (loading screen needs log.script)") : "off",
        g_hsWant ? "on" : "off", static_cast<LONG>(g_hsMs), static_cast<LONG>(g_hsSkips), g_usWant ? "on" : "off",
        static_cast<LONG>(g_usUnlocks));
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
                          "100 ms each, 250 ms apart), e.g. RB RB RB; 0.23.6: LS=<dir|deg>[@pct][:ms] / RS=.. / LS=off "
                          "hold a stick from that step until the next LS= / RS= or the end, e.g. LS=167 A (A comes "
                          "while the stick is held)", false, ValPadLast, RunPadSeq},
    {"pad.stick", "action", "0.23.6 <L|R> <up|down|left|right|upleft|upright|downleft|downright|degrees 0 = up, clockwise> "
                            "[ms 1 .. 3000, default 300] [strength 1 .. 100 %, default 100] [+<button>]: a held thumbstick "
                            "on the pad path (own slot: pad.press works while it is held); +A presses A from half the "
                            "hold time for 100 ms while the stick stays (ms >= 250) - the ring takes A only while the "
                            "stick is held; 0.23.8: +A! presses A only when the ring's selection (ring sel) is the "
                            "slot of this angle (left stick; checked every poll from half the hold time, the stick "
                            "stays until A is up; never matched = not pressed, the line says so)", false, ValPadLast,
     RunPadStick},
    {"pad.stop", "action", "0.23.5: ends pad.press / pad.seq (the buttons are released at the next poll); 0.23.6 also "
                           "pad.stick; 0.23.73 also pad.hold", false, ValPadLast, RunPadStop},
    {"pad.hold", "action", "0.23.73 (PADH1) <button>[+<button>..] <seconds 1 .. 60> | off: holds the buttons without a "
                           "release (one press for the game and for TruShadowPower's meter through TruMenuPadSim), e.g. "
                           "pad.hold LB+RB 30 = the shadow power held 30 s; own slot (pad.press A works meanwhile); ends at "
                           "the time, pad.hold off, pad.stop, TruMenu's bar / menu / ring, a level change or the loading "
                           "screen (one line with the reason); refused like pad.press; a [Pad] hold line every 5 s",
     false, ValPadHold, RunPadHold, kTmSession},
    {"pad.state", "info", "0.23.5: simulation running / idle, the last simulated press (ms, frames, polls by the game), the "
                          "polled pad indexes, [Pad] LogReal, the last game.mainmenu; 0.23.6: pad.stick, the ring's "
                          "selection (ring sel, m0xa80 of script 7; 0.23.8 read through its uiintproperty value "
                          "object), the player-status screen", false, ValPadState,
     nullptr},
    {"pad.logreal", "int", "0.23.5 [Pad] LogReal <0 | 1 | 2>: 1 = a line per real press of A, 2 = of every button (the same "
                           "fields as the simulated line); no argument = off <-> A", false, ValPadLogReal, RunPadLogReal},
    {"game.mainmenu", "action", "0.23.5: from a level back to the main menu the way the pause menu's QUIT GAME -> yes does "
                                "it (dialog case 4: 0x483810, front end 1 / 3, uigamedata f39 0x77e460 -> GameTracker+0xb8 "
                                "= 2); refused on the loading screen, in a cinematic, in the front end and while a level "
                                "change is pending; 0.23.6: then B once on the player-status screen (script line "
                                "'Opening Initial Settings screen...' within 3 s, needs log.script) up to the ring main "
                                "menu, never A", true, ValMainMenu, RunMainMenu},
    {"pad.ring", "action", "0.23.20 <position 1 .. 14> [ms, default 800] [+A | +A!]: pad.stick L on the middle of the "
                           "position's sector as the game's ring computes it (1 top, 2 .. 7 left half, 8 .. 13 right "
                           "half, 14 bottom; the right half's sectors lie half a slot before their symbols), e.g. pad.ring 7 "
                           "800 +A! = DLC", false, ValPadLast, RunPadRing},
    {"game.status", "info", "0.23.20: what the game does now, one line - state word, main state, front end (menu / film / "
                            "transition / teaser), film handle, ring open + selection + sub-ring, loading screen shown "
                            "(script lines, log.script) and STUCK? when the level runs under it, unit, checkpoint, "
                            "cinematic, pause, Lara control, last Present", false, ValGameStatus, nullptr, kTmReading},
    {"wait.state", "action", "0.23.20 <state> [seconds 1 .. 600, default 30]: answers when game.status reaches the state "
                             "(mainmenu submenu frontend film teaser transition outfit loading stuck level play cine "
                             "pause frames, 0.23.29: unit=<unit> = Lara in that unit with the level running, "
                             "!<state> = not) or err timeout with the status; only over TruLink (blocks "
                             "the calling thread; TruLink's own wait.state keeps its other clients going)", false,
     ValGameStatus, RunWaitState, kTmReading},
    {"cine.holdbskip", "bool", "0.23.51 (CSK1) [Cine] HoldBSkip: hold B in a cutscene - a filling circle (bottom right), "
                               "when full A on the pad path (the game's own skip dialog: B opens it, A skips); released "
                               "earlier = nothing; B then A unchanged; not in the pause menu / PDA / loading screen",
     false, ValHoldBSkip, RunHoldBSkip},
    {"cine.holdbms", "int", "0.23.51 (CSK1) [Cine] HoldBMs <300 .. 3000>: how long B is held for cine.holdbskip "
                            "(default 1000)", false, ValHoldBMs, RunHoldBMs},
    {"cine.unlockskip", "bool", "0.23.54 (CSK3) [Cine] UnlockSkip: a cutscene the game locks (+0x98 = 1: 001 prologue "
                                "corridor, 052 ship approach) gets the game's skip dialog (B then A, HoldBSkip) once the "
                                "loading screen is gone and no unit loads; relocked at its end; RAM only",
     false, ValUnlockSkip, RunUnlockSkip},
};
const QbRow kPadRows[] = {   TRUMENU_MODULE_TABLE(Pad, ROWS)
    // pad.press / pad.seq have no row: the bar is open while a row runs, and an open bar refuses them (TruLink only)
    {"Pad-Simulation (Claude)", "Pad simulation (Claude)", "-", "pad", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Stand", "State", "pad.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"Spielzustand (game.status)", "Game state (game.status)", "game.status", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"Simulation abbrechen", "Stop the simulation", "pad.stop", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    // 0.23.73 (PADH1): pad.hold itself only over TruLink (an open bar refuses it, as pad.press); this row releases it
    {"Gehaltene Tasten loslassen (pad.hold)", "Release held buttons (pad.hold)", "pad.hold", "off", kQbAction, -1, kQcNone,
     0, kQbWhite, 0},
    {"Echte Tasten ins Log (0 / 1 A / 2 alle)", "Real buttons to the log (0 / 1 A / 2 all)", "pad.logreal", "", kQbAction,
     -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Zur\303\274ck ins Hauptmen\303\274", "Back to the main menu", "game.mainmenu", "", kQbAction, -1, kQcNone, 0, kQbCheat,
     kQfConfirm},
    {"Szene: B halten = \303\274berspringen", "Cutscene: hold B = skip", "cine.holdbskip", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Gesperrte Szenen freigeben", "Unlock locked cutscenes", "cine.unlockskip", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kPadHelp[] = {   TRUMENU_MODULE_TABLE(Pad, HELP)
    // (help rows hold at most 60 characters per language)
    {"pad.state", "", "Nur lesen: Simulation, Stick, Ring-Auswahl, LogReal|Read only: simulation, stick, ring selection, "
                      "LogReal"},
    {"pad.stop", "", "Bricht pad.press / seq / stick / hold ab, alles los|Ends pad.press / seq / stick / hold, all "
                     "released"},
    {"pad.hold", "off", "L\303\244sst die von pad.hold gehaltenen Tasten los|Releases the buttons pad.hold holds"},
    {"pad.logreal", "", "0 aus, 1 echtes A, 2 alle Tasten ins Log|0 off, 1 real A, 2 every button to the log"},
    {"game.mainmenu", "", "Wie Pause > Spiel beenden > Ja: ins Hauptmen\303\274|As pause > quit game > yes: to the main "
                          "menu"},
    {"game.status", "", "Nur lesen: Men\303\274 / Film / Laden / Level, Ladebild, Lara|Read only: menu / film / loading / "
                        "level, loading screen"},
    {"cine.holdbskip", "", "B halten, Kreis voll: A dr\303\274cken = Szene weg|Hold B, circle full: A = cutscene skipped"},
    {"cine.unlockskip", "", "Gesperrte Szene nach dem Laden mit B, A weg|Locked cutscene: B, A skips after loading"},
};
const TmSub kPadSubs[] = {
    {"Press", "Tastendruck simulieren (pad.press, pad.seq)", "Simulated press (pad.press, pad.seq)"},
    {"Hold", "Tasten lange halten (pad.hold, bis 60 s)", "Buttons held for long (pad.hold, up to 60 s)"},   // 0.23.73
    {"Stick", "Stick halten (pad.stick, pad.seq LS=, pad.ring), Ring-Auswahl", "Held stick (pad.stick, pad.seq LS=, "
                                                                               "pad.ring), ring selection"},
    {"RealLog", "Echte Tasten ins Log ([Pad] LogReal)", "Real buttons to the log ([Pad] LogReal)"},
    {"MainMenu", "Zur\303\274ck ins Hauptmen\303\274 (game.mainmenu)", "Back to the main menu (game.mainmenu)"},
    {"Status", "Spielzustand lesen und abwarten (game.status, wait.state)", "Game state, read and waited for (game.status, "
                                                                           "wait.state)"},
    {"HoldSkip", "Szene \303\274berspringen mit B halten (cine.holdbskip)", "Skip a cutscene by holding B (cine.holdbskip)"},
    {"SkipUnlock", "Gesperrte Szenen freigeben (cine.unlockskip)", "Unlock locked cutscenes (cine.unlockskip)"},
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

// 0.23.72 (TMF1, PADSP1; live 12.12. 05:21: pad.press LB+RB reached the game, TruShadowPower's meter saw nothing): the
// buttons TruMenu's simulation (pad.press / pad.seq / pad.stick +A / game.mainmenu's B; 0.23.73 pad.hold the whole time
// it holds) added to its last poll of this
// pad - for plugins that read the pad themselves. PadHook mixes them in after the call of the hook below it, so a plugin
// TruMenu wraps (game -> TruMenu -> TruShadowPower -> XInputGetState, live order) never sees them in its state; it ORs
// these in instead (one poll late when TruMenu is outside, the same poll when it is inside). Buttons the real pad holds
// are not counted (they are in the state anyway). Any thread, no lock, never blocks; pad 0..3, else 0; module Pad off = 0.
extern "C" __declspec(dllexport) DWORD __cdecl TruMenuPadSim(DWORD pad) {
    if (pad > 3 || !trumenu::g_padMix) return 0;
    return trumenu::g_lastMix[pad];
}

// 0.23.20 (TL1, TruLink 0.5.6): the status for other plugins. Any thread, never blocks (a few guarded reads).
// TruMenuGameStatus: the game.status line into out; 1 = ok, -2 = module Pad off (out names it), -1 = bad arguments.
extern "C" __declspec(dllexport) int __cdecl TruMenuGameStatus(char *out, int size) {
    if (!out || size < 16) return -1;
    if (!trumenu::g_stOn) { trumenu::Out(out, static_cast<size_t>(size), "module Pad off ([Modules] Pad=0 or not started)"); return -2; }
    trumenu::StNow s;
    trumenu::StRead(&s);
    trumenu::StLine(s, out, static_cast<size_t>(size));
    return 1;
}
// TruMenuStateIs: 1 = the state is reached now, 0 = not yet, -1 = unknown state name (out lists the names), -2 = module
// Pad off; out = the game.status line (or the reason)
extern "C" __declspec(dllexport) int __cdecl TruMenuStateIs(const char *state, char *out, int size) {
    if (!state || !out || size < 16) return -1;
    if (!trumenu::g_stOn) { trumenu::Out(out, static_cast<size_t>(size), "module Pad off ([Modules] Pad=0 or not started)"); return -2; }
    trumenu::StNow s;
    trumenu::StRead(&s);
    const int is = trumenu::StIs(state, s);
    if (is < 0) { trumenu::Out(out, static_cast<size_t>(size), "unknown state '%s' (%s)", state, trumenu::kStNames); return -1; }
    trumenu::StLine(s, out, static_cast<size_t>(size));
    return is;
}
