// GS8-A DRAFT (2026-12-06 night, not compiled, not built): the complete next version of the module "Golden" after
// GS8 phase 1 (work/gs8_0612/gs8_trumenu_draft.cpp), PFX (generalbank B + 24 DRMs installed 21:31), HN2 (hints module
// draft work/hn2_0612/TruMenu_Hints.cpp) and PD1 (PDA module draft work/pd1_0612/TruMenu_Pda.cpp). Replaces
// src/asi/TruMenu/TruMenu_Golden.cpp (0.23.1) once the owner decides; workspace docs\Befund-GS8A-0612.md (diff list,
// questions), docs\Testanleitung-GS8-Phase2-Entwurf.md. Byte checks: work/gs8_0612/precheck_gs8.txt (9 / 9, kLmChecks),
// work/gs8a_0612/precheck_gs8a.txt (7 / 7, kSauChecks + MaxAmmo evidence).
//
// TruMenu_Module.h needs these declarations in addition (definitions stay in the core, one line each):
//   DWORD HandleInstance(DWORD handle);            // TruMenu.cpp "0.4 weapon slots": a slot handle -> instance, 0 = none
//   const char *SafePauseReason(bool timeScale);   // TruMenu.cpp 0.10.2 / 0.22.24: menu, ring, flight, pause, main
//                                                  // state, cinematic, player control ("" = none); the core keeps its
//                                                  // default argument in the definition
//   const char *SlBusyWhy(char *o, size_t n);      // TruMenu.cpp: the save system is not idle ("" = idle)
//   int __cdecl B7SaveGate(int arg);               // TruMenu.cpp: the checkpoint handler's SAVE_SaveGame(0) with the
//                                                  // [Guard] and [Saves] end-scene gates (K)
//   extern volatile LONG g_b7Guard, g_b7NoSave;    // [Guard]: guard.on, "a guard intervened - checkpoint saves skipped"
//
// Module "Golden" - the golden shotgun. Sub-modules:
//   Port   - what the title update has itself or what the converter got wrong (hand-over to the upstream port, PR-G):
//            the HUD name of weapon kind 5 (memory patch; recognised as "in the exe" once PR-G patches tru.exe), and
//            the read-only port state of the data (generalbank 8:6 label path 16897 / binding 1 / label text 5172 and
//            the 10 sentence words of dlc_dungeon 23339 m2 - PFX installed them 21:31).
//   Unlock - our new build: the trigger at the DLC 1 relic (reward bit 219), the unlock screen 23339 (or the toast),
//            the give and the give-back ([Golden] RegiveMode), the save after the unlock ([Golden] SaveAfterUnlock),
//            the loading screen's weapon menu (entry 6), the PDA weapon page entry 6, the PDA inventory list entry 8,
//            the PDA ammo of the golden shotgun.
// Not here: reward.reset / reward.goto (Rewards / Flight & movement), weapon.take / weapon.give (Weapons), [DLC2] DPad
// (DLC 2), [Hints] NoFreeze / AutoHideMs / UnlockScreen (module UiScreens, HN2: 23339 follows hints.nofreeze only with
// [Hints] UnlockScreen=1 - UsAutoHide below reads its effective switches g_hnOn / g_hnUsWant / g_haMs), the PDA
// inventory A fix 3368 +0xec4 13 -> 14 (module Pda, PD1; golden.pda2 only reads that word).
#include "TruMenu_Module.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

