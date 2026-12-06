// DRAFT HN2 (2026-12-06 night, not built, not in src/asi/TruMenu): module "UiScreens" (UI screens & hints), sub-module
// "Hints" - the hint popups (uipopupmgr) and the unlock screen 23339 on one switch. Workspace docs\Befund-HN2-0612.md.
//
// Why the game still stopped with [Hints] NoFreeze=1 (live 2026-12-06 20:32, TruMenu 0.23.0, DLC 2 hint_20 / hint_02):
// HnScreenClass (core, 0.22.99) reads the class id of a screen as WORD [root + 0x14] (root = [[ScriptUIScreen+0x240]+8]+8,
// the script section). In the .drm file that word is the section id (generalbank 9: +0x14 = 9), but the ScriptType
// constructor 0x5784e0 overwrites it when the script is loaded: 0x57850c mov [esi+8], eax (root); 0x57850f
// mov [eax+0x14], esi - root +0x14 = the ScriptType object itself. The low word of a heap pointer is never 9 (nor 23339),
// so HnSkipScreen never matched, HnPauseQuery returned true for the hint popup like 0x5a9b40, and 0x78bb1e called the
// pause 0x5d4780(1) as before. The log shows it: no "[Hints] NoFreeze (hint popup ...)" line in the whole session,
// although the hook was in (20:09:05) and two popups were seen by AutoHideMs (20:32:20 / 20:32:37). AutoHideMs worked
// on its own (popup tick 0x4ccf20 runs in the UI update while the world is paused) - "Freeze ist noch da, Zeit geht".
// Fix: compare the screen's ScriptType pointer ([NsUIScreen+8]) with the resident ScriptType of the wanted id
// (S5ScriptObject = the resource table [0x8a6ed8], vtable 0x84e4d4, the same object FindResource 0x551560 returns),
// after the self check [root+0x14] == type. No new game write, the hook at 0x78bb0a stays the same.
//
// Moves out of TruMenu.cpp into this module (list only - nothing moved by HN2):
//   kOpts rows [Hints] NoFreeze / AutoHideMs / UnlockScreen (1265 .. 1274) -> kHintsOpts
//   kItems rows hints.nofreeze / hints.autohide / hints.unlockscreen (49132 .. 49140) + their 6 declarations (48075 ..
//     48080) -> kHintsItems
//   bar rows "Hinweise ohne Anhalten" / "Hinweise ausblenden nach (ms)" / "Freischalt-Bildschirm: weiterlaufen" (page
//     Figur, 53938 .. 53945) -> kHintsRows, a marker row TRUMENU_MODULE_ROWS("UiScreens") in their place
//   kQbHelp rows hints.* (55677 .. 55682) -> kHintsHelp
//   section "[Hints] NoFreeze" + "[Hints] AutoHideMs" (63412 .. 63620 without UiStackHas): kHnCall, kHnChecks,
//     kHnOrigCall, g_hnWant / g_hnUsWant / g_hnOn / g_hnSkips, HnPopupClass, HnScreenClass (replaced), HnNoteSkip,
//     HnSkipScreen, HnPauseQuery, HnOursAt, HnTick, Val/Run x 3, kHaUntilClosed, kHaClock, kHaChecks, g_haMs, g_haSet,
//     g_haChecked, HaOk, HaNow, HaNodeSet, HaPopupTick
//   the [Hints] lines of ReadOptions and the HnTick call in GsFrameTick (55976) -> HintsReadOptions / HintsTick
// Stays in the core: UiStackHas, kUiStackHead / kUiListEnd / kUiVisibleHead (also TruMenu_Golden.cpp), S5ScriptObject,
//   the step table kHaSteps of kQvHintHide (one change below), kTmKnown gets {"UiScreens", "hints.", "TruMenu_Hints.cpp"}.
// TruMenu_Module.h needs in addition: bool ReadString(DWORD, char *, size_t); extern const ImU32 kQbPlayer;
//   g_haMs / g_hnOn / g_hnUsWant stay declared there (TruMenu_Golden.cpp UsAutoHide reads them) - defined here now.
// Core change kHaSteps (owner 20:33 "Zeit an den Freeze binden", variant A of the Befund): steps 3000 .. 15000 without
//   0 - the time row exists only with NoFreeze on, so "0 = until accept" is the NoFreeze-off case.
#include "TruMenu_Module.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace trumenu {
namespace {

struct HnCheck { DWORD at; const char *hex; };

// ---- the world stop and the hook (GS7): the UI update 0x78ba40.. calls 0x5a9b40, then 0x5d4780(1) ----
const DWORD kHnCall = 0x0078bb0a, kHnQuery = 0x005a9b40;
const DWORD kHnUiListEnd = 0x00cdcc3c, kHnUiVisibleHead = 0x00cdc9e0, kHnPopupMgr = 0x00a13f5c;
const DWORD kHnScriptTypeVt = 0x0084e4d4;     // runtime ScriptType (ctor 0x5784e0)
const BYTE kHnOrigCall[5] = {0xe8, 0x31, 0xe0, 0xe1, 0xff};
const HnCheck kHnChecks[] = {
    {0x0078bb0f, "84c0 7415 803d43f1e70006 741f 6a01 e85d8ce4ff"},   // after the call: test, the pause 0x5d4780(1)
    {0x005a9b40, "8b153ccccd00 56 8b35e0c9cd00 3bf2 57 742b 8b3dfcc9cd00 3bfa 8b4e04"},   // the query: lists, end node
    {0x005a9b6e, "80b93402000000 750b"},                            // ... its +0x234 test
    // HN2: what the class test relies on
    {0x004be468, "89b740020000 c7079c7a8400 897e20"},               // NsUIScreen ctor: screen +0x240 = it, it +0x20 = screen
    {0x005784f0, "c706d4e48400"},                                  // ScriptType vtable 0x84e4d4
    {0x0057850c, "894608 897014"},                                 // type +8 = root, root +0x14 = type (the id is gone)
};

// switches: g_hnWant = [Hints] NoFreeze; g_hnUsCfg = [Hints] UnlockScreen (1 = 23339 follows NoFreeze); g_hnUsWant = the
// effective 23339 switch (read by TruMenu_Golden.cpp UsAutoHide); g_hnOn = the call at 0x78bb0a is ours
volatile LONG g_hnWant = 1, g_hnUsCfg = 1, g_hnSkips = 0, g_hnRefused = 0;
DWORD g_hnLastSkip = 0, g_hnLastStop = 0;

DWORD HnPopupClass() {
    DWORD mgr = 0, id = 0;
    return ReadDword(kHnPopupMgr, &mgr) && mgr && ReadDword(mgr + 4, &id) ? id : 0;
}
// the ScriptType of a ScriptUIScreen: +0x240 = its NsUIScreen, [+8] = ScriptType; checked: vtable 0x84e4d4 and the
// constructor's own mark [root + 0x14] == type (0x57850f). 0 = not a script screen
DWORD HnScreenType(DWORD screen) {
    DWORD ns = 0, type = 0, vt = 0, root = 0, self = 0;
    if (!ReadDword(screen + 0x240, &ns) || !ns || !ReadDword(ns + 8, &type) || !type) return 0;
    if (!ReadDword(type, &vt) || vt != kHnScriptTypeVt) return 0;
    if (!ReadDword(type + 8, &root) || !root || !ReadDword(root + 0x14, &self) || self != type) return 0;
    return type;
}
// the screen's type is the resident ScriptType of section id
bool HnTypeIs(DWORD type, DWORD id) {
    if (!type || !id) return false;
    return S5ScriptObject(id) == type;
}
void HnNoteSkip(DWORD screen, DWORD id, const char *what) {
    if (screen == g_hnLastSkip) return;
    g_hnLastSkip = screen;
    InterlockedIncrement(&g_hnSkips);
    Log(1, "[Hints] %s: screen 0x%08lx (script %lu) on the UI stack - no game pause (0x5d4780(1) not asked for), the "
           "world keeps running", what, screen, id);
}
// HN2 diagnosis: once per screen that does stop the game while the hook is in (names its type, the popup's type)
void HnNoteStop(DWORD screen, DWORD type, DWORD popup) {
    if (screen == g_hnLastStop) return;
    g_hnLastStop = screen;
    Log(1, "[Hints] pausing screen 0x%08lx (script type 0x%08lx; popup class %lu = type 0x%08lx, 23339 = type 0x%08lx) "
           "stops the game as the original (0x5d4780(1))", screen, type, popup, S5ScriptObject(popup),
        S5ScriptObject(kUsScript));
}
bool HnSkipScreen(DWORD screen, DWORD type, DWORD popup) {
    if (g_hnWant && HnTypeIs(type, popup)) {
        HnNoteSkip(screen, popup, "NoFreeze (hint popup, the popup manager's class)");
        return true;
    }
    if (g_hnUsWant && HnTypeIs(type, kUsScript)) {
        HnNoteSkip(screen, kUsScript, "UnlockScreen (unlock screen 23339)");
        return true;
    }
    return false;
}
// a visible screen that is on the UI stack and pauses (+0x234)
bool HnPausingOnStack(DWORD screen) {
    BYTE pauses = 0;
    return screen && ReadByte(screen + 0x234, &pauses) && pauses && UiStackHas(screen);
}
// = 0x5a9b40 (a visible screen [0xcdc9e0] that is on the UI stack and has +0x234), except for the skipped classes
bool __cdecl HnPauseQuery() {
    DWORD end = 0, node = 0;
    const DWORD popup = HnPopupClass();
    if (!ReadDword(kHnUiListEnd, &end) || !ReadDword(kHnUiVisibleHead, &node)) return false;
    for (int i = 0; node && node != end && i < 256; ++i) {
        DWORD screen = 0, next = 0;
        if (!ReadDword(node + 4, &screen) || !ReadDword(node, &next)) return false;
        node = next;
        if (!HnPausingOnStack(screen)) continue;
        const DWORD type = HnScreenType(screen);
        if (HnSkipScreen(screen, type, popup)) continue;
        HnNoteStop(screen, type, popup);
        return true;
    }
    return false;
}
bool HnOursAt() {
    BYTE op = 0;
    DWORD rel = 0;
    const DWORD want = reinterpret_cast<DWORD>(&HnPauseQuery) - (kHnCall + 5);
    return ReadByte(kHnCall, &op) && op == 0xe8 && ReadDword(kHnCall + 1, &rel) && rel == want;
}
bool HnTailOk() {
    for (const HnCheck &k : kHnChecks)
        if (!HexBytesAt(k.at, k.hex)) return false;
    return true;
}
bool HnWriteCall(bool ours) {
    if (!ours) return WriteBytes(kHnCall, kHnOrigCall, 5);
    BYTE call[5] = {0xe8, 0, 0, 0, 0};
    const DWORD rel = reinterpret_cast<DWORD>(&HnPauseQuery) - (kHnCall + 5);
    memcpy(call + 1, &rel, 4);
    return WriteBytes(kHnCall, call, 5);
}

// ---- AutoHideMs (GI1, unchanged): a popup node waiting for accept (time -1) gets "now + AutoHideMs" ----
const DWORD kHaUntilClosed = 0xbf800000;       // -1.0f
const DWORD kHaClock = 0x00597f70;
typedef unsigned __int64(__cdecl *HaClockFn)();
const HnCheck kHaChecks[] = {
    {0x005abf7b, "e84021f1ff 8bc8 e8990ff2ff"},                        // UI update: manager 0x4be0c0, tick 0x4ccf20
    {0x004be0c0, "a15c3fa100 c3"},                                     // the manager [0xa13f5c]
    {0x004ccf6e, "d90530118400 d85f10 dfe0 f6c444 0f8bff000000"},       // time +0x10 == -1: skip
    {0x004ccf82, "8b442418 2b4708 8b4c241c 1b4f0c"},                    // now - start (+8 / +0xc)
    {0x004ccf9c, "dc0dd0168400"},                                      // x 0.001
    {0x004ccfaa, "d94710 ded9 dfe0 f6c441 0f8ac7000000"},               // time > elapsed: skip
    {0x004ccfc0, "8bc7 8b3f 8b7018"},                                  // next, screen object +0x18
    {0x004cd03c, "e81f812d00"},                                        // 0x7a5160 on it
    {0x004cd0d0, "8b4614"},                                            // name +0x14
    {0x007a5160, "56 8bf1 8b0e 8b410c 85c0 7405 0fb600 eb02 33c0 8b1584b70501"},   // vt [0x105b784]
    {0x00597f70, "e89bffffff 6a00 68e8030000 52 50 e8bde92700 c3"},     // the clock
    {0x00841130, "000080bf"},                                          // -1.0f
    {0x008416d0, "000000e04d62503f"},                                  // 0.001 (double)
};
volatile LONG g_haSet = 0;
int g_haChecked = 0;                           // 0 = not yet, 1 = ok, -1 = failed
bool HaOk() {
    if (g_haChecked) return g_haChecked > 0;
    int bad = 0;
    for (const HnCheck &k : kHaChecks) {
        if (HexBytesAt(k.at, k.hex)) continue;
        ++bad;
        Log(0, "[Hints] AutoHideMs: 0x%08lx does not match - hints are not hidden after a time", k.at);
    }
    g_haChecked = bad ? -1 : 1;
    if (!bad) Log(1, "[Hints] AutoHideMs: %d byte checks ok (popup tick 0x4ccf20, node time +0x10, close 0x7a5160)",
                  static_cast<int>(_countof(kHaChecks)));
    return !bad;
}
unsigned __int64 HaNow() {
    __try {
        return reinterpret_cast<HaClockFn>(kHaClock)();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        return 0;
    }
}
void HaNodeSet(DWORD node, unsigned __int64 now, LONG ms) {
    DWORD lo = 0, hi = 0, name = 0, obj = 0;
    char text[48] = "?";
    if (!ReadDword(node + 8, &lo) || !ReadDword(node + 0xc, &hi)) return;
    if (ReadDword(node + 0x14, &name) && name) ReadString(name, text, sizeof(text));
    ReadDword(node + 0x18, &obj);
    const unsigned __int64 start = (static_cast<unsigned __int64>(hi) << 32) | lo;
    const double shown = now > start ? static_cast<double>(now - start) * 0.001 : 0.0;
    const float t = static_cast<float>(shown + ms / 1000.0);
    if (!WriteBytes(node + 0x10, &t, 4)) return;
    InterlockedIncrement(&g_haSet);
    Log(1, "[Hints] AutoHideMs %ld: popup '%s' (node 0x%08lx, screen object 0x%08lx, shown %.2f s) time -1 -> %.2f s - "
           "the game's popup tick 0x4ccf20 closes it then (0x7a5160, script vt 3)", ms, text, node, obj, shown,
        static_cast<double>(t));
}
// game thread, every frame: the nodes of the popup manager that wait for accept - only while NoFreeze is in
void HaPopupTick() {
    const LONG ms = g_haMs;
    if (!g_hnOn || !g_hnWant || ms <= 0 || !HaOk()) return;
    DWORD mgr = 0, head = 0, node = 0;
    if (!ReadDword(kHnPopupMgr, &mgr) || !mgr || !ReadDword(mgr, &head) || !head || !ReadDword(head, &node)) return;
    unsigned __int64 now = 0;
    for (int i = 0; node && node != head && i < 32; ++i) {
        DWORD next = 0, time = 0;
        const DWORD cur = node;
        if (!ReadDword(cur, &next) || !ReadDword(cur + 0x10, &time)) return;
        node = next;
        if (time != kHaUntilClosed) continue;
        if (!now) now = HaNow();
        if (now) HaNodeSet(cur, now, ms);
    }
}

// ---- the binding (owner 2026-12-06 20:33): NoFreeze off = accept as the original, on = the world runs + hide ----
// 23339 follows the same switch when [Hints] UnlockScreen=1 (owner 18:57 "durch den gleichen Haken")
void HnApplyBinding() {
    InterlockedExchange(&g_hnUsWant, g_hnWant && g_hnUsCfg ? 1 : 0);
}
// game thread (HintsTick): puts the hook in / out once per change
void HnHookTick() {
    HnApplyBinding();
    const bool want = g_hnWant != 0 || g_hnUsWant != 0;
    if (want == (g_hnOn != 0)) return;
    const bool tail = HnTailOk();
    const bool orig = tail && HexBytesAt(kHnCall, "e831e0e1ff"), ours = tail && HnOursAt();
    const bool ok = want ? (ours || (orig && HnWriteCall(true))) : (orig || (ours && HnWriteCall(false)));
    if (!ok) {
        Log(0, "[Hints] NoFreeze %s refused - bytes at 0x%08lx / 0x%08lx / the ScriptType constructor are neither the "
               "original nor ours", want ? "on" : "off", kHnCall, kHnQuery);
        InterlockedExchange(&g_hnWant, 0);
        InterlockedExchange(&g_hnUsWant, 0);
        InterlockedExchange(&g_hnRefused, 1);
        return;
    }
    InterlockedExchange(&g_hnOn, want ? 1 : 0);
    g_hnLastSkip = g_hnLastStop = 0;
    Log(1, "[Hints] NoFreeze %ld (23339 %s): 0x%08lx call %s (popup class %lu by its ScriptType 0x%08lx; the pause menu, "
           "the PDA and every other pausing screen stop the game as before)", static_cast<LONG>(g_hnWant),
        g_hnUsWant ? "runs too" : "stops", kHnCall, want ? "HnPauseQuery" : "0x5a9b40 (original)", HnPopupClass(),
        S5ScriptObject(HnPopupClass()));
}
void HintsTick() {
    HaPopupTick();
    HnHookTick();
}

// ---- items ----
void ValHintsNoFreeze(char *o, size_t n) { Out(o, n, "%d%s", g_hnOn && g_hnWant ? 1 : 0, g_hnSkips ? " (popups seen)" : ""); }
bool RunHintsNoFreeze(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_hnWant != 0);
    InterlockedExchange(&g_hnWant, on ? 1 : 0);
    InterlockedExchange(&g_hnRefused, 0);
    IniKeepInt("Hints", "NoFreeze", on ? 1 : 0);
    Out(o, n, "hints.nofreeze %d (%s; [Hints] NoFreeze written)", on ? 1 : 0,
        on ? "hints stay, the world runs, they go after hints.autohide; accept still closes them" :
             "hints stop the game until accept, as the original");
    return true;
}
void ValHintsAutoHide(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_haMs)); }
bool RunHintsAutoHide(const char *arg, char *o, size_t n) {
    if (!arg || !*arg) { Out(o, n, "hints.autohide %ld ms (1000 .. 60000; only with hints.nofreeze 1)", static_cast<LONG>(g_haMs)); return true; }
    long ms = atol(arg);
    ms = ms < 1000 ? 1000 : (ms > 60000 ? 60000 : ms);
    InterlockedExchange(&g_haMs, ms);
    IniKeepInt("Hints", "AutoHideMs", ms);
    Log(1, "[Hints] hints.autohide %ld: with NoFreeze a hint hides itself after %ld ms ([Hints] AutoHideMs written)", ms, ms);
    Out(o, n, "hints.autohide %ld ms ([Hints] AutoHideMs written)", ms);
    return true;
}
void ValHintsUnlockScreen(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_hnUsCfg)); }
bool RunHintsUnlockScreen(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_hnUsCfg != 0);
    InterlockedExchange(&g_hnUsCfg, on ? 1 : 0);
    IniKeepInt("Hints", "UnlockScreen", on ? 1 : 0);
    Out(o, n, "hints.unlockscreen %d (1 = screen 23339 follows hints.nofreeze; 0 = it always stops the game until accept)",
        on ? 1 : 0);
    return true;
}

