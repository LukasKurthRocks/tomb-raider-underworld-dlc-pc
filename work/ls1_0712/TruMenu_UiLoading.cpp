// DRAFT LS1 (2026-12-07 morning, NOT BUILT, not in src/asi/TruMenu): module "UiLoading" - sub-module "FixedTop" of the
// UI screens topic (loading screen). Proposed home: the UiScreens topic (MODCHK-A: TruMenu_UiScreens.cpp); kept as an
// own small module here so it can be built, switched off ([Modules] UiLoading=0) and reviewed on its own; merging its
// four tables into UiScreens later is a copy job (see the end of the file). Workspace finding: docs\Befund-LS1-0712.md.
//
// IMPROVEMENT, NOT XBOX PARITY. The Xbox (title update, Xenia) and the PC retail script centre the loading-screen
// description the same way; this switch changes the look on purpose (owner 2026-12-04 13:55).
//
// What it changes (generalbank script 8:6 "uiloading", installed TU port, offsets of the section data):
//   the description text is ONE element for every loading screen: member m28 (instance +248, name Symbol 323, class
//   8:91), init block B = +0xdf34: position (0, 1.4, 100) at +0xdf4c / +0xdf50 / +0xdf54, box 23 x 3 units, size 10,
//   wrap 1, horizontal 2 (centre), VERTICAL 8 (+0xdfa8 = centred on the position). Centred means the block grows up AND
//   down: 3 lines start at ~572 px (1080p), the German DLC 1 text (5 lines) at ~543 px, right on the line under the
//   title. f19 only sets the text (8:91 f38 with the string of m40 .. m50); no script call moves or re-aligns m28 on the
//   loading screen.
//   The outfit / weapon menu after a DLC load moves the same element: timeline m25 (name 327, keys +0x11a60) y 1.4 -> 7.5,
//   m26 (328, keys +0x11a80) y 7.5 -> 1.4, both with the default target path {323, 318} = m28's position (never
//   retargeted; m23 / m24 are retargeted to the title with 8:84 f14 / f12 in f20).
// FixedTop = 1 writes, in memory only (the file stays):
//   +0xdfa8 vertical 8 -> 0 (top: the first line's box top at the position; 0 measured on the title m30 and on 23339 m2)
//   +0xdf50 y 1.4 -> TopY100 / 100 (default 0.60 = where a 3-line text starts today: 540 + 0.6 * 54 = 572 px)
//   +0x11a68 / +0x11a98 (m25 start, m26 end) 1.4 -> the same TopY
//   +0x11a78 / +0x11a88 (m25 end, m26 start) 7.5 -> MenuTopY100 / 100 (default 6.43 = where the 4-line English text
//   starts in the outfit menu today: 945 - 2 * 29 = 887 px)
// so a text of up to 3 lines (base game, DLC 2) stands where it stands today, a longer one keeps its first line there and
// grows downwards (German DLC 1: 572 .. 717 px instead of 543 .. 688; the lower band of the screen is at ~878 px).
// FixedTop = 0 writes the six file values back (only where the word is still ours).
//
// When it takes effect: the element reads its init block when the loading screen builds its members (0x57c1e0 at the
// creation of the screen; state 0 = f0 runs before every Open, so one instance per load - to confirm, see the
// finding). The words are therefore written only when no loading screen can be up: before the first level (main menu)
// or in play ([kMainState] == 1); a change made in a loading screen waits for the next play frame.
//
// Interfaces: nothing from other modules. From the core (TruMenu_Module.h): S5ScriptObject (ScriptType of a resident
// script, +8 = the section data, as TruMenu_Golden_Style.cpp), ReadDword, WriteBytes, Log, Out, BoolArg, OptInt,
// IniKeepInt, g_qbLang, kMainState. Core rows: kTmKnown {"UiLoading", "loadtext.", "TruMenu_UiLoading.cpp"} after
// "UiScreens"; marker rows TRUMENU_MODULE_OPTS / _ITEMS / _HELP("UiLoading") after those of UiScreens and
// TRUMENU_MODULE_ROWS("UiLoading") on page Character, group Movement / display, right after TRUMENU_MODULE_ROWS("UiScreens").
// Needs from TruMenu_Module.h in addition: extern const ImU32 kQbPlayer (HN2 asks for the same).
#include "TruMenu_Module.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace trumenu {
namespace {

struct LtWord { DWORD off, original; const char *what; };

const DWORD kLtScript = 6;                    // generalbank 8:6 "uiloading" (installed TU port, 75 348 bytes)
const DWORD kLtVertical = 0xdfa8;             // m28 B+0x74: 8 = centred on the position, 0 = top at the position
const DWORD kLtCentred = 8, kLtTop = 0;
const DWORD kLtF14 = 0x3fb33333, kLtF75 = 0x40f00000;   // 1.4f, 7.5f (file values; PC retail script 6 has the same)

// the six words the switch writes (file value first); y words get TopY / MenuTopY, the vertical word 0
enum LtKind { kLtIsVertical = 0, kLtIsTopY, kLtIsMenuY };
struct LtSet { DWORD off, original; LtKind kind; const char *what; };
const LtSet kLtSets[] = {
    {kLtVertical, kLtCentred, kLtIsVertical, "m28 vertical"},
    {0xdf50, kLtF14, kLtIsTopY, "m28 y"},
    {0x11a68, kLtF14, kLtIsTopY, "m25 start y"},
    {0x11a78, kLtF75, kLtIsMenuY, "m25 end y"},
    {0x11a88, kLtF75, kLtIsMenuY, "m26 start y"},
    {0x11a98, kLtF14, kLtIsTopY, "m26 end y"},
};
// context words that must hold before anything is written (installed generalbank, tools/drm_words_at.py 2026-12-07)
const LtWord kLtContext[] = {
    {0xdf4c, 0x00000000, "m28 x 0"},
    {0xdf54, 0x42c80000, "m28 z 100"},
    {0xdf68, 0x41b80000, "m28 box width 23"},
    {0xdf6c, 0x40400000, "m28 box height 3"},
    {0xdf9c, 0x0000000a, "m28 size 10"},
    {0xdfa0, 0x00000001, "m28 wrap 1"},
    {0xdfa4, 0x00000002, "m28 horizontal centre"},
    {0x11a6c, 0x42c80000, "m25 key 0 z 100"},
    {0x11a70, 0x40800000, "m25 key 1 time 4"},
    {0x11a7c, 0x42c80000, "m25 key 1 z 100"},
    {0x11a90, 0x40800000, "m26 key 1 time 4"},
    {0x11af8, 0x013e0143, "m25 path {323, 318}"},
    {0x11b08, 0x013e0143, "m26 path {323, 318}"},
};

volatile LONG g_ltWant = 0, g_ltTopY100 = 60, g_ltMenuY100 = 643;
LONG g_ltApplied = -1;                        // -1 = nothing written yet, 0 = file values, 1 = fixed top
DWORD g_ltSection = 0;                        // section data the last write went to
LONG g_ltAppliedTop = 0, g_ltAppliedMenu = 0; // the y values (1/100 unit) of that write
bool g_ltRefused = false;                     // a context word or a switch word is foreign: hands off until restart
char g_ltWhy[160] = "";
bool g_ltNotResidentLogged = false;

float LtUnits(LONG hundredths) { return static_cast<float>(hundredths) / 100.0f; }
int LtPx1080(float units) { return static_cast<int>(540.0f + units * 54.0f + 0.5f); }
DWORD LtFloatBits(float f) {
    DWORD v = 0;
    memcpy(&v, &f, 4);
    return v;
}

DWORD LtOurValue(const LtSet &s, LONG top100, LONG menu100) {
    if (s.kind == kLtIsVertical) return kLtTop;
    return LtFloatBits(LtUnits(s.kind == kLtIsTopY ? top100 : menu100));
}

// section data of 8:6, 0 = not resident
DWORD LtSection() {
    const DWORD type = S5ScriptObject(kLtScript);
    DWORD bytes = 0;
    if (!type || !ReadDword(type + 8, &bytes)) return 0;
    return bytes;
}

bool LtContextHolds(DWORD bytes) {
    for (const LtWord &w : kLtContext) {
        DWORD v = 0;
        if (ReadDword(bytes + w.off, &v) && v == w.original) continue;
        Out(g_ltWhy, sizeof(g_ltWhy), "context word +0x%lx = %08lx, expected %08lx (%s)", w.off, v, w.original, w.what);
        return false;
    }
    return true;
}

// every switch word must be the file value or the value of our last write (else someone else changed it)
bool LtSwitchWordsOurs(DWORD bytes) {
    for (const LtSet &s : kLtSets) {
        DWORD v = 0;
        if (!ReadDword(bytes + s.off, &v)) {
            Out(g_ltWhy, sizeof(g_ltWhy), "+0x%lx (%s) not readable", s.off, s.what);
            return false;
        }
        if (v == s.original) continue;
        if (g_ltApplied == 1 && v == LtOurValue(s, g_ltAppliedTop, g_ltAppliedMenu)) continue;
        Out(g_ltWhy, sizeof(g_ltWhy), "+0x%lx (%s) = %08lx: neither the file value %08lx nor ours", s.off, s.what, v,
            s.original);
        return false;
    }
    return true;
}

bool LtWriteAll(DWORD bytes, bool on, LONG top100, LONG menu100) {
    for (const LtSet &s : kLtSets) {
        const DWORD v = on ? LtOurValue(s, top100, menu100) : s.original;
        if (WriteBytes(bytes + s.off, &v, 4)) continue;
        Out(g_ltWhy, sizeof(g_ltWhy), "+0x%lx (%s) not written", s.off, s.what);
        return false;
    }
    return true;
}

void LtLogWrite(DWORD bytes, bool on, LONG top100, LONG menu100) {
    if (!on) {
        Log(1, "[UiLoading] loading text: back to the original - generalbank 8:6 (section 0x%08lx) text m28 centred at "
               "y 1.40, outfit menu move 1.40 -> 7.50 (the file values); takes effect at the next loading screen", bytes);
        return;
    }
    const float top = LtUnits(top100), menu = LtUnits(menu100);
    Log(1, "[UiLoading] loading text: fixed top edge ON (improvement, not Xbox behaviour) - generalbank 8:6 (section "
           "0x%08lx): text m28 vertical centre -> top, y 1.40 -> %.2f (first line at %d px / 1080p, more lines grow "
           "downwards), outfit menu move 1.40 -> 7.50 became %.2f -> %.2f (%d px); memory only, the file stays; takes "
           "effect at the next loading screen", bytes, static_cast<double>(top), LtPx1080(top), static_cast<double>(top),
        static_cast<double>(menu), LtPx1080(menu));
}

// the game is in a state where no loading screen can be up: before the first level, or in play
bool LtQuiet() {
    if (g_ltApplied < 0) return true;
    DWORD state = 0;
    return ReadDword(kMainState, &state) && state == 1;
}

void LtApplyIfNeeded() {
    if (g_ltRefused) return;
    const LONG want = g_ltWant, top100 = g_ltTopY100, menu100 = g_ltMenuY100;
    const DWORD bytes = LtSection();
    if (!bytes) {
        if (!g_ltNotResidentLogged) Log(2, "[UiLoading] loading text: generalbank script 8:6 not resident yet - waiting");
        g_ltNotResidentLogged = true;
        return;
    }
    const bool sameSection = bytes == g_ltSection;
    const bool upToDate = sameSection && g_ltApplied == want &&
                          (!want || (g_ltAppliedTop == top100 && g_ltAppliedMenu == menu100));
    if (upToDate) return;
    if (!want && g_ltApplied < 0) {           // switch off and nothing written: the file values are in place
        g_ltApplied = 0;
        g_ltSection = bytes;
        return;
    }
    if (!LtQuiet()) return;                   // decided on the old state: a reloaded section waits for play too
    if (!sameSection) g_ltApplied = -1;       // generalbank reloaded: its words are the file values again
    if (!LtContextHolds(bytes) || !LtSwitchWordsOurs(bytes)) {
        g_ltRefused = true;
        Log(0, "[UiLoading] loading text: NOT changed - %s (section 0x%08lx); the switch stays off until restart",
            g_ltWhy, bytes);
        return;
    }
    if (!LtWriteAll(bytes, want != 0, top100, menu100)) {
        g_ltRefused = true;
        Log(0, "[UiLoading] loading text: write failed - %s; the switch stays off until restart", g_ltWhy);
        LtWriteAll(bytes, false, top100, menu100);
        return;
    }
    g_ltApplied = want ? 1 : 0;
    g_ltSection = bytes;
    g_ltAppliedTop = top100;
    g_ltAppliedMenu = menu100;
    LtLogWrite(bytes, want != 0, top100, menu100);
}

LONG LtClamp(LONG v, LONG lo, LONG hi) { return v < lo ? lo : (v > hi ? hi : v); }

// ---- command items ----
void ValLoadTextTop(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_ltWant)); }
bool RunLoadTextTop(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_ltWant != 0);
    InterlockedExchange(&g_ltWant, on ? 1 : 0);
    IniKeepInt("LoadText", "FixedTop", on ? 1 : 0);
    Out(o, n, "loadtext.top %d (1 = the loading-screen text keeps its first line where a 3-line text starts and grows "
              "downwards - improvement, not Xbox behaviour; 0 = centred as the original); next loading screen", on ? 1 : 0);
    return true;
}
void ValLoadTextTopY(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_ltTopY100)); }
bool RunLoadTextTopY(const char *arg, char *o, size_t n) {
    if (!arg || !arg[0]) {
        Out(o, n, "loadtext.topy %ld (1/100 unit; 60 = 572 px at 1080p, 1 unit = 54 px)", static_cast<LONG>(g_ltTopY100));
        return true;
    }
    const LONG v = LtClamp(strtol(arg, nullptr, 10), -200, 400);
    InterlockedExchange(&g_ltTopY100, v);
    IniKeepInt("LoadText", "TopY100", v);
    Out(o, n, "loadtext.topy %ld = first line at %d px (1080p); next loading screen", v, LtPx1080(LtUnits(v)));
    return true;
}
void ValLoadTextMenuY(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_ltMenuY100)); }
bool RunLoadTextMenuY(const char *arg, char *o, size_t n) {
    if (!arg || !arg[0]) {
        Out(o, n, "loadtext.menuy %ld (1/100 unit; 643 = 887 px at 1080p)", static_cast<LONG>(g_ltMenuY100));
        return true;
    }
    const LONG v = LtClamp(strtol(arg, nullptr, 10), 400, 800);
    InterlockedExchange(&g_ltMenuY100, v);
    IniKeepInt("LoadText", "MenuTopY100", v);
    Out(o, n, "loadtext.menuy %ld = first line in the outfit menu at %d px (1080p); next loading screen", v,
        LtPx1080(LtUnits(v)));
    return true;
}
void ValLoadTextState(char *o, size_t n) {
    const char *now = g_ltRefused ? "refused" : (g_ltApplied == 1 ? "fixed top" : (g_ltApplied == 0 ? "original" : "-"));
    Out(o, n, "%s", now);
}
bool RunLoadTextState(const char *, char *o, size_t n) {
    Out(o, n, "loading text: switch %ld, written %s (section 0x%08lx, top %ld, menu %ld)%s%s", static_cast<LONG>(g_ltWant),
        g_ltRefused ? "REFUSED" : (g_ltApplied == 1 ? "fixed top" : (g_ltApplied == 0 ? "original" : "nothing yet")),
        g_ltSection, g_ltAppliedTop, g_ltAppliedMenu, g_ltRefused ? " - " : "", g_ltRefused ? g_ltWhy : "");
    return true;
}