namespace trumenu {
namespace {

// the core's types this module needs privately (same layout as in TruMenu.cpp)
struct ChCheck { DWORD at; const char *hex; };
struct S5Word { DWORD off, value; };
typedef void(__fastcall *GiveWeaponFn)(void *wm, int, const char *name, int a, int b);   // thiscall via fastcall
typedef unsigned short(__cdecl *MaxAmmoFn)(int type);
typedef DWORD(__thiscall *SpFindFn)(void *so, DWORD level, DWORD vt);
typedef unsigned char(__thiscall *SpCallFn)(void *so, DWORD entry, DWORD argc, DWORD argv, DWORD result);

bool ChecksOk(const ChCheck *c, size_t count, DWORD *failedAt) {
    for (size_t i = 0; i < count; ++i) {
        if (HexBytesAt(c[i].at, c[i].hex)) continue;
        *failedAt = c[i].at;
        return false;
    }
    return true;
}
bool WordIs(DWORD at, DWORD want) {
    DWORD v = 0;
    return ReadDword(at, &v) && v == want;
}

// ---- 0.22.97 (GS4): the golden shotgun at the DLC 1 relic - a NEW build, not a port ----
// Neither the Xbox (title update) nor the PC has a trigger: script 8:20313 of the relic only holds an empty pointer
// member for the unlock screen 8:23339, nobody opens that screen, no program gives the weapon (workspace
// docs\Befund-GS3-0612.md, docs\Befund-GS4-0612.md). [Golden] Enabled=1: once per second in a level (main state 1)
// TruMenu reads reward bit 219 (the relic, intro 9475 in dlc_dungeon). A 0 -> 1 change of the bit while Lara is in the
// level is the pickup. GS8-A: what is given when is [Golden] RegiveMode (section "give-back" below); the level start
// gives the weapon of the loading screen's menu itself (section "loading screen").
const int kGoldenIndex = 219;
const char *const kGoldenWeapon = "wp_dlc_gold_shotgun";
volatile LONG g_goldenOn = 1;
struct GoldenState {
    DWORD player, nextTick, settleTick, giveTick, countTick;
    int lastBit, gives, lastHas;
    bool hasLogged, paused, declineLogged, dlc2Ammo, notPendingLogged;
    char last[120], pauseWhy[96];
};
GoldenState g_gd = {};
// 0.22.98 (GS6 B2): 1 = the golden shotgun left the slots by a choice (PDA, weapon.take, another give) while the same
// Lara stayed in the level - [Golden] does not give it back until the relic is picked up again or weapon.give gives it
volatile LONG g_goldenDeclined = 0;
// 0.22.98 (GS6, A20; owner 2026-12-06 17:16 and evening: golden.unlocked across saves): the unlock counts
// across saves - TruMenu keeps [Golden] Unlocked=1 in TruMenu.ini, written at the first pickup. GS8-A: Unlocked means
// "offered" (loading-screen menu entry 6, PDA entries, no second message); whether TruMenu GIVES it is RegiveMode
// (owner 18:26: the weapon of a level comes from the loading screen's choice, not given automatically).
volatile LONG g_goldenUnlocked = 0;
// 0.22.99 (GS7): [Golden] GiveDelayMs - the wait of the give after a pause / a new player; 0 .. 5000 ms, default 500
volatile LONG g_gdDelay = 500;
void GoldenReset(DWORD player) {
    g_gd.player = player;
    g_gd.lastBit = -1;
    g_gd.gives = 0;
    g_gd.lastHas = -1;
    g_gd.hasLogged = false;
    g_gd.dlc2Ammo = false;
    g_gd.notPendingLogged = false;
    g_gd.giveTick = 0;
    g_gd.countTick = 0;
}
bool GoldenHas() { return WeaponSlotsHave(kGoldenWeapon); }
int GoldenInstanceCount() { return InstanceCountOf(ObjectId(kGoldenWeapon)); }
bool GoldenUnlockedNow() { return RewardBit(kGoldenIndex) == 1 || g_goldenUnlocked; }
void GoldenToast() {
    char o[160];
    const bool de = g_qbLang == 0;
    ToastEnqueue("", de ? "Goldene Schrotflinte" : "Golden shotgun",
                 de ? "Freigeschaltet am Relikt von DLC 1 (TruMenu-Neubau)" : "Unlocked at the DLC 1 relic (TruMenu build)",
                 "", o, sizeof(o));
}
// game thread; GiveWeaponByName blocks until the object is loaded (as weapon.give)
bool GoldenGive(const char *why) {
    DWORD p = PlayerState(), wm = 0;
    if (!p || !ReadDword(p + 0x500, &wm) || !wm) return false;
    static char name[32];
    strncpy_s(name, sizeof(name), kGoldenWeapon, _TRUNCATE);
    __try {   // 0.22.98 (GS6 B1): (1, 1) as the PDA choice - the weapon it replaces goes away cleanly (0x6f5a10)
        reinterpret_cast<GiveWeaponFn>(kGiveWeapon)(reinterpret_cast<void *>(wm), 0, name, 1, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        Log(0, "[Golden] exception in GiveWeaponByName 0x%08lx (%s) - [Golden] off for this game run", kGiveWeapon, why);
        InterlockedExchange(&g_goldenOn, 0);
        return false;
    }
    return true;
}
void GoldenEnsure(const char *why, DWORD now) {
    if (GoldenHas()) {
        if (!g_gd.hasLogged) Log(1, "[Golden] %s: Lara already has %s - nothing given", why, kGoldenWeapon);
        g_gd.hasLogged = true;
        return;
    }
    if (g_gd.gives >= 3 || (g_gd.giveTick && static_cast<LONG>(now - g_gd.giveTick) < 5000)) return;
    if (!ObjectId(kGoldenWeapon)) {
        Log(0, "[Golden] %s is not in the object list - [Golden] off for this game run", kGoldenWeapon);
        InterlockedExchange(&g_goldenOn, 0);
        return;
    }
    ++g_gd.gives;
    g_gd.giveTick = now;
    g_gd.countTick = now + 5000;
    g_gd.hasLogged = false;
    const bool ok = GoldenGive(why);
    Out(g_gd.last, sizeof(g_gd.last), "%s: give #%d %s", why, g_gd.gives, ok ? "done" : "failed");
    Log(1, "[Golden] %s: Lara had no %s -> WM::GiveWeaponByName 0x%08lx (try %d of 3) %s; has it now: %s", why,
        kGoldenWeapon, kGiveWeapon, g_gd.gives, ok ? "done" : "FAILED", GoldenHas() ? "yes" : "no");
}
void GoldenCountTick(DWORD now) {
    if (!g_gd.countTick || static_cast<LONG>(now - g_gd.countTick) < 0) return;
    g_gd.countTick = 0;
    const int count = GoldenInstanceCount();
    Log(count > 1 ? 0 : 1, "[Golden] 5 s after the give: %d instance(s) of %s in the list, in a slot: %s%s", count,
        kGoldenWeapon, GoldenHas() ? "yes" : "no", count > 1 ? " - MORE THAN ONE (a restored copy?)" : "");
}

// ---- Port: 0.22.97 (GS4) the HUD name of weapon kind 5 - port of the title update's sixth case ----
// (TU 0x8247dbc0 case 5 -> 0x8247dd10, the only program site the TU changed for the golden shotgun; ENGINE "Golden
// shotgun as a port (GS2)"). PC 0x77bd80 compares the kind with 4 (0x77be4a) and jumps through the 5-entry table
// 0x77bfa4; kind 5 fell to the default 'wp_handgun'. [Golden] HudName=1 (golden.hud): memory only, every byte checked
// first: cmp eax,4 -> cmp eax,5 and the table operand (0x77be56) -> our 6-entry copy whose entry 5 (WnCase5) pushes
// "wp_dlc_gold_shotgun" and joins the other cases at 0x77bf6a. GS8-A: an exe that carries the port itself (PR-G: cmp 5,
// a table of its own whose five first targets are the original ones) is recognised - "in the exe", nothing written.
const DWORD kWnCmp = 0x0077be4a, kWnTableOp = 0x0077be56, kWnTable = 0x0077bfa4;
char g_wnName[] = "wp_dlc_gold_shotgun";
DWORD g_wnTable[6] = {};
volatile LONG g_wnWant = 1, g_wnOn = 0;
volatile LONG g_wnRefused = 0;               // 1 = the last WnTick found foreign bytes (sub-module Port greyed)
volatile LONG g_wnExe = 0;                   // GS8-A: 1 = tru.exe has kind 5 itself (PR-G), nothing to patch
__declspec(naked) void WnCase5() {
    __asm {
        push offset g_wnName
        mov eax, 0x0077bf6a
        jmp eax
    }
}
// the five original targets, each inside 0x77bd80's case blocks (0x77be5a .. 0x77bf33)
bool WnTargetsAt(DWORD table, DWORD *out) {
    for (int i = 0; i < 5; ++i) {
        DWORD t = 0;
        if (!ReadDword(table + 4 * i, &t) || t < 0x0077be5a || t > 0x0077bf33) return false;
        if (out) out[i] = t;
    }
    return true;
}
bool WnTableRead() {
    if (!WnTargetsAt(kWnTable, g_wnTable)) return false;
    g_wnTable[5] = reinterpret_cast<DWORD>(&WnCase5);
    return true;
}
bool WnPatchedNow() {
    DWORD op = 0;
    BYTE kind = 0;
    return ReadByte(kWnCmp + 2, &kind) && kind == 5 && ReadDword(kWnTableOp, &op) &&
           op == reinterpret_cast<DWORD>(&g_wnTable[0]);
}
// GS8-A: cmp eax,5 and a table that is neither 0x77bfa4 nor ours, with the original five targets = the exe's own port
bool WnExeHasPort() {
    DWORD op = 0, orig[5], theirs[5];
    BYTE kind = 0;
    if (!ReadByte(kWnCmp + 2, &kind) || kind != 5 || !ReadDword(kWnTableOp, &op)) return false;
    if (op == kWnTable || op == reinterpret_cast<DWORD>(&g_wnTable[0])) return false;
    if (!WnTargetsAt(kWnTable, orig) || !WnTargetsAt(op, theirs)) return false;
    return !memcmp(orig, theirs, sizeof(orig));
}
// order: a kind-5 compare never meets the 5-entry table (on: table first; off: compare first)
bool WnWrite(bool on) {
    const BYTE kind = on ? 5 : 4;
    const DWORD op = on ? reinterpret_cast<DWORD>(&g_wnTable[0]) : kWnTable;
    if (on) return WriteBytes(kWnTableOp, &op, 4) && WriteBytes(kWnCmp + 2, &kind, 1);
    return WriteBytes(kWnCmp + 2, &kind, 1) && WriteBytes(kWnTableOp, &op, 4);
}
void WnNoteExe() {
    if (g_wnExe) return;
    InterlockedExchange(&g_wnExe, 1);
    Log(1, "[Golden] port: HUD name kind 5 is in tru.exe itself (0x%08lx cmp eax,5, own 6-entry table) - golden.hud "
           "writes nothing", kWnCmp);
}
// game thread (GoldenTick): applies golden.hud / [Golden] HudName once per change
void WnTick() {
    const bool want = g_wnWant != 0;
    if (g_wnExe || want == (g_wnOn != 0)) return;
    if (WnExeHasPort()) { WnNoteExe(); return; }   // once: the exe does not change while the game runs
    const bool orig = HexBytesAt(kWnCmp, "83f8040f87e2000000ff2485a4bf7700"), ours = WnPatchedNow();
    const bool ok = want ? (ours || (orig && WnTableRead() && WnWrite(true))) : (orig || (ours && WnWrite(false)));
    if (!ok) {
        Log(0, "[Golden] HUD name kind 5: %s refused - bytes at 0x%08lx are neither the original nor ours", want ? "patch" :
            "undo", kWnCmp);
        InterlockedExchange(&g_wnWant, g_wnOn);
        InterlockedExchange(&g_wnRefused, 1);
        return;
    }
    InterlockedExchange(&g_wnRefused, 0);
    InterlockedExchange(&g_wnOn, want ? 1 : 0);
    Log(1, "[Golden] HUD name kind 5 %s: 0x%08lx cmp eax,%d, jmp table %s (case 5 = WnCase5 0x%08lx)", want ? "on" : "off",
        kWnCmp, want ? 5 : 4, want ? "ours (6 entries)" : "0x77bfa4 (5 entries)", reinterpret_cast<DWORD>(&WnCase5));
}
void ValGoldenHud(char *o, size_t n) {
    if (g_wnExe) { Out(o, n, "%s", g_qbLang == 0 ? "in der exe" : "in the exe"); return; }
    Out(o, n, "%ld", static_cast<LONG>(g_wnOn));
}
bool RunGoldenHud(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_wnWant != 0);
    InterlockedExchange(&g_wnWant, on ? 1 : 0);
    Out(o, n, "golden.hud %d requested (written on the game thread after the byte check; see TruMenu.log [Golden])",
        on ? 1 : 0);
    return true;
}

// ---- 0.22.98 (GS6): pause during a costume switch / a load, and the player's choice (B2) ----
// 0 = none, 1 = a pause that keeps the slot memory (a PDA choice made there is the player's), 2 = one that forgets it
// (a load, a restart or a costume switch takes weapons away without asking the player)
enum { kGdRun = 0, kGdPauseKeep = 1, kGdPauseForget = 2 };
int GoldenPauseWhy(DWORD *player, char *why, size_t n) {
    DWORD state = 0;
    *player = 0;
    if (!InLevel() || !ReadDword(kPlayerPtr, player) || !*player) { Out(why, n, "no level / no player"); return kGdPauseForget; }
    if (GoldenCostumeBusy(why, n)) return kGdPauseForget;
    if (!ReadDword(kMainState, &state) || state != 1) {
        Out(why, n, "main state %lu (loading / pause / PDA / menu)", state);
        return kGdPauseKeep;
    }
    return kGdRun;
}
void GoldenPause(const char *why, bool forget) {
    if (forget) g_gd.lastHas = -1;           // a slot change by a load / costume switch is no choice of the player
    if (g_gd.paused) return;
    g_gd.paused = true;
    strncpy_s(g_gd.pauseWhy, sizeof(g_gd.pauseWhy), why, _TRUNCATE);
    Log(1, "[Golden] paused: %s - no give and no ownership check until it is over", why);
}
void GoldenSettle(DWORD now) {
    g_gd.settleTick = now + static_cast<DWORD>(g_gdDelay);
    g_gd.nextTick = g_gd.settleTick;
}
void GoldenResume(DWORD now) {
    if (!g_gd.paused) return;
    g_gd.paused = false;
    GoldenSettle(now);
    Log(1, "[Golden] pause over (%s) - the ownership check waits %ld ms ([Golden] GiveDelayMs)", g_gd.pauseWhy,
        static_cast<LONG>(g_gdDelay));
}
// B2: the golden shotgun leaving the slots while the same Lara stays (not paused) is the player's choice
void GoldenWatchChoice(bool has) {
    const int was = g_gd.lastHas;
    g_gd.lastHas = has ? 1 : 0;
    if (was == 1 && !has && !g_goldenDeclined) {
        InterlockedExchange(&g_goldenDeclined, 1);
        Log(1, "[Golden] %s left the weapon slots while the same Lara stayed in the level (PDA choice / weapon.take / "
               "another give) - a choice: not given back until the relic is picked up again or weapon.give gives it",
            kGoldenWeapon);
    }
    if (has && g_goldenDeclined) {
        InterlockedExchange(&g_goldenDeclined, 0);
        Log(1, "[Golden] %s is back in a slot - kept again from now on (death / load / costume)", kGoldenWeapon);
    }
}
void GoldenNoteGiven(const char *name) {     // weapon.give (game thread)
    if (_stricmp(name, kGoldenWeapon) || !g_goldenDeclined) return;
    InterlockedExchange(&g_goldenDeclined, 0);
    Log(1, "[Golden] weapon.give %s: kept again from now on", kGoldenWeapon);
}
void GoldenNoteTaken(const char *name) {     // weapon.take (game thread)
    if (_stricmp(name, kGoldenWeapon)) return;
    InterlockedExchange(&g_goldenDeclined, 1);
    g_gd.lastHas = 0;
    Log(1, "[Golden] weapon.take %s: not given back until the relic is picked up again (reward.reset %d + pickup) or "
           "weapon.give gives it", kGoldenWeapon, kGoldenIndex);
}

// ---- GS8-A: the give-back ([Golden] RegiveMode) and what the checkpoint snapshot holds ----
// Facts (MJ1, ENGINE "Inventory restore", TruSaveProbe.h): the pickup sets reward bit 219 in the live AND the snapshot
// game block at once; the weapon reaches the snapshot only at the next SAVE_SaveGame(0) (player query 0x17 -> game block
// +0x34c, the 15 slot ids at +0x34c+0x48). A death / checkpoint reload / save load restores ONLY the snapshot inventory
// (bit 21 of [0xe7f0b8] keeps +0x390 -> message 35 restore branch 0x715ef0); a level start without restore gives the
// unit's list without its last weapon plus the loading screen's choice [0xe7f204] (0x7198d0). A restored child
// instance comes back only when its object is loaded (ENGINE "Inventory restore"; whether wp_dlc_gold_shotgun is loaded
// after a fresh start + Continue is open - MJ1 8).
// Modes: 0 = only the pickup's own Lara (no give-back after a death / load);
//        1 (default) = given back while "pending" ([Golden] RegivePending: from the pickup / golden.unlocked 1 until the
//          snapshot holds the weapon - SaveAfterUnlock makes that the next second), and once after a restore that lost
//          it (the snapshot lists [Golden] SnapId, the id TruMenu last saw the weapon under, and no instance of the
//          object exists); NOT when it is merely unlocked and missing (new game, main game, another level, a checkpoint
//          before the relic, the Uzi chosen at the loading screen): the loading screen's menu offers it (entry 6);
//        2 = every time it is missing (0.22.97 .. 0.23.1).
// A weapon choice at a loading screen ends "pending" (the player's choice wins; LsWatchTick).
const DWORD kGdSnapPtr = 0x00c59268, kGdInvIds = 0x34c + 0x48;   // = TruSaveProbe.h kSvGbSnap / kSvInv + 0x48
volatile LONG g_rgMode = 1, g_rgPending = 0, g_rgSnapId = 0;
DWORD g_rgPlayer = 0, g_rgTick = 0;
bool g_rgLostGiven = false;
LONG RgClamp(long v) { return v < 0 ? 0 : (v > 2 ? 2 : v); }
const char *RgModeName(LONG m) {
    return m == 0 ? "only at the pickup" : (m == 1 ? "until a checkpoint holds it" : "every time it is missing");
}
void RgArm(const char *why, DWORD player) {
    g_rgPlayer = player;
    g_rgLostGiven = false;
    if (InterlockedExchange(&g_rgPending, 1) == 0) IniKeepInt("Golden", "RegivePending", 1);
    Log(1, "[Golden] give-back armed (%s, RegiveMode %ld): given back after a death / load until the checkpoint "
           "snapshot holds %s", why, static_cast<LONG>(g_rgMode), kGoldenWeapon);
}
void RgDisarm(const char *why) {
    if (InterlockedExchange(&g_rgPending, 0) == 0) return;
    IniKeepInt("Golden", "RegivePending", 0);
    Log(1, "[Golden] give-back ends: %s", why);
}
// the intro id (+0x58) of the golden shotgun in a weapon slot (hand 0), 0 = none
DWORD RgSlotId() {
    DWORD p = PlayerState(), wm = 0;
    const int golden = ObjectId(kGoldenWeapon);
    if (!p || !golden || !ReadDword(p + 0x500, &wm) || !wm) return 0;
    for (int s = 0; s < 15; ++s) {
        const DWORD inst = HandleInstance(wm + 4 + 16 * s);
        DWORD object = 0, oid = 0, id = 0;
        if (!inst || !ReadDword(inst + 0x10, &object) || !object || !ReadDword(object + 0x14, &oid)) continue;
        if (static_cast<int>(oid & 0xffff) != golden || !ReadDword(inst + 0x58, &id)) continue;
        return id;
    }
    return 0;
}
// one id among the 15 slot ids of the snapshot game block
bool RgSnapHolds(DWORD id) {
    DWORD gbs = 0;
    if (!id || !ReadDword(kGdSnapPtr, &gbs) || !gbs) return false;
    for (int i = 0; i < 15; ++i) {
        if (WordIs(gbs + kGdInvIds + 4 * i, id)) return true;
    }
    return false;
}
// game thread, world running, once a second: the snapshot holds the weapon in Lara's slot -> remember its id, end pending
void RgSnapTick(DWORD now) {
    if (g_rgTick && now - g_rgTick < 1000) return;
    g_rgTick = now ? now : 1;
    const DWORD id = RgSlotId();
    if (!RgSnapHolds(id)) return;
    if (static_cast<DWORD>(g_rgSnapId) != id) {
        InterlockedExchange(&g_rgSnapId, static_cast<LONG>(id));
        IniKeepInt("Golden", "SnapId", static_cast<long>(id));
    }
    if (g_rgPending) {
        char why[120];
        Out(why, sizeof(why), "the checkpoint snapshot holds %s (slot id %lu) - the save carries it from now on", kGoldenWeapon,
            id);
        RgDisarm(why);
    }
}
// a restore lost it: the snapshot lists the remembered id, but no instance of the object exists
bool RgRestoreLost() {
    return g_rgSnapId && RgSnapHolds(static_cast<DWORD>(g_rgSnapId)) && GoldenInstanceCount() == 0;
}
bool RgAllowed(DWORD player) {
    if (g_rgMode == 2) return true;
    if (g_rgMode == 0) return g_rgPending && (!g_rgPlayer || player == g_rgPlayer);
    if (g_rgPending) return true;
    if (!g_rgLostGiven && RgRestoreLost()) {
        g_rgLostGiven = true;
        Log(0, "[Golden] restore lost %s: the snapshot lists its id %ld, no instance of the object exists (object not "
               "loaded after the restore?) - given back once", kGoldenWeapon, static_cast<LONG>(g_rgSnapId));
        RgArm("restore lost it", player);
        return true;
    }
    if (!g_gd.notPendingLogged) Log(1, "[Golden] unlocked, %s not in a slot, nothing pending (RegiveMode 1) - not given: "
                                       "the loading screen's menu offers it (the player's choice)", kGoldenWeapon);
    g_gd.notPendingLogged = true;
    return false;
}
void ValGoldenRegive(char *o, size_t n) {
    Out(o, n, "%ld%s", static_cast<LONG>(g_rgMode), g_rgPending ? (g_qbLang == 0 ? " (scharf)" : " (armed)") : "");
}
bool RunGoldenRegive(const char *arg, char *o, size_t n) {
    const LONG mode = arg && *arg ? RgClamp(atol(arg)) : (g_rgMode + 1) % 3;
    InterlockedExchange(&g_rgMode, mode);
    IniKeepInt("Golden", "RegiveMode", mode);
    Log(1, "[Golden] golden.regive %ld (%s)", mode, RgModeName(mode));
    Out(o, n, "golden.regive %ld: give back %s ([Golden] RegiveMode written)", mode, RgModeName(mode));
    return true;
}

// ---- GS8-A: [Golden] SaveAfterUnlock (owner 20:29 "better for players", evening: default on) ----
// Without it the weapon reaches the snapshot / the autosave file only at the next checkpoint: a death, a quit or a
// save load before that has bit 219 (both blocks) but not the weapon (MJ1 7.4). SaveAfterUnlock repeats exactly what
// the checkpoint handler 0x6a1a70 does at 0x6a1e12 / 0x6a1e20 - SAVE_SaveGame(0) (through the core's B7SaveGate, so the
// [Guard] and [Saves] end-scene gates apply), then the countdown [0xe7ee5c] = 5 (the frame code 0x5d48e8 then requests
// the autosave file 0x789e40(0) at 0x5d490c, held while a cinematic plays 0x453f00) - once, as soon as it is safe:
//   armed by the pickup, golden.unlocked 1 or a "restore lost" give; Lara has the weapon in a slot for >= 1 s; main
//   state 1; SafePauseReason(false) empty (no menu / ring / flight / world pause / cinematic / player control off);
//   health > 0 (P+0x628); no restart request ([0xe7f0b8] bit 0x80000); no costume switch; not the doppelganger; screen
//   23339 closed and not requested; the save system idle (SlBusyWhy); the [Guard] not blocking checkpoint saves; byte
//   checks kSauChecks. Gives up after 120 s (log). Not when the snapshot already holds it (a checkpoint came first).
// SAVE_SaveGame(0) keeps the checkpoint RECORD (query 0x62 = tracker +0x648 copied unchanged, 0x555c08): a death still
// restarts at the last checkpoint, now with the weapon; the world state is the one of the save moment (RR1: the relic
// as "no interaction" block, as after any checkpoint behind it). Risk (unproven): a state behind a one-way passage
// between the last checkpoint and the relic (test step "die after the save").
const ChCheck kSauChecks[] = {
    {0x005570f0, "807c240400 751d a19092c500 68d8d98400 50 e899e60e00 83c408 e8b1f7ffff e8cceaffff"},   // SAVE_SaveGame
    {0x00557114, "8b0d5892c500 8b155c92c500 6804001400 51 52 e874d72b00"},       // ... arena live -> snapshot
    {0x006a1e17, "8b74243c 83c420 85f6 c7055ceee70005000000"},                    // handler: countdown 5 after the save
    {0x005d48e8, "833d5ceee70000 b301 7438 e808f6e7ff 84c0 751c 832d5ceee70001 752a e8960e0700 6a00"},   // countdown
    {0x00789e40, "803db6f7fa0000 7419 803dbcf7fa0000 c605b7f7fa0001"},          // autosave request
};
const DWORD kSauCountdown = 0x00e7ee5c, kSauHealth = 0x628;
const LONG kSauGiveUpMs = 120000;
volatile LONG g_sauWant = 1;
int g_sauOk = -1;                            // -1 not checked, 0 failed, 1 ok
struct SauState { bool armed; DWORD since, hasSince; int saves; char why[48], block[96], last[120]; };
SauState g_sau = {};
bool SauCheck() {
    if (g_sauOk >= 0) return g_sauOk == 1;
    DWORD at = 0;
    g_sauOk = ChecksOk(kSauChecks, _countof(kSauChecks), &at) ? 1 : 0;
    if (g_sauOk) Log(1, "[Golden] save after unlock: %d byte checks ok (SAVE_SaveGame 0x5570f0, countdown 0x5d48e8, "
                        "request 0x789e40)", static_cast<int>(_countof(kSauChecks)));
    else Log(0, "[Golden] save after unlock: code differs at 0x%08lx - golden.saveafterunlock off", at);
    return g_sauOk == 1;
}
void SauArm(const char *why) {
    if (!g_sauWant) return;
    g_sau.armed = true;
    g_sau.since = GetTickCount();
    g_sau.hasSince = 0;
    g_sau.block[0] = 0;
    strncpy_s(g_sau.why, sizeof(g_sau.why), why, _TRUNCATE);
    Log(1, "[Golden] save after unlock armed (%s): the checkpoint snapshot + autosave follow once it is safe", why);
}
bool UsBusy();                                // section "unlock screen 23339": open or requested
const char *SauSay(char *o, size_t n, const char *text) {
    Out(o, n, "%s", text);
    return o;
}
float SauHealth() {
    DWORD p = PlayerState(), raw = 0;
    float health = 0.0f;
    if (!p || !ReadDword(p + kSauHealth, &raw)) return 0.0f;
    memcpy(&health, &raw, 4);
    return health;
}
bool SauRestartRequested() {
    DWORD flags = 0;
    return ReadDword(kStreamFlags, &flags) && (flags & 0x80000);
}
// "" = safe now; else the reason
const char *SauBlocked(DWORD now, char *o, size_t n) {
    if (UsBusy()) return SauSay(o, n, "unlock screen 23339 open / requested");
    const char *pause = SafePauseReason(false);
    if (pause[0]) return SauSay(o, n, pause);
    if (!(SauHealth() > 0.0f)) return SauSay(o, n, "no player state / health <= 0 (dying)");
    if (SauRestartRequested()) return SauSay(o, n, "a restart is requested ([0xe7f0b8] bit 0x80000)");
    if (GoldenCostumeBusy(o, n)) return o;
    if (CosDoppelFlag()) return SauSay(o, n, "the doppelganger plays (DLC 2)");
    if (!GoldenHas()) {
        g_sau.hasSince = 0;
        return SauSay(o, n, "wp_dlc_gold_shotgun not in a slot yet");
    }
    if (!g_sau.hasSince) g_sau.hasSince = now ? now : 1;
    if (now - g_sau.hasSince < 1000) return SauSay(o, n, "the weapon settles (1 s)");
    if (SlBusyWhy(o, n)[0]) return o;
    if (g_b7Guard && g_b7NoSave) return SauSay(o, n, "[Guard] blocks checkpoint saves this session (guard.save 1)");
    o[0] = 0;
    return o;
}
void SauSave() {
    DWORD count = 0;
    __try {
        B7SaveGate(0);                       // = the handler's SAVE_SaveGame(0) with the [Guard] / end-scene gates
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        Log(0, "[Golden] save after unlock: exception in SAVE_SaveGame(0) (caught) - nothing more done");
        return;
    }
    if (ReadDword(kSauCountdown, &count) && !count) {
        const DWORD five = 5;
        WriteBytes(kSauCountdown, &five, 4);
    }
    ++g_sau.saves;
    const DWORD id = RgSlotId();
    const bool holds = RgSnapHolds(id);
    Out(g_sau.last, sizeof(g_sau.last), "%s: snapshot %s", g_sau.why, holds ? "holds it" : "WITHOUT it");
    Log(holds ? 1 : 0, "[Golden] save after unlock (%s): SAVE_SaveGame(0) done, checkpoint record unchanged; the snapshot "
                       "holds %s (slot id %lu): %s; autosave file via the countdown [0xe7ee5c] (was %lu) -> 0x789e40(0)",
        g_sau.why, kGoldenWeapon, id, holds ? "yes" : "NO", count);
}
// game thread, world running (GoldenTick after the pause gate), once a second
void SauTick(DWORD now) {
    if (!g_sau.armed) return;
    if (!g_sauWant) { g_sau.armed = false; Log(1, "[Golden] save after unlock: switched off - disarmed"); return; }
    if (!SauCheck()) { g_sau.armed = false; return; }
    if (RgSnapHolds(RgSlotId())) {
        g_sau.armed = false;
        Log(1, "[Golden] save after unlock (%s): the snapshot already holds %s (a checkpoint came first) - no extra save",
            g_sau.why, kGoldenWeapon);
        return;
    }
    char block[96];
    SauBlocked(now, block, sizeof(block));
    if (block[0]) {
        if (strcmp(block, g_sau.block)) Log(1, "[Golden] save after unlock waits: %s", block);
        strncpy_s(g_sau.block, sizeof(g_sau.block), block, _TRUNCATE);
        if (static_cast<LONG>(now - g_sau.since) < kSauGiveUpMs) return;
        g_sau.armed = false;
        Log(0, "[Golden] save after unlock (%s): not safe within %ld s (last: %s) - given up; the next checkpoint saves it, "
               "the give-back (RegiveMode) covers a death before", g_sau.why, kSauGiveUpMs / 1000, block);
        return;
    }
    g_sau.armed = false;
    SauSave();
}
void ValGoldenSau(char *o, size_t n) {
    Out(o, n, "%ld%s, saves %d", static_cast<LONG>(g_sauWant), g_sau.armed ? (g_qbLang == 0 ? " (wartet)" : " (waiting)") :
        "", g_sau.saves);
}
bool RunGoldenSau(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_sauWant != 0);
    InterlockedExchange(&g_sauWant, on ? 1 : 0);
    IniKeepInt("Golden", "SaveAfterUnlock", on ? 1 : 0);
    Out(o, n, "golden.saveafterunlock %d (1 = after the unlock the checkpoint snapshot and the autosave are written once it "
        "is safe; [Golden] SaveAfterUnlock written)%s%s", on ? 1 : 0, g_sau.last[0] ? "; last: " : "", g_sau.last);
    return true;
}

// 0.22.99 (GS7), section "unlock screen 23339" below
void UsAnnounce(const char *why, bool force);
void UsTick();
void Wp6Tick();
void LsWatchTick();
void LmTick();
void Wp8Tick();
void PaTick();
// the relic bit 0 -> 1: the message only at the first unlock (owner 17:16); GS8-A: every pickup arms the give-back and
// the save after the unlock (a pickup in a new game gives and saves too, without a message)
void GoldenPickup(DWORD player) {
    InterlockedExchange(&g_goldenDeclined, 0);
    RgArm("pickup", player);
    SauArm("pickup");
    if (g_goldenUnlocked) {
        Log(1, "[Golden] reward bit %d 0 -> 1: the DLC 1 relic was picked up - already unlocked ([Golden] Unlocked=1), no "
               "message", kGoldenIndex);
        return;
    }
    InterlockedExchange(&g_goldenUnlocked, 1);
    IniKeepInt("Golden", "Unlocked", 1);
    Log(1, "[Golden] reward bit %d 0 -> 1: the DLC 1 relic was picked up - unlocked, [Golden] Unlocked=1 written to "
           "TruMenu.ini", kGoldenIndex);
    UsAnnounce("pickup", false);             // 0.22.99 (GS7, A14): screen 23339; the toast only as the fallback
}
// DLC 2: the selector 0x704930 skips a weapon without ammo (0x6f5d00, live 17:05), and the doppelganger has none of
// type 1 (the golden shotgun's) - a reserve of 0 gets MaxAmmo(1) once per player instance
void GoldenDlc2Ammo() {
    const DWORD p = PlayerState();
    WORD now = 0;
    if (g_gd.dlc2Ammo || !g_ammoOk || !g_maxAmmoOk || !p || !GoldenHas() || !ReadWord(p + 0x51c + 2, &now)) return;
    g_gd.dlc2Ammo = true;
    if (now) return;
    WORD max = 0;
    __try {
        max = reinterpret_cast<MaxAmmoFn>(kMaxAmmo)(1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        return;
    }
    if (!max || max == 0xffff) return;
    *reinterpret_cast<volatile WORD *>(p + 0x51c + 2) = max;
    Log(1, "[Golden] DLC 2: shotgun reserve (type 1) 0 -> %u (MaxAmmo 0x%08lx) - the selector skips a weapon without ammo",
        max, kMaxAmmo);
}
// game thread, once per game frame (PadHook). Data ticks first (also outside a level, e.g. the loading screen's menu
// from the main menu), then the give / save part only in a running level.
void GoldenTick() {
    WnTick();
    UsTick();                                // 0.22.99 (GS7): unlock screen 23339 (request, open, release)
    LsWatchTick();                           // GS8: the loading-screen instance (read only, every frame)
    LmTick();                                // GS8-A: [Golden] LoadMenu, once a second
    Wp6Tick();                               // 0.22.99 (GS7): [Golden] PdaEntry, once a second, PDA closed
    Wp8Tick();                               // GS8-A: [Golden] PdaPage2, once a second, PDA closed
    PaTick();                                // GS8-A: [Golden] PdaAmmo, once a second, PDA closed
    if (!g_goldenOn || !g_weaponOk || !g_slotsOk || !g_p5Ok) return;
    const DWORD now = GetTickCount();
    DWORD player = 0;
    char why[96];
    const int pause = GoldenPauseWhy(&player, why, sizeof(why));
    if (pause != kGdRun) {
        if (!player && g_gd.player) GoldenReset(0);
        GoldenPause(why, pause == kGdPauseForget);
        return;
    }
    if (static_cast<LONG>(now - g_gd.nextTick) < 0) return;
    g_gd.nextTick = now + 1000;
    GoldenResume(now);
    if (player != g_gd.player) {
        GoldenReset(player);
        GoldenSettle(now);
    }
    GoldenCountTick(now);
    const int bit = RewardBit(kGoldenIndex);
    if (bit < 0) return;
    const bool pickup = g_gd.lastBit == 0 && bit == 1;
    g_gd.lastBit = bit;
    if (pickup) GoldenPickup(player);
    if ((!bit && !g_goldenUnlocked) || static_cast<LONG>(now - g_gd.settleTick) < 0) return;
    // the doppelganger (DLC 2, flag [[0xfadb58]+0x1244]): only with [DLC2] DPad=1 (0.22.98, owner 17:16)
    const bool doppel = CosDoppelFlag();
    if (doppel && !g_dpad) return;
    GoldenWatchChoice(GoldenHas());
    RgSnapTick(now);                         // GS8-A: remember the snapshot id, end "pending"
    SauTick(now);                            // GS8-A: the save after the unlock
    if (g_goldenDeclined) return;
    if (!RgAllowed(player)) return;          // GS8-A: [Golden] RegiveMode
    GoldenEnsure(pickup ? "pickup" : (g_rgPending ? "give-back (pending)" : "give-back (RegiveMode 2)"), now);
    if (doppel) GoldenDlc2Ammo();
}
void ValGoldenOn(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_goldenOn)); }
bool RunGoldenOn(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_goldenOn != 0);
    InterlockedExchange(&g_goldenOn, on ? 1 : 0);
    Log(1, "[Golden] golden.enabled %d", on ? 1 : 0);
    Out(o, n, "golden.enabled %d (this game run; [Golden] Enabled in TruMenu.ini keeps it)", on ? 1 : 0);
    return true;
}
void ValGoldenState(char *o, size_t n) {
    Out(o, n, "%s, bit %d = %d, has %s: %s, gives %d%s%s%s%s%s", g_goldenOn ? "on" : "off", kGoldenIndex,
        RewardBit(kGoldenIndex), kGoldenWeapon, GoldenHas() ? "yes" : "no", g_gd.gives, g_gd.last[0] ? ", last " : "",
        g_gd.last, g_goldenDeclined ? ", declined (not given back)" : "", g_gd.paused ? ", paused: " : "",
        g_gd.paused ? g_gd.pauseWhy : "");
    const size_t used = strlen(o);
    if (used + 80 < n) _snprintf_s(o + used, n - used, _TRUNCATE, ", unlocked %ld, regive %ld%s, snap id %ld, DLC 2 %s",
                                   static_cast<LONG>(g_goldenUnlocked), static_cast<LONG>(g_rgMode),
                                   g_rgPending ? " pending" : "", static_cast<LONG>(g_rgSnapId), g_dpad ? "yes" : "no");
}
void ValGoldenDelay(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_gdDelay)); }
bool RunGoldenDelay(const char *arg, char *o, size_t n) {   // 0.22.99 (GS7): [Golden] GiveDelayMs
    if (!arg || !*arg) { Out(o, n, "golden.delay %ld ms (0 .. 5000)", static_cast<LONG>(g_gdDelay)); return true; }
    long ms = atol(arg);
    ms = ms < 0 ? 0 : (ms > 5000 ? 5000 : ms);
    InterlockedExchange(&g_gdDelay, ms);
    IniKeepInt("Golden", "GiveDelayMs", ms);
    Log(1, "[Golden] golden.delay %ld: the give waits %ld ms after a pause / a new player ([Golden] GiveDelayMs written)",
        ms, ms);
    Out(o, n, "golden.delay %ld ms ([Golden] GiveDelayMs written to TruMenu.ini)", ms);
    return true;
}
void ValGoldenUnlocked(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_goldenUnlocked)); }
bool RunGoldenUnlocked(const char *arg, char *o, size_t n) {   // 0.22.98 (GS6, A20)
    const bool on = BoolArg(arg, g_goldenUnlocked != 0);
    InterlockedExchange(&g_goldenUnlocked, on ? 1 : 0);
    IniKeepInt("Golden", "Unlocked", on ? 1 : 0);
    Log(1, "[Golden] golden.unlocked %d: [Golden] Unlocked=%d written to TruMenu.ini", on ? 1 : 0, on ? 1 : 0);
    if (on) {                                // GS7 (live 18:05): a choice for the weapon - ends "declined"; GS8-A: arms
        if (InterlockedExchange(&g_goldenDeclined, 0)) g_gd.gives = 0;   // the give-back and the save like a pickup
        RgArm("golden.unlocked 1", 0);
        SauArm("golden.unlocked 1");
    }
    Out(o, n, "golden.unlocked %d (TruMenu.ini; 1 = offered in every save - loading-screen menu, PDA - no second "
        "message, given once now; 0 = the next pickup shows the message again)", on ? 1 : 0);
    return true;
}