// ---- the module's interface to the core ----
void HintsReadOptions(const char *ini) {
    InterlockedExchange(&g_hnWant, OptInt(ini, "Hints", "NoFreeze") != 0 ? 1 : 0);
    InterlockedExchange(&g_hnUsCfg, OptInt(ini, "Hints", "UnlockScreen") != 0 ? 1 : 0);
    const int ms = OptInt(ini, "Hints", "AutoHideMs");
    InterlockedExchange(&g_haMs, ms < 1000 ? 1000 : (ms > 60000 ? 60000 : ms));   // old INIs with 0: the minimum
}
void HintsShutdown() {
    if (!g_hnOn || !HnOursAt()) return;
    HnWriteCall(false);                        // the original call back (DLL unload)
}
// true + reason = the row is greyed / the command refused (cheap, flags only)
bool HintsItemWhy(const char *id, char *why, size_t n) {
    if (g_hnRefused) {
        Out(why, n, "Hints: bytes at 0x%08lx are neither the original nor ours (TruMenu.log [Hints])", kHnCall);
        return true;
    }
    const bool needsNoFreeze = !_stricmp(id, "hints.autohide") || !_stricmp(id, "hints.unlockscreen");
    if (!needsNoFreeze || g_hnWant) return false;
    Out(why, n, "%s", g_qbLang ? "only with 'Hints without stopping the game' on (off = accept as the original)" :
                                 "nur mit 'Hinweise ohne Anhalten' an (aus = best\303\244tigen wie das Original)");
    return true;
}
void HintsModuleState(char *o, size_t n) {
    Out(o, n, "Hints: NoFreeze %ld (hook %s), AutoHideMs %ld (%ld set), 23339 follows %ld (now %s), popups seen %ld%s",
        static_cast<LONG>(g_hnWant), g_hnOn ? "in" : "out", static_cast<LONG>(g_haMs), static_cast<LONG>(g_haSet),
        static_cast<LONG>(g_hnUsCfg), g_hnUsWant ? "runs" : "stops", static_cast<LONG>(g_hnSkips),
        g_hnRefused ? ", REFUSED (foreign bytes)" : "");
}

}  // namespace

