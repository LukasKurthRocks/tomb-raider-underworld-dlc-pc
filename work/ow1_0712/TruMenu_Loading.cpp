// TruMenu module "UiLoading" - the loading screen (OW1 draft, 2026-12-07; NOT BUILT, not in src/asi/TruMenu).
// Interface: TruMenu_Module.h, README "Modules". The same day LS1 drafted the module UiLoading
// (work/ls1_0712/TruMenu_UiLoading.cpp, sub-module FixedTop); this file is meant as its second sub-module and has to be
// merged into that file (one TmModule, the tables joined) before a build - two registrations of one name would clash.
// Proposed sub-modules (the owner decides the cut):
//   FixedTop   - LS1 (loading screen text pinned to the top).
//   OutfitSkip - this file: skip the outfit / weapon choice of a level start ([Loading] SkipOutfitChoice, default 0).
//   PanelSlide - SK1 (0.22.88 [Menu] SkipPanelAnim / PanelAnimLog, TruMenu.cpp "0.22.88 (SK1)"), moved here when
//                someone works on it anyway (plan rule 4.3); not part of this draft.
//
// What decides the choice (static, ENGINE section 23 row "Outfit / weapon choice of a level start (OW1)"):
//   f27 0x77e170 stores its 2nd argument as the selection byte [0xfae8d9] (0x77e193); the pause-ring DLC dialog stores 1
//   (case 8, 0x77e8c0) or a name-dependent 1 / 0 (case 6, 0x77e844 / 0x77e872); New Game calls f27(.., 0, 0, 1)
//   (0x5db02b .. 0x5db036). Main state 2 (0x5de7e0) reads the byte at 0x5de877: != 0 -> main state 9 = the choice
//   (0x5de884), the level load 0x5de2b0 does not start; 0 -> the load. The loading screen script 8:6 shows the menu only
//   when uigamedata f35 (0x7a0e60 -> 0x77c240 = the byte) is 1, 10 s after it opened (f31). The weapon confirm calls
//   uigamedata f31 (0x77e450: byte = 0, 0x5de9c0: main state 2 + loader). So the byte is the only switch, and the game
//   itself starts levels with 0 (New Game, death / save loads, the title update's DLC 2 rule).
//
// What this module does (memory patch, two bytes, checked, reversible):
//   0x5de877  38 1d d9 e8 fa 00   cmp byte [0xfae8d9], bl      ->  88 1d d9 e8 fa 00   mov byte [0xfae8d9], bl
//   0x5de87d  74 0d               je  0x5de88c                 ->  eb 0d               jmp 0x5de88c
//   bl is 0 there (xor ebx, ebx at 0x5de850; the original compares the byte with bl). Every level start then clears the
//   byte and loads at once - the path of New Game. The loading screen sees f35() = 0 and never opens the menu.
//   Kept: the costume and weapons the game gives without a choice (see the finding: a main-menu mission start resets the
//   chosen costume through f27's 4th argument, an in-game start keeps it; the weapons are the unit's list A).
// Not done here (variants in the finding): shortening the script waits (10 s before the menu, f31 +0x7374), confirming
// in main state 9 (0x77e450 with the last weapon choice [0xe7f204]), simulated presses.
//
// Core interplay: the core's PendingCheck (TruMenu.cpp 0.7.2) checks the ORIGINAL bytes at 0x5de877 at the start; the
// module patches only in its gameTick, after the core's start checks. If the core ever re-runs PendingCheck, it has to
// accept the patched bytes too (open point in the finding).
#include "TruMenu_Module.h"
#include <string.h>
#include <stdio.h>