// ---- 0.22.99 (GS7, plan 5.1b A14 / A9 / GS5 B3): unlock screen 23339, PDA entry 6 ----
// workspace docs\Befund-GS7-0612.md. How the game opens a script screen (uipopupmgr f0 = 0x7a3f30 -> 0x4cdee0 ->
// 0x4ccdb0): FindResource 0x551560 -> section object; stamp [bytes+0x4e] (0x574a10) and script name (bytes +8 / +0xa)
// -> 0x579e40([0xcc4f5c], &key, &key[2]) = a new script object (NsUIScreen, vtable 0x847724, +0x20 = ScriptUIScreen),
// kept by a handle (0x4a2fe0), then its vf+0x10 (0x4b1c10). 23339 f1 = vt 2 pushes / shows / fades in; f3 = vt 14 waits
// for accept and calls f2 = vt 3 (f92, colour, f7 hide). Whether 23339 stops the world is module UiScreens (HN2):
// HnPauseQuery skips it only with [Hints] UnlockScreen=1 and hints.nofreeze on (decided evening: 23339 stops by
// default); UsAutoHide below hides it after [Hints] AutoHideMs only then.
const WORD kUsVtOpen = 2;
const DWORD kUsTitleOff = 16, kUsButtonOff = 52;   // m1 uitext (text 5174, heading) and m4 uitext (text 5171)
const DWORD kUsFindRes = 0x00551560, kUsStamp = 0x00574a10, kUsCreate = 0x00579e40, kUsHandleSet = 0x004a2fe0;
const DWORD kUsScriptMgr = 0x00cc4f5c, kUsTextShow = 0x007a59c0, kUsNsScreenVt = 0x00847724;
const DWORD kPauseStateByte = 0x00e7f143;          // 6 = the game's in-game pause (0x5d4780 / 0x5d4810)
const ChCheck kUsChecks[] = {
    {0x004ccdd4, "e887470800 8bf0 83c404 3bf7 0f8421010000 8b4608 668b4808 8b3d5c4fcc00 83c008"},   // popup manager
    {0x004ccdf6, "66894c2414 668b5002 8d442416 50 8d4c2416 51 8bce 668954241e e8fb7b0a00 50 8bcf e823d00a00"},
    {0x004cce8d, "8b17 8b4210 8bcf ffd0"},                                  // its vf+0x10 call on the new object
    {0x00574a10, "8b4108 668b484e 8b442404 668908 c20400"},                 // stamp [bytes+0x4e]
    {0x00579e40, "8b442408 8b542404 50 52 e811f1ffff 85c0 741d"},          // create
    {0x004a2fe0, "56 8bf1 8b06 57 8b7c240c 3bf8"},                          // handle assign (reference count)
    {0x00551560, "8b4c2404 33d2 8bc1 f735d06e8a00 a1d86e8a00"},             // FindResource
    {0x007a59c0, "8b4c2404 8b01 8b10 ffe2"},                                // uitext f3 (show) = [obj] vf+0
    {0x005a9bae, "a1fcc9cd00 83c404 85c0 7504 33c9 eb03 8b4804"},          // UI stack head, node +4 = screen
    {0x004b1c10, "56 8bf1 8b4e20 85c9 7413 807e1900"},                      // NsUIScreen vf+0x10 (start)
};
typedef DWORD(__cdecl *UsFindFn)(DWORD id);
typedef WORD *(__thiscall *UsStampFn)(void *res, WORD *out);
typedef DWORD(__thiscall *UsCreateFn)(void *mgr, WORD *key, WORD *name2);
typedef void(__thiscall *UsHandleFn)(DWORD *slot, DWORD obj);
typedef void(__thiscall *UsVoidFn)(void *self);
typedef void(__cdecl *UsNativeFn)(DWORD obj, DWORD unused, DWORD args, DWORD result);
volatile LONG g_usScreen = 1, g_usTitle = 1, g_usWant = 0;
struct UsState {
    DWORD slot, obj, screen, since, wantSince;
    bool seen;
    char why[48];
    bool hid;                                  // 0.23.0 (GI1): [Hints] UnlockScreen + AutoHideMs called its vt 3
};
UsState g_us = {};
bool UsBusy() { return g_us.slot != 0 || g_usWant != 0; }   // GS8-A: SaveAfterUnlock waits for it
void UsAutoHide(DWORD now);
int g_usChecked = 0;                           // 0 = not yet, 1 = ok, -1 = failed
bool UsOk() {
    if (!g_usChecked) {
        int bad = 0;
        for (const ChCheck &k : kUsChecks) {
            if (HexBytesAt(k.at, k.hex)) continue;
            ++bad;
            Log(0, "[Golden] unlock screen: 0x%08lx does not match - the toast stays the message", k.at);
        }
        g_usChecked = bad ? -1 : 1;
        if (!bad) Log(1, "[Golden] unlock screen: %d byte checks ok (popup manager steps 0x4ccdd4 / 0x4cce8d, stamp, "
                         "create, handle, FindResource, uitext show, UI stack, start)", static_cast<int>(_countof(kUsChecks)));
    }
    return g_usChecked > 0 && PullOk();
}
void UsRelease(const char *why) {
    const DWORD obj = g_us.obj;
    if (g_us.slot) {
        __try {
            reinterpret_cast<UsHandleFn>(kUsHandleSet)(&g_us.slot, 0);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            InterlockedIncrement(&g_ownExceptions);
            g_us.slot = 0;
        }
        Log(1, "[Golden] unlock screen 23339 (object 0x%08lx): %s - TruMenu's handle released (0x4a2fe0), the game's "
               "collector frees it", obj, why);
    }
    g_us.obj = g_us.screen = 0;
    g_us.seen = false;
    g_us.hid = false;
}
DWORD UsCreate(DWORD res, DWORD bytes, char *err, size_t n) {
    WORD key[3] = {0, 0, 0};
    DWORD mgr = 0, obj = 0, vt = 0;
    if (!ReadWord(bytes + 8, &key[1]) || !ReadWord(bytes + 0xa, &key[2]) || !ReadDword(kUsScriptMgr, &mgr) || !mgr) {
        Out(err, n, "script name or script manager [0xcc4f5c] not readable");
        return 0;
    }
    __try {
        reinterpret_cast<UsStampFn>(kUsStamp)(reinterpret_cast<void *>(res), &key[0]);
        obj = reinterpret_cast<UsCreateFn>(kUsCreate)(reinterpret_cast<void *>(mgr), &key[0], &key[2]);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        Out(err, n, "exception in stamp 0x574a10 / create 0x579e40");
        return 0;
    }
    if (!obj || !ReadDword(obj, &vt) || vt != kUsNsScreenVt) {
        Out(err, n, "create 0x579e40 returned 0x%08lx (vtable 0x%08lx, want NsUIScreen 0x%08lx)", obj, vt, kUsNsScreenVt);
        return 0;
    }
    __try {
        reinterpret_cast<UsHandleFn>(kUsHandleSet)(&g_us.slot, obj);
        reinterpret_cast<UsVoidFn>(0x004b1c10)(reinterpret_cast<void *>(obj));   // = [vt+0x10], checked above
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        Out(err, n, "exception in handle 0x4a2fe0 / start 0x4b1c10");
        return 0;
    }
    return obj;
}
bool UsCallVt(DWORD obj, WORD vt, DWORD *sid, char *err, size_t n) {
    DWORD data = 0, entry = 0, proto = 0, cand[8];
    BYTE level = 0;
    if (!ReadDword(obj + 0xc, &data) || !data || !ReadByte(data, &level)) { Out(err, n, "no instance data"); return false; }
    const int cn = SpVtEntries(obj, vt, cand, 8);
    __try {
        entry = reinterpret_cast<SpFindFn>(0x00575fb0)(reinterpret_cast<void *>(obj), level, vt);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        Out(err, n, "exception in 0x575fb0 (vt %u)", vt);
        return false;
    }
    bool known = false;
    for (int i = 0; i < cn; ++i) known = known || cand[i] == entry;
    *sid = 0;
    if (ReadDword(entry, &proto) && proto) ReadDword(proto, sid);
    if (!known) { Out(err, n, "vt %u entry 0x%08lx is none of the chain's %d vt-%u functions", vt, entry, cn, vt); return false; }
    __try {
        reinterpret_cast<SpCallFn>(0x0057b380)(reinterpret_cast<void *>(obj), entry, 0, 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        Out(err, n, "exception in 0x57b380 (vt %u entry 0x%08lx)", vt, entry);
        return false;
    }
    return true;
}
bool UsCallOpen(DWORD obj, DWORD *sid, char *err, size_t n) { return UsCallVt(obj, kUsVtOpen, sid, err, n); }
// [Golden] ScreenTitle=1: the heading m1 (text 5174), which 23339 f0 hides, shown with uitext f3 on the member object
bool UsShowTitle(DWORD obj) {
    DWORD data = 0, vt1 = 0, vt4 = 0;
    if (!ReadDword(obj + 0xc, &data) || !data || !ReadDword(data + kUsTitleOff, &vt1) ||
        !ReadDword(data + kUsButtonOff, &vt4) || !vt1 || vt1 != vt4)
        return false;
    __try {
        reinterpret_cast<UsNativeFn>(kUsTextShow)(data + kUsTitleOff, 0, 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        return false;
    }
    return true;
}
// [Golden] ScreenSentence - GS8-A: a show / hide switch of the developer sentence m2 (owner 21:38: "0 = ohne den blauen
// Text, 1 = mit"). The 10 init words of m2 (uidebugtext, section +0x544 .. +0x5bc) exist in two forms: the converter's
// (an old dlc_dungeon, sentence invisible) and the Xbox's (PFX file a5355ae0 installed 21:31, sentence visible; GI1
// cmp_23339.py, PF1 6.1). 1 = show: an old file gets the Xbox words in memory (port fallback), the PFX file nothing;
// 0 = hide: the PFX file gets the converter's words in memory (proven invisible, live 21:38), the old file nothing. The
// file is never changed; the first open logs which form the installed file has.
struct UsWordFix { DWORD off, pc, xbox; };
const UsWordFix kUsSentenceFix[] = {{0x544, 0x00010000, 0x00000001}, {0x578, 0x000042f0, 0x41100000},
                                    {0x57c, 0xcccd334f, 0x3dcccccd}, {0x590, 0x32ff0112, 0xff3232ff},
                                    {0x59c, 0x60600140, 0xff606060}, {0x5a4, 0x00040000, 0x00000004},
                                    {0x5ac, 0x000e0000, 0x0000000e}, {0x5b0, 0x00000102, 0x00000001},
                                    {0x5b4, 0x00020000, 0x00000002}, {0x5bc, 0x0000c160, 0xbf800000}};
volatile LONG g_usSentence = 1;
DWORD g_usSentenceSeen = 0;                    // the section whose file form was logged
int g_usSentenceFile = -1;                     // -1 unknown, 0 converter's words (old file), 1 Xbox words (PFX)
// 0 = all converter's words, 1 = all Xbox words, -1 = mixed / not readable
int UsSentenceForm(DWORD bytes) {
    int atPc = 0, atXbox = 0;
    for (const UsWordFix &f : kUsSentenceFix) {
        DWORD w = 0;
        if (!ReadDword(bytes + f.off, &w)) return -1;
        atPc += w == f.pc ? 1 : 0;
        atXbox += w == f.xbox ? 1 : 0;
    }
    const int count = static_cast<int>(_countof(kUsSentenceFix));
    return atXbox == count ? 1 : (atPc == count ? 0 : -1);
}
void UsSentenceApply(DWORD bytes) {
    const bool show = g_usSentence != 0;
    const int form = UsSentenceForm(bytes);
    if (bytes != g_usSentenceSeen) {         // first look at this section: its form = the installed file's (we only
        g_usSentenceSeen = bytes;            // write right before an open and the section is new after a reload)
        g_usSentenceFile = form;
        Log(1, "[Golden] port: dlc_dungeon 23339 sentence words (m2, +0x544 .. +0x5bc) in the loaded section 0x%08lx: %s",
            bytes, form == 1 ? "Xbox values (PFX file)" : (form == 0 ? "converter's values (old file, before PFX)" : "mixed"));
    }
    if (form < 0) {
        Log(0, "[Golden] unlock screen sentence: section 0x%08lx has neither form whole - nothing written", bytes);
        return;
    }
    if ((show && form == 1) || (!show && form == 0)) return;
    for (const UsWordFix &f : kUsSentenceFix) {
        const DWORD v = show ? f.xbox : f.pc;
        WriteBytes(bytes + f.off, reinterpret_cast<const BYTE *>(&v), 4);
    }
    Log(1, "[Golden] unlock screen sentence %s (memory only, section 0x%08lx, 10 words -> %s values; the file stays as "
           "installed)", show ? "shown" : "hidden", bytes, show ? "Xbox" : "converter's");
}
void ValGoldenSentence(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_usSentence)); }
bool RunGoldenSentence(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_usSentence != 0);
    InterlockedExchange(&g_usSentence, on ? 1 : 0);
    IniKeepInt("Golden", "ScreenSentence", on ? 1 : 0);
    Out(o, n, "golden.sentence %d (1 = screen 23339 shows the developer sentence, 0 = hides it; applied at the next "
        "golden.screen / unlock; [Golden] ScreenSentence written)", on ? 1 : 0);
    return true;
}
bool UsOpenTry(const char *why, char *err, size_t n) {
    if (!UsOk()) { Out(err, n, "byte checks failed (see the lines above)"); return false; }
    const DWORD byHand = S5ScriptObject(kUsScript);
    if (!byHand) { Out(err, n, "script %lu not resident (dlc_dungeon not loaded)", kUsScript); return false; }
    DWORD res = 0, bytes = 0, screen = 0, sid = 0;
    __try {
        res = reinterpret_cast<UsFindFn>(kUsFindRes)(kUsScript);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        Out(err, n, "exception in FindResource 0x551560");
        return false;
    }
    if (res != byHand || !ReadDword(res + 8, &bytes) || !bytes) {
        Out(err, n, "FindResource 0x551560 gave 0x%08lx, by hand 0x%08lx", res, byHand);
        return false;
    }
    UsSentenceApply(bytes);                  // before the members are built
    const DWORD obj = UsCreate(res, bytes, err, n);
    if (!obj) return false;
    g_us.obj = obj;
    if (!ReadDword(obj + 0x20, &screen) || !screen) { Out(err, n, "no ScriptUIScreen at object +0x20"); return false; }
    g_us.screen = screen;
    if (!UsCallOpen(obj, &sid, err, n)) return false;
    const bool title = g_usTitle && UsShowTitle(obj);
    BYTE pauses = 0;
    ReadByte(screen + 0x234, &pauses);
    g_us.since = GetTickCount();
    g_us.seen = UiStackHas(screen);
    Log(1, "[Golden] unlock screen 23339 (%s): object 0x%08lx (NsUIScreen), screen 0x%08lx, vt 2 of script %lu called "
           "(f1: push f90, show f6, fade-in m5); on the UI stack: %s, pauses the game (+0x234): %u; heading (text 5174) %s; "
           "world: %s", why, obj, screen, sid, g_us.seen ? "yes" : "not yet", pauses,
        title ? "shown (uitext f3 on m1)" : (g_usTitle ? "NOT shown (m1 / m4 check)" : "hidden as the original f0 does"),
        g_hnOn && g_hnUsWant ? "runs ([Hints] UnlockScreen + NoFreeze)" : "stops until accept (original)");
    return true;
}
void UsOpen(const char *why) {
    char err[160] = "";
    if (UsOpenTry(why, err, sizeof(err))) return;
    Log(0, "[Golden] unlock screen 23339 (%s): not opened - %s; the toast instead", why, err);
    UsRelease("open failed");
    GoldenToast();
}
void UsAnnounce(const char *why, bool force) {
    if (!g_usScreen && !force) { GoldenToast(); return; }
    strncpy_s(g_us.why, sizeof(g_us.why), why, _TRUNCATE);
    InterlockedExchange(&g_usWant, 1);
    Log(1, "[Golden] unlock message: screen 23339 requested (%s) - opened on the game thread once a level runs "
           "(main state 1, no pause)", why);
}
void UsTick() {
    const DWORD now = GetTickCount();
    if (g_us.slot) {
        const bool on = UiStackHas(g_us.screen);
        if (on && !g_us.seen) {
            g_us.seen = true;
            Log(1, "[Golden] unlock screen 23339 is on the UI stack (screen 0x%08lx)", g_us.screen);
        }
        if (on && g_us.seen) UsAutoHide(now);
        if (!on && g_us.seen) UsRelease("left the UI stack (accept: f3 -> f2 = uiscreen f92, hide)");
        else if (!on && now - g_us.since > 3000) {
            Log(0, "[Golden] unlock screen 23339 did not reach the UI stack within 3 s - the toast instead");
            UsRelease("never on the UI stack");
            GoldenToast();
        }
        return;
    }
    if (!g_usWant) return;
    DWORD state = 0, flags = 0;
    BYTE pause = 0;
    const bool ready = InLevel() && ReadDword(kMainState, &state) && state == 1 && ReadDword(kStreamFlags, &flags) &&
                       !(flags & 0x1000) && ReadByte(kPauseStateByte, &pause) && pause != 6;
    if (!g_us.wantSince) g_us.wantSince = now ? now : 1;
    if (!ready) {
        if (now - g_us.wantSince < 10000) return;
        InterlockedExchange(&g_usWant, 0);
        g_us.wantSince = 0;
        Log(0, "[Golden] unlock screen 23339: 10 s without a running level (main state %lu, pause byte %u) - the toast "
               "instead", state, pause);
        GoldenToast();
        return;
    }
    InterlockedExchange(&g_usWant, 0);
    g_us.wantSince = 0;
    UsOpen(g_us.why);
}
void ValGoldenScreen(char *o, size_t n) {
    Out(o, n, "%s%s", g_us.slot ? "open" : "closed", g_usWant ? ", requested" : "");
}
bool RunGoldenScreen(const char *, char *o, size_t n) {
    if (g_us.slot) { Out(o, n, "golden.screen: screen 23339 is open (object 0x%08lx)", g_us.obj); return true; }
    UsAnnounce("golden.screen (test)", true);
    Out(o, n, "golden.screen: screen 23339 requested (game thread; needs dlc_dungeon loaded; see TruMenu.log [Golden])");
    return true;
}
void ValGoldenScreenOn(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_usScreen)); }
bool RunGoldenScreenOn(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_usScreen != 0);
    InterlockedExchange(&g_usScreen, on ? 1 : 0);
    Out(o, n, "golden.unlockscreen %d (1 = the unlock opens screen 23339, 0 = the toast; [Golden] Screen keeps it)", on ? 1 : 0);
    return true;
}
void ValGoldenTitle(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_usTitle)); }
bool RunGoldenTitle(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_usTitle != 0);
    InterlockedExchange(&g_usTitle, on ? 1 : 0);
    Out(o, n, "golden.title %d (1 = screen 23339 shows its heading, text 5174; 0 = hidden as the original f0 does)",
        on ? 1 : 0);
    return true;
}
// 0.23.0 (GI1): screen 23339 open, on the stack, [Hints] UnlockScreen in force (module UiScreens) - vt 3 after AutoHideMs
void UsAutoHide(DWORD now) {
    const LONG ms = g_haMs;
    if (g_us.hid || !g_hnOn || !g_hnUsWant || ms <= 0 || now - g_us.since < static_cast<DWORD>(ms)) return;
    g_us.hid = true;
    char err[160] = "";
    DWORD sid = 0;
    if (!UsCallVt(g_us.obj, 3, &sid, err, sizeof(err))) {
        Log(0, "[Hints] UnlockScreen: screen 23339 not hidden after %ld ms - %s (accept still closes it)", ms, err);
        return;
    }
    Log(1, "[Hints] UnlockScreen: screen 23339 (object 0x%08lx) hidden after %ld ms - vt 3 of script %lu called (f2: "
           "uiscreen f92, colour, f7 hide = what accept f3 calls)", g_us.obj, ms, sid);
}

