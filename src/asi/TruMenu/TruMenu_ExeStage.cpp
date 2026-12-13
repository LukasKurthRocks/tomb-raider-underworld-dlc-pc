// TruMenu module "ExeStage" (0.23.80, TMB3 EXT1; finding workspace docs\Befund-TMB3-1213.md part EXT1). Module format:
// TruMenu_Module.h.
//
// Switches on bar page "Exe patches" for the parts of the exe stages hit / mission of the chain (upstream proposal
// work/ws/stage_combat/patch_hit.py / patch_mission.py; chain stages 48 / 49 behind #104 padshadow, 47 / 48 before).
// Both test their parts in the third byte of the .tucmb mask (dword 0x1243000, marker "CMB1" at +4): every entry starts
// with `test byte ptr [0x1243002], <bit>` (f6 05 02 30 24 01 <bit>), a clear bit = the exe runs the PC path there.
//   bit 16 (0x01) hit selector with the companion hit records    calls 0x623429 / 0x63b157 / 0x64f338
//   bit 17 (0x02) hit knockback force record +0x40                jumps 0x620940 / 0x620971
//   bit 18 (0x04) hit knockback flag of the second call           jump 0x620983
//   bit 19 (0x08) mission: dialog case 8 rule (DLC 2 from the game without the outfit / weapon selection, as the TU) +
//                 f27 UILoadLevel(name, sel, 0, 1)                jump 0x77e8c7
//   bit 20 (0x10) mission: render hold store after the case-8 tail  call 0x77e8f9
// Positive proof per part (as TruShadowCombat 0.6.29 / TruDlc2Player 0.12): every site of the part is a call / jmp rel32
// whose target is such an entry with the part's own bit, and the marker is there. A part not proven = its row grey with
// the reason, nothing written. Writes: one byte (0x1243002, read - change the bit - write), live; the exe reads the bit
// at every use (live checks 2026-12-12 block A: TruLink write of 0x1243002, hit and mission followed at once).
// [ExeStage] <Key> = -1 (default) leaves the exe's bit as built, 0 / 1 sets it at the start (module start, after the
// proof) - a row switch writes the key (kTmSet: TruMenu.ini with "Keep settings", else for the session).
// The outfit selection and the weapon selection are ONE screen of the game (main state 9 "outfit / weapon selection",
// ENGINE "Main state"; f27's second argument decides both) - one switch (bit 19) covers both; a weapon-only switch has no
// place in the game's code that is known (TODO in the finding, not built).
// Without the stage (our exe, older chain exes): the rows are grey ("no stage ... in this exe"); our exe's DLC 2 start
// without the selection is TruDlc2Player's [Mission] DialogStart (page Fixes).
#include "TruMenu_Module.h"
#include <stdlib.h>
#include <string.h>

