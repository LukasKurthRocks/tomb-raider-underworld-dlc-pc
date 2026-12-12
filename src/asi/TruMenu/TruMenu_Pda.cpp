// TruMenu module "Pda" (0.23.74, PD5; design: workspace docs\Befund-PD1-1012.md section 3 "V1", finding
// docs\Befund-PD5-1212.md). Module format: TruMenu_Module.h.
//
// Sub-module Unify: one PDA menu for the main game, DLC 1 and DLC 2 - the same 7 rows everywhere; in DLC 2 the journal
// row opens the DLC 2 objectives / tips page (g_pda script 26427). Default off (as the game / the Xbox).
// It builds on the core's base PDA switch (0.22.51 pda.basepda, [PDA] ShadowPdaAsBasePda): with it DLC 2 shows the base
// menu (3347 f1 "level tag == dlc2" answers 0: word +0x22b4 04000001 -> 04000000), but there the journal row is grey
// and would open the journal 3367, and the DLC 2 pages objectives / tips (26427) and controls (26428) are unreachable.
// The words, in memory only, in the resident g_pda script 3347 (section bytes = [S5ScriptObject(3347) + 8]):
//   J1 +0x4850 'dlc1' -> 'dlc2'      f2: the journal row is enabled for the level tag "dlc2" (was: "dlc1" only, the
//                                    "Enabling DLC Journal!" way; the literal is used by f2 +0x46a0 only)
//   J2 +0x46d8 0f0004c4 -> 0f00051c  f2: that row's label (member +364) := local +1308 = text 1317 OBJECTIVES / TIPS
//   J3 +0x5a88 10000498 -> 1000052c  f9: the journal row (id +1056) opens member +1324 (26427) instead of +1176 (3367);
//                                    op6a calls virtually (the vt index of the prototype): 3367 f1 and 26427 f1 are both
//                                    (1, vt 2, 521); +1324 is a member of 3347 in every part (f3 closes it everywhere)
//   J4 +0x4744 0f0004cc -> 0f00051c  f2: the same label on the "journal counter > 0" path
// Sub-module Controls (own switch - owner question PD1 F1, weapons or controls on row 3 in DLC 2, is open):
//   S1 +0x59f4 6400000a -> 64000000  f9 row 3: op64 (jump if 0) over the DLC 2 branch -> a jump of 0 words (op64 pops
//                                    the condition either way, ENGINE "op63 / op64 target"): row 3 always opens 26428
//   S2 +0x4564 0f000564 -> 0f00055c  f2: row 3 label := local +1372 = text 1328 CONTROLS
// Written only while the unit is DLC 2 (AsPartOf == 2), the base menu runs there (f1 word = 04000000), every check word
// of kPdLayout matches (the g_pda B+ layout, md5 23b68257) and the PDA cannot be open (S5PdaSafe); every word is read
// before its write and must hold the game's or our value, else the set is refused with a log line. Switch off, another
// part, the base PDA off: the words back - only where our own write stands (a rebuilt g_pda that carries the words is
// left alone); DLL unload: back. Help in DLC 2 like DLC 1 (PD1 H1, 4 words) is NOT built: owner question PD1 F2 is open.
// 0.23.75 (PD5b): the live test of 0.23.74 crashed right after the four writes - PdSetState's format had one "%s" less
// than its arguments (address 4 read in the CRT); fixed, and every state text goes through PdSetStateSafe (SEH: a fault
// = a short text + one log line). tools/trumenu_quick_check.py "pdaformat" counts placeholders against arguments.
#include "TruMenu_Module.h"
#include <stdlib.h>
#include <string.h>

