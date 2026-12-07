// DRAFT GEAR-A (2026-12-07 night, not built, not in src/asi/TruMenu): module "Gear" (weapons & gear), sub-module
// "DoppelGear" - [DLC2] DPadGear: the flashlight and medipacks for the DLC 2 doppelganger, so that D-pad left / up do
// what they do for Lara. Workspace finding docs\Befund-GEAR-0612.md; byte list work/geara_0612/precheck_gear.txt
// (16 checks, 0 mismatches on the installed exe).
//
// What the game does (PC exe, static; ENGINE section 20.6 / 21):
//   - DLC 2 gives the doppelganger default list B = DTP 25270 = wp_dlc_handgun + g_pda (Xbox the same); Lara's DLC 1
//     list A = DTP 11546 holds g_personal_light, the main game's lists too. So the light and the medipack slot are empty
//     in DLC 2 by data - no code gate (the only TU gate is the weapon switch 0x0200003d, built as [DLC2] DPad=0).
//   - g_personal_light: object data +0xd8 = slot 6, +0xdc = family 5 (f2 process 0x6b1810, f3 0x6cbdc0); the process
//     attaches the light with message 0x183 to the player at segment data +0xb4 = 17 (0x6b192a / 0x6b194d); segment 17
//     exists in doppelganger_casual (116 segments, same parent 16 and pivot as lara.drm); timer word +0xf4 = 0xffff
//     (none); battery rates +0xf0 / +0xf2 = -1 (the drain branch never empties it). On = extra E+0x54 bit 0x4000, toggled
//     by the use message 0x19b (0x6cbe15; data +0xe0 = 0x4000).
//   - g_healthpack: object data +0xd8 = slot 5, +0xdc = family 2 (only f3 = 0x6cbb20). Its handler takes 0x0800003f
//     (D-pad up released, forwarded by 0x71fc73 to WM slot 5) or 0x19b: cooldown E+0x58 == 0, player query 0x29 == 0,
//     count E+0x78 (u16) > 0 (or cheat bit [0xe7ed7c] & 0x10000) -> cooldown = data +0xea (60), count - 1, HUD count
//     0x6e8a00, then INSTANCE_Post(player, 5, data +0xf0 = 640) -> 0x704870 -> 0x6f4ef0: health [[0xfadb58]+0x628] +=
//     640, clamped by 0x6e7990, HUD value 0x2c. None of these functions reads the doppelganger flag +0x1244 (PC flag users:
//     0x505052 .. 0x777dc5, none here); the TU's 45 flag users do not include the handler's TU twin 0x823bdf40.
//   - So giving both items is enough in the code. Open (live): does left toggle the light for her (the forward of
//     0x08000040 to slot 6 is static; the step from it to 0x19b is not traced - lamp.on sends 0x19b itself), does the
//     DLC 2 HUD show the medipack count, does the chart play the medipack animation (player event 0x6b).
//
// Not the Xbox: the original never gives her either item. Default 0 (off); it only acts with [DLC2] DPad=1 (on = "as
// on the PC"); DPad=0 means "as on the Xbox", where she has neither.
//
// Core additions this module needs (TruMenu_Module.h):
//   bool GearGiveChecked(const char *name, char *o, size_t n);   // RunGearGive without the [Menu] Experimental gate:
//                                                                 // g_gearOk, main state 1, ObjectId, WvGiveLoadable
//   bool CallGameVoid(DWORD fn);                                  // __try call of a cdecl void(void) on the game thread
// Rows: TRUMENU_MODULE_ROWS("Gear") on page Character in the new group "DLC 2 (doppelganger)" (finding section 5,
// variant A) - below the moved row dlc2.dpad. kTmKnown gets {"Gear", "dlc2.gear", "TruMenu_Gear.cpp"}.
// Moves nothing out of the core (gear.give / the give lists stay; their greying per game part is finding section 4).
#include "TruMenu_Module.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace trumenu {

bool GearGiveChecked(const char *name, char *o, size_t n);   // core (see above)
bool CallGameVoid(DWORD fn);                                 // core (see above)