// the effective switches, declared in TruMenu_Module.h (TruMenu_Golden.cpp UsAutoHide reads them)
volatile LONG g_haMs = 6000, g_hnOn = 0, g_hnUsWant = 0;

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kHintsOpts[] = {   TRUMENU_MODULE_TABLE(UiScreens, OPTS)
    {"Hints", "NoFreeze", "1", "0.22.99 (GS7, hints.nofreeze; HN2 binding): 1 = the hint popups (uipopupmgr: DLC 2 tutorial "
                               "hints, the main game's hints) stay on\nscreen, the world runs and they go after "
                               "AutoHideMs (accept still closes them earlier); 0 = as the original: the\ngame stops until "
                               "accept, no time"},
    {"Hints", "AutoHideMs", "6000", "0.23.0 (GI1, hints.autohide; HN2: 1000 .. 60000, only with NoFreeze=1): the time in ms "
                                    "after which a hint hides itself (the\npopup manager's node time from -1 to the value, "
                                    "the game's own timer closes it as its 10 s hint in dlc_level2_start)"},
    {"Hints", "UnlockScreen", "1", "0.23.0 (GI1, hints.unlockscreen; HN2: follows NoFreeze): 1 = the golden shotgun's "
                                   "unlock screen 23339 behaves like the hints\n(NoFreeze=1: the world runs, it hides after "
                                   "AutoHideMs; NoFreeze=0: it stops the game until accept); 0 = it always\nstops the game "
                                   "until accept"},
};
const Item kHintsItems[] = {   TRUMENU_MODULE_TABLE(UiScreens, ITEMS)
    {"hints.nofreeze", "bool", "[Hints] NoFreeze: 1 = hint popups do not stop the game and hide after hints.autohide "
                               "(accept still closes them); 0 = the original (stop until accept)", false,
     ValHintsNoFreeze, RunHintsNoFreeze},
    {"hints.autohide", "int", "[Hints] AutoHideMs <1000 .. 60000>: with hints.nofreeze 1 a hint hides itself after this "
                              "time (the game's popup timer, 0x7a5160 = script vt 3)", false, ValHintsAutoHide,
     RunHintsAutoHide},
    {"hints.unlockscreen", "bool", "[Hints] UnlockScreen: 1 = screen 23339 follows hints.nofreeze (runs + hides after "
                                   "hints.autohide, or stops until accept); 0 = it always stops until accept", false,
     ValHintsUnlockScreen, RunHintsUnlockScreen},
};
const QbRow kHintsRows[] = {   TRUMENU_MODULE_TABLE(UiScreens, ROWS)
    {"Hinweise ohne Anhalten", "Hints without stopping the game", "hints.nofreeze", "", kQbBool, -1, kQcNone, 0, kQbPlayer, 0},
    {"Hinweise ausblenden nach (ms)", "Hide hints after (ms)", "hints.autohide", "", kQbValue, -1, kQcNone, kQvHintHide,
     kQbPlayer, 0},
    {"Freischalt-Bildschirm wie Hinweise", "Unlock screen like the hints", "hints.unlockscreen", "", kQbBool, -1, kQcNone, 0,
     kQbPlayer, 0},
};
const QbHelp kHintsHelp[] = {   TRUMENU_MODULE_TABLE(UiScreens, HELP)
    {"hints.nofreeze", "", "an: Spiel l\303\244uft, Hinweis geht nach der Zeit; aus: best\303\244tigen wie das Original|on: "
                           "the game runs, the hint goes after the time; off: accept as the original"},
    {"hints.autohide", "", "Zeit bis der Hinweis verschwindet (nur mit 'ohne Anhalten')|Time until the hint goes (only with "
                           "'without stopping')"},
    {"hints.unlockscreen", "", "23339 verh\303\244lt sich wie die Hinweise|23339 behaves like the hints"},
};
const TmSub kUiScreensSubs[] = {
    {"Hints", "Hinweise: Pop-ups ohne Anhalten, ausblenden nach Zeit, 23339", "Hints: popups without stopping, hide after a "
                                                                              "time, 23339"},
};
const TmModule kUiScreensModule = {
    "UiScreens", "UI-Bildschirme & Hinweise", "UI screens & hints",
    kUiScreensSubs, static_cast<int>(_countof(kUiScreensSubs)),
    kHintsOpts, static_cast<int>(_countof(kHintsOpts)),
    kHintsItems, static_cast<int>(_countof(kHintsItems)),
    kHintsRows, static_cast<int>(_countof(kHintsRows)),
    kHintsHelp, static_cast<int>(_countof(kHintsHelp)),
    HintsReadOptions, nullptr, HintsTick, HintsShutdown, nullptr, HintsItemWhy, HintsModuleState,
};
TmRegistrar g_uiScreensRegistrar(kUiScreensModule);

}  // namespace trumenu