namespace trumenu {
namespace {

const DWORD kPdScript = 3347;                   // g_pda PDA main page (Xbox 3207)
const DWORD kPdTickMs = 500;                    // game thread: one look per 500 ms (and at once from the items)
const DWORD kPdF1Word = 0x22b4;                 // the base PDA's word (core 0.22.51: f1 at +0x2294, word +0x20)
const DWORD kPdF1Game = 0x04000001, kPdF1Base = 0x04000000;

struct PdWord { DWORD off, game, ours; const char *what; };
const PdWord kPdJournalWords[] = {
    {0x4850, 0x31636c64, 0x32636c64, "J1 f2 journal-enable tag literal 'dlc1' -> 'dlc2'"},
    {0x46d8, 0x0f0004c4, 0x0f00051c, "J2 f2 journal label (tag path) local +1220 -> +1308 (text 1317 objectives / tips)"},
    {0x5a88, 0x10000498, 0x1000052c, "J3 f9 journal row opens member +1176 (3367) -> +1324 (26427)"},
    {0x4744, 0x0f0004cc, 0x0f00051c, "J4 f2 journal label (counter path) local +1228 -> +1308 (text 1317)"},
};
const PdWord kPdControlWords[] = {
    {0x59f4, 0x6400000a, 0x64000000, "S1 f9 row 3: jump over the DLC 2 branch 10 -> 0 words (always 26428)"},
    {0x4564, 0x0f000564, 0x0f00055c, "S2 f2 row 3 label local +1380 -> +1372 (text 1328 controls)"},
};
// the B+ layout around the words (drm_words_at.py on g_pda B+, PD5 2026-12-12); all must match before any write
struct PdCheck { DWORD off, value; const char *what; };
const PdCheck kPdLayout[] = {
    {0x46a0, 0x05000000, "f2 op05 (string compare with the J1 literal)"},
    {0x46a8, 0x4f000000, "f2 op4f after it"},
    {0x4860, 0x62616e45, "f2 string 'Enabling DLC Journal!'"},
    {0x46d0, 0x0000006b, "f2 line mark 107 (before J2)"},
    {0x46dc, 0x0f00016c, "f2 push member +364 (after J2)"},
    {0x4740, 0x00000076, "f2 line mark 118 (before J4)"},
    {0x4748, 0x0f00016c, "f2 push member +364 (after J4)"},
    {0x5a68, 0x0e000420, "f9 row id +1056 (journal)"},
    {0x5a84, 0x000000fb, "f9 line mark 251 (before J3)"},
    {0x5a8c, 0x6a000000, "f9 op6a (after J3)"},
    {0x59b0, 0x1000052c, "f9 DLC 2 row 1 opens member +1324 (26427)"},
    {0x59b4, 0x6a000000, "f9 op6a after it"},
    {0x4560, 0x00000053, "f2 line mark 83 (before S2)"},
    {0x4568, 0x0f000130, "f2 push member +304 (after S2)"},
    {0x59d0, 0x0e00040c, "f9 row id +1036 (row 3)"},
    {0x59f0, 0x0600002e, "f9 op06 46 (before S1)"},
    {0x59f8, 0x000000f0, "f9 line mark 240 (after S1)"},
    {0x5a0c, 0x1000056c, "f9 DLC 2 row 3 opens member +1388 (26428)"},
};
// relocated pointers of the J1 compare (logged only, as the core's f1 pointer): word -> target in the section
const DWORD kPdLitPtr = 0x46a4, kPdLitAt = 0x4850, kPdMsgPtr = 0x46c0, kPdMsgAt = 0x4860;

enum { kPdNone = 0, kPdNoScript, kPdOther, kPdReady };
volatile LONG g_pdLayout = kPdNone;
char g_pdLayoutWhy[200] = "";
DWORD g_pdObj = 0, g_pdData = 0, g_pdTick = 0;
bool g_pdOtherLogged = false, g_pdRead = false, g_pdBase = false, g_pdDlc2 = false;
char g_pdUnit[64] = "";

struct PdSet {
    const char *name, *item, *key;
    const PdWord *words;
    int count;
    volatile LONG on;                           // the switch ([PDA] <key>)
    DWORD oursData;                             // section bytes our own words were written into (0 = none)
    DWORD refusedData;                          // section bytes a refusal line was logged for
    LONG writes;
    char wait[200];                             // why nothing is written now ("" = nothing to do)
    char last[200];                             // the last write
};
PdSet g_pdSets[] = {
    {"unify", "pda.unify", "Unify", kPdJournalWords, static_cast<int>(_countof(kPdJournalWords)), 0, 0, 0, 0, "", ""},
    {"controls", "pda.unifyctl", "UnifyControls", kPdControlWords, static_cast<int>(_countof(kPdControlWords)), 0, 0, 0, 0,
     "", ""},
};

bool PdAnyOn() {
    for (const PdSet &s : g_pdSets)
        if (s.on) return true;
    return false;
}
PdSet *PdSetOf(const char *id) {
    for (PdSet &s : g_pdSets)
        if (id && !_stricmp(id, s.item)) return &s;
    return nullptr;
}

// ---- checks (game thread) ----
bool PdLayoutOk(DWORD data, char *why, size_t n) {
    for (const PdCheck &c : kPdLayout) {
        DWORD v = 0;
        if (ReadDword(data + c.off, &v) && v == c.value) continue;
        Out(why, n, "check word +0x%lx = 0x%08lx, expected 0x%08lx (%s)", c.off, v, c.value, c.what);
        return false;
    }
    DWORD f1 = 0;
    if (ReadDword(data + kPdF1Word, &f1) && (f1 == kPdF1Game || f1 == kPdF1Base)) {
        why[0] = 0;
        return true;
    }
    Out(why, n, "f1 word +0x%lx = 0x%08lx, expected 0x%08lx or 0x%08lx (base PDA)", kPdF1Word, f1, kPdF1Game, kPdF1Base);
    return false;
}
void PdLogOther() {
    if (g_pdOtherLogged) return;
    g_pdOtherLogged = true;
    Log(1, "[PDA] unify (PD5): g_pda script %lu at 0x%08lx is not the B+ layout - %s - nothing written (this line once per "
        "start)", kPdScript, g_pdData, g_pdLayoutWhy);
}
void PdNewData(DWORD obj, DWORD data) {
    g_pdObj = obj;
    g_pdData = data;
    for (PdSet &s : g_pdSets) {
        s.oursData = 0;
        s.refusedData = 0;
    }
    const bool ok = PdLayoutOk(data, g_pdLayoutWhy, sizeof(g_pdLayoutWhy));
    InterlockedExchange(&g_pdLayout, ok ? kPdReady : kPdOther);
    if (!PdAnyOn()) return;
    if (!ok) {
        PdLogOther();
        return;
    }
    DWORD lit = 0, msg = 0;
    const bool rel = ReadDword(data + kPdLitPtr, &lit) && lit == data + kPdLitAt && ReadDword(data + kPdMsgPtr, &msg) &&
                     msg == data + kPdMsgAt;
    Log(1, "[PDA] unify (PD5): g_pda script %lu object 0x%08lx, section bytes 0x%08lx - B+ layout (%d check words + f1 "
        "word ok); the J1 compare's string pointers %s", kPdScript, obj, data, static_cast<int>(_countof(kPdLayout)),
        rel ? "point at 'dlc1' / 'Enabling ...' (relocated as expected)" : "are not those addresses (logged only)");
}
// every word holds the game's or our value: the count of ours; false + why = refused
bool PdWordsKnown(DWORD data, const PdSet &s, int *ours, char *why, size_t n) {
    *ours = 0;
    for (int k = 0; k < s.count; ++k) {
        const PdWord &w = s.words[k];
        DWORD v = 0;
        if (!ReadDword(data + w.off, &v)) {
            Out(why, n, "3347 +0x%lx not readable", w.off);
            return false;
        }
        if (v == w.ours) {
            ++*ours;
            continue;
        }
        if (v == w.game) continue;
        Out(why, n, "3347 +0x%lx = 0x%08lx, neither the game's 0x%08lx nor ours 0x%08lx (%s)", w.off, v, w.game, w.ours,
            w.what);
        return false;
    }
    return true;
}
// why the set's words should be the game's now ("" = ours are wanted)
const char *PdOffReason(const PdSet &s) {
    if (!s.on) return "switch off";
    if (!g_pdDlc2) return "not DLC 2";
    if (!g_pdBase) return "the base PDA is not active (pda.basepda 0, or its word not written yet)";
    return "";
}

// ---- the writes (game thread, PDA closed) ----
int PdWrite(DWORD data, PdSet &s, bool want, const char *reason) {
    int done = 0;
    for (int k = 0; k < s.count; ++k) {
        const PdWord &w = s.words[k];
        const DWORD from = want ? w.game : w.ours, to = want ? w.ours : w.game;
        DWORD v = 0, check = 0;
        if (!ReadDword(data + w.off, &v) || v != from) continue;
        if (!WriteBytes(data + w.off, &to, 4) || !ReadDword(data + w.off, &check) || check != to) {
            Log(0, "[PDA] %s (PD5): writing 0x%08lx at 3347 +0x%lx (0x%08lx) failed - nothing changed", s.name, to, w.off,
                data + w.off);
            continue;
        }
        ++done;
        Log(1, "[PDA] %s (PD5): 3347 +0x%lx (0x%08lx) 0x%08lx -> 0x%08lx %s - %s (%s)", s.name, w.off, data + w.off, from,
            to, want ? "written" : "restored", w.what, reason);
    }
    return done;
}
void PdSetTick(PdSet &s, DWORD data) {
    const char *off = PdOffReason(s);
    const bool want = !off[0];
    const bool mine = s.oursData == data;
    int ours = 0;
    char why[200];
    if (!PdWordsKnown(data, s, &ours, why, sizeof(why))) {
        if (!want && !mine) {
            s.wait[0] = 0;
            return;
        }
        Out(s.wait, sizeof(s.wait), "refused: %s", why);
        if (s.refusedData == data) return;
        s.refusedData = data;
        Log(1, "[PDA] %s (PD5): refused - %s - nothing written", s.name, why);
        return;
    }
    const bool done = want ? ours == s.count : ours == 0;
    if (done || (!want && !mine)) {             // nothing to do; off: only our own writes go back
        s.wait[0] = 0;
        if (!want && ours == 0) s.oursData = 0;
        return;
    }
    char safe[64];
    if (!S5PdaSafe(safe, sizeof(safe))) {
        Out(s.wait, sizeof(s.wait), "%s %s", want ? "writes when the PDA is closed:" : "restores when the PDA is closed:",
            safe);
        return;
    }
    s.wait[0] = 0;
    const int n = PdWrite(data, s, want, want ? "switch on, DLC 2 with the base PDA" : off);
    s.writes += n;
    s.oursData = want ? data : 0;
    Out(s.last, sizeof(s.last), "%s %d of %d words (%s)", want ? "wrote" : "restored", n, s.count,
        want ? "DLC 2 with the base PDA" : off);
}
void PdTick(bool now) {
    const DWORD t = GetTickCount();
    if (!now && g_pdTick && t - g_pdTick < kPdTickMs) return;
    g_pdTick = t ? t : 1;
    const DWORD obj = S5ScriptObject(kPdScript);
    DWORD data = 0;
    if (!obj || !ReadDword(obj + 8, &data) || !data) {   // no g_pda: our words went with it
        InterlockedExchange(&g_pdLayout, kPdNoScript);
        g_pdObj = g_pdData = 0;
        for (PdSet &s : g_pdSets) s.oursData = 0;
        return;
    }
    if (obj != g_pdObj || data != g_pdData) PdNewData(obj, data);
    if (g_pdLayout != kPdReady) {
        if (PdAnyOn()) PdLogOther();
        return;
    }
    char why[200];
    if (!PdLayoutOk(data, why, sizeof(why))) {  // changed under us: look again next time
        g_pdObj = g_pdData = 0;
        return;
    }
    DWORD f1 = 0;
    g_pdBase = ReadDword(data + kPdF1Word, &f1) && f1 == kPdF1Base;
    CurrentUnit(g_pdUnit, sizeof(g_pdUnit));
    g_pdDlc2 = g_pdUnit[0] && AsPartOf(g_pdUnit) == 2;
    for (PdSet &s : g_pdSets) PdSetTick(s, data);
}

// ---- state texts ----
void PdSetState(const PdSet &s, char *o, size_t n) {
    const LONG l = g_pdLayout;
    const char *sw = s.on ? "on" : "off";
    if (l == kPdNone) { Out(o, n, "%s; not checked yet", sw); return; }
    if (l == kPdNoScript) { Out(o, n, "%s; g_pda script 3347 not resident (no level)", sw); return; }
    if (l == kPdOther) { Out(o, n, "%s; other g_pda (not the B+ layout): %s", sw, g_pdLayoutWhy); return; }
    int ours = 0;
    char why[200] = "";
    const bool known = g_pdData && PdWordsKnown(g_pdData, s, &ours, why, sizeof(why));
    const char *off = PdOffReason(s);
    // 0.23.75 (PD5b): 12 placeholders for the 12 arguments - 0.23.74 had 11 (the "%s" of s.wait was missing), so "%s"
    // took s.writes as a pointer and read address 4 right after the first writes (live crash 2026-12-12)
    Out(o, n, "%s; words ours %d of %d%s%s; %s%s%s%s; writes %ld%s%s", sw, known ? ours : -1, s.count,
        known ? "" : " - ", why, off[0] ? "game's wanted: " : "ours wanted (DLC 2 with the base PDA)", off,
        s.wait[0] ? "; " : "", s.wait, static_cast<LONG>(s.writes), s.last[0] ? "; last: " : "", s.last);
}
// 0.23.75 (PD5b): the state text on any thread (bar row, TruLink, the switch's answer) cannot end the game: a fault
// inside the formatting gives a short text and one log line per start instead of an access violation
volatile LONG g_pdStateFaults = 0;
bool PdSetStateTry(const PdSet &s, char *o, size_t n) {
    __try {
        PdSetState(s, o, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void PdSetStateSafe(const PdSet &s, char *o, size_t n) {
    if (PdSetStateTry(s, o, n)) return;
    Out(o, n, "%s; state text failed (exception caught, see TruMenu.log)", s.on ? "on" : "off");
    if (InterlockedIncrement(&g_pdStateFaults) == 1)
        Log(0, "[PDA] %s (PD5b): the state text of %s faulted and was caught - nothing else changed (once per start)",
            s.name, s.item);
}
void ValPdUnify(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_pdSets[0].on)); }
void ValPdControls(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_pdSets[1].on)); }
void ValPdState(char *o, size_t n) {
    char a[400], b[400];
    PdSetStateSafe(g_pdSets[0], a, sizeof(a));
    PdSetStateSafe(g_pdSets[1], b, sizeof(b));
    Out(o, n, "unit %s (%s), base PDA %s; Unify: %s | Controls: %s | help in DLC 2 like DLC 1: not built (PD1 F2 open)",
        g_pdUnit[0] ? g_pdUnit : "-", g_pdDlc2 ? "DLC 2" : "not DLC 2", g_pdBase ? "active" : "not active", a, b);
}
bool PdRun(PdSet &s, const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, s.on != 0);
    const LONG was = InterlockedExchange(&s.on, on ? 1 : 0);
    IniKeepInt("PDA", s.key, on ? 1 : 0);
    PdTick(true);
    char state[400];
    PdSetStateSafe(s, state, sizeof(state));
    Log(1, "[PDA] %s (PD5): %s %d (was %ld), [PDA] %s=%d - %s", s.name, s.item, on ? 1 : 0, was, s.key, on ? 1 : 0, state);
    Out(o, n, "%s %d: %s", s.item, on ? 1 : 0, state);
    return true;
}
bool RunPdUnify(const char *arg, char *o, size_t n) { return PdRun(g_pdSets[0], arg, o, n); }
bool RunPdControls(const char *arg, char *o, size_t n) { return PdRun(g_pdSets[1], arg, o, n); }