// ---- [Golden] PdaEntry (GS5 B3): g_pda 3360 f8 adds the golden shotgun as entry 6 ----
const DWORD kWp6Script = 3360, kWp6At = 0x1df4, kWp6Op65 = 0x1de0, kWp6Op68 = 0x1df0;
const S5Word kWp6Fifth[] = {{0x1dd4, 0x0f0000f8}, {0x1dd8, 0x0f000020}, {0x1ddc, 0x65000000},
                            {0x1de4, 0x0000006e}, {0x1de8, 0x03000005}, {0x1dec, 0x68000000}};
const DWORD kWp6Marks[7] = {0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75};
volatile LONG g_wp6Want = 1, g_wp6On = 0;
DWORD g_wp6Data = 0, g_wp6Tick = 0;
int g_wp6Refused = 0;
bool Wp6Words(DWORD data, DWORD *ours) {
    for (const S5Word &w : kWp6Fifth) {
        if (!WordIs(data + w.off, w.value)) return false;
    }
    DWORD op65 = 0, op68 = 0;
    if (!ReadDword(data + kWp6Op65, &op65) || !op65 || !ReadDword(data + kWp6Op68, &op68) || !op68) return false;
    const DWORD sixth[7] = {0x0f000100, 0x0f000020, 0x65000000, op65, 0x03000006, 0x68000000, op68};
    memcpy(ours, sixth, sizeof(sixth));
    return true;
}
int Wp6State(DWORD data, const DWORD *ours) {
    for (DWORD i = 7; i < 18; ++i) {
        if (!WordIs(data + kWp6At + 4 * i, 0x6f + i)) return -1;
    }
    bool orig = true, mine = true;
    for (DWORD i = 0; i < 7; ++i) {
        DWORD v = 0;
        if (!ReadDword(data + kWp6At + 4 * i, &v)) return -1;
        orig = orig && v == kWp6Marks[i];
        mine = mine && v == ours[i];
    }
    return mine ? 1 : (orig ? 0 : -1);
}
void Wp6Refuse(const char *why) {
    if (g_wp6Refused++) return;
    Log(0, "[Golden] PDA weapon page (g_pda 3360 f8): %s - nothing written", why);
}
void Wp6Tick() {
    const DWORD now = GetTickCount();
    if (g_wp6Tick && now - g_wp6Tick < 1000) return;
    g_wp6Tick = now ? now : 1;
    char why[64];
    if (!S5PdaSafe(why, sizeof(why))) return;
    const DWORD obj = S5ScriptObject(kWp6Script);
    DWORD data = 0, ours[7];
    if (!obj || !ReadDword(obj + 8, &data) || !data) { g_wp6Data = 0; return; }
    if (data != g_wp6Data) g_wp6Refused = 0;
    if (!Wp6Words(data, ours)) { Wp6Refuse("the fifth call is not the expected one"); return; }
    const int st = Wp6State(data, ours);
    if (st < 0) { Wp6Refuse("the words behind the fifth call are neither the markers 111 .. 128 nor ours"); return; }
    if (data != g_wp6Data) {
        g_wp6Data = data;
        Log(1, "[Golden] PDA weapon page: script %lu section 0x%08lx, f8 holds %s", kWp6Script, data,
            st ? "our sixth entry" : "five entries (original)");
    }
    InterlockedExchange(&g_wp6On, st);
    const bool want = g_wp6Want && GoldenUnlockedNow() && !(CosDoppelFlag() && !g_dpad);
    if ((st == 1) == want) return;
    if (!WriteBytes(data + kWp6At, want ? ours : kWp6Marks, sizeof(kWp6Marks))) { Wp6Refuse("write failed"); return; }
    InterlockedExchange(&g_wp6On, want ? 1 : 0);
    Log(1, "[Golden] PDA weapon page (g_pda 3360 f8 +0x%lx): %s", kWp6At,
        want ? "sixth entry written (label +256 = text 5240, index 6, operands of the fifth call)" :
               "back to five entries (line markers 111 .. 117)");
}
void ValGoldenPda(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_wp6On)); }
bool RunGoldenPda(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_wp6Want != 0);
    InterlockedExchange(&g_wp6Want, on ? 1 : 0);
    Out(o, n, "golden.pda %d (1 = the PDA weapon page lists the golden shotgun as entry 6 once it is unlocked; written "
        "while the PDA is closed; [Golden] PdaEntry keeps it)", on ? 1 : 0);
    return true;
}