namespace {

struct DgCheck { DWORD at; const char *hex; };
// = work/geara_0612/precheck_gear.txt (one source; tools/trumenu_precheck_match.py compares both)
const DgCheck kDgChecks[] = {
    {0x008afca4, "20bb6c00"},                                   // family 2 f3 = 0x6cbb20 (healthpack handler)
    {0x008afcdc, "10186b00 c0bd6c00"},                          // family 5 f2 / f3 (personal light)
    {0x006cbb9d, "3d3f000008 75d0"},                            // handler: 0x0800003f (D-pad up released)
    {0x006cbbcd, "0fb74778 6685c0 7510"},                       // count E+0x78
    {0x006cbbfd, "83c0ff 66894778 e8f7cd0100"},                 // count - 1, HUD count 0x6e8a00
    {0x006cbc09, "8b83f0000000 8b0d94f0e700 50 6a05 51 e8327beeff"},   // heal message 5 to the player
    {0x0071f28c, "db4604 51 d91c24 e8d855feff"},                // player message 5 -> 0x704870
    {0x006f4ef0, "a158dbfa00 d9442404 d88028060000"},           // health += amount
    {0x0071fc73, "a158dbfa00 8bb800050000"},                    // up released -> WM
    {0x0071fc8a, "8b5754 8b4758"},                              // ... slot 5 handle
    {0x0071fb98, "8b1558dbfa00 8b9a00050000 8a8334010000"},     // left released -> WM, held slot
    {0x0071fc31, "8b4f64 8b5768"},                              // ... slot 6 handle
    {0x006b192a, "0fbe85b4000000"},                             // light attach segment data +0xb4
    {0x006b194d, "6883010000"},                                 // attach message 0x183
    {0x006b186b, "0fb785f4000000"},                             // light timer word data +0xf4
    {0x006e8a00, "d9ee 83ec08 6a01 51 d91c24 6a3e e8eec6eeff"}, // HUD count 0x6e8a00
};
const DWORD kDgHudCount = 0x006e8a00;
const int kDgSlotPack = 5, kDgSlotLight = 6;
const DWORD kDgSlotFamily[2][2] = {{5, 2}, {6, 5}};           // {slot, family} medipack / light (object data +0xd8 / +0xdc)
const DWORD kDgNewPlayerWaitMs = 3000;                        // as [Golden] after a new player (death, load)

// [DLC2] DPadGear bits: 1 = flashlight, 2 = medipacks; [DLC2] MedipackCount 1 .. 9
volatile LONG g_dgWant = 0, g_dgPacks = 3;
struct DgState {
    int checked;                             // 0 = not yet, 1 = ok, -1 = refused (why)
    char why[120];
    DWORD player, playerSince, next;
    bool gaveLight, gavePack, countSet;
    LONG gives;
    char last[160];
};
DgState g_dg = {0, "", 0, 0, 0, false, false, false, 0, "nothing yet"};

bool DgCheck() {
    if (g_dg.checked) return g_dg.checked > 0;
    g_dg.checked = -1;
    if (!g_gearOk) { Out(g_dg.why, sizeof(g_dg.why), "gear give: byte check of GiveObject 0x555f60 failed"); return false; }
    for (const DgCheck &c : kDgChecks) {
        if (HexBytesAt(c.at, c.hex)) continue;
        Out(g_dg.why, sizeof(g_dg.why), "bytes differ at 0x%08lx (work/geara_0612/precheck_gear.txt)", c.at);
        return false;
    }
    g_dg.checked = 1;
    Log(1, "[DLC2] DPadGear: %d byte checks ok", static_cast<int>(_countof(kDgChecks)));
    return true;
}
// the live item in a weapon-manager slot (right hand), the rule of 0x5b39d0: [inst+0x44] == handle id
DWORD DgSlotItem(int slot) {
    DWORD p = PlayerState(), wm = 0, inst = 0, id = 0, check = 0;
    if (!p || !ReadDword(p + 0x500, &wm) || !wm) return 0;
    const DWORD h = wm + 4 + 0x10 * static_cast<DWORD>(slot);
    if (!ReadDword(h, &inst) || !inst || !ReadDword(h + 4, &id) || !ReadDword(inst + 0x44, &check) || check != id) return 0;
    return inst;
}
DWORD DgExtra(DWORD inst) {                  // [[inst+0x2d0]]+0x2ec (0x6cbb27 .. 0x6cbb34)
    DWORD a = 0, b = 0, e = 0;
    if (!ReadDword(inst + 0x2d0, &a) || !a || !ReadDword(a, &b) || !b || !ReadDword(b + 0x2ec, &e)) return 0;
    return e;
}
// the item's object data (instance +0x50) has the expected slot / family
bool DgDataIs(DWORD inst, const DWORD *slotFamily) {
    DWORD data = 0, slot = 0, family = 0;
    return ReadDword(inst + 0x50, &data) && data && ReadDword(data + 0xd8, &slot) && ReadDword(data + 0xdc, &family) &&
           slot == slotFamily[0] && family == slotFamily[1];
}
void DgNote(int level, _Printf_format_string_ const char *fmt, const char *a, const char *b) {
    Out(g_dg.last, sizeof(g_dg.last), fmt, a, b);
    Log(level, "[DLC2] DPadGear: %s", g_dg.last);
}
// why the module does nothing now ("" = it may act)
const char *DgIdleWhy() {
    if (!g_dgWant) return "off";
    if (!g_dpad) return "DPad=0 (as on the Xbox: she has neither item)";
    if (!InLevel()) return "no level";
    DWORD state = 0;
    if (!ReadDword(kMainState, &state) || state != 1) return "main state is not 1";
    if (!CosDoppelFlag()) return "not the doppelganger (flag +0x1244 is 0)";
    char why[96];
    if (GoldenCostumeBusy(why, sizeof(why))) return "costume switch";
    return "";
}
// a new player instance (load, death, costume): everything again, after a short wait
bool DgPlayerReady(DWORD now) {
    DWORD player = 0;
    ReadDword(kPlayerPtr, &player);
    if (player != g_dg.player) {
        g_dg.player = player;
        g_dg.playerSince = now;
        g_dg.gaveLight = g_dg.gavePack = g_dg.countSet = false;
    }
    return player && static_cast<LONG>(now - g_dg.playerSince) >= static_cast<LONG>(kDgNewPlayerWaitMs);
}
// one give per call; true = something was given (the next tick checks it)
bool DgGiveIfEmpty(int slot, const char *name, bool *gave) {
    if (*gave || DgSlotItem(slot)) return false;
    char o[200];
    *gave = true;                            // once per player instance, also when it fails (no retry loop)
    InterlockedIncrement(&g_dg.gives);
    if (GearGiveChecked(name, o, sizeof(o))) {
        DgNote(1, "gave %s - %s", name, o);
        return true;
    }
    DgNote(0, "give %s refused - %s", name, o);
    return false;
}
// the medipack count once per player instance: E+0x78 (u16) up to [DLC2] MedipackCount, then the HUD count
void DgPackCount() {
    if (g_dg.countSet) return;
    const DWORD inst = DgSlotItem(kDgSlotPack);
    if (!inst) return;
    g_dg.countSet = true;
    if (!DgDataIs(inst, kDgSlotFamily[0])) {
        DgNote(0, "slot 5 holds no healthpack (object data +0xd8 / +0xdc differ)%s%s - count not set", "", "");
        return;
    }
    const DWORD e = DgExtra(inst);
    WORD count = 0;
    if (!e || !ReadWord(e + 0x78, &count)) return;
    const WORD want = static_cast<WORD>(g_dgPacks);
    if (count >= want) return;
    const bool ok = WriteBytes(e + 0x78, &want, 2);
    const bool hud = ok && CallGameVoid(kDgHudCount);
    char msg[80];
    Out(msg, sizeof(msg), "%u -> %u", count, want);
    DgNote(ok ? 1 : 0, "medipack count %s%s", msg, ok ? (hud ? " (HUD count 0x6e8a00 called)" : " (HUD call failed)")
                                                       : " - WRITE FAILED");
}
// game thread, every game frame (module on); acts once a second
void DgTick() {
    const DWORD now = GetTickCount();
    if (static_cast<LONG>(now - g_dg.next) < 0) return;
    g_dg.next = now + 1000;
    if (DgIdleWhy()[0] || !DgCheck() || !DgPlayerReady(now)) return;
    if ((g_dgWant & 1) && DgGiveIfEmpty(kDgSlotLight, "g_personal_light", &g_dg.gaveLight)) return;
    if ((g_dgWant & 2) && DgGiveIfEmpty(kDgSlotPack, "g_healthpack", &g_dg.gavePack)) return;
    if (g_dgWant & 2) DgPackCount();
}

// ---- items ----
bool DgSetBit(LONG bit, const char *arg, char *o, size_t n, const char *id) {
    const bool on = BoolArg(arg, (g_dgWant & bit) != 0);
    const LONG v = on ? (g_dgWant | bit) : (g_dgWant & ~bit);
    InterlockedExchange(&g_dgWant, v);
    IniKeepInt("DLC2", "DPadGear", v);
    g_dg.gaveLight = g_dg.gavePack = g_dg.countSet = false;
    Out(o, n, "%s %d ([DLC2] DPadGear = %ld; given once per player instance while the doppelganger plays and DPad=1; "
              "switching off takes nothing back - the next load drops it)", id, on ? 1 : 0, v);
    return true;
}
void ValGearLight(char *o, size_t n) { Out(o, n, "%d", (g_dgWant & 1) ? 1 : 0); }
bool RunGearLight(const char *arg, char *o, size_t n) { return DgSetBit(1, arg, o, n, "dlc2.gearlight"); }
void ValGearPacks(char *o, size_t n) { Out(o, n, "%d", (g_dgWant & 2) ? 1 : 0); }
bool RunGearPacks(const char *arg, char *o, size_t n) { return DgSetBit(2, arg, o, n, "dlc2.gearpacks"); }
void ValPackCount(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_dgPacks)); }
bool RunPackCount(const char *arg, char *o, size_t n) {
    const int v = arg && arg[0] ? atoi(arg) : 0;
    if (v < 1 || v > 9) { Out(o, n, "usage: dlc2.medipacks <1 .. 9> (now %ld)", static_cast<LONG>(g_dgPacks)); return false; }
    InterlockedExchange(&g_dgPacks, v);
    IniKeepInt("DLC2", "MedipackCount", v);
    g_dg.countSet = false;
    Out(o, n, "dlc2.medipacks %d (set once per player instance; uses count down as for Lara)", v);
    return true;
}
void ValGearState(char *o, size_t n) {
    const char *idle = DgIdleWhy();
    const DWORD light = DgSlotItem(kDgSlotLight), pack = DgSlotItem(kDgSlotPack);
    const DWORD e = pack ? DgExtra(pack) : 0;
    WORD count = 0;
    if (e) ReadWord(e + 0x78, &count);
    Out(o, n, "%s; slot 6 %s, slot 5 %s (count %u); gives %ld; last: %s", idle[0] ? idle : "active",
        light ? "flashlight" : "empty", pack ? "medipack" : "empty", count, static_cast<LONG>(g_dg.gives), g_dg.last);
}