namespace trumenu {
namespace {

struct ChCheck { DWORD at; const char *hex; };

const DWORD kOwSelect = 0x00fae8d9;              // selection byte (f27 2nd argument; uigamedata f35 / f36 get / set)
const DWORD kOwSite = 0x005de877;                // main state 2: the only reader that switches to main state 9
const BYTE kOwOrig[8] = {0x38, 0x1d, 0xd9, 0xe8, 0xfa, 0x00, 0x74, 0x0d};   // cmp byte [0xfae8d9], bl; je +0x0d
const BYTE kOwOurs[8] = {0x88, 0x1d, 0xd9, 0xe8, 0xfa, 0x00, 0xeb, 0x0d};   // mov byte [0xfae8d9], bl; jmp +0x0d
const ChCheck kOwChecks[] = {                    // context: read on data/pc/tru.exe 2026-12-07 (OW1, tools/pe_dis.py)
    {0x005de850, "33db 895e24"},                              // xor ebx, ebx (bl = 0 below); +0x24 = 0
    {0x005de87f, "8b54240c 5e c70209000000 5b c3"},           // byte set: *state = 9 (the choice), return
    {0x005de88c, "57 8b7c2410 8d4638 56 50 c70702000000 e80ffaffff"},   // byte 0: *state = 2, level load 0x5de2b0
    {0x0077e193, "8815d9e8fa00"},                             // f27: byte = 2nd argument
    {0x0077e450, "c605d9e8fa0000 e96405e6ff"},                // uigamedata f31: byte = 0, jmp 0x5de9c0
    {0x0077c240, "a0d9e8fa00 c3"},                            // uigamedata f35: return the byte
};
const DWORD kOwMainChoice = 9, kOwMainLoad = 2, kOwMainPlay = 1;

volatile LONG g_owWant = 0;                      // [Loading] SkipOutfitChoice
volatile LONG g_owOn = 0;                        // 1 = our bytes are in place
int g_owChecked = 0;                             // 0 not yet, 1 ok, -1 refused
char g_owWhy[96] = "not checked yet";
struct OwWatch {
    DWORD lastState;
    BYTE lastSel;
    LONG requested, skipped, choicesSeen;        // byte 0 -> 1 seen, main state 2 -> 1 with a request, main state 9 seen
    bool pending;                                // a request (byte 1) seen since the last level start
    bool sawChoice;                              // main state 9 seen since that request
    char last[120];
};
OwWatch g_ow = {0xffffffff, 0, 0, 0, 0, false, false, "nothing yet"};

bool OwContextOk() {
    for (const ChCheck &c : kOwChecks) {
        if (HexBytesAt(c.at, c.hex)) continue;
        Out(g_owWhy, sizeof(g_owWhy), "bytes differ at 0x%08lx", c.at);
        return false;
    }
    return true;
}
// 1 = original, 2 = ours, 0 = foreign
int OwSiteState() {
    BYTE now[8] = {};
    for (int i = 0; i < 8; ++i)
        if (!ReadByte(kOwSite + i, &now[i])) return 0;
    if (!memcmp(now, kOwOrig, sizeof(now))) return 1;
    if (!memcmp(now, kOwOurs, sizeof(now))) return 2;
    return 0;
}
bool OwCheck() {
    if (g_owChecked) return g_owChecked > 0;
    g_owChecked = -1;
    if (!OwContextOk()) {
        Log(0, "[OutfitSkip] disabled - %s; loading.skipoutfit does nothing", g_owWhy);
        return false;
    }
    const int site = OwSiteState();
    if (!site) {
        Out(g_owWhy, sizeof(g_owWhy), "0x%08lx is neither the original nor ours", kOwSite);
        Log(0, "[OutfitSkip] disabled - %s (another patch?)", g_owWhy);
        return false;
    }
    g_owChecked = 1;
    InterlockedExchange(&g_owOn, site == 2 ? 1 : 0);
    Out(g_owWhy, sizeof(g_owWhy), "ok");
    Log(1, "[OutfitSkip] %d byte checks ok; 0x%08lx holds the %s bytes", static_cast<int>(_countof(kOwChecks)), kOwSite,
        site == 2 ? "patched" : "original");
    return true;
}
// write only outside main state 2 / 9: a level start in progress keeps the bytes it began with
void OwApply(DWORD state) {
    const bool want = g_owWant != 0;
    if ((g_owOn != 0) == want || state == kOwMainLoad || state == kOwMainChoice) return;
    if (!WriteBytes(kOwSite, want ? kOwOurs : kOwOrig, sizeof(kOwOrig))) {
        Log(0, "[OutfitSkip] writing 0x%08lx failed - off for this game run", kOwSite);
        g_owChecked = -1;
        Out(g_owWhy, sizeof(g_owWhy), "write failed");
        return;
    }
    InterlockedExchange(&g_owOn, want ? 1 : 0);
    Log(1, "[OutfitSkip] %s at 0x%08lx (main state %lu): %s", want ? "on" : "off", kOwSite, state,
        want ? "cmp -> mov byte [0xfae8d9], 0 and je -> jmp: every level start loads without the outfit / weapon choice"
             : "original bytes back: the game decides the choice again");
}
// the log lines that make the test readable (one per event, no per-frame lines). With the patch on the byte is 1 only
// from f27 / the dialog to the next pass of 0x5de877, which may fall between two ticks - then no request line comes and
// the proof is the missing "main state -> 9" line (and the missing menu)
void OwWatchTick(DWORD state) {
    BYTE sel = 0;
    ReadByte(kOwSelect, &sel);
    if (sel && !g_ow.lastSel) {
        ++g_ow.requested;
        g_ow.pending = true;
        Log(1, "[OutfitSkip] the game asks for the outfit / weapon choice (byte [0x%08lx] 0 -> 1, main state %lu)%s",
            kOwSelect, state, g_owOn ? " - it will be skipped at 0x5de877" : "");
    }
    if (state != g_ow.lastState) {
        if (state == kOwMainChoice) {
            ++g_ow.choicesSeen;
            g_ow.sawChoice = true;
            Out(g_ow.last, sizeof(g_ow.last), "main state 9: the choice opened%s", g_owOn ? " although patched" : "");
            Log(g_owOn ? 0 : 1, "[OutfitSkip] main state %lu -> 9: the outfit / weapon choice is open%s", g_ow.lastState,
                g_owOn ? " - NOT skipped (patch on; byte set after the check?)" : "");
        }
        // main state 2 may pass between two ticks (f27 sets it, the next loop iteration loads), so the test is "in play
        // again after a request, without main state 9 in between"
        if (state == kOwMainPlay && g_ow.pending && !g_ow.sawChoice) {
            ++g_ow.skipped;
            Out(g_ow.last, sizeof(g_ow.last), "level start without the choice (#%ld)", static_cast<LONG>(g_ow.skipped));
            Log(1, "[OutfitSkip] main state %lu -> 1 without main state 9 (request #%ld skipped)", g_ow.lastState,
                static_cast<LONG>(g_ow.requested));
        }
        if (state == kOwMainPlay) {
            g_ow.pending = false;
            g_ow.sawChoice = false;
        }
        g_ow.lastState = state;
    }
    g_ow.lastSel = sel;
}
void OwTick() {                                  // game thread, once per game frame (module gameTick)
    if (!OwCheck()) return;
    DWORD state = 0;
    if (!ReadDword(kMainState, &state)) return;
    OwApply(state);
    OwWatchTick(state);
}
void OwShutdown() {                              // DLL unload: original bytes back
    if (!g_owOn) return;
    if (WriteBytes(kOwSite, kOwOrig, sizeof(kOwOrig))) InterlockedExchange(&g_owOn, 0);
}

// ---- items ----
void ValOwSkip(char *o, size_t n) {
    Out(o, n, "%ld (%s; patched %ld; requests %ld, skipped %ld, choices seen %ld; last: %s)",
        static_cast<LONG>(g_owWant), g_owChecked > 0 ? "checks ok" : (g_owChecked < 0 ? g_owWhy : "not checked yet"),
        static_cast<LONG>(g_owOn), static_cast<LONG>(g_ow.requested), static_cast<LONG>(g_ow.skipped),
        static_cast<LONG>(g_ow.choicesSeen), g_ow.last);
}
bool RunOwSkip(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_owWant != 0);
    InterlockedExchange(&g_owWant, on ? 1 : 0);
    IniKeepInt("Loading", "SkipOutfitChoice", on ? 1 : 0);
    Log(1, "loading.skipoutfit %d: [Loading] SkipOutfitChoice written", on ? 1 : 0);
    Out(o, n, "loading.skipoutfit %d - %s (kept in TruMenu.ini; takes effect outside a level start in progress)%s%s",
        on ? 1 : 0, on ? "level starts load without the outfit / weapon choice" : "the game's outfit / weapon choice",
        g_owChecked < 0 ? "; disabled: " : "", g_owChecked < 0 ? g_owWhy : "");
    return true;
}

// ---- the module's interface to the core ----
void LoadingReadOptions(const char *ini) {
    InterlockedExchange(&g_owWant, OptInt(ini, "Loading", "SkipOutfitChoice") != 0 ? 1 : 0);   // OW1: default off
}
bool LoadingItemWhy(const char *id, char *why, size_t n) {
    if (_stricmp(id, "loading.skipoutfit") || g_owChecked >= 0) return false;
    Out(why, n, "OutfitSkip: %s (TruMenu.log [OutfitSkip])", g_owWhy);
    return true;
}
void LoadingModuleState(char *o, size_t n) {
    Out(o, n, "OutfitSkip %s, patched %ld, requests %ld, skipped %ld, choices seen %ld",
        g_owChecked < 0 ? g_owWhy : (g_owWant ? "wanted" : "off"), static_cast<LONG>(g_owOn),
        static_cast<LONG>(g_ow.requested), static_cast<LONG>(g_ow.skipped), static_cast<LONG>(g_ow.choicesSeen));
}

}  // namespace