// ---- GS8 / GS8-A: the loading screen's weapon menu (generalbank 8:6), entry 6 ----
// When the game builds 8:6 (workspace docs\Befund-GS8-0612.md 2): the loading-screen manager [0xa13f4c] (made once by
// 0x4ccce0: vtable 0x847ce8, +8 = class id GlobalInfo+0xdc = 6) creates an instance only while its handle +4 is 0
// (open 0x4c52c0 from the level load 0x5de5bf / 0x5d3fc3 and stdscreenmgr f0); 8:6 f4 calls stdscreenmgr f1 = close
// 0x4bdd20 = destroy 0x4c7c40 at the end of its fade-out. So every loading screen after a closed one is a new
// instance, and its member construction builds the uimenu +476 list (0x4ca180) from the init words of the resident
// section 8:6: count +0xed2c, packed list +0xed30 ({u32 n, u32 ptr, u16 name, pad}, 12 bytes; names 353 .. 357).
// GS8-A (owner 18:30 / evening: "6. Eintrag"): TruMenu points +0xed30 to its own list 353, 354, 355, 356, 357, 16896
// (16896 = the golden item m55 +504) and sets the count 6. 8:6 f5 chooses by member (uimenuitem f14 on +504 at +0x9100,
// then uigamedata f29('wp_dlc_gold_shotgun') -> 0x5d9f70 -> [0xe7f204] = object id 884), not by the list index, so the
// position in the list only decides the order of the cursor (unproven; the item widget keeps its own placement, ENGINE "PDA
// menus": 0x5ac370 computes no position). PFX (installed 21:31, generalbank B 6cc659fe): the label binding +0xeda4 = 1
// and its path +0x10cfc = [16897, 363] are in the DATA now (gs8_drm_words.py on the PFX copy: exactly these two words
// differ from GS4) - TruMenu no longer writes them; on an old generalbank (16417 / 0) it writes both as the port
// fallback and puts them back when switched off. Rows +0xed20: PC 5, TU 6 ([Golden] LoadMenuRows, default 6 as the TU;
// whether 5 rows scroll is open). The label text +0xc7e0 is 5172 since GS4 (1287 -> 5172 only as a fallback).
// Not every loading screen is new: one that stays open (ENGINE "Loading screen close", case (c)) keeps its list - the
// words take effect with the next new instance (logged).
const ChCheck kLmChecks[] = {
    {0x004ccd03, "c706e87c8400 8b0d50eee700 8b91dc000000 895608 89354c3fa100"},   // manager: vtable, +8 = GI+0xdc
    {0x004c52c0, "a17c40a100 c6800c16010001 8b0d4c3fa100 83790400 7507 8b11 8b4204 ffe0"},   // open: create if +4 == 0
    {0x004bdd20, "8b0d4c3fa100 8b01 8b5008 ffd2"},                                   // close: vf+8
    {0x004c7c40, "56 8bf1 8b4e04 85c9 7458 8b01 8b5014 ffd2"},                       // destroy: stop
    {0x004c7c94, "c7460400000000"},                                                  // ... handle +4 = 0
    {0x004c7c06, "e835220b00 83c604 50 8bce e8cab3fdff"},                            // create: 0x579e40, handle
    {0x0079e9a0, "8b4c2404 e977f3d1ff"},                                             // stdscreenmgr f1 = close
    {0x004ca22c, "8b06 33ff 39b864020000 765c"},                                     // menu list: count impl+0x264
    {0x004ca240, "85ff 8b8068020000 7e16 8bcf 8d642400 8b10 8d54120b 83e2fc 03c2 83e901 75f0 8b08 8b5004"},   // stride
};
const DWORD kLsManager = 0x00a13f4c, kLsManagerVt = 0x00847ce8, kLsChoice = 0x00e7f204, kLmScript = 6;
const DWORD kLmRows = 0xed20, kLmCount = 0xed2c, kLmList = 0xed30, kLmOrigList = 0x10c90, kLmBind = 0xeda4,
            kLmPath = 0x10cfc, kLmLabel = 0xc7e0;