// ---- the module's interface to the core ----
void LoadTextReadOptions(const char *ini) {
    InterlockedExchange(&g_ltWant, OptInt(ini, "LoadText", "FixedTop") != 0 ? 1 : 0);
    InterlockedExchange(&g_ltTopY100, LtClamp(OptInt(ini, "LoadText", "TopY100"), -200, 400));
    InterlockedExchange(&g_ltMenuY100, LtClamp(OptInt(ini, "LoadText", "MenuTopY100"), 400, 800));
}
void LoadTextTick() { LtApplyIfNeeded(); }
void LoadTextShutdown() {
    const DWORD bytes = LtSection();
    if (g_ltApplied != 1 || !bytes || bytes != g_ltSection || !LtSwitchWordsOurs(bytes)) return;
    LtWriteAll(bytes, false, g_ltAppliedTop, g_ltAppliedMenu);   // DLL unload: the file values back
}
bool LoadTextItemWhy(const char *id, char *why, size_t n) {
    if (g_ltRefused) {
        Out(why, n, "UiLoading: %s (TruMenu.log [UiLoading])", g_ltWhy);
        return true;
    }
    const bool needsOn = !_stricmp(id, "loadtext.topy") || !_stricmp(id, "loadtext.menuy");
    if (!needsOn || g_ltWant) return false;
    Out(why, n, "%s", g_qbLang ? "only with 'Loading text: fixed top edge' on" :
                                 "nur mit 'Ladetext: feste Oberkante' an");
    return true;
}
void LoadTextModuleState(char *o, size_t n) {
    char s[200];
    RunLoadTextState("", s, sizeof(s));
    Out(o, n, "FixedTop: %s", s);
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kLoadTextOpts[] = {   TRUMENU_MODULE_TABLE(UiLoading, OPTS)
    {"LoadText", "FixedTop", "0", "LS1 (loadtext.top; improvement, not Xbox behaviour): 1 = the loading-screen description "
                                  "keeps its first line where a 3-line\ntext starts (TopY100) and grows downwards, also in "
                                  "the outfit menu after a DLC load (MenuTopY100); 0 = centred as the\noriginal (the German "
                                  "DLC 1 text then starts on the line under the title)"},
    {"LoadText", "TopY100", "60", "LS1 (loadtext.topy): first line of the loading-screen text in 1/100 UI units below the "
                                  "middle (1 unit = 54 px at 1080p; 60 = 572 px)"},
    {"LoadText", "MenuTopY100", "643", "LS1 (loadtext.menuy): first line of the text in the outfit menu, 1/100 units "
                                       "(643 = 887 px, where the English 4-line text starts today)"},
};
const Item kLoadTextItems[] = {   TRUMENU_MODULE_TABLE(UiLoading, ITEMS)
    {"loadtext.top", "bool", "[LoadText] FixedTop: 1 = loading-screen text with a fixed top edge (grows downwards; "
                             "improvement), 0 = centred as the original - next loading screen", false, ValLoadTextTop,
     RunLoadTextTop},
    {"loadtext.topy", "int", "[LoadText] TopY100 <-200 .. 400>: the fixed top edge on the loading screen, 1/100 unit",
     false, ValLoadTextTopY, RunLoadTextTopY},
    {"loadtext.menuy", "int", "[LoadText] MenuTopY100 <400 .. 800>: the fixed top edge in the outfit menu, 1/100 unit",
     false, ValLoadTextMenuY, RunLoadTextMenuY},
    {"loadtext.state", "action", "loading text: switch, what is written, refusal reason", false, ValLoadTextState,
     RunLoadTextState},
};
const QbRow kLoadTextRows[] = {   TRUMENU_MODULE_TABLE(UiLoading, ROWS)
    {"Ladetext: feste Oberkante (Verbesserung)", "Loading text: fixed top edge (improvement)", "loadtext.top", "",
     kQbBool, -1, kQcNone, 0, kQbPlayer, 0},
    {"Ladetext: Oberkante (1/100)", "Loading text: top edge (1/100 unit)", "loadtext.topy", "", kQbAction, -1, kQcNone, 0,
     kQbPlayer, kQfLine},
    {"Ladetext im Outfit-Men\303\274: Oberkante (1/100)", "Loading text in the outfit menu: top edge (1/100 unit)",
     "loadtext.menuy", "", kQbAction, -1, kQcNone, 0, kQbPlayer, kQfLine},
    {"Ladetext: Stand", "Loading text: state", "loadtext.state", "", kQbInfo, -1, kQcNone, 0, kQbPlayer, 0},
};
const QbHelp kLoadTextHelp[] = {   TRUMENU_MODULE_TABLE(UiLoading, HELP)
    {"loadtext.top", "", "erste Zeile fest, weitere Zeilen nach unten (Xbox zentriert auch - Verbesserung)|first line "
                         "fixed, more lines grow downwards (the Xbox centres too - improvement)"},
    {"loadtext.topy", "", "60 = wo ein 3-Zeilen-Text heute beginnt (572 px)|60 = where a 3-line text starts today (572 px)"},
    {"loadtext.menuy", "", "643 = wo der englische 4-Zeilen-Text im Outfit-Men\303\274 beginnt|643 = where the English "
                           "4-line text starts in the outfit menu"},
    {"loadtext.state", "", "was geschrieben ist|what is written"},
};
const TmSub kUiLoadingSubs[] = {
    {"FixedTop", "Ladebildschirm-Text mit fester Oberkante", "Loading-screen text with a fixed top edge"},
};
const TmModule kUiLoadingModule = {
    "UiLoading", "UI-Bildschirme: Ladebildschirm-Text", "UI screens: loading-screen text",
    kUiLoadingSubs, static_cast<int>(_countof(kUiLoadingSubs)),
    kLoadTextOpts, static_cast<int>(_countof(kLoadTextOpts)),
    kLoadTextItems, static_cast<int>(_countof(kLoadTextItems)),
    kLoadTextRows, static_cast<int>(_countof(kLoadTextRows)),
    kLoadTextHelp, static_cast<int>(_countof(kLoadTextHelp)),
    LoadTextReadOptions, nullptr, LoadTextTick, LoadTextShutdown, nullptr, LoadTextItemWhy, LoadTextModuleState,
};
TmRegistrar g_uiLoadingRegistrar(kUiLoadingModule);

// Merge into UiScreens later (MODCHK-A file TruMenu_UiScreens.cpp): move the unnamed-namespace part, append the four
// tables' rows to kHintsOpts / kHintsItems / kHintsRows / kHintsHelp, add {"FixedTop", ...} to kUiScreensSubs, call
// LoadTextReadOptions / LoadTextTick / LoadTextShutdown from HintsReadOptions / HintsTick / HintsShutdown, chain the two
// itemWhy and state functions, drop kUiLoadingModule and its kTmKnown row.

}  // namespace trumenu