// ---- tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
// table anchors name the module UiLoading (LS1's module); merge these rows into its tables
const OptDef kLoadingOpts[] = {   TRUMENU_MODULE_TABLE(UiLoading, OPTS)
    {"Loading", "SkipOutfitChoice", "0", "OW1 (loading.skipoutfit): 1 = every level start loads without the outfit / "
                                         "weapon choice of the loading screen\n(memory patch 0x5de877, 2 bytes: the "
                                         "selection byte is cleared as at New Game); the costume and weapons are the\n"
                                         "ones the game gives without a choice; 0 = the game's choice (default)"},
};
const Item kLoadingItems[] = {   TRUMENU_MODULE_TABLE(UiLoading, ITEMS)
    {"loading.skipoutfit", "bool", "OW1 [Loading] SkipOutfitChoice: 1 = level starts load without the outfit / weapon "
                                   "choice (0x5de877 cmp -> mov byte [0xfae8d9], 0; written outside main state 2 / 9, "
                                   "bytes checked)", false, ValOwSkip, RunOwSkip},
};
const QbRow kLoadingRows[] = {   TRUMENU_MODULE_TABLE(UiLoading, ROWS)
    {"Outfit-/Waffenwahl \303\274berspringen", "Skip outfit / weapon choice", "loading.skipoutfit", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
};
const QbHelp kLoadingHelp[] = {   TRUMENU_MODULE_TABLE(UiLoading, HELP)
    {"loading.skipoutfit", "", "L\303\244dt ohne Outfit-/Waffenwahl (wie Neues Spiel)|Loads without the outfit / weapon "
                               "choice (as New Game)"},
};
const TmSub kLoadingSubs[] = {
    {"OutfitSkip", "Outfit-/Waffenwahl \303\274berspringen", "Skip the outfit / weapon choice"},
};
const TmModule kLoadingModule = {
    "UiLoading", "Lade-Bildschirm", "Loading screen",
    kLoadingSubs, static_cast<int>(_countof(kLoadingSubs)),
    kLoadingOpts, static_cast<int>(_countof(kLoadingOpts)),
    kLoadingItems, static_cast<int>(_countof(kLoadingItems)),
    kLoadingRows, static_cast<int>(_countof(kLoadingRows)),
    kLoadingHelp, static_cast<int>(_countof(kLoadingHelp)),
    LoadingReadOptions, nullptr, OwTick, OwShutdown, nullptr, LoadingItemWhy, LoadingModuleState,
};
TmRegistrar g_loadingRegistrar(kLoadingModule);

}  // namespace trumenu