const DWORD kLmPathTu = 0x016b4021, kLmPathPc = 0x016b4201, kLmTextGolden = 5172, kLmTextRewards = 1287;
const DWORD kGoldenObjectId = 884;
const WORD kLmNames[6] = {353, 354, 355, 356, 357, 16896};
DWORD g_lmList[18] = {};                     // 6 x {n = 1, ptr -> name, name}; built once
volatile LONG g_lmWant = 1, g_lmOn = 0, g_lmRowsWant = 6;
int g_lmOk = -1, g_lmRefused = 0;
DWORD g_lmTick = 0, g_lmData = 0, g_lmLabelOrig = 0;
bool g_lmFallback = false;                   // the path / binding were written by us (old generalbank)
DWORD g_lsHandle = 0, g_lsBuilds = 0;        // the watch below
bool LmCheck() {
    if (g_lmOk >= 0) return g_lmOk == 1;
    DWORD at = 0;
    g_lmOk = ChecksOk(kLmChecks, _countof(kLmChecks), &at) ? 1 : 0;
    if (g_lmOk) Log(1, "[Golden] loading screen: %d byte checks ok (manager 0x%08lx, menu list 0x4ca180)",
                    static_cast<int>(_countof(kLmChecks)), kLsManager);
    else Log(0, "[Golden] loading screen: code differs at 0x%08lx - golden.loadmenu off", at);
    return g_lmOk == 1;
}
void LmBuildList() {
    if (g_lmList[0]) return;
    for (int i = 0; i < 6; ++i) {
        g_lmList[3 * i] = 1;
        g_lmList[3 * i + 1] = reinterpret_cast<DWORD>(&g_lmList[3 * i + 2]);
        g_lmList[3 * i + 2] = kLmNames[i];
    }
}
// the original 5-entry list of the section (names 353 .. 357, each pointer resolved to its own name word)
bool LmOrigListOk(DWORD data) {
    const DWORD list = data + kLmOrigList;
    for (DWORD i = 0; i < 5; ++i) {
        const DWORD e = list + 12 * i;
        if (!WordIs(e, 1) || !WordIs(e + 4, e + 8) || !WordIs(e + 8, 353 + i)) return false;
    }
    return WordIs(list + 60, 0);
}
// fixed context words of the menu init and the golden item's binding (pointers resolved in memory)
bool LmContextOk(DWORD data) {
    return WordIs(data + 0xed1c, 1) && WordIs(data + 0xed24, 1) && WordIs(data + 0xed28, 0) &&
           WordIs(data + 0xeda0, data + kLmBind) && WordIs(data + 0xeda8, data + 0x10cf0) &&
           WordIs(data + 0x10cf0, 0xffffffff) && WordIs(data + 0x10cf4, 2) && WordIs(data + 0x10cf8, data + kLmPath) &&
           LmOrigListOk(data);
}
struct LmWords { DWORD rows, count, list, bind, path; };
bool LmRead(DWORD data, LmWords *w) {
    return ReadDword(data + kLmRows, &w->rows) && ReadDword(data + kLmCount, &w->count) &&
           ReadDword(data + kLmList, &w->list) && ReadDword(data + kLmBind, &w->bind) && ReadDword(data + kLmPath, &w->path);
}
bool LmBindPc(const LmWords &w) { return w.path == kLmPathPc && w.bind == 1; }
bool LmBindOld(const LmWords &w) { return w.path == kLmPathTu && w.bind == 0; }
// 0 = the original menu (PFX or old binding), 1 = ours, -1 = other words (refused)
int LmState(DWORD data, LmWords *w) {
    if (!LmContextOk(data) || !LmRead(data, w)) return -1;
    const bool orig = w->rows == 5 && w->count == 5 && w->list == data + kLmOrigList && (LmBindPc(*w) || LmBindOld(*w));
    const bool ours = w->rows == static_cast<DWORD>(g_lmRowsWant) && w->count == 6 &&
                      w->list == reinterpret_cast<DWORD>(&g_lmList[0]) && LmBindPc(*w);
    return ours ? 1 : (orig ? 0 : -1);
}
void LmRefuse(const char *why) {
    if (g_lmRefused++) return;
    Log(0, "[Golden] loading-screen menu (generalbank 8:6): %s - nothing written", why);
}
// order: on = list first, then the count (a count of 6 never meets the 5-entry list); off = count first
bool LmWrite(DWORD data, bool on, const LmWords &w) {
    const DWORD rows = on ? static_cast<DWORD>(g_lmRowsWant) : 5, count = on ? 6 : 5;
    const DWORD list = on ? reinterpret_cast<DWORD>(&g_lmList[0]) : data + kLmOrigList;
    if (on) {
        if (LmBindOld(w)) {                  // port fallback: an old generalbank without PFX
            const DWORD path = kLmPathPc, bind = 1;
            if (!WriteBytes(data + kLmPath, &path, 4) || !WriteBytes(data + kLmBind, &bind, 4)) return false;
            g_lmFallback = true;
        }
        return WriteBytes(data + kLmList, &list, 4) && WriteBytes(data + kLmCount, &count, 4) &&
               WriteBytes(data + kLmRows, &rows, 4);
    }
    if (!WriteBytes(data + kLmCount, &count, 4) || !WriteBytes(data + kLmList, &list, 4) ||
        !WriteBytes(data + kLmRows, &rows, 4))
        return false;
    if (!g_lmFallback) return true;          // never back to 16417 when the file has 16897 (PF1 8)
    const DWORD path = kLmPathTu, bind = 0;
    g_lmFallback = false;
    return WriteBytes(data + kLmBind, &bind, 4) && WriteBytes(data + kLmPath, &path, 4);
}
// the golden label's text: GS4 data has 5172; a generalbank without it (1287 = "Rewards" on PC) gets 5172 with us
void LmLabel(DWORD data, bool on) {
    DWORD now = 0;
    if (!ReadDword(data + kLmLabel, &now)) return;
    if (on && now == kLmTextRewards) {
        g_lmLabelOrig = now;
        const DWORD t = kLmTextGolden;
        if (WriteBytes(data + kLmLabel, &t, 4)) Log(1, "[Golden] port fallback: 8:6 +0x%lx label text 1287 -> 5172", kLmLabel);
        return;
    }
    if (!on && g_lmLabelOrig && now == kLmTextGolden) {
        WriteBytes(data + kLmLabel, &g_lmLabelOrig, 4);
        g_lmLabelOrig = 0;
    }
}
// game thread (GoldenTick), once a second; also outside a level (the menu of a loading screen from the main menu)
void LmTick() {
    const DWORD now = GetTickCount();
    if (g_lmTick && now - g_lmTick < 1000) return;
    g_lmTick = now ? now : 1;
    if (!LmCheck()) return;
    const DWORD obj = S5ScriptObject(kLmScript);
    DWORD data = 0;
    if (!obj || !ReadDword(obj + 8, &data) || !data) { g_lmData = 0; return; }
    if (data != g_lmData) g_lmRefused = 0;
    LmWords w = {};
    const int st = LmState(data, &w);
    if (st < 0) { LmRefuse("the menu init words are neither the original nor ours"); return; }
    if (data != g_lmData) {
        g_lmData = data;
        Log(1, "[Golden] loading-screen menu: script 8:%lu section 0x%08lx, %s; golden label binding %s", kLmScript, data,
            st ? "6 entries (ours)" : "5 entries (original)",
            LmBindPc(w) ? "[16897, 363] / 1 (PFX data or ours)" : "[16417, 363] / 0 (old generalbank: port fallback)");
    }
    InterlockedExchange(&g_lmOn, st);
    const bool want = g_lmWant && GoldenUnlockedNow();
    if ((st == 1) == want) return;
    LmBuildList();
    if (!LmWrite(data, want, w)) { LmRefuse("write failed"); return; }
    LmLabel(data, want);
    InterlockedExchange(&g_lmOn, want ? 1 : 0);
    Log(1, "[Golden] loading-screen menu (8:6 +0xed2c / +0xed30 / +0xed20%s): %s - %s", g_lmFallback ? " / +0xeda4 / "
        "+0x10cfc port fallback" : "", want ? "6 entries, golden shotgun 6th (item 16896)" : "back to 5 entries",
        g_lsHandle ? "a loading screen is open now and keeps its list; the next new one shows it" :
                     "the next loading screen shows it");
}
void ValGoldenLoadMenu(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_lmOn)); }
bool RunGoldenLoadMenu(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_lmWant != 0);
    InterlockedExchange(&g_lmWant, on ? 1 : 0);
    IniKeepInt("Golden", "LoadMenu", on ? 1 : 0);
    Out(o, n, "golden.loadmenu %d (1 = once unlocked the loading screen's weapon menu lists the golden shotgun as entry 6; "
        "written within a second, used by the next loading screen; [Golden] LoadMenu written)", on ? 1 : 0);
    return true;
}
// the loading-screen instance live (read only, every frame): every change of [[0xa13f4c]+4] with the build count and
// [0xe7f204] (the chosen start weapon, 884 = wp_dlc_gold_shotgun); a choice at a loading screen ends "pending"
int g_lsState = -1;                          // -1 not checked, 0 manager not as expected, 1 watching
DWORD g_lsChoiceAtNew = 0;                   // [0xe7f204] when the instance was built
// a loading screen ends: [0xe7f204] changed during its life = the player chose (f5 -> uigamedata f29 -> 0x5d9f70); the
// choice wins over the give-back, and the remembered snapshot id is history (a new level's start checkpoint follows).
// An unchanged value (same weapon again, or a loading screen without a choice - a reload, a save load) keeps both.
void LsNoteChoice(DWORD choice) {
    if (choice == g_lsChoiceAtNew) {
        Log(1, "[Golden] loading screen ended, [0xe7f204] unchanged (%lu) - give-back / snapshot id kept", choice);
        return;
    }
    char why[140];
    Out(why, sizeof(why), "the player chose object %lu at the loading screen (was %lu)%s - the choice wins", choice,
        g_lsChoiceAtNew, choice == kGoldenObjectId ? " = the golden shotgun, the level start gives it" : "");
    RgDisarm(why);
    if (!g_rgSnapId) return;
    InterlockedExchange(&g_rgSnapId, 0);
    IniKeepInt("Golden", "SnapId", 0);
    Log(1, "[Golden] snapshot id forgotten (a new choice; the next checkpoint holding the weapon sets it again)");
}
bool LsManager(DWORD *manager) {
    DWORD vt = 0, cls = 0;
    return ReadDword(kLsManager, manager) && *manager && ReadDword(*manager, &vt) && vt == kLsManagerVt &&
           ReadDword(*manager + 8, &cls) && cls == kLmScript;
}
void LsWatchTick() {
    DWORD manager = 0, handle = 0, choice = 0;
    if (g_lmOk == 0) return;
    if (!LsManager(&manager)) {
        if (g_lsState == 1) Log(1, "[Golden] loading-screen watch: manager [0x%08lx] gone / not the 8:6 manager", kLsManager);
        g_lsState = 0;
        return;
    }
    if (g_lsState != 1) Log(1, "[Golden] loading-screen watch: manager 0x%08lx (vtable 0x%08lx, class 8:%lu)", manager,
                            kLsManagerVt, kLmScript);
    g_lsState = 1;
    if (!ReadDword(manager + 4, &handle) || handle == g_lsHandle) return;
    ReadDword(kLsChoice, &choice);
    if (handle) ++g_lsBuilds;
    Log(1, "[Golden] loading screen 8:6: instance handle 0x%08lx -> 0x%08lx (%s, build #%lu of this run); menu words %s; "
           "[0xe7f204] = %lu%s", g_lsHandle, handle, handle ? (g_lsHandle ? "replaced" : "NEW instance - its menu list "
           "is built now") : "destroyed", g_lsBuilds, g_lmOn == 1 ? "ours (6)" : "original (5)", choice,
        choice == kGoldenObjectId ? " (wp_dlc_gold_shotgun)" : "");
    if (handle && !g_lsHandle) g_lsChoiceAtNew = choice;
    if (!handle && g_lsHandle) LsNoteChoice(choice);
    g_lsHandle = handle;
}
void ValGoldenLsState(char *o, size_t n) {
    DWORD manager = 0, choice = 0;
    ReadDword(kLsChoice, &choice);
    Out(o, n, "manager %s, handle 0x%08lx, builds %lu, menu %s, [0xe7f204] = %lu", LsManager(&manager) ? "ok" : "-",
        g_lsHandle, g_lsBuilds, g_lmOn == 1 ? "ours (6)" : "original (5)", choice);
}

// ---- GS8 (B5) / GS8-A: PDA inventory list, g_pda 3384 ('view inventory' -> Weapons -> A) ----
// f8 (+0x8b4) adds rows 1 .. 7 (the 7th only when larabase f39 says so, its jump +0x0acc lands on +0x0afc); behind the
// 7th call 18 empty line markers 117 .. 134 (+0x0afc .. +0x0b40). The 8th call (label +296 = text 5240, index 8; f9's
// case 8 shows +296 / +304 = text 1244, the shotgun's description) is 7 words, operands copied from the 7th call.
// GS8-A (PD1): the page is reached only through 3368 f6 (inventory -> A), and the installed 3368 compares A with Local
// +12 = 13 (word +0xec4; Xbox 14) - nothing opens. The entry is written anyway (harmless), the row is greyed with the
// reason while 3368 is resident with 13; the fix is module Pda (pda.invfix) or the rebuilt g_pda (gpda_port, PD1 B1).
const DWORD kWp8Script = 3384, kWp8At = 0x0afc, kWp8Op65 = 0x0ae4, kWp8Op68 = 0x0af4;
const S5Word kWp8Seventh[] = {{0x0acc, 0x6400000b}, {0x0ad8, 0x0f000118}, {0x0adc, 0x0f000020}, {0x0ae0, 0x65000000},
                              {0x0ae8, 0x00000073}, {0x0aec, 0x03000007}, {0x0af0, 0x68000000}, {0x0af8, 0x00000074},
                              {0x1018, 0x03000008}, {0x1044, 0x0f000128}, {0x1058, 0x0f000130}};