namespace trumenu {
namespace {

const DWORD kEsMask = 0x01243000, kEsMaskByte = 0x01243002, kEsMarker = 0x01243004;
const int kEsSiteMax = 3;
struct EsPart {
    const char *item, *key, *name;
    int bit;                                    // bit number in the mask dword (16 .. 20)
    BYTE b;                                     // its bit in the byte 0x1243002
    bool mission;                               // stage mission (else hit)
    DWORD sites[kEsSiteMax];
    int siteN;
};
const EsPart kEsParts[] = {
    {"exestage.hitsel", "HitSelector", "hit selector with the companion hit records", 16, 0x01, false,
     {0x00623429, 0x0063b157, 0x0064f338}, 3},
    {"exestage.hitforce", "HitKnockForce", "hit knockback force record +0x40", 17, 0x02, false,
     {0x00620940, 0x00620971, 0}, 2},
    {"exestage.hitflag", "HitKnockFlag", "hit knockback flag of the second call", 18, 0x04, false, {0x00620983, 0, 0}, 1},
    {"exestage.misrule", "MissionNoSelection", "mission: DLC 2 from the game without the outfit / weapon selection (case-8 "
     "rule + UILoadLevel)", 19, 0x08, true, {0x0077e8c7, 0, 0}, 1},
    {"exestage.mishold", "MissionRenderHold", "mission: render hold store after the case-8 tail", 20, 0x10, true,
     {0x0077e8f9, 0, 0}, 1},
};
const int kEsPartN = static_cast<int>(_countof(kEsParts));
volatile LONG g_esFound[kEsPartN] = {};         // 1 = proven in this exe (EsDetect, once)
volatile LONG g_esWant[kEsPartN] = {-1, -1, -1, -1, -1};   // [ExeStage] <Key>: -1 as built, 0 / 1
char g_esWhy[kEsPartN][120] = {};               // why a part is not proven
volatile LONG g_esChecked = 0, g_esWrites = 0;
int g_esHitNo = 47;                             // stage numbers of this chain (#104 padshadow in front: 48 / 49)

// target of a call / jmp rel32 at `at`, 0 = neither
DWORD EsBranch(DWORD at) {
    BYTE op = 0;
    DWORD rel = 0;
    if (!ReadByte(at, &op) || (op != 0xe8 && op != 0xe9) || !ReadDword(at + 1, &rel)) return 0;
    return at + 5 + rel;
}
// the entry of a stage part: `test byte ptr [0x1243002], <b>`
bool EsEntry(DWORD fn, BYTE b) {
    BYTE e[7] = {};
    for (int k = 0; k < 7; ++k)
        if (!ReadByte(fn + k, &e[k])) return false;
    DWORD at = 0;
    memcpy(&at, e + 2, 4);
    return e[0] == 0xf6 && e[1] == 0x05 && at == kEsMaskByte && e[6] == b;
}
bool EsProve(const EsPart &p, char *why, size_t n) {
    if (!HexBytesAt(kEsMarker, "434d4231")) { Out(why, n, "no .tucmb marker CMB1 at 0x%08lx", kEsMarker); return false; }
    for (int s = 0; s < p.siteN; ++s) {
        const DWORD t = EsBranch(p.sites[s]);
        if (EsEntry(t, p.b)) continue;
        Out(why, n, "0x%08lx -> 0x%08lx is no entry `test byte [0x1243002], 0x%02x`", p.sites[s], t, p.b);
        return false;
    }
    why[0] = 0;
    return true;
}
int EsStageNo(const EsPart &p) { return p.mission ? g_esHitNo + 1 : g_esHitNo; }
const char *EsStageName(const EsPart &p) { return p.mission ? "mission" : "hit"; }
int EsIndex(const char *id) {
    for (int i = 0; i < kEsPartN; ++i)
        if (id && !_stricmp(id, kEsParts[i].item)) return i;
    return -1;
}
// the bit now (-1 = not readable)
int EsBit(int i) {
    BYTE m = 0;
    if (!ReadByte(kEsMaskByte, &m)) return -1;
    return (m & kEsParts[i].b) ? 1 : 0;
}
bool EsWrite(int i, bool on, const char *why) {
    BYTE m = 0;
    if (!ReadByte(kEsMaskByte, &m)) return false;
    const BYTE v = on ? static_cast<BYTE>(m | kEsParts[i].b) : static_cast<BYTE>(m & ~kEsParts[i].b);
    if (v == m) return true;
    if (!WriteBytes(kEsMaskByte, &v, 1)) return false;
    InterlockedIncrement(&g_esWrites);
    Log(1, "[ExeStage] stage %d %s bit %d (%s): %s - mask byte 0x%08lx 0x%02x -> 0x%02x (%s)", EsStageNo(kEsParts[i]),
        EsStageName(kEsParts[i]), kEsParts[i].bit, kEsParts[i].name, on ? "ON" : "off", kEsMaskByte, m, v, why);
    return true;
}
// once (module start): proof per part, the stage numbers, the INI values written
void EsDetect() {
    if (InterlockedExchange(&g_esChecked, 1)) return;
    g_esHitNo = HexBytesAt(0x0123df5c, "e81f500000 0fb6d8") &&
                HexBytesAt(0x01242f80, "e8a8acffff 84c0 7531 803de6b48a0000") ? 48 : 47;
    int found = 0;
    for (int i = 0; i < kEsPartN; ++i) {
        const bool ok = EsProve(kEsParts[i], g_esWhy[i], sizeof(g_esWhy[i]));
        InterlockedExchange(&g_esFound[i], ok ? 1 : 0);
        if (ok) ++found;
    }
    Log(1, "[ExeStage] (EXT1) %d of %d stage parts proven (hit = stage %d, mission = stage %d%s); mask 0x%08lx", found,
        kEsPartN, g_esHitNo, g_esHitNo + 1, g_esHitNo == 48 ? ", #104 padshadow in front" : "", kEsMask);
    for (int i = 0; i < kEsPartN; ++i) {
        if (!g_esFound[i]) {
            if (found) Log(1, "[ExeStage] bit %d %s: not in this exe - %s", kEsParts[i].bit, kEsParts[i].name, g_esWhy[i]);
            continue;
        }
        const LONG want = g_esWant[i];
        Log(1, "[ExeStage] bit %d %s: in the exe, %s; [ExeStage] %s=%ld%s", kEsParts[i].bit, kEsParts[i].name,
            EsBit(i) == 1 ? "on" : "off", kEsParts[i].key, want, want < 0 ? " (as built, nothing written)" : "");
        if (want >= 0 && !EsWrite(i, want != 0, "TruMenu.ini at the start"))
            Log(0, "[ExeStage] bit %d: write failed - the exe keeps its bit", kEsParts[i].bit);
    }
}

// ---- items ----
void EsValue(int i, char *o, size_t n) { Out(o, n, "%d", g_esFound[i] && EsBit(i) == 1 ? 1 : 0); }
void ValEsHitSel(char *o, size_t n) { EsValue(0, o, n); }
void ValEsHitForce(char *o, size_t n) { EsValue(1, o, n); }
void ValEsHitFlag(char *o, size_t n) { EsValue(2, o, n); }
void ValEsMisRule(char *o, size_t n) { EsValue(3, o, n); }
void ValEsMisHold(char *o, size_t n) { EsValue(4, o, n); }
bool EsRun(int i, const char *arg, char *o, size_t n) {
    const EsPart &p = kEsParts[i];
    if (!g_esFound[i]) {
        Out(o, n, "%s: no stage %s part in this exe (%s) - nothing written", p.item, EsStageName(p), g_esWhy[i]);
        return false;
    }
    const bool on = BoolArg(arg, EsBit(i) == 1);
    if (!EsWrite(i, on, "switch")) {
        Out(o, n, "%s: write of 0x%08lx failed - nothing changed", p.item, kEsMaskByte);
        return false;
    }
    InterlockedExchange(&g_esWant[i], on ? 1 : 0);
    IniKeepInt("ExeStage", p.key, on ? 1 : 0);
    Out(o, n, "%s %d: stage %d %s bit %d (%s) %s; [ExeStage] %s=%d", p.item, on ? 1 : 0, EsStageNo(p), EsStageName(p),
        p.bit, p.name, on ? "on" : "off (the exe's PC path)", p.key, on ? 1 : 0);
    return true;
}
bool RunEsHitSel(const char *arg, char *o, size_t n) { return EsRun(0, arg, o, n); }
bool RunEsHitForce(const char *arg, char *o, size_t n) { return EsRun(1, arg, o, n); }
bool RunEsHitFlag(const char *arg, char *o, size_t n) { return EsRun(2, arg, o, n); }
bool RunEsMisRule(const char *arg, char *o, size_t n) { return EsRun(3, arg, o, n); }
bool RunEsMisHold(const char *arg, char *o, size_t n) { return EsRun(4, arg, o, n); }
void ValEsState(char *o, size_t n) {
    BYTE m = 0;
    const bool r = ReadByte(kEsMaskByte, &m);
    int found = 0;
    for (int i = 0; i < kEsPartN; ++i) found += g_esFound[i] ? 1 : 0;
    if (!found) {
        Out(o, n, "no stage hit / mission part in this exe (%s); writes 0", g_esWhy[0][0] ? g_esWhy[0] : "not checked yet");
        return;
    }
    Out(o, n, "hit = stage %d, mission = stage %d; mask byte 0x%08lx = %s0x%02x; parts proven %d of %d; bits 16 %s, 17 %s, "
        "18 %s, 19 %s, 20 %s; writes %ld", g_esHitNo, g_esHitNo + 1, kEsMaskByte, r ? "" : "(not readable) ", m, found,
        kEsPartN, g_esFound[0] ? (m & 1 ? "on" : "off") : "-", g_esFound[1] ? (m & 2 ? "on" : "off") : "-",
        g_esFound[2] ? (m & 4 ? "on" : "off") : "-", g_esFound[3] ? (m & 8 ? "on" : "off") : "-",
        g_esFound[4] ? (m & 0x10 ? "on" : "off") : "-", static_cast<LONG>(g_esWrites));
}

// ---- module callbacks ----
void EsReadOptions(const char *ini) {
    for (int i = 0; i < kEsPartN; ++i) {
        const int v = OptInt(ini, "ExeStage", kEsParts[i].key);
        InterlockedExchange(&g_esWant[i], v < 0 ? -1 : (v ? 1 : 0));
    }
}
void EsStart() { EsDetect(); }
// a row greyed while its part is not in this exe
bool EsItemWhy(const char *id, char *why, size_t n) {
    const int i = EsIndex(id);
    if (i < 0) return false;
    if (!g_esChecked) { Out(why, n, "not checked yet"); return true; }
    if (g_esFound[i]) return false;
    Out(why, n, "no stage %s part in this exe: %s", EsStageName(kEsParts[i]), g_esWhy[i]);
    return true;
}
void EsModuleState(char *o, size_t n) { ValEsState(o, n); }

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kExeStageOpts[] = {   TRUMENU_MODULE_TABLE(ExeStage, OPTS)
    {"ExeStage", "HitSelector", "-1", "0.23.80 (EXT1, exestage.hitsel, module ExeStage): exe stage hit bit 16 (the selector "
                                      "with the companion hit records) - -1 = as the exe\nis built (nothing written), 1 = on, "
                                      "0 = off (the PC path); only with the part proven in the exe (.tucmb entry)", kTmSet},
    {"ExeStage", "HitKnockForce", "-1", "0.23.80 (EXT1, exestage.hitforce): exe stage hit bit 17 (knockback force record "
                                        "+0x40) - -1 = as built, 1 = on, 0 = off", kTmSet},
    {"ExeStage", "HitKnockFlag", "-1", "0.23.80 (EXT1, exestage.hitflag): exe stage hit bit 18 (knockback flag of the second "
                                       "call) - -1 = as built, 1 = on, 0 = off", kTmSet},
    {"ExeStage", "MissionNoSelection", "-1", "0.23.80 (EXT1, exestage.misrule): exe stage mission bit 19 - 1 = DLC 2 started "
                                             "from the game has no outfit / weapon selection\n(the TU's rule, one screen for "
                                             "both), 0 = the selection comes (PC path), -1 = as built", kTmSet},
    {"ExeStage", "MissionRenderHold", "-1", "0.23.80 (EXT1, exestage.mishold): exe stage mission bit 20 (render hold store "
                                            "after the case-8 tail, as the TU) - -1 = as built, 1 = on, 0 = off", kTmSet},
};
const Item kExeStageItems[] = {   TRUMENU_MODULE_TABLE(ExeStage, ITEMS)
    {"exestage.hitsel", "bool", "0.23.80 (EXT1) [ExeStage] HitSelector, 'menu exestage.hitsel 0|1': exe stage hit bit 16 "
                                "(selector with the companion hit records) live in the .tucmb mask", false, ValEsHitSel,
     RunEsHitSel, kTmSet},
    {"exestage.hitforce", "bool", "0.23.80 (EXT1) [ExeStage] HitKnockForce: exe stage hit bit 17 (knockback force record "
                                  "+0x40) live", false, ValEsHitForce, RunEsHitForce, kTmSet},
    {"exestage.hitflag", "bool", "0.23.80 (EXT1) [ExeStage] HitKnockFlag: exe stage hit bit 18 (knockback flag of the second "
                                 "call) live", false, ValEsHitFlag, RunEsHitFlag, kTmSet},
    {"exestage.misrule", "bool", "0.23.80 (EXT1) [ExeStage] MissionNoSelection: exe stage mission bit 19 - 1 = DLC 2 from "
                                 "the game without the outfit / weapon selection (TU), 0 = with it", false, ValEsMisRule,
     RunEsMisRule, kTmSet},
    {"exestage.mishold", "bool", "0.23.80 (EXT1) [ExeStage] MissionRenderHold: exe stage mission bit 20 (render hold after "
                                 "the case-8 tail) live", false, ValEsMisHold, RunEsMisHold, kTmSet},
    {"exestage.state", "info", "0.23.80 (EXT1): stage numbers of this chain, the mask byte 0x1243002, which parts are proven, "
                               "the bits, writes", false, ValEsState, nullptr, kTmReading},
};
const QbRow kExeStageRows[] = {   TRUMENU_MODULE_TABLE(ExeStage, ROWS)
    {"Exe-Stufen hit / mission (Masken-Bits)", "Exe stages hit / mission (mask bits)", "-", "es_main", kQbGroup, -1, kQcNone,
     0, 0, 0},
    {"Stand", "State", "exestage.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"hit: Trefferauswahl mit Begleit-Datens\303\244tzen (Bit 16)", "hit: selector with companion hit records (bit 16)",
     "exestage.hitsel", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"hit: R\303\274cksto\303\237-Kraft aus dem Datensatz (Bit 17)", "hit: knockback force from the record (bit 17)",
     "exestage.hitforce", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"hit: R\303\274cksto\303\237-Kennbyte (Bit 18)", "hit: knockback flag (bit 18)", "exestage.hitflag", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"DLC 2 aus dem Spiel ohne Outfit- / Waffenauswahl (Bit 19)", "DLC 2 from the game: no outfit / weapon selection (bit 19)",
     "exestage.misrule", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"mission: Bild-Halt nach Fall 8 (Bit 20)", "mission: render hold after case 8 (bit 20)", "exestage.mishold", "", kQbBool,
     -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kExeStageHelp[] = {   TRUMENU_MODULE_TABLE(ExeStage, HELP)
    {"exestage.hitsel", "*", "Aus = PC-Weg (keine Begleit-Treffer)|Off = PC path (no companion hit records)"},
    {"exestage.hitforce", "*", "Aus = R\303\274cksto\303\237 immer 3,0 (PC)|Off = knockback always 3.0 (PC)"},
    {"exestage.hitflag", "*", "Aus = zweiter Aufruf mit 1 (PC)|Off = second call with 1 (PC)"},
    {"exestage.misrule", "*", "Aus = Auswahl kommt auch nach DLC 2|Off = the selection also comes for DLC 2"},
    {"exestage.mishold", "*", "Aus = kein Bild-Halt nach Fall 8 (PC)|Off = no render hold after case 8 (PC)"},
    {"exestage.state", "*", "Stufennummern, Masken-Byte, Bits|Stage numbers, mask byte, bits"},
};
const TmSub kExeStageSubs[] = {
    {"Bits", "Bits der Exe-Stufen hit / mission", "Bits of the exe stages hit / mission"},
};
const TmModule kExeStageModule = {
    "ExeStage", "Exe-Stufen-Schalter", "Exe stage switches",
    kExeStageSubs, static_cast<int>(_countof(kExeStageSubs)),
    kExeStageOpts, static_cast<int>(_countof(kExeStageOpts)),
    kExeStageItems, static_cast<int>(_countof(kExeStageItems)),
    kExeStageRows, static_cast<int>(_countof(kExeStageRows)),
    kExeStageHelp, static_cast<int>(_countof(kExeStageHelp)),
    EsReadOptions, EsStart, nullptr, nullptr, nullptr, EsItemWhy, EsModuleState,
};
TmRegistrar g_exeStageRegistrar(kExeStageModule);

}  // namespace trumenu