// ---- the module's interface to the core ----
void DgReadOptions(const char *ini) {
    InterlockedExchange(&g_dgWant, OptInt(ini, "DLC2", "DPadGear") & 3);
    const int packs = OptInt(ini, "DLC2", "MedipackCount");
    InterlockedExchange(&g_dgPacks, packs < 1 ? 1 : (packs > 9 ? 9 : packs));
}
bool DgItemWhy(const char *, char *why, size_t n) {
    if (g_dg.checked >= 0) return false;
    Out(why, n, "DoppelGear: %s", g_dg.why);
    return true;
}
void DgModuleState(char *o, size_t n) { ValGearState(o, n); }

}  // namespace

// ---- the tables ----
const OptDef kGearOpts[] = {   TRUMENU_MODULE_TABLE(Gear, OPTS)
    {"DLC2", "DPadGear", "0", "GEAR-A draft (dlc2.gearlight / dlc2.gearpacks): bits 1 = the flashlight (g_personal_light, "
                              "slot 6, D-pad left), 2 = medipacks\n(g_healthpack, slot 5, D-pad up) for the DLC 2 "
                              "doppelganger, given once per player instance; only with DPad=1;\nnot the Xbox original "
                              "(she has neither item there); 0 = off"},
    {"DLC2", "MedipackCount", "3", "GEAR-A draft (dlc2.medipacks): the medipack count (1 .. 9) set once per player "
                                   "instance when DPadGear bit 2 gives the medipack"},
};
const Item kGearItems[] = {   TRUMENU_MODULE_TABLE(Gear, ITEMS)
    {"dlc2.gearlight", "bool", "[DLC2] DPadGear bit 1: the doppelganger gets the flashlight (slot 6, D-pad left; "
                               "attached at segment 17) - not the Xbox", true, ValGearLight, RunGearLight},
    {"dlc2.gearpacks", "bool", "[DLC2] DPadGear bit 2: the doppelganger gets medipacks (slot 5, D-pad up; heals 640) - "
                               "not the Xbox", true, ValGearPacks, RunGearPacks},
    {"dlc2.medipacks", "int", "[DLC2] MedipackCount <1 .. 9>: the count set once per player instance", false,
     ValPackCount, RunPackCount},
    {"dlc2.gearstate", "info", "DPadGear: idle reason, slots 5 / 6, medipack count, gives, the last action", true,
     ValGearState, nullptr},
};
const QbRow kGearRows[] = {   TRUMENU_MODULE_TABLE(Gear, ROWS)
    {"Doppelg\303\244ngerin: Taschenlampe geben", "Doppelganger: give the flashlight", "dlc2.gearlight", "", kQbBool, -1,
     kQcNone, 0, kQbCheat, 0},
    {"Doppelg\303\244ngerin: Medipacks geben", "Doppelganger: give medipacks", "dlc2.gearpacks", "", kQbBool, -1, kQcNone, 0,
     kQbCheat, 0},
    {"Medipacks (Anzahl) ...", "Medipacks (count) ...", "dlc2.medipacks", "", kQbAction, -1, kQcNone, 0, kQbCheat, kQfLine},
    {"Ausr\303\274stung: Stand", "Gear: state", "dlc2.gearstate", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"  nicht auf der Xbox; nur mit Steuerkreuz an", "  not on the Xbox; only with the D-pad on", "-", "", kQbNote, -1,
     kQcNone, 0, kQbWhite, 0},
};
const QbHelp kGearHelp[] = {   TRUMENU_MODULE_TABLE(Gear, HELP)
    {"dlc2.gearlight", "", "Lampe f\303\274r die Doppelg\303\244ngerin (Steuerkreuz links)|Flashlight for the "
                           "doppelganger (D-pad left)"},
    {"dlc2.gearpacks", "", "Medipacks f\303\274r sie (Steuerkreuz oben)|Medipacks for her (D-pad up)"},
    {"dlc2.medipacks", "", "Anzahl 1 .. 9, einmal je Laden|Count 1 .. 9, once per load"},
};
const TmSub kGearSubs[] = {
    {"DoppelGear", "Doppelg\303\244ngerin: Lampe / Medipacks (DPadGear)", "Doppelganger: flashlight / medipacks (DPadGear)"},
};
const TmModule kGearModule = {
    "Gear", "Waffen & Ausr\303\274stung", "Weapons & gear",
    kGearSubs, static_cast<int>(_countof(kGearSubs)),
    kGearOpts, static_cast<int>(_countof(kGearOpts)),
    kGearItems, static_cast<int>(_countof(kGearItems)),
    kGearRows, static_cast<int>(_countof(kGearRows)),
    kGearHelp, static_cast<int>(_countof(kGearHelp)),
    DgReadOptions, nullptr, DgTick, nullptr, nullptr, DgItemWhy, DgModuleState,
};
TmRegistrar g_gearRegistrar(kGearModule);

}  // namespace trumenu