const DWORD kWp8Marks[7] = {0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b};
const DWORD kPdInvScript = 3368, kPdInvAction = 0xec4;   // PD1: 13 installed, 14 Xbox / fixed
volatile LONG g_wp8Want = 1, g_wp8On = 0, g_pdInvA = -1;   // g_pdInvA: the A action of 3368 (-1 = not resident)
DWORD g_wp8Data = 0, g_wp8Tick = 0;
int g_wp8Refused = 0;
bool Wp8Words(DWORD data, DWORD *ours) {
    for (const S5Word &w : kWp8Seventh) {
        if (!WordIs(data + w.off, w.value)) return false;
    }
    DWORD op65 = 0, op68 = 0;
    if (!ReadDword(data + kWp8Op65, &op65) || !op65 || !ReadDword(data + kWp8Op68, &op68) || !op68) return false;
    const DWORD eighth[7] = {0x0f000128, 0x0f000020, 0x65000000, op65, 0x03000008, 0x68000000, op68};
    memcpy(ours, eighth, sizeof(eighth));
    return true;
}
int Wp8State(DWORD data, const DWORD *ours) {
    for (DWORD i = 7; i < 18; ++i) {
        if (!WordIs(data + kWp8At + 4 * i, 0x75 + i)) return -1;
    }
    bool orig = true, mine = true;
    for (DWORD i = 0; i < 7; ++i) {
        DWORD v = 0;
        if (!ReadDword(data + kWp8At + 4 * i, &v)) return -1;
        orig = orig && v == kWp8Marks[i];
        mine = mine && v == ours[i];
    }
    return mine ? 1 : (orig ? 0 : -1);
}
void Wp8Refuse(const char *why) {
    if (g_wp8Refused++) return;
    Log(0, "[Golden] PDA inventory list (g_pda 3384 f8): %s - nothing written", why);
}
// PD1: the A action word of 3368 (read only)
void PdInvRead() {
    const DWORD obj = S5ScriptObject(kPdInvScript);
    DWORD data = 0, a = 0;
    const LONG was = g_pdInvA;
    const LONG now = obj && ReadDword(obj + 8, &data) && data && ReadDword(data + kPdInvAction, &a) ? static_cast<LONG>(a) : -1;
    InterlockedExchange(&g_pdInvA, now);
    if (now != was && now >= 0) Log(1, "[Golden] PDA inventory: 3368 +0x%lx (A action) = %ld - the list page 3384 is %s",
                                    kPdInvAction, now, now == 14 ? "reachable" : "NOT reachable (PD1: module Pda / g_pda rebuild)");
}
void Wp8Tick() {
    const DWORD now = GetTickCount();
    if (g_wp8Tick && now - g_wp8Tick < 1000) return;
    g_wp8Tick = now ? now : 1;
    char why[64];
    if (!S5PdaSafe(why, sizeof(why))) return;
    PdInvRead();
    const DWORD obj = S5ScriptObject(kWp8Script);
    DWORD data = 0, ours[7];
    if (!obj || !ReadDword(obj + 8, &data) || !data) { g_wp8Data = 0; return; }
    if (data != g_wp8Data) g_wp8Refused = 0;
    if (!Wp8Words(data, ours)) { Wp8Refuse("the 7th call / focus case 8 is not the expected one"); return; }
    const int st = Wp8State(data, ours);
    if (st < 0) { Wp8Refuse("the words behind the 7th call are neither the markers 117 .. 134 nor ours"); return; }
    if (data != g_wp8Data) {
        g_wp8Data = data;
        Log(1, "[Golden] PDA inventory list: script %lu section 0x%08lx, f8 holds %s", kWp8Script, data,
            st ? "our 8th entry" : "seven entries (original)");
    }
    InterlockedExchange(&g_wp8On, st);
    const bool want = g_wp8Want && GoldenUnlockedNow() && !(CosDoppelFlag() && !g_dpad);
    if ((st == 1) == want) return;
    if (!WriteBytes(data + kWp8At, want ? ours : kWp8Marks, sizeof(kWp8Marks))) { Wp8Refuse("write failed"); return; }
    InterlockedExchange(&g_wp8On, want ? 1 : 0);
    Log(1, "[Golden] PDA inventory list (g_pda 3384 f8 +0x%lx): %s", kWp8At,
        want ? "8th entry written (label +296 = text 5240, index 8, operands of the 7th call)" :
               "back to seven entries (line markers 117 .. 123)");
}
void ValGoldenPda2(char *o, size_t n) {
    Out(o, n, "%ld%s", static_cast<LONG>(g_wp8On), g_pdInvA >= 0 && g_pdInvA != 14 ?
        (g_qbLang == 0 ? " (nicht erreichbar: PD1)" : " (not reachable: PD1)") : "");
}
bool RunGoldenPda2(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_wp8Want != 0);
    InterlockedExchange(&g_wp8Want, on ? 1 : 0);
    IniKeepInt("Golden", "PdaPage2", on ? 1 : 0);
    Out(o, n, "golden.pda2 %d (1 = 'view inventory' -> weapons lists the golden shotgun as entry 8 once it is unlocked; "
        "written while the PDA is closed; [Golden] PdaPage2 written)", on ? 1 : 0);
    return true;
}

// ---- GS8 (B4) / GS8-A: PDA weapon page ammo of the golden shotgun ----
// 3360 f13 asks larabase f11 (reserve P+0x51c + 2*type) / f12 (MaxAmmo 0x6eeae0) per entry with ammo type = entry - 1
// (uzi 0, shotgun 1, assault rifle 2, tranq 3, speargun 4 - the HUD kinds), and entry 6 with 5 (+0x1474 / +0x14cc): the
// author continued the row; the golden shotgun uses type 1 (tuning T+0xa, GS2). Type 5 is the only one without a
// difficulty split in MaxAmmo (one value [settings+0x886], 0x6eec56) - live entry 6 shows 10000 (unproven: the endless
// pistol reserve). The Xbox data has 5 as well (DLC 1 g_pda 3220): an ORIGINAL error, not a port error - not for PR-G.
// [Golden] PdaAmmo=1 writes both words 03000005 -> 03000001 in memory (PDA closed, context words checked).
const S5Word kPaContext[] = {{0x1470, 0x09000080}, {0x1478, 0x0900007c}, {0x14c8, 0x09000088}, {0x14d0, 0x09000084}};
const DWORD kPaAt[2] = {0x1474, 0x14cc}, kPaGame = 0x03000005, kPaOurs = 0x03000001;
volatile LONG g_paWant = 1, g_paOn = 0;
DWORD g_paTick = 0, g_paData = 0;
int g_paRefused = 0;
int PaState(DWORD data) {
    for (const S5Word &w : kPaContext) {
        if (!WordIs(data + w.off, w.value)) return -1;
    }
    DWORD a = 0, b = 0;
    if (!ReadDword(data + kPaAt[0], &a) || !ReadDword(data + kPaAt[1], &b) || a != b) return -1;
    return a == kPaOurs ? 1 : (a == kPaGame ? 0 : -1);
}
void PaTick() {
    const DWORD now = GetTickCount();
    if (g_paTick && now - g_paTick < 1000) return;
    g_paTick = now ? now : 1;
    char why[64];
    if (!S5PdaSafe(why, sizeof(why))) return;
    const DWORD obj = S5ScriptObject(kWp6Script);
    DWORD data = 0;
    if (!obj || !ReadDword(obj + 8, &data) || !data) { g_paData = 0; return; }
    if (data != g_paData) { g_paData = data; g_paRefused = 0; }
    const int st = PaState(data);
    if (st < 0) {
        if (!g_paRefused++) Log(0, "[Golden] PDA ammo (g_pda 3360 f13 +0x1474 / +0x14cc): words not as expected - nothing "
                                   "written");
        return;
    }
    InterlockedExchange(&g_paOn, st);
    const bool want = g_paWant != 0;
    if ((st == 1) == want) return;
    const DWORD w = want ? kPaOurs : kPaGame;
    if (!WriteBytes(data + kPaAt[0], &w, 4) || !WriteBytes(data + kPaAt[1], &w, 4)) return;
    InterlockedExchange(&g_paOn, want ? 1 : 0);
    Log(1, "[Golden] PDA ammo of the golden shotgun: ammo type %d (g_pda 3360 f13 +0x1474 / +0x14cc)", want ? 1 : 5);
}
void ValGoldenPdaAmmo(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_paOn)); }
bool RunGoldenPdaAmmo(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_paWant != 0);
    InterlockedExchange(&g_paWant, on ? 1 : 0);
    IniKeepInt("Golden", "PdaAmmo", on ? 1 : 0);
    Out(o, n, "golden.pdaammo %d (1 = the PDA shows the golden shotgun's shells, ammo type 1; 0 = type 5 as the original; "
        "[Golden] PdaAmmo written)", on ? 1 : 0);
    return true;
}

// ---- Port: the read-only port state (for PR-G and the tests) ----
void ValGoldenPortState(char *o, size_t n) {
    DWORD data = 0, label = 0;
    LmWords w = {};
    const DWORD obj = S5ScriptObject(kLmScript);
    const bool gb = obj && ReadDword(obj + 8, &data) && data && LmRead(data, &w) && ReadDword(data + kLmLabel, &label);
    const char *bind = !gb ? "-" : (LmBindPc(w) ? (g_lmFallback ? "16897 / 1 (our fallback)" : "16897 / 1 (data)") :
                                   (LmBindOld(w) ? "16417 / 0 (old)" : "other"));
    Out(o, n, "HUD kind 5 %s; 8:6 label path / binding %s, label text %lu; 23339 sentence file %s", g_wnExe ? "in the exe" :
        (g_wnOn ? "memory patch" : "off"), bind, gb ? label : 0,
        g_usSentenceFile == 1 ? "Xbox (PFX)" : (g_usSentenceFile == 0 ? "old" : "not seen yet"));
}

// ---- MOD1: the module's interface to the core ----
void GoldenReadOptions(const char *ini) {
    InterlockedExchange(&g_goldenOn, OptInt(ini, "Golden", "Enabled") != 0 ? 1 : 0);   // 0.22.97 (GS4)
    InterlockedExchange(&g_wnWant, OptInt(ini, "Golden", "HudName") != 0 ? 1 : 0);     // 0.22.97 (GS4), WnTick
    InterlockedExchange(&g_goldenUnlocked, OptInt(ini, "Golden", "Unlocked") != 0 ? 1 : 0);   // 0.22.98 (GS6, A20)
    {                                                                                          // 0.22.99 (GS7)
        const int ms = OptInt(ini, "Golden", "GiveDelayMs");
        InterlockedExchange(&g_gdDelay, ms < 0 ? 0 : (ms > 5000 ? 5000 : ms));
    }
    InterlockedExchange(&g_usScreen, OptInt(ini, "Golden", "Screen") != 0 ? 1 : 0);           // 0.22.99 (GS7, A14)
    InterlockedExchange(&g_usTitle, OptInt(ini, "Golden", "ScreenTitle") != 0 ? 1 : 0);       // 0.22.99 (GS7, A14)
    InterlockedExchange(&g_usSentence, OptInt(ini, "Golden", "ScreenSentence") != 0 ? 1 : 0); // 0.23.0 (GI1), GS8-A
    InterlockedExchange(&g_wp6Want, OptInt(ini, "Golden", "PdaEntry") != 0 ? 1 : 0);          // 0.22.99 (GS7, B3)
    InterlockedExchange(&g_lmWant, OptInt(ini, "Golden", "LoadMenu") != 0 ? 1 : 0);           // GS8-A (B6)
    {
        const int rows = OptInt(ini, "Golden", "LoadMenuRows");
        InterlockedExchange(&g_lmRowsWant, rows == 5 ? 5 : 6);
    }
    InterlockedExchange(&g_rgMode, RgClamp(OptInt(ini, "Golden", "RegiveMode")));              // GS8-A
    InterlockedExchange(&g_rgPending, OptInt(ini, "Golden", "RegivePending") != 0 ? 1 : 0);    // GS8-A
    InterlockedExchange(&g_rgSnapId, OptInt(ini, "Golden", "SnapId"));                         // GS8-A
    InterlockedExchange(&g_sauWant, OptInt(ini, "Golden", "SaveAfterUnlock") != 0 ? 1 : 0);    // GS8-A
    InterlockedExchange(&g_wp8Want, OptInt(ini, "Golden", "PdaPage2") != 0 ? 1 : 0);           // GS8-A (B5)
    InterlockedExchange(&g_paWant, OptInt(ini, "Golden", "PdaAmmo") != 0 ? 1 : 0);             // GS8-A (B4)
}
void GoldenWeaponNote(const char *name, bool given) {
    if (given) GoldenNoteGiven(name);
    else GoldenNoteTaken(name);
}
// the sub-module of an item: Port = golden.hud / golden.portstate, Unlock = every other golden.* item
bool GoldenIsPort(const char *id) { return !_stricmp(id, "golden.hud") || !_stricmp(id, "golden.portstate"); }
const char *GoldenUnlockWhy() {
    if (!g_weaponOk) return "Unlock: byte check of WM::GiveWeaponByName / main state failed (TruMenu.log '0.3 checks')";
    if (!g_slotsOk) return "Unlock: byte checks of the weapon slots failed (TruMenu.log '0.4 checks')";
    if (!g_p5Ok) return "Unlock: byte checks of the debug view P5 failed (reward bit; TruMenu.log '0.22.37')";
    return "";
}
// true + reason = the item's sub-module (or its own part) has no state now (rows greyed, commands refused)
bool GoldenItemWhy(const char *id, char *why, size_t n) {
    if (GoldenIsPort(id)) {
        if (!g_wnRefused || _stricmp(id, "golden.hud")) return false;
        Out(why, n, "Port: bytes at 0x%08lx are neither the original nor ours (TruMenu.log [Golden] HUD name)", kWnCmp);
        return true;
    }
    const char *unlock = GoldenUnlockWhy();
    if (unlock[0]) { Out(why, n, "%s", unlock); return true; }
    if (!_stricmp(id, "golden.loadmenu") && g_lmOk == 0) {
        Out(why, n, "Unlock: loading-screen byte checks failed (TruMenu.log [Golden] loading screen)");
        return true;
    }
    if (!_stricmp(id, "golden.saveafterunlock") && g_sauOk == 0) {
        Out(why, n, "Unlock: save byte checks failed (TruMenu.log [Golden] save after unlock)");
        return true;
    }
    if (!_stricmp(id, "golden.pda2") && g_pdInvA >= 0 && g_pdInvA != 14) {
        Out(why, n, "PDA inventory A does nothing (3368 +0xec4 = %ld, PD1): module Pda pda.invfix or the rebuilt g_pda first",
            static_cast<LONG>(g_pdInvA));
        return true;
    }
    return false;
}
void GoldenModuleState(char *o, size_t n) {
    const char *unlock = GoldenUnlockWhy();
    Out(o, n, "Port (HUD name kind 5) %s; Unlock (relic %d) %s, regive %ld%s, save after unlock %ld, loading menu %ld, "
        "screen 23339 checks %s, PDA entry 6 %ld / entry 8 %ld, PDA ammo %ld",
        g_wnExe ? "in the exe" : (g_wnRefused ? "refused (foreign bytes)" : (g_wnOn ? "patched" : "off")), kGoldenIndex,
        unlock[0] ? unlock : (g_goldenOn ? "on" : "off"), static_cast<LONG>(g_rgMode), g_rgPending ? " pending" : "",
        static_cast<LONG>(g_sauWant), static_cast<LONG>(g_lmOn),
        g_usChecked > 0 ? "ok" : (g_usChecked < 0 ? "FAILED (toast)" : "not run yet"), static_cast<LONG>(g_wp6On),
        static_cast<LONG>(g_wp8On), static_cast<LONG>(g_paOn));
}

}  // namespace

