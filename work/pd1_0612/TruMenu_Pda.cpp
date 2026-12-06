// TruMenu_Pda.cpp - DRAFT (PD1-A, 2026-12-06 night: not built, not part of Build-TruAsi.ps1 Sources).
// Sub-module "Inventory" of the proposed module "PDA" (docs/TruMenu-Module.md: PDA = base PDA in DLC 2, weapon page,
// sonar, help). Written against TruMenu 0.23.1 (MOD1, commit 3246901), reuses section "(f) base PDA" of TruMenu.cpp
// (S5ScriptObject, S5PdaSafe - they move into this module with the base PDA switch). Integration points: "HOOK".
// Workspace finding: docs/Befund-PD1-0612.md.
//
// What it fixes (live 2026-12-06 15:17 DLC 2 with the base PDA, 20:47 DLC 1 dlc_caverns): PDA -> Inventory ->
// Backpack / Gear / Weapons shows the pictures and "PRESS (A) TO VIEW LARA'S ..." (texts 1236 - 1239), but A does nothing.
//   The inventory page is g_pda script 3368 (Xbox 3227), a PORTED script (tools/gpda_port.py PORT): Xbox code, Xbox
//   offsets. Its A handler is f6 (uiscreen vtable slot 14, name 517): it asks `inputaction` f0 (PC 8:80) whether the
//   pressed action equals local +12 (userType 518, init block {0xbeebbeeb, action}) and only then calls f7 .. f10(1) =
//   open the list screen 3387 / 3386 / 3384 / 3385 (protos f4 / f5 / f5 / f6 = name 521) and SetFocus (uiscreen f73).
//   Xbox base (input/xbox-game layer1) and the converted packs (work/generic/out/pack10 and pack11): local +12 = 14,
//   the other four locals of f6 (close branch) = 13. Installed g_pda 49bae90e: all five = 13 - gpda_port copied the
//   init words of the PC twin (port_init2 -> script_init_from_pc.copy_tree; build report 3368 "locals from the PC: 2").
//   14 is the accept action of the ported PDA pages that work live (3360 f12 local +12 = 14: weapon picked 15:19;
//   3347 f9 uses 13 / 14 / 11 like the Xbox). So the check never matches A and the list screens never open.
//
// The fix here = the one word, live in memory, like pda.basepda: section 3368 +0xec4 0x0000000d -> 0x0000000e, only with
// every check word equal (the four other input locals 13, the init markers, f6's code around the inputaction call), only
// while the PDA cannot be open (S5PdaSafe), again after every new load of g_pda. The lasting fix is the data rule in
// gpda_port (finding, plan step 1); with a rebuilt g_pda this sub-module finds 0x0e already and writes nothing.

// ---------------------------------------------------------------------------------------------------------------------
// state
// ---------------------------------------------------------------------------------------------------------------------
volatile LONG g_pdInvFix = 1;                    // [PDA] InventoryViewFix (proposal: 1 = Xbox behaviour; owner decides)
const DWORD kPdInvScript = 3368;                 // g_pda inventory page (Xbox 3227)
const DWORD kPdInvWord = 0xec4;                  // f6 local +12 init block {0xbeebbeeb, action} +4 (installed 49bae90e)
const DWORD kPdActBack = 0x0000000d, kPdActAccept = 0x0000000e;
struct PdWord { DWORD off, value; };
const DWORD kPdSelfPtr = 0xffffffff;             // value marker: a relocated pointer that must equal data + off + 4
// check words, all relative to the section bytes of 3368 in the installed 49bae90e (drm_words_at.py 3368 0xe80 0x60 /
// 0xee0 0x48 and pda_3368.txt): the five input-action init blocks of f6 = {relocated pointer to the next word (file
// 0xbeebbeeb), action} (+0xec0 is ours) and f6's code up to the first inputaction call (relocated call words skipped:
// +0xef4 -> uimenu 8:87 +0x18c, +0xf18 -> inputaction 8:80 +0x54)
const PdWord kPdInvPattern[] = {
    {0xe90, kPdSelfPtr}, {0xe94, kPdActBack},    // f6 local +44
    {0xea0, kPdSelfPtr}, {0xea4, kPdActBack},    // f6 local +52
    {0xeb0, kPdSelfPtr}, {0xeb4, kPdActBack},    // f6 local +60
    {0xec0, kPdSelfPtr},                         // f6 local +12 (the word +0xec4 is checked separately: 0x0d or 0x0e)
    {0xed0, kPdSelfPtr}, {0xed4, kPdActBack},    // f6 local +36
    {0xee4, 0x00000068}, {0xee8, 0x09000008}, {0xeec, 0x0f000004}, {0xef0, 0x65000000},   // f6: menu +4 uimenu f10
    {0xef8, 0x06000008}, {0xefc, 0x6400004f},
    {0xf08, 0x09000009}, {0xf0c, 0x0900000c}, {0xf10, 0x09000000}, {0xf14, 0x65000000},   // inputaction f0(local +12, arg)
    {0xf1c, 0x06000009}, {0xf20, 0x64000040},
};
enum { kPdUnchecked = 0, kPdNoScript, kPdNoMatch, kPdGameWord, kPdOurWord };
const char *const kPdStateName[] = {"not checked yet", "3368 not resident", "words differ (other g_pda) - nothing written",
                                    "installed word 0x0d (A does nothing)", "0x0e (A opens the lists)"};