// ---- module callbacks ----
void PdReadOptions(const char *ini) {
    for (PdSet &s : g_pdSets) {
        const LONG v = OptInt(ini, "PDA", s.key) != 0 ? 1 : 0;
        const LONG was = InterlockedExchange(&s.on, v);
        if (g_pdRead && was != v) Log(1, "[PDA] %s (PD5): [PDA] %s %ld -> %ld (TruMenu.ini)", s.name, s.key, was, v);
    }
    g_pdRead = true;
}
void PdGameTick() { PdTick(false); }
void PdShutdown() {                             // DLL unload: our words back (only where they still stand)
    if (!g_pdData) return;
    const DWORD obj = S5ScriptObject(kPdScript);
    DWORD data = 0;
    if (!obj || !ReadDword(obj + 8, &data) || data != g_pdData) return;
    for (PdSet &s : g_pdSets)
        if (s.oursData == data) PdWrite(data, s, false, "TruMenu unload");
}
// a switch row greyed while the resident g_pda is not the B+ layout - unless it is on (then it may still be switched off)
bool PdItemWhy(const char *id, char *why, size_t n) {
    const PdSet *s = PdSetOf(id);
    if (!s || g_pdLayout != kPdOther || s->on) return false;
    Out(why, n, "other g_pda (not the B+ layout): %s", g_pdLayoutWhy);
    return true;
}
void PdModuleState(char *o, size_t n) {
    Out(o, n, "Unify: [PDA] Unify=%ld, Controls: [PDA] UnifyControls=%ld (write only in DLC 2 with the base PDA)",
        static_cast<LONG>(g_pdSets[0].on), static_cast<LONG>(g_pdSets[1].on));
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kPdaOpts[] = {   TRUMENU_MODULE_TABLE(Pda, OPTS)
    {"PDA", "Unify", "0", "0.23.74 (PD5, pda.unify, module Pda): 1 = DLC 2 with the base PDA (ShadowPdaAsBasePda=1) gets "
                          "the main game's 7 rows\nand the journal row opens the DLC 2 objectives / tips (26427): 4 words "
                          "of g_pda 3347 in memory, only in DLC 2,\nonly while the PDA is closed, back at 0 / in another "
                          "part / at the unload; 0 = as the game", kTmSet},
    {"PDA", "UnifyControls", "0", "0.23.74 (PD5, pda.unifyctl, module Pda): 1 = in DLC 2 with the base PDA row 3 opens "
                                  "the DLC 2 controls page\n(26428, label CONTROLS) instead of the weapon selection: 2 "
                                  "words of g_pda 3347 in memory; 0 = weapon selection", kTmSet},
};
const Item kPdaItems[] = {   TRUMENU_MODULE_TABLE(Pda, ITEMS)
    {"pda.unify", "bool", "0.23.74 (PD5) [PDA] Unify, 'menu pda.unify 0|1': DLC 2 with the base PDA - the same 7 rows, the "
                          "journal row opens the objectives / tips (26427; 4 words of g_pda 3347, PDA closed); help in "
                          "DLC 2 like DLC 1: not yet (PD1 F2 open)", true, ValPdUnify, RunPdUnify, kTmSet},
    {"pda.unifyctl", "bool", "0.23.74 (PD5) [PDA] UnifyControls, 'menu pda.unifyctl 0|1': DLC 2 with the base PDA - row 3 "
                             "opens the controls (26428) instead of the weapon selection (2 words)", true, ValPdControls,
     RunPdControls, kTmSet},
    {"pda.unifystate", "info", "0.23.74 (PD5): unit, base PDA, per switch the words (ours / the game's), what it waits "
                               "for, writes, the last write", false, ValPdState, nullptr, kTmReading},
};
const QbRow kPdaRows[] = {   TRUMENU_MODULE_TABLE(Pda, ROWS)
    {"PDA angleichen: Tagebuch = Ziele / Tipps (DLC 2)", "Unify PDA: journal = objectives / tips (DLC 2)", "pda.unify", "",
     kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"PDA angleichen: Zeile 3 = Steuerung (DLC 2)", "Unify PDA: row 3 = controls (DLC 2)", "pda.unifyctl", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"PDA angleichen: Stand", "Unify PDA: state", "pda.unifystate", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"Hilfe in DLC 2 wie DLC 1: noch nicht (PD1 F2 offen)", "Help in DLC 2 like DLC 1: not yet (PD1 F2 open)", "-", "",
     kQbNote, -1, kQcNone, 0, 0, 0},
};
const QbHelp kPdaHelp[] = {   TRUMENU_MODULE_TABLE(Pda, HELP)
    {"pda.unify", "*", "Basis-PDA in DLC 2: Tagebuch \303\266ffnet Ziele / Tipps|Base PDA in DLC 2: journal opens "
                       "objectives / tips"},
    {"pda.unifyctl", "*", "Basis-PDA in DLC 2: Zeile 3 \303\266ffnet die Steuerung|Base PDA in DLC 2: row 3 opens the "
                          "controls"},
    {"pda.unifystate", "*", "Teil, Basis-PDA, Worte, worauf es wartet|Part, base PDA, words, what it waits for"},
};
const TmSub kPdaSubs[] = {
    {"Unify", "Angleichen: Tagebuch-Zeile = Ziele / Tipps in DLC 2", "Unify: journal row = objectives / tips in DLC 2"},
    {"Controls", "Zeile 3 = Steuerung in DLC 2", "Row 3 = controls in DLC 2"},
};
const TmModule kPdaModule = {
    "Pda", "PDA angleichen", "Unify the PDA",
    kPdaSubs, static_cast<int>(_countof(kPdaSubs)),
    kPdaOpts, static_cast<int>(_countof(kPdaOpts)),
    kPdaItems, static_cast<int>(_countof(kPdaItems)),
    kPdaRows, static_cast<int>(_countof(kPdaRows)),
    kPdaHelp, static_cast<int>(_countof(kPdaHelp)),
    PdReadOptions, nullptr, PdGameTick, PdShutdown, nullptr, PdItemWhy, PdModuleState,
};
TmRegistrar g_pdaRegistrar(kPdaModule);

}  // namespace trumenu