// ---- MOD1: the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kGoldenOpts[] = {   TRUMENU_MODULE_TABLE(Golden, OPTS)
    {"Golden", "Enabled", "1", "0.22.97 (GS4, golden.enabled): 1 = once per second in a level TruMenu reads reward bit 219 "
                               "(the DLC 1 relic, intro 9475 in\ndlc_dungeon); its pickup unlocks the golden shotgun, "
                               "gives it and saves (RegiveMode, SaveAfterUnlock); 0 = off"},
    {"Golden", "HudName", "1", "0.22.97 (GS4, golden.hud; port): 1 = the HUD names weapon kind 5 'wp_dlc_gold_shotgun' "
                               "(the title update's sixth case of 0x77bd80;\nmemory only, bytes checked; nothing when "
                               "tru.exe has it itself); 0 = the PC's five cases, kind 5 shows as the pistol"},
    {"Golden", "Unlocked", "0", "0.22.98 (GS6, golden.unlocked): written 1 by TruMenu at the first pickup of the relic - the "
                                "unlock then counts across saves\n(loading-screen menu entry 6, PDA entries, no second "
                                "message); 0 = only saves with reward bit 219"},
    {"Golden", "GiveDelayMs", "500", "0.22.99 (GS7, golden.delay): the wait in ms (0 .. 5000) before the golden shotgun is "
                                     "given after a pause (death, load,\ncostume switch) or a new player"},
    {"Golden", "RegiveMode", "1", "GS8-A (golden.regive): when TruMenu gives the golden shotgun back after a death / load - "
                                  "0 = only the pickup's own\nLara, 1 = until the checkpoint snapshot holds it (and once "
                                  "after a restore that lost it), never merely because it is\nunlocked (the loading "
                                  "screen's menu offers it), 2 = every time it is missing (0.22.97 .. 0.23.1)"},
    {"Golden", "RegivePending", "0", "GS8-A: written by TruMenu - 1 = picked up, the checkpoint snapshot does not hold it yet "
                                     "(RegiveMode 1 gives it back)"},
    {"Golden", "SnapId", "0", "GS8-A: written by TruMenu - the slot id under which the checkpoint snapshot last held the "
                              "golden shotgun (detects a restore\nthat lost it)"},
    {"Golden", "SaveAfterUnlock", "1", "GS8-A (golden.saveafterunlock): 1 = after the pickup, once it is safe (no scene, "
                                       "menu, pause, screen 23339, dying,\ncostume switch; save system idle), the game's "
                                       "checkpoint save SAVE_SaveGame(0) + its autosave countdown run once: the\n"
                                       "snapshot and the autosave file hold the weapon (the checkpoint place stays); 0 = "
                                       "only the next checkpoint saves it"},
    {"Golden", "LoadMenu", "1", "GS8-A (golden.loadmenu): 1 = once unlocked the weapon menu of the loading screen "
                                "(generalbank 8:6) lists the golden shotgun\nas entry 6; the level start gives the chosen "
                                "weapon itself ([0xe7f204] -> 0x7198d0); memory only, words checked; 0 = five\nentries as "
                                "the original"},
    {"Golden", "LoadMenuRows", "6", "GS8-A: the rows word of the loading screen's menu with entry 6 (8:6 +0xed20): 6 = as "
                                    "the title update, 5 = the PC's (test)"},
    {"Golden", "Screen", "1", "0.22.99 (GS7, golden.unlockscreen): 1 = the first unlock opens the game's own screen 23339 "
                              "(dlc_dungeon) the way the popup\nmanager opens its screens; whether it stops the game is "
                              "[Hints] UnlockScreen (module UiScreens); 0 = the toast"},
    {"Golden", "ScreenTitle", "1", "0.22.99 (GS7, golden.title): 1 = screen 23339 shows its heading (text 5174, the weapon "
                                   "name since GS4); 0 = hidden as the\noriginal constructor does"},
    {"Golden", "ScreenSentence", "1", "0.23.0 (GI1) / GS8-A (golden.sentence): 1 = screen 23339 shows its developer "
                                      "sentence, 0 = hides it (memory only; the\nPFX dlc_dungeon has the sentence words, an "
                                      "old one gets them in memory)"},
    {"Golden", "PdaEntry", "1", "0.22.99 (GS7, golden.pda): 1 = once unlocked the PDA weapon page (g_pda 3360) lists the "
                                "golden shotgun as entry 6 (memory\nonly, words checked, written while the PDA is closed); "
                                "0 = five entries as the original"},
    {"Golden", "PdaPage2", "1", "GS8-A (golden.pda2): 1 = once unlocked the PDA inventory weapon list (g_pda 3384, 'view "
                                "inventory' -> weapons) lists the golden\nshotgun as entry 8; reachable only with the "
                                "PDA inventory fix (PD1); 0 = seven entries as the original"},
    {"Golden", "PdaAmmo", "1", "GS8-A (golden.pdaammo): 1 = the PDA weapon page shows the golden shotgun's ammo as type 1 "
                               "(its shells) instead of type 5\n(g_pda 3360 f13 +0x1474 / +0x14cc; the Xbox data has 5 "
                               "too - an original error); 0 = original"},
};
const Item kGoldenItems[] = {   TRUMENU_MODULE_TABLE(Golden, ITEMS)
    {"golden.enabled", "bool", "0.22.97 [Golden] Enabled: reward bit 219 (DLC 1 relic) unlocks, gives and saves the golden "
                               "shotgun (a new build, no original trigger)", false, ValGoldenOn, RunGoldenOn},
    {"golden.state", "info", "[Golden] on / off, reward bit 219, golden shotgun in a slot, gives of this player instance, "
                             "declined, unlocked, regive mode / pending, snapshot id", false, ValGoldenState, nullptr},
    {"golden.hud", "bool", "0.22.97 [Golden] HudName (port): 1 = 0x77bd80 names weapon kind 5 'wp_dlc_gold_shotgun' (TU "
                           "case 5; memory only, bytes checked; 'in the exe' once tru.exe has it)", false, ValGoldenHud,
     RunGoldenHud},
    {"golden.portstate", "info", "GS8-A (port): HUD kind 5 (memory / exe), generalbank 8:6 label path / binding / text, "
                                 "dlc_dungeon 23339 sentence words (file form)", false, ValGoldenPortState, nullptr},
    {"golden.unlocked", "bool", "0.22.98 [Golden] Unlocked (TruMenu.ini, written at the first pickup): 1 = offered in every "
                                "save, no second message, given once now; 0 = forget it", false, ValGoldenUnlocked,
     RunGoldenUnlocked},
    {"golden.delay", "int", "0.22.99 [Golden] GiveDelayMs <0 .. 5000>: the wait of the golden shotgun's give after a "
                            "pause (death, load) or a new player, default 500 ms", false, ValGoldenDelay, RunGoldenDelay},
    {"golden.regive", "int", "GS8-A [Golden] RegiveMode <0 | 1 | 2>: 0 = only the pickup's Lara, 1 = until the checkpoint "
                             "snapshot holds it, 2 = every time it is missing (no argument = next mode)", false,
     ValGoldenRegive, RunGoldenRegive},
    {"golden.saveafterunlock", "bool", "GS8-A [Golden] SaveAfterUnlock: 1 = after the pickup the game's checkpoint save + "
                                       "autosave once it is safe (the checkpoint place stays)", false, ValGoldenSau,
     RunGoldenSau},
    {"golden.loadmenu", "bool", "GS8-A [Golden] LoadMenu: 1 = once unlocked the loading screen's weapon menu (8:6) lists the "
                                "golden shotgun as entry 6 (init words in memory, used by the next loading screen)", false,
     ValGoldenLoadMenu, RunGoldenLoadMenu},
    {"golden.lsstate", "info", "GS8: loading-screen manager (stdscreenmgr, [0xa13f4c]): instance handle, instances built in "
                               "this run, the 8:6 menu words, [0xe7f204] (the chosen weapon id)", false, ValGoldenLsState,
     nullptr},
    {"golden.unlockscreen", "bool", "0.22.99 [Golden] Screen: 1 = the first unlock opens the game's own screen 23339 "
                                    "(dlc_dungeon), the toast only when that fails; 0 = the toast", false,
     ValGoldenScreenOn, RunGoldenScreenOn},
    {"golden.screen", "action", "0.22.99: open screen 23339 now (test, as at the pickup; needs dlc_dungeon loaded)", false,
     ValGoldenScreen, RunGoldenScreen},
    {"golden.title", "bool", "0.22.99 [Golden] ScreenTitle: 1 = screen 23339 shows its heading (text 5174) with uitext f3; "
                             "0 = hidden as the original constructor f0 does", false, ValGoldenTitle, RunGoldenTitle},
    {"golden.sentence", "bool", "0.23.0 / GS8-A [Golden] ScreenSentence: 1 = screen 23339 shows the developer sentence, 0 = "
                                "hides it (memory only, the file stays as installed)", false, ValGoldenSentence,
     RunGoldenSentence},
    {"golden.pda", "bool", "0.22.99 [Golden] PdaEntry: 1 = once unlocked the PDA weapon page (g_pda 3360 f8) adds the golden "
                           "shotgun as entry 6", false, ValGoldenPda, RunGoldenPda},
    {"golden.pda2", "bool", "GS8-A [Golden] PdaPage2: 1 = once unlocked the PDA inventory weapon list (g_pda 3384 f8) adds "
                            "the golden shotgun as entry 8 (needs the PDA inventory fix, PD1)", false, ValGoldenPda2,
     RunGoldenPda2},
    {"golden.pdaammo", "bool", "GS8-A [Golden] PdaAmmo: 1 = PDA weapon page ammo of the golden shotgun = type 1 (3360 f13 "
                               "+0x1474 / +0x14cc 5 -> 1)", false, ValGoldenPdaAmmo, RunGoldenPdaAmmo},
};
const QbRow kGoldenRows[] = {   TRUMENU_MODULE_TABLE(Golden, ROWS)
    {"Goldene Schrotflinte am Relikt", "Golden shotgun at the relic", "golden.enabled", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"HUD-Name Goldene Schrotflinte", "HUD name golden shotgun", "golden.hud", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Goldene: Port-Stand (Daten / Exe)", "Golden shotgun: port state (data / exe)", "golden.portstate", "", kQbInfo, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Goldene Schrotflinte wegnehmen", "Take the golden shotgun", "weapon.take", "wp_dlc_gold_shotgun", kQbAction, -1,
     kQcNone, 0, kQbCheat, 0},
    {"Goldene freigeschaltet (alle Spielst\303\244nde)", "Golden shotgun unlocked (all saves)", "golden.unlocked", "",
     kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Goldene nachgeben: Modus 0 / 1 / 2", "Give the golden shotgun back: mode 0 / 1 / 2", "golden.regive", "", kQbAction,
     -1, kQcNone, 0, kQbWhite, 0},
    {"Nach dem Freischalten speichern", "Save after the unlock", "golden.saveafterunlock", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Goldene: Wartezeit nach Pause (ms)", "Golden shotgun: wait after a pause (ms)", "golden.delay", "", kQbValue, -1,
     kQcNone, kQvGiveDelay, kQbWhite, 0},
    {"Ladebildschirm: Goldene als 6. Eintrag", "Loading screen: golden shotgun as entry 6", "golden.loadmenu", "", kQbBool,
     -1, kQcNone, 0, kQbWhite, 0},
    {"Ladebildschirm: Stand", "Loading screen: state", "golden.lsstate", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"Freischalt-Bildschirm 23339 (statt Toast)", "Unlock screen 23339 (instead of the toast)", "golden.unlockscreen", "",
     kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Freischalt-Bildschirm jetzt zeigen (Test)", "Show the unlock screen now (test)", "golden.screen", "", kQbAction, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Freischalt-Bildschirm: \303\234berschrift zeigen", "Unlock screen: show the heading", "golden.title", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Freischalt-Bildschirm: Entwickler-Satz zeigen", "Unlock screen: show the developer sentence", "golden.sentence", "",
     kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"PDA-Waffenseite: Goldene als 6. Eintrag", "PDA weapon page: golden shotgun as entry 6", "golden.pda", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"PDA-Inventar: Goldene als 8. Eintrag", "PDA inventory: golden shotgun as entry 8", "golden.pda2", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"PDA: Munition der Goldenen (Typ 1)", "PDA: golden shotgun ammo (type 1)", "golden.pdaammo", "", kQbBool, -1, kQcNone,
     0, kQbWhite, 0},
};
const QbHelp kGoldenHelp[] = {   TRUMENU_MODULE_TABLE(Golden, HELP)
    {"golden.sentence", "", "Satz \"YOU'VE UNLOCKED ...\" zeigen (1) oder verstecken (0)|Show (1) or hide (0) the sentence "
                            "\"YOU'VE UNLOCKED ...\""},
    {"golden.unlockscreen", "", "Spiel-eigener Bildschirm beim Freischalten; aus = Toast|The game's own screen at the "
                                "unlock; off = toast"},
    {"golden.screen", "", "\303\226ffnet Bildschirm 23339 (nur in dlc_dungeon)|Opens screen 23339 (only in dlc_dungeon)"},
    {"golden.title", "", "Zeigt die \303\234berschrift (Waffenname); aus = wie das Original|Shows the heading (weapon name); "
                         "off = as the original"},
    {"golden.pda", "", "Nach dem Freischalten 6. Eintrag auf der PDA-Waffenseite|After the unlock entry 6 on the PDA "
                       "weapon page"},
    {"golden.delay", "", "Wartezeit, bis die Goldene nach Tod / Laden zur\303\274ckkommt|Wait until the golden shotgun "
                         "returns after a death / load"},
    {"golden.regive", "", "0 = nur die Lara des Aufhebens, 1 = bis ein Checkpoint sie hat, 2 = immer|0 = only the pickup's "
                          "Lara, 1 = until a checkpoint holds it, 2 = always"},
    {"golden.saveafterunlock", "", "Nach dem Aufheben einmal speichern, sobald sicher (Checkpoint-Ort bleibt)|Save once "
                                   "after the pickup when safe (the checkpoint place stays)"},
    {"golden.loadmenu", "", "Nach dem Freischalten 6. Eintrag im Waffenmen\303\274 des Ladebildschirms|After the unlock "
                            "entry 6 in the loading screen's weapon menu"},
    {"golden.lsstate", "", "Ladebildschirm-Instanz, gew\303\244hlte Waffe (884 = Goldene)|Loading-screen instance, chosen "
                           "weapon (884 = golden)"},
    {"golden.pda2", "", "8. Eintrag in Inventar -> Waffen (braucht den PDA-Fix PD1)|Entry 8 in inventory -> weapons (needs "
                        "the PDA fix PD1)"},
    {"golden.pdaammo", "", "PDA zeigt die Schrotflinten-Munition der Goldenen|PDA shows the golden shotgun's shells"},
    {"golden.portstate", "", "Was die Daten / die exe schon richtig haben (PR-G)|What the data / the exe already have "
                             "right (PR-G)"},
};
const TmSub kGoldenSubs[] = {
    {"Port", "Port: HUD-Name Waffenart 5, Port-Stand der Daten", "Port: HUD name weapon kind 5, port state of the data"},
    {"Unlock", "Freischaltung: Relikt, Bildschirm 23339, Nachgabe, Speichern, Ladebildschirm, PDA",
     "Unlock: relic, screen 23339, give-back, save, loading screen, PDA"},
};
const TmModule kGoldenModule = {
    "Golden", "Goldene Schrotflinte", "Golden shotgun",
    kGoldenSubs, static_cast<int>(_countof(kGoldenSubs)),
    kGoldenOpts, static_cast<int>(_countof(kGoldenOpts)),
    kGoldenItems, static_cast<int>(_countof(kGoldenItems)),
    kGoldenRows, static_cast<int>(_countof(kGoldenRows)),
    kGoldenHelp, static_cast<int>(_countof(kGoldenHelp)),
    GoldenReadOptions, nullptr, GoldenTick, nullptr, GoldenWeaponNote, GoldenItemWhy, GoldenModuleState,
};
TmRegistrar g_goldenRegistrar(kGoldenModule);

}  // namespace trumenu