volatile LONG g_pdState = kPdUnchecked;
DWORD g_pdObj = 0, g_pdData = 0, g_pdTick = 0;
LONG g_pdWrites = 0;
char g_pdWait[64] = "";

// ---------------------------------------------------------------------------------------------------------------------
// checks and the write (game thread)
// ---------------------------------------------------------------------------------------------------------------------
bool PdPatternOk(DWORD data) {
    for (const PdWord &w : kPdInvPattern) {
        DWORD v = 0;
        const DWORD expect = w.value == kPdSelfPtr ? data + w.off + 4 : w.value;
        if (!ReadDword(data + w.off, &v) || v != expect) return false;
    }
    DWORD word = 0;
    return ReadDword(data + kPdInvWord, &word) && (word == kPdActBack || word == kPdActAccept);
}
// one line per new g_pda: where 3368 is and what its word holds
void PdNewData(DWORD obj, DWORD data) {
    g_pdObj = obj;
    g_pdData = data;
    DWORD word = 0;
    const bool ok = PdPatternOk(data) && ReadDword(data + kPdInvWord, &word);
    Log(1, "[PDA] inventory (PD1): script %lu object 0x%08lx, section bytes 0x%08lx - %s", kPdInvScript, obj, data,
        !ok ? "check words differ (not the installed 49bae90e layout) - nothing written"
            : word == kPdActAccept ? "f6 accept action already 14 (rebuilt g_pda or written before)"
                                   : "f6 accept action 13 (port fault: A does nothing on Backpack / Gear / Weapons)");
}
// game thread, about once a second (and from the item at once)
void PdInvTick(bool now) {
    const DWORD t = GetTickCount();
    if (!now && g_pdTick && t - g_pdTick < 1000) return;
    g_pdTick = t ? t : 1;
    const DWORD obj = S5ScriptObject(kPdInvScript);
    DWORD data = 0;
    if (!obj || !ReadDword(obj + 8, &data) || !data) {
        if (g_pdState != kPdNoScript) Log(1, "[PDA] inventory (PD1): script %lu not resident - nothing written", kPdInvScript);
        InterlockedExchange(&g_pdState, kPdNoScript);
        g_pdObj = g_pdData = 0;
        return;
    }
    if (obj != g_pdObj || data != g_pdData) PdNewData(obj, data);
    if (!PdPatternOk(data)) { InterlockedExchange(&g_pdState, kPdNoMatch); return; }
    DWORD word = 0;
    ReadDword(data + kPdInvWord, &word);
    InterlockedExchange(&g_pdState, word == kPdActAccept ? kPdOurWord : kPdGameWord);
    const DWORD want = g_pdInvFix ? kPdActAccept : kPdActBack;
    if (word == want) { g_pdWait[0] = 0; return; }
    if (!g_pdInvFix && g_pdWrites == 0) { g_pdWait[0] = 0; return; }   // off: only undo our own write, never a rebuilt file
    char why[64];
    if (!S5PdaSafe(why, sizeof(why))) { Out(g_pdWait, sizeof(g_pdWait), "%s", why); return; }
    g_pdWait[0] = 0;
    DWORD check = 0;
    if (!WriteBytes(data + kPdInvWord, &want, 4) || !ReadDword(data + kPdInvWord, &check) || check != want) {
        Log(0, "[PDA] inventory (PD1): writing 0x%08lx at 0x%08lx failed - nothing changed", want, data + kPdInvWord);
        return;
    }
    ++g_pdWrites;
    InterlockedExchange(&g_pdState, want == kPdActAccept ? kPdOurWord : kPdGameWord);
    Log(1, "[PDA] inventory (PD1): 3368 f6 local +12 (section +0x%lx, 0x%08lx): %lu -> %lu - %s from the next PDA open",
        kPdInvWord, data + kPdInvWord, word, want,
        want == kPdActAccept ? "A opens Backpack / Gear / Weapons / Treasures (Xbox value)" : "A does nothing again (as installed)");
}
// HOOK the base PDA's action handler is not touched. Diagnose line for the live test (the A press itself is not hooked):
// pda.invstate answers the state and the last write; TruLink "menu pda.invstate".

// ---------------------------------------------------------------------------------------------------------------------
// module tables (format TruMenu_Module.h; rows on bar page Settings, group "PDA / sonar", under "Base PDA: state";
// greyed with the reason while 3368 is not resident or its check words differ)
// ---------------------------------------------------------------------------------------------------------------------
TRUMENU_MODULE_TABLE(Pda, OPTS)
const OptDef kPdOpts[] = {
    {"PDA", "InventoryViewFix", "1",
     "1 = PDA inventory: A on Backpack / Gear / Weapons opens the list as on the Xbox (g_pda 3368 f6: accept action 14\n"
     "instead of the 13 our g_pda port copied from the PC script; one word in memory, only while the PDA is closed);\n"
     "0 = as installed (A does nothing); a rebuilt g_pda with the port rule needs no write"},
};
void PdValFix(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_pdInvFix)); }
bool PdRunFix(const char *arg, char *o, size_t n) {
    const LONG was = g_pdInvFix;
    const bool on = arg && *arg ? atoi(arg) != 0 : !was;     // no argument = toggle (like other bool items)
    InterlockedExchange(&g_pdInvFix, on ? 1 : 0);
    IniKeepInt("PDA", "InventoryViewFix", on ? 1 : 0);
    PdInvTick(true);
    Out(o, n, "[PDA] InventoryViewFix=%d (was %ld): %s%s%s", on ? 1 : 0, was, kPdStateName[g_pdState],
        g_pdWait[0] ? ", waits: " : "", g_pdWait);
    Log(1, "pda.invfix %d (src=%s, was %ld): %s", on ? 1 : 0, ShotSource("pda.invfix"), was, kPdStateName[g_pdState]);
    return true;
}
void PdValState(char *o, size_t n) {
    Out(o, n, "%s; [PDA] InventoryViewFix=%ld; writes %ld%s%s", kPdStateName[g_pdState], static_cast<LONG>(g_pdInvFix),
        g_pdWrites, g_pdWait[0] ? "; waits: " : "", g_pdWait);
}
TRUMENU_MODULE_TABLE(Pda, ITEMS)
const Item kPdItems[] = {
    {"pda.invfix", "bool", "PDA inventory: A opens the lists (Xbox accept action)", true, PdValFix, PdRunFix},
    {"pda.invstate", "info", "PDA inventory: state of g_pda 3368 f6", false, PdValState, nullptr},
};
TRUMENU_MODULE_TABLE(Pda, ROWS)
const QbRow kPdRows[] = {
    {"PDA-Inventar: A \303\266ffnet die Listen", "PDA inventory: A opens the lists", "pda.invfix", "", kQbBool, -1, kQcNone,
     0, kQbBlue, 0},
    {"PDA-Inventar: Stand", "PDA inventory: state", "pda.invstate", "", kQbInfo, -1, kQcNone, 0, kQbGrey, 0},
};
TRUMENU_MODULE_TABLE(Pda, HELP)
const QbHelp kPdHelp[] = {
    {"pda.invfix", "*", "Inventar -> Rucksack / Ausr\303\274stung / Waffen: A \303\266ffnet die Liste wie auf der Xbox "
     "(ein Wort in g_pda 3368, nur bei geschlossenem PDA)|Inventory -> Backpack / Gear / Weapons: A opens the list as on "
     "the Xbox (one word in g_pda 3368, only while the PDA is closed)"},
    {"pda.invstate", "*", "Ob das Wort gefunden ist und welchen Wert es hat|Whether the word is found and its value"},
};
// itemWhy (HOOK the module's itemWhy): "pda.invfix" greyed with kPdStateName[g_pdState] while g_pdState is kPdNoScript or
// kPdNoMatch (the PC's own g_pda has no ported 3368: its words differ, the PC script needs no fix).
// readOptions (HOOK): IniInt "PDA" "InventoryViewFix" into g_pdInvFix. gameTick (HOOK, after S5PdaTick): PdInvTick(false).
//
// Log lines (all with the prefix "[PDA] inventory (PD1)"): one per new g_pda (where, which value), one per write (old ->
// new), "not resident" once, write failures at level 0. Nothing is logged per frame.
