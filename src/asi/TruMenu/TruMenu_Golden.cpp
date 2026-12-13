// TruMenu module "Golden" - the golden shotgun (MOD1, TruMenu 0.23.1). The code is the [Golden] code of TruMenu.cpp
// 0.22.97 .. 0.23.0 (GS4 - GS7, GI1), moved here unchanged; interface: TruMenu_Module.h, README "Modules".
// Sub-modules:
//   Port   - what the title update has itself: the HUD name of weapon kind 5 (section "HUD name of weapon kind 5").
//   Unlock - our new build: the trigger at the DLC 1 relic (reward bit 219), the unlock screen 23339 (or the toast),
//            the give and give-back (pause, the player's choice, [Golden] GiveDelayMs), the PDA weapon page entry 6.
//            0.23.2 (GR1): golden.reset - take it, forget the unlock, reset the relic (the core items, called).
//   UnlockStyle - 0.23.3 (UX2): the look of the unlock message, four styles switched live (golden.style), and which
//            hints switch stops it (golden.style.pause; section "sub-module UnlockStyle").
//            0.23.4 (GR2): golden.hold alone decides whether the message stops the game (golden.style.pause and the
//            hints switches no longer count); bar group "Golden shotgun" with a status row, switch rows with their state.
// Not here: reward.reset / reward.goto (module plan: Rewards / Flight & movement), weapon.take / weapon.give (Weapons),
// [DLC2] DPad (DLC 2; the golden shotgun only reads g_dpad), [Hints] NoFreeze / AutoHideMs / UnlockScreen (UI screens &
// hints; UsAutoHide below acts on our screen 23339 with the hints' switches). The core calls GoldenTick once per game
// frame (PadHook, where 0.23.0 called it), GoldenWeaponNote from weapon.give / weapon.take, GoldenReadOptions from
// ReadOptions.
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

// ---- 0.22.97 (GS4): the golden shotgun at the DLC 1 relic - a NEW build, not a port ----
// Neither the Xbox (title update) nor the PC has a trigger: script 8:20313 of the relic only holds an empty pointer
// member for the unlock screen 8:23339, nobody opens that screen, no program gives the weapon (workspace
// docs\Befund-GS3-0612.md, docs\Befund-GS4-0612.md). [Golden] Enabled=1: once per second in a level (main state 1)
// TruMenu reads reward bit 219 (the relic, intro 9475 in dlc_dungeon). Set and wp_dlc_gold_shotgun in none of the 15
// weapon slots -> WM::GiveWeaponByName (loads the object itself, as weapon.give; 3 s after a new player instance, at
// most 3 tries per player instance, 5 s apart). A 0 -> 1 change of the bit while Lara is in the level is the pickup: a
// toast (0.22.99: the game's own screen 23339, the toast only as the fallback). The has-check makes it idempotent: a checkpoint, a load or a
// costume switch never gives a second one; a state that lost the weapon (ENGINE "Inventory restore": a saved item whose
// instance never comes back stays missing) gets it back. 5 s after a give one [Golden] line counts the instances of
// object 884 (more than one = a restored copy next to ours).
const int kGoldenIndex = 219;
const char *const kGoldenWeapon = "wp_dlc_gold_shotgun";
volatile LONG g_goldenOn = 1;
struct GoldenState {
    DWORD player, nextTick, settleTick, giveTick, countTick;
    int lastBit, gives, lastHas;
    bool hasLogged, paused, declineLogged, dlc2Ammo;
    char last[120], pauseWhy[96];
};
GoldenState g_gd = {};
// 0.22.98 (GS6 B2): 1 = the golden shotgun left the slots by a choice (PDA, weapon.take, another give) while the same
// Lara stayed in the level - [Golden] does not give it back until the relic is picked up again or weapon.give gives it
volatile LONG g_goldenDeclined = 0;
// 0.22.98 (GS6, plan 5.1b A20; owner 2026-12-06 17:16): the unlock counts across saves - the game keeps its own unlocks
// (costumes, music: IsUnlocked 0x5db8a0) only in the game block of the save, no profile store is known, so TruMenu keeps
// [Golden] Unlocked=1 in TruMenu.ini, written at the first pickup: with it the weapon comes in every save and game part,
// and a later pickup (new game, reward.reset) shows no second message. golden.unlocked 0 forgets it (to test the
// message again).
volatile LONG g_goldenUnlocked = 0;
// 0.22.99 (GS7, live 18:05 / 18:07): [Golden] GiveDelayMs - the wait of the golden shotgun's give after a pause /
// a new player (was a fixed 3 s); 0 .. 5000 ms, default 500 (MOD1: moved here from the bar value section; the bar row
// "Goldene: Wartezeit" reads it through golden.delay)
volatile LONG g_gdDelay = 500;
void GoldenReset(DWORD player) {
    g_gd.player = player;
    g_gd.lastBit = -1;
    g_gd.gives = 0;
    g_gd.lastHas = -1;
    g_gd.hasLogged = false;
    g_gd.dlc2Ammo = false;
    g_gd.giveTick = 0;
    g_gd.countTick = 0;
}
// MOD1: the slot walk and the instance walk are core templates - the core's WeaponSlotsHave / InstanceCountOf do the
// same walks (WeaponManager first; object id 0 counts nothing)
bool GoldenHas() { return WeaponSlotsHave(kGoldenWeapon); }
int GoldenInstanceCount() { return InstanceCountOf(ObjectId(kGoldenWeapon)); }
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
// ---- 0.23.49 (GS8b 1; owner 2026-12-09 21:28 "no ammo = the only reason for the switch is gone"): ammo with the give ----
// The golden shotgun uses ammo type 1, the shotgun's shells (tuning T+0xa; ENGINE "Golden shotgun: weapon kind 5
// complete"), and the weapon selector 0x704930 skips a weapon without ammo (0x6f5d00, live 2026-12-06 17:05): a give
// with an empty type-1 reserve left a weapon the D-pad never reached (owner 21:28, weapon.give in DLC 2: only after
// ammo.fill). [Golden] GiveAmmo (golden.giveammo): 0 = off, 1 = an empty reserve gets MaxAmmo(1) (default: the rule of
// GoldenDlc2Ammo since 0.22.98, now at every give of this weapon), 2 = the reserve is filled to MaxAmmo(1) at every give.
// MaxAmmo(1) is the game's own cap by difficulty (the PDA showed 90 / 90 with golden.pdaammo, 2026-12-09 21:55). Only
// wp_dlc_gold_shotgun: a give of wp_shotgun stays as before.
volatile LONG g_gaMode = 1;
bool GoldenAmmoTopUp(LONG mode, const char *why) {   // game thread
    const DWORD p = PlayerState();
    WORD now = 0, max = 0;
    if (!mode || !g_ammoOk || !g_maxAmmoOk || !p || !ReadWord(p + 0x51c + 2, &now)) return false;
    if (mode == 1 && now) return false;
    __try {
        max = reinterpret_cast<MaxAmmoFn>(kMaxAmmo)(1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        return false;
    }
    if (!max || max == 0xffff || now >= max) return false;
    *reinterpret_cast<volatile WORD *>(p + 0x51c + 2) = max;
    Log(1, "[Golden] %s: shotgun reserve (ammo type 1) %u -> %u (MaxAmmo 0x%08lx, [Golden] GiveAmmo %ld) - the selector "
           "skips a weapon without ammo", why, now, max, kMaxAmmo, static_cast<LONG>(mode));
    return true;
}
void GoldenEnsure(const char *why, DWORD now) {
    if (GoldenHas()) {
        if (!g_gd.hasLogged) Log(1, "[Golden] %s: bit %d set, Lara already has %s - nothing given", why, kGoldenIndex,
                                 kGoldenWeapon);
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
    if (ok) GoldenAmmoTopUp(g_gaMode, why);  // 0.23.49 (GS8b 1): the relic give and the give-back
    Out(g_gd.last, sizeof(g_gd.last), "%s: give #%d %s", why, g_gd.gives, ok ? "done" : "failed");
    Log(1, "[Golden] %s: bit %d set, Lara had no %s -> WM::GiveWeaponByName 0x%08lx (try %d of 3) %s; has it now: %s",
        why, kGoldenIndex, kGoldenWeapon, kGiveWeapon, g_gd.gives, ok ? "done" : "FAILED", GoldenHas() ? "yes" : "no");
}
void GoldenCountTick(DWORD now) {
    if (!g_gd.countTick || static_cast<LONG>(now - g_gd.countTick) < 0) return;
    g_gd.countTick = 0;
    const int count = GoldenInstanceCount();
    Log(count > 1 ? 0 : 1, "[Golden] 5 s after the give: %d instance(s) of %s in the list, in a slot: %s%s", count,
        kGoldenWeapon, GoldenHas() ? "yes" : "no", count > 1 ? " - MORE THAN ONE (a restored copy?)" : "");
}
// 0.22.97 (GS4): the HUD name of weapon kind 5 - port of the title update's sixth case (TU 0x8247dbc0 case 5 ->
// 0x8247dd10, the only program site the TU changed for the golden shotgun; ENGINE "Golden shotgun as a port (GS2)").
// PC 0x77bd80 compares the kind with 4 (0x77be4a) and jumps through the 5-entry table 0x77bfa4; kind 5 fell to the
// default 'wp_handgun'. [Golden] HudName=1 (golden.hud): memory only, every byte checked first, on the game thread:
// cmp eax,4 -> cmp eax,5 and the table operand of the jmp (0x77be56) -> our 6-entry copy, whose entry 5 (WnCase5)
// pushes "wp_dlc_gold_shotgun" and joins the other cases at 0x77bf6a (0x4a2a90 copies the name like theirs; eax is
// free there). golden.hud 0 writes the original bytes back.
const DWORD kWnCmp = 0x0077be4a, kWnTableOp = 0x0077be56, kWnTable = 0x0077bfa4;
char g_wnName[] = "wp_dlc_gold_shotgun";
DWORD g_wnTable[6] = {};
volatile LONG g_wnWant = 1, g_wnOn = 0;
volatile LONG g_wnRefused = 0;               // MOD1: 1 = the last WnTick found foreign bytes (sub-module Port greyed)
volatile LONG g_wnExe = 0;                   // 0.23.26 (GS8): 1 = tru.exe carries kind 5 itself (ours.tu77bd80)
__declspec(naked) void WnCase5() {
    __asm {
        push offset g_wnName
        mov eax, 0x0077bf6a
        jmp eax
    }
}
// the five original targets, each inside 0x77bd80's case blocks (0x77be5a .. 0x77bf33)
bool WnTableRead() {
    for (int i = 0; i < 5; ++i) {
        DWORD t = 0;
        if (!ReadDword(kWnTable + 4 * i, &t) || t < 0x0077be5a || t > 0x0077bf33) return false;
        g_wnTable[i] = t;
    }
    g_wnTable[5] = reinterpret_cast<DWORD>(&WnCase5);
    return true;
}
bool WnPatchedNow() {
    DWORD op = 0;
    BYTE kind = 0;
    return ReadByte(kWnCmp + 2, &kind) && kind == 5 && ReadDword(kWnTableOp, &op) &&
           op == reinterpret_cast<DWORD>(&g_wnTable[0]);
}
// order: a kind-5 compare never meets the 5-entry table (on: table first; off: compare first)
bool WnWrite(bool on) {
    const BYTE kind = on ? 5 : 4;
    const DWORD op = on ? reinterpret_cast<DWORD>(&g_wnTable[0]) : kWnTable;
    if (on) return WriteBytes(kWnTableOp, &op, 4) && WriteBytes(kWnCmp + 2, &kind, 1);
    return WriteBytes(kWnCmp + 2, &kind, 1) && WriteBytes(kWnTableOp, &op, 4);
}
// 0.23.26 (GS8, DOC5 O0569): the exe form of catalogue entry ours.tu77bd80 (PR-G, in game 2026-12-07) keeps the table
// operand 0x77bfa4, sets cmp eax,5 and puts the sixth entry into the int3 filler right after the table (0x77bfb8); that
// entry points at "push <name>; jmp 0x77bf6a" (in the entry: 0x83dc60 in the .text zero tail). Recognised by shape,
// not by address: the five original targets, a sixth target whose push names wp_dlc_gold_shotgun and whose jmp joins
// the other cases at 0x77bf6a. Then golden.hud writes nothing and reports "in the exe" (like ledge.tu with B274).
bool WnCaseIsGold(DWORD at) {
    BYTE push = 0, jmp = 0;
    DWORD name = 0, rel = 0;
    if (!ReadByte(at, &push) || push != 0x68 || !ReadDword(at + 1, &name)) return false;
    if (!ReadByte(at + 5, &jmp) || jmp != 0xe9 || !ReadDword(at + 6, &rel)) return false;
    return at + 10 + rel == 0x0077bf6a && HexBytesAt(name, "77705f646c635f676f6c645f73686f7467756e00");
}
bool WnExeHasPort() {
    DWORD op = 0, t = 0, sixth = 0;
    BYTE kind = 0;
    if (!ReadByte(kWnCmp + 2, &kind) || kind != 5 || !ReadDword(kWnTableOp, &op) || op != kWnTable) return false;
    for (int i = 0; i < 5; ++i) {
        if (!ReadDword(kWnTable + 4 * i, &t) || t < 0x0077be5a || t > 0x0077bf33) return false;
    }
    return ReadDword(kWnTable + 4 * 5, &sixth) && WnCaseIsGold(sixth);
}
// once per run (the exe does not change while the game runs); one log line
void WnExeCheck() {
    static bool checked = false;
    if (checked) return;
    checked = true;
    if (!WnExeHasPort()) return;
    InterlockedExchange(&g_wnExe, 1);
    InterlockedExchange(&g_wnRefused, 0);
    Log(1, "[Golden] HUD name kind 5 is in tru.exe itself (ours.tu77bd80: 0x77be4c cmp eax,5, sixth table entry 0x77bfb8) "
           "- golden.hud writes nothing");
}
// game thread (GoldenTick): applies golden.hud / [Golden] HudName once per change
void WnTick() {
    WnExeCheck();
    if (g_wnExe) return;
    const bool want = g_wnWant != 0;
    if (want == (g_wnOn != 0)) return;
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
// 0.23.4 (GR2): the value is the switch (g_wnWant), the patch state is the bar note (GoldenHudNote); was g_wnOn
void ValGoldenHud(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_wnWant)); }
bool RunGoldenHud(const char *arg, char *o, size_t n) {
    if (g_wnExe) {                           // 0.23.26 (GS8): nothing to switch, nothing written
        Out(o, n, "golden.hud: the HUD name of kind 5 is in tru.exe itself (ours.tu77bd80: 0x77be4c cmp eax,5, sixth "
            "table entry 0x77bfb8) - nothing written; A/B only with an exe without the entry");
        return true;
    }
    const bool on = BoolArg(arg, g_wnWant != 0);
    InterlockedExchange(&g_wnWant, on ? 1 : 0);
    Out(o, n, "golden.hud %d requested (written on the game thread after the byte check; see TruMenu.log [Golden])",
        on ? 1 : 0);
    return true;
}
// ---- 0.22.98 (GS6): pause during a costume switch / a load, and the player's choice (B2) ----
// the reasons that stop every give and every ownership check (read every frame, cheap): no level / no player, a main
// state other than 1 (loading screen, pause, PDA, pickup screen), a costume switch until the new Lara after its reload.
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
    Log(1, "[Golden] paused: %s - no give and no ownership check until it is over (then 3 s)", why);
}
// 0.22.99 (GS7, live 18:05 / 18:07): the wait is [Golden] GiveDelayMs (0 .. 5000, default 500; was 3 s); the next
// one-second read comes at its end, not up to a second later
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
    if (_stricmp(name, kGoldenWeapon)) return;
    GoldenAmmoTopUp(g_gaMode, "weapon.give");   // 0.23.49 (GS8b 1)
    if (!g_goldenDeclined) return;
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
// 0.22.99 (GS7), section "unlock screen 23339" below
void UsAnnounce(const char *why, bool force);
void UsTick();
void Wp6Tick();
void PaTick();                               // 0.23.26 (GS8 B4): PDA ammo of entry 6
void Wp8Tick();                              // 0.23.49 (GS8b 4, B5): PDA inventory list entry 8
void LmTick();                               // 0.23.26 (GS8 B6): loading-screen weapon menu 8:6
void LsWatchTick();                          // 0.23.26 (GS8 B6): loading-screen instance watch (read only)
void LiApply(DWORD data, bool listOurs);     // 0.23.50 (GS8c): picture of loading-screen entry 6 (words)
void GrNotePause();                         // 0.23.2 (GR1), section "golden.reset" below
void GrAfterReload(DWORD now);
bool UstOpen(const char *why);               // 0.23.3 (UX2), section "sub-module UnlockStyle" below
void UstApply23339(DWORD bytes);
bool UstBusy();
bool UstRuns(bool popup);
LONG UstHoldNow();                           // 0.23.7 (GR3): golden.hold
void UstTick();
void HbTick();                               // 0.23.27 (HB2): sub-module HintBench
void UstBoxTick();                           // 0.23.30 (GSU1): styles 4 / 5 (the bench box)
int UstBoxOwner(DWORD screen, DWORD scriptObj);
bool UstBoxOpen(LONG style, const char *why);
// the relic bit 0 -> 1: the message only at the first unlock (owner 17:16: a pickup in a new game shows none)
void GoldenPickup() {
    InterlockedExchange(&g_goldenDeclined, 0);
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
// type 1 (the golden shotgun's) - a reserve of 0 gets MaxAmmo(1) once per player instance. 0.23.49 (GS8b 1): the same
// write as GoldenAmmoTopUp mode 1 (independent of [Golden] GiveAmmo, as before)
void GoldenDlc2Ammo() {
    if (g_gd.dlc2Ammo || !PlayerState() || !GoldenHas()) return;
    g_gd.dlc2Ammo = true;
    GoldenAmmoTopUp(1, "DLC 2");
}
// game thread, once per game frame (PadHook); the pause reasons every frame, the bit once per second. MOD1: [DLC2]
// DPad (DpadTick), [Hints] NoFreeze (HnTick) and the give lists' .drm check (WvDrmTick) are core ticks now
// (GsFrameTick in TruMenu.cpp, run right before this module tick)
void GoldenTick() {
    WnTick();
    UsTick();                                // 0.22.99 (GS7): unlock screen 23339 (request, open, release)
    UstTick();                               // 0.23.3 (UX2): styles 1 / 2 - our hint popup (form word, auto-hide)
    HbTick();                                // 0.23.27 (HB2): hint.show - form word back, our node followed
    UstBoxTick();                            // 0.23.30 (GSU1): styles 4 / 5 - accept closes the box, gone = forgotten
    Wp6Tick();                              // 0.22.99 (GS7): [Golden] PdaEntry, once a second, PDA closed
    PaTick();                                // 0.23.26 (GS8 B4): [Golden] PdaAmmo, once a second, PDA closed
    Wp8Tick();                               // 0.23.49 (GS8b 4, B5): [Golden] PdaPage2, once a second, PDA closed
    LmTick();                                // 0.23.26 (GS8 B6): [Golden] LoadMenu / LoadMenuRows6, once a second
    LsWatchTick();                           // 0.23.26 (GS8 B6): one line per loading-screen instance
    // 0.23.80 (TMB3 GSF1): LiPictureTick (texture 7036 per new screen) removed - it never took (GSI1 2.1)
    if (!g_goldenOn || !g_weaponOk || !g_slotsOk || !g_p5Ok) return;
    const DWORD now = GetTickCount();
    DWORD player = 0;
    char why[96];
    const int pause = GoldenPauseWhy(&player, why, sizeof(why));   // 0.22.98: also a costume switch (crash 16:52)
    if (pause != kGdRun) {
        if (!player && g_gd.player) GoldenReset(0);
        GoldenPause(why, pause == kGdPauseForget);
        GrNotePause();                       // 0.23.2 (GR1): golden.reset's reload pause
        return;
    }
    if (static_cast<LONG>(now - g_gd.nextTick) < 0) return;
    g_gd.nextTick = now + 1000;
    GoldenResume(now);
    if (player != g_gd.player) {
        GoldenReset(player);
        GoldenSettle(now);                   // 0.22.99 (GS7): [Golden] GiveDelayMs (was 3 s)
    }
    GoldenCountTick(now);
    GrAfterReload(now);                      // 0.23.2 (GR1): before the bit test (bit 0 + not unlocked returns there)
    const int bit = RewardBit(kGoldenIndex);
    if (bit < 0) return;
    const bool pickup = g_gd.lastBit == 0 && bit == 1;
    g_gd.lastBit = bit;
    if (pickup) GoldenPickup();
    if ((!bit && !g_goldenUnlocked) || static_cast<LONG>(now - g_gd.settleTick) < 0) return;
    // the doppelganger (DLC 2, flag [[0xfadb58]+0x1244]): 0.22.97 gave her none (live 15:42 she wore it on her back);
    // 0.22.98 (owner 17:16): only with [DLC2] DPad=0 (the Xbox way)
    const bool doppel = CosDoppelFlag();
    if (doppel && !g_dpad) return;
    GoldenWatchChoice(GoldenHas());
    if (g_goldenDeclined) return;
    GoldenEnsure(pickup ? "pickup" : (bit ? "bit set" : "unlocked (TruMenu.ini)"), now);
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
    if (used + 40 < n) _snprintf_s(o + used, n - used, _TRUNCATE, ", unlocked (TruMenu.ini) %ld, DLC 2 %s",
                                   static_cast<LONG>(g_goldenUnlocked), g_dpad ? "yes" : "no");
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
    // 0.22.99 (GS7, live 18:05): switching the unlock on is a choice for the weapon - it ends "declined" (weapon.take
    // still sets it); GoldenEnsure then gives it after its usual wait (settle 3 s, the one-second read)
    if (on && InterlockedExchange(&g_goldenDeclined, 0)) {
        g_gd.gives = 0;                      // a fresh round of at most 3 gives
        Log(1, "[Golden] golden.unlocked 1: \"declined\" (weapon.take / PDA choice) cleared - %s comes back after the "
               "usual wait", kGoldenWeapon);
    }
    Out(o, n, "golden.unlocked %d (TruMenu.ini; 1 = the weapon in every save, no second message; 0 = the next pickup "
        "shows the message again)", on ? 1 : 0);
    return true;
}
// ---- 0.22.99 (GS7, plan 5.1b A14 / A9 / GS5 B3): unlock screen 23339, hints without stopping, PDA entry 6 ----
// workspace docs\Befund-GS7-0612.md. How the game opens a script screen (uipopupmgr f0 = 0x7a3f30 -> 0x4cdee0 ->
// 0x4ccdb0, the hint popups of DLC 2, e.g. hall02 23101 f8 "hint_08"): FindResource 0x551560(class id of the popup
// screen, popup manager +4) -> the section object; stamp [bytes+0x4e] (0x574a10) and script name (bytes +8 / +0xa) ->
// 0x579e40([0xcc4f5c], &key, &key[2]) = a new script object (NsUIScreen, vtable 0x847724, +0x20 = the native
// ScriptUIScreen), kept by a handle (0x4a2fe0), then its vf+0x10 (0x4b1c10 -> 0x4a3ba0: members, start). The screen
// pushes itself: uiscreen f99 (0x4b20e0 -> 0x59bb70) sets ScriptUIScreen +0x234 = "pauses the game", f90 (0x4b2030 ->
// 0x5aaaf0 -> 0x5a9ba0) pushes it onto the UI stack [0xcdc9fc], f91 / f92 (0x5a9c50 / 0x5a9d40) take it off. 23339
// does that in its own functions: f0 (constructor, Symbol 232) hides it, f99, colour 1/1/1/0, hides the heading m1
// (uitext f4); f1 = vt 2 (Symbol 521, native default uiscreen f16 = show) = f90 + f6 + fade-in timeline m5; f3 = vt 14
// (Symbol 517) waits for the accept action (inputaction f0) and calls f2 = vt 3 (f92, colour, f7 hide). TruMenu takes
// the popup manager's steps with id 23339, then vt 2 through the exe's own native-to-script call (0x575fb0 + 0x57b380,
// as puzzle.pull). The world stop: the UI update 0x78ba40.. calls 0x5a9b40 (a visible screen [0xcdc9e0] that is on
// the UI stack and has +0x234) and then the in-game pause 0x5d4780(1) (no pause menu); false while paused ->
// [0xe7f0b4] |= 0x40000000 -> the pause control 0x5d4870 resumes. [Hints] NoFreeze replaces only that call (0x78bb0a)
// by HnPauseQuery: the same walk, a screen of the popup class does not count.
// MOD1: kUsScript is in TruMenu_Module.h (the core's [Hints] UnlockScreen skips the same screen); the UI stack walk
// UiStackHas and the UI list addresses stay in the core (HnPauseQuery uses them too)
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
    // 0.23.7 (GR3): what the core's pause walk (0x78bb0a hook) did with our screen - evidence for golden.hold 0
    DWORD asked, clock0;                       // walk questions about our screen; game clock 0xe7f15c at the open
    int answer;                                // the last answer (1 runs, 0 stops)
    bool matchLogged, watched;                 // the first-answer line / the 10 s line were written
};
UsState g_us = {};
void UsAutoHide(DWORD now);                    // 0.23.0 (GI1), section "[Hints] AutoHideMs" below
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
    g_us.asked = g_us.clock0 = 0;
    g_us.answer = -1;
    g_us.matchLogged = g_us.watched = false;
}
// the popup manager's steps 0x4ccdd4 .. 0x4cce94 with class 23339 instead of the popup class; 0 = failed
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
// a script vt of the screen through 0x575fb0 + 0x57b380, only when the entry is one of the chain's functions of that vt;
// vt 2 = 23339 f1 (push, show, fade in), vt 3 = 23339 f2 (f92, colour, f7 hide = what its accept f3 / vt 14 calls)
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
// [Golden] ScreenTitle=1: the heading m1 (text 5174 = the weapon name since GS4), which 23339 f0 hides, shown with the
// game's own uitext f3 on the member object (instance +16; m4 +52 is the other uitext - both must share one vtable)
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
// 0.23.0 (GI1, coordinator 18:58: the developer sentence m2 does not show): the init block of m2 (uidebugtext, 8:91,
// section +0x544) in the installed dlc_dungeon differs from the Xbox file in 10 words - the converter wrote them as u16
// halves or took other values (work/gi1_0612/cmp_23339.py): +0x544 flag 0x00010000 (Xbox 1), +0x578 / +0x57c the size
// pair 2.4e-41 / -1.1e8 (Xbox 9.0 / 0.1; the hint popup's own uidebugtext 8:9 has 12.0 / 0.1 there), +0x590 / +0x59c
// the colours, +0x5a4 / +0x5ac / +0x5b0 / +0x5b4 four counts, +0x5bc -1.0. m1 / m4 (uitext) are right. [Golden]
// ScreenSentence=1 writes the Xbox values into the loaded section before TruMenu creates 23339 (memory only, every word
// checked against the installed value first; 0 puts them back).
struct UsWordFix { DWORD off, pc, xbox; };
const UsWordFix kUsSentenceFix[] = {{0x544, 0x00010000, 0x00000001}, {0x578, 0x000042f0, 0x41100000},
                                    {0x57c, 0xcccd334f, 0x3dcccccd}, {0x590, 0x32ff0112, 0xff3232ff},
                                    {0x59c, 0x60600140, 0xff606060}, {0x5a4, 0x00040000, 0x00000004},
                                    {0x5ac, 0x000e0000, 0x0000000e}, {0x5b0, 0x00000102, 0x00000001},
                                    {0x5b4, 0x00020000, 0x00000002}, {0x5bc, 0x0000c160, 0xbf800000}};
volatile LONG g_usSentence = 1;
// all words of one side (installed / Xbox) or none: write the other side; logs what it did
void UsSentenceApply(DWORD bytes) {
    const bool want = g_usSentence != 0;
    int atPc = 0, atXbox = 0;
    const int count = static_cast<int>(_countof(kUsSentenceFix));
    for (const UsWordFix &f : kUsSentenceFix) {
        DWORD w = 0;
        if (!ReadDword(bytes + f.off, &w)) continue;
        atPc += w == f.pc ? 1 : 0;
        atXbox += w == f.xbox ? 1 : 0;
    }
    if ((want && atXbox == count) || (!want && atPc == count)) return;
    if ((want && atPc != count) || (!want && atXbox != count)) {
        Log(0, "[Golden] unlock screen sentence (m2): section 0x%08lx has %d installed / %d Xbox words of %d - neither "
               "side whole, nothing written", bytes, atPc, atXbox, count);
        return;
    }
    for (const UsWordFix &f : kUsSentenceFix) {
        const DWORD v = want ? f.xbox : f.pc;
        WriteBytes(bytes + f.off, reinterpret_cast<const BYTE *>(&v), 4);
    }
    Log(1, "[Golden] unlock screen sentence (m2 uidebugtext init, section 0x%08lx +0x544 .. +0x5bc): %d words -> %s values "
           "([Golden] ScreenSentence=%d)", bytes, count, want ? "Xbox" : "installed", want ? 1 : 0);
}
void ValGoldenSentence(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_usSentence)); }
bool RunGoldenSentence(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_usSentence != 0);
    InterlockedExchange(&g_usSentence, on ? 1 : 0);
    Out(o, n, "golden.sentence %d (1 = the m2 init words of 23339 as on the Xbox before the next golden.screen / unlock; "
        "0 = the installed words; [Golden] ScreenSentence keeps it)", on ? 1 : 0);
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
    UsSentenceApply(bytes);                  // 0.23.0 (GI1): [Golden] ScreenSentence, before the members are built
    UstApply23339(bytes);                    // 0.23.3 (UX2): styles 0 / 3 - the layout words of m1 / m2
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
    g_us.asked = 0;
    g_us.answer = -1;
    g_us.matchLogged = g_us.watched = false;
    ReadDword(0x00e7f15c, &g_us.clock0);       // the game clock (kGameClock): the 10 s line says whether it moved
    Log(1, "[Golden] unlock screen 23339 (%s): object 0x%08lx (NsUIScreen), screen 0x%08lx, vt 2 of script %lu called "
           "(f1: push f90, show f6, fade-in m5); on the UI stack: %s, pauses the game (+0x234): %u; heading (text 5174) %s",
        why, obj, screen, sid, g_us.seen ? "yes" : "not yet", pauses,
        title ? "shown (uitext f3 on m1)" : (g_usTitle ? "NOT shown (m1 / m4 check)" : "hidden as the original f0 does"));
    // 0.23.7 (GR3): +0x234 = 1 is f99's mark and stays; golden.hold decides in the pause walk (UstOwner, by pointer)
    Log(1, "[Golden] 23339 hold %ld: +0x234 = %u stays (f99); the pause walk (hook 0x78bb0a %s) %s this screen - %s",
        UstHoldNow(), pauses, g_hnOn ? "in" : "NOT in", UstRuns(false) ? "skips" : "counts",
        UstRuns(false) ? (g_hnOn ? "the world runs, hints.autohide closes it" : "the hook is missing: it stops anyway")
                       : "the world stops until accept");
    return true;
}
void UsOpen(const char *why) {
    char err[160] = "";
    if (UstOpen(why)) return;                // 0.23.3 (UX2): styles 1 / 2 = the hint popup (false = screen 23339)
    if (UsOpenTry(why, err, sizeof(err))) return;
    Log(0, "[Golden] unlock screen 23339 (%s): not opened - %s; the toast instead", why, err);
    UsRelease("open failed");
    GoldenToast();
}
// the unlock message: screen 23339 ([Golden] Screen=1) or the toast; force = golden.screen (test, ignores the switch)
void UsAnnounce(const char *why, bool force) {
    if (!g_usScreen && !force) { GoldenToast(); return; }
    strncpy_s(g_us.why, sizeof(g_us.why), why, _TRUNCATE);
    InterlockedExchange(&g_usWant, 1);
    Log(1, "[Golden] unlock message: screen 23339 requested (%s) - opened on the game thread once a level runs "
           "(main state 1, no pause)", why);
}
// game thread, every frame (GoldenTick): serve a request; watch the open screen and release it when it left the stack
void UsTick() {
    const DWORD now = GetTickCount();
    if (g_us.slot) {
        const bool on = UiStackHas(g_us.screen);
        if (on && !g_us.seen) {
            g_us.seen = true;
            Log(1, "[Golden] unlock screen 23339 is on the UI stack (screen 0x%08lx)", g_us.screen);
        }
        if (on && g_us.seen) UsAutoHide(now);   // 0.23.0 (GI1): [Hints] UnlockScreen + AutoHideMs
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
const char *UstStyleName(LONG s);            // 0.23.3 (UX2)
LONG UstStyleNow();
bool RunGoldenScreen(const char *, char *o, size_t n) {
    if (g_us.slot) { Out(o, n, "golden.screen: screen 23339 is open (object 0x%08lx)", g_us.obj); return true; }
    if (UstBusy()) { Out(o, n, "golden.screen: our hint popup is still up (golden.style.state)"); return true; }
    UsAnnounce("golden.screen (test)", true);
    // 0.23.3 (UX2): the test shows the chosen style; styles 1 / 2 work in every level, 0 / 3 need dlc_dungeon
    Out(o, n, "golden.screen: unlock message style %ld requested (%s; game thread; see TruMenu.log [Golden])",
        UstStyleNow(), UstStyleName(UstStyleNow()));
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
// 0.23.0 (GI1), moved from the core's section "[Hints] AutoHideMs" (it acts on our screen 23339 with the hints' switches)
// game thread (UsTick): screen 23339 open, on the stack, golden.hold 0 - vt 3 after AutoHideMs (its accept path).
// 0.23.7 (GR3): UsTick runs in GsFrameTick, which the core calls only when the game clock 0xe7f15c moves
// (TruMenu.cpp PadHook "clock != g_lastClock") - while the world stands this never runs; it needs the walk to skip 23339.
void UsAutoHide(DWORD now) {
    const LONG ms = g_haMs;
    // 0.23.4 (GR2): [Golden] UnlockHold decides (0.23.3: UnlockPauseBy chose a hints switch)
    if (g_us.hid || !g_hnOn || !UstRuns(false) || ms <= 0 || now - g_us.since < static_cast<DWORD>(ms)) return;
    g_us.hid = true;
    char err[160] = "";
    DWORD sid = 0;
    if (!UsCallVt(g_us.obj, 3, &sid, err, sizeof(err))) {
        Log(0, "[Golden] 23339 hold 0: screen 23339 not hidden after %ld ms - %s (accept still closes it)", ms, err);
        return;
    }
    Log(1, "[Golden] 23339 hold 0: screen 23339 (object 0x%08lx) hidden after %ld ms (hints.autohide) - vt 3 of script %lu "
           "called (f2: uiscreen f92, colour, f7 hide = what accept f3 calls)", g_us.obj, ms, sid);
}
// ---- [Golden] PdaEntry (GS5 B3): g_pda 3360 f8 adds the golden shotgun as entry 6 ----
// f8 (+0x1c74) adds five entries (op0f label, op0f 32, op65 uitext f39, line, op03 index, op68 f7); behind the fifth
// (+0x1dd4 .. +0x1df0) 18 empty line markers 111 .. 128 (+0x1df4 .. +0x1e38). The sixth call (label +256 = text 5240,
// index 6) is 7 words; the two operands are copied from the fifth call in memory (already relocated).
const DWORD kWp6Script = 3360, kWp6At = 0x1df4, kWp6Op65 = 0x1de0, kWp6Op68 = 0x1df0;
const S5Word kWp6Fifth[] = {{0x1dd4, 0x0f0000f8}, {0x1dd8, 0x0f000020}, {0x1ddc, 0x65000000},
                            {0x1de4, 0x0000006e}, {0x1de8, 0x03000005}, {0x1dec, 0x68000000}};
const DWORD kWp6Marks[7] = {0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75};
volatile LONG g_wp6Want = 1, g_wp6On = 0;
DWORD g_wp6Data = 0, g_wp6Tick = 0;
int g_wp6Refused = 0;
// 0.23.49 (GS8b 3; owner 2026-12-09 21:26, DLC 2, weapon.give without the unlock: "if you gave the weapon it should be
// shown here"): [Golden] PdaOwned (golden.pdaowned, default 1) - the PDA entries of the golden shotgun (weapon page entry
// 6, inventory list entry 8) also while it is in a weapon slot without the unlock; 0 = only once unlocked (0.22.99). It
// goes back when the weapon leaves the slots and it is not unlocked (written while the PDA is closed, as before).
volatile LONG g_wp6Owned = 1;
bool GoldenPdaOffered() {
    return RewardBit(kGoldenIndex) == 1 || g_goldenUnlocked || (g_wp6Owned && GoldenHas());
}
// the fifth call as expected and the sixth one built from it
bool Wp6Words(DWORD data, DWORD *ours) {
    for (const S5Word &w : kWp6Fifth) {
        DWORD v = 0;
        if (!ReadDword(data + w.off, &v) || v != w.value) return false;
    }
    DWORD op65 = 0, op68 = 0;
    if (!ReadDword(data + kWp6Op65, &op65) || !op65 || !ReadDword(data + kWp6Op68, &op68) || !op68) return false;
    const DWORD sixth[7] = {0x0f000100, 0x0f000020, 0x65000000, op65, 0x03000006, 0x68000000, op68};
    memcpy(ours, sixth, sizeof(sixth));
    return true;
}
// 0 = the original markers, 1 = our sixth call, -1 = other words (refused)
int Wp6State(DWORD data, const DWORD *ours) {
    for (DWORD i = 7; i < 18; ++i) {
        DWORD v = 0;
        if (!ReadDword(data + kWp6At + 4 * i, &v) || v != 0x6f + i) return -1;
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
// game thread, once a second, only while the PDA cannot be open: unlocked (bit 219 or [Golden] Unlocked) -> 6 entries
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
    const bool want = g_wp6Want && GoldenPdaOffered() && !(CosDoppelFlag() && !g_dpad);   // 0.23.49 (GS8b 3): or owned
    if ((st == 1) == want) return;
    if (!WriteBytes(data + kWp6At, want ? ours : kWp6Marks, sizeof(kWp6Marks))) { Wp6Refuse("write failed"); return; }
    InterlockedExchange(&g_wp6On, want ? 1 : 0);
    Log(1, "[Golden] PDA weapon page (g_pda 3360 f8 +0x%lx): %s", kWp6At,
        want ? "sixth entry written (label +256 = text 5240, index 6, operands of the fifth call)" :
               "back to five entries (line markers 111 .. 117)");
}
// 0.23.4 (GR2): the value is the switch (g_wp6Want; the row showed "off" while it waited for the unlock), the state is
// the bar note (GoldenPdaNote) and golden.status; was g_wp6On
void ValGoldenPda(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_wp6Want)); }
bool RunGoldenPda(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_wp6Want != 0);
    InterlockedExchange(&g_wp6Want, on ? 1 : 0);
    Out(o, n, "golden.pda %d (1 = the PDA weapon page lists the golden shotgun as entry 6 once it is unlocked; written "
        "while the PDA is closed; [Golden] PdaEntry keeps it)", on ? 1 : 0);
    return true;
}

// ---- 0.23.26 (GS8 B4; owner decision E24 open, start value "on, switchable"): PDA weapon page ammo of entry 6 ----
// 3360 f13 asks larabase f11 (reserve) / f12 (MaxAmmo 0x6eeae0) per entry with ammo type = entry - 1 (uzi 0, shotgun 1,
// assault rifle 2, tranq 3, speargun 4), and entry 6 with 5 (+0x1474 / +0x14cc): the author continued the row; the
// golden shotgun uses type 1 (tuning T+0xa, GS2). Type 5 has one MaxAmmo value only ([settings+0x886], 0x6eec56) - live
// entry 6 showed 10000 (owner table 2026-12-07). The Xbox data has 5 as well: an ORIGINAL error, not a port error.
// [Golden] PdaAmmo=1 writes both words 03000005 -> 03000001 in memory (PDA closed, context words checked; draft GS8-A).
const S5Word kPaContext[] = {{0x1470, 0x09000080}, {0x1478, 0x0900007c}, {0x14c8, 0x09000088}, {0x14d0, 0x09000084}};
const DWORD kPaAt[2] = {0x1474, 0x14cc}, kPaGame = 0x03000005, kPaOurs = 0x03000001;
volatile LONG g_paWant = 1, g_paOn = 0;
DWORD g_paTick = 0, g_paData = 0;
int g_paRefused = 0;
// 0 = the game's type 5, 1 = ours (type 1), -1 = other words (refused)
int PaState(DWORD data) {
    for (const S5Word &w : kPaContext) {
        DWORD v = 0;
        if (!ReadDword(data + w.off, &v) || v != w.value) return -1;
    }
    DWORD a = 0, b = 0;
    if (!ReadDword(data + kPaAt[0], &a) || !ReadDword(data + kPaAt[1], &b) || a != b) return -1;
    return a == kPaOurs ? 1 : (a == kPaGame ? 0 : -1);
}
// game thread, once a second, only while the PDA cannot be open (as Wp6Tick)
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
    Log(1, "[Golden] PDA ammo of entry 6: ammo type %d (g_pda 3360 f13 +0x1474 / +0x14cc)", want ? 1 : 5);
}
void ValGoldenPdaAmmo(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_paWant)); }
bool RunGoldenPdaAmmo(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_paWant != 0);
    InterlockedExchange(&g_paWant, on ? 1 : 0);
    Out(o, n, "golden.pdaammo %d (1 = the PDA weapon page shows the golden shotgun's shells, ammo type 1; 0 = type 5 as "
        "the original; written while the PDA is closed; [Golden] PdaAmmo keeps it)", on ? 1 : 0);
    return true;
}
void ValGoldenPdaOwned(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_wp6Owned)); }
bool RunGoldenPdaOwned(const char *arg, char *o, size_t n) {   // 0.23.49 (GS8b 3)
    const bool on = BoolArg(arg, g_wp6Owned != 0);
    InterlockedExchange(&g_wp6Owned, on ? 1 : 0);
    Out(o, n, "golden.pdaowned %d (1 = the PDA lists the golden shotgun while it is in a slot, also without the unlock; 0 = "
        "only once unlocked; [Golden] PdaOwned keeps it)", on ? 1 : 0);
    return true;
}
void ValGoldenGiveAmmo(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_gaMode)); }
bool RunGoldenGiveAmmo(const char *arg, char *o, size_t n) {   // 0.23.49 (GS8b 1)
    if (!arg || !*arg) {
        Out(o, n, "golden.giveammo %ld (0 off, 1 an empty shotgun reserve gets MaxAmmo(1), 2 filled at every give)",
            static_cast<LONG>(g_gaMode));
        return true;
    }
    long mode = atol(arg);
    mode = mode < 0 ? 0 : (mode > 2 ? 2 : mode);
    InterlockedExchange(&g_gaMode, mode);
    IniKeepInt("Golden", "GiveAmmo", mode);
    Log(1, "[Golden] golden.giveammo %ld ([Golden] GiveAmmo written)", mode);
    Out(o, n, "golden.giveammo %ld (0 off, 1 an empty shotgun reserve gets MaxAmmo(1), 2 filled at every give of the golden "
        "shotgun; [Golden] GiveAmmo written to TruMenu.ini)", mode);
    return true;
}

// ---- 0.23.49 (GS8b 4, B5; owner decision E25 open, start value "on, switchable", description text 1244 for now) ----
// The PDA inventory list g_pda 3384 ('view inventory' -> weapons -> A; reachable since g_pda B+ / PD3 2026-12-08). Draft
// GS8-A (work/gs8a_0612/TruMenu_Golden.cpp, section "PDA inventory list"), words checked on the installed g_pda
// (snapshot 2026-12-08 01:36: work/gs8_0612/gs8_drm_words.py, 3384 32 / 0). f8 (+0x8b4) adds rows 1 .. 7 (the 7th only
// when larabase f39 says so, its jump +0x0acc lands on +0x0afc); behind the 7th call 18 empty line markers 117 .. 134
// (+0x0afc .. +0x0b40). The 8th call (label +296 = text 5240, index 8; f9's case 8 shows +296 / +304 = text 1244, the
// shotgun's description - E25 "1244 for now" is the file's own value) is 7 words, operands copied from the 7th call in
// memory. [Golden] PdaPage2 (golden.pda2); the same offer rule as the weapon page (GoldenPdaOffered).
const DWORD kWp8Script = 3384, kWp8At = 0x0afc, kWp8Op65 = 0x0ae4, kWp8Op68 = 0x0af4;
const S5Word kWp8Seventh[] = {{0x0acc, 0x6400000b}, {0x0ad8, 0x0f000118}, {0x0adc, 0x0f000020}, {0x0ae0, 0x65000000},
                              {0x0ae8, 0x00000073}, {0x0aec, 0x03000007}, {0x0af0, 0x68000000}, {0x0af8, 0x00000074},
                              {0x1018, 0x03000008}, {0x1044, 0x0f000128}, {0x1058, 0x0f000130}};
const DWORD kWp8Marks[7] = {0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b};
volatile LONG g_wp8Want = 1, g_wp8On = 0;
DWORD g_wp8Data = 0, g_wp8Tick = 0;
int g_wp8Refused = 0;
bool Wp8Words(DWORD data, DWORD *ours) {
    for (const S5Word &w : kWp8Seventh) {
        DWORD v = 0;
        if (!ReadDword(data + w.off, &v) || v != w.value) return false;
    }
    DWORD op65 = 0, op68 = 0;
    if (!ReadDword(data + kWp8Op65, &op65) || !op65 || !ReadDword(data + kWp8Op68, &op68) || !op68) return false;
    const DWORD eighth[7] = {0x0f000128, 0x0f000020, 0x65000000, op65, 0x03000008, 0x68000000, op68};
    memcpy(ours, eighth, sizeof(eighth));
    return true;
}
// 0 = the original markers, 1 = our 8th call, -1 = other words (refused)
int Wp8State(DWORD data, const DWORD *ours) {
    for (DWORD i = 7; i < 18; ++i) {
        DWORD v = 0;
        if (!ReadDword(data + kWp8At + 4 * i, &v) || v != 0x75 + i) return -1;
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
// game thread, once a second, only while the PDA cannot be open (as Wp6Tick)
void Wp8Tick() {
    const DWORD now = GetTickCount();
    if (g_wp8Tick && now - g_wp8Tick < 1000) return;
    g_wp8Tick = now ? now : 1;
    char why[64];
    if (!S5PdaSafe(why, sizeof(why))) return;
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
    const bool want = g_wp8Want && GoldenPdaOffered() && !(CosDoppelFlag() && !g_dpad);
    if ((st == 1) == want) return;
    if (!WriteBytes(data + kWp8At, want ? ours : kWp8Marks, sizeof(kWp8Marks))) { Wp8Refuse("write failed"); return; }
    InterlockedExchange(&g_wp8On, want ? 1 : 0);
    Log(1, "[Golden] PDA inventory list (g_pda 3384 f8 +0x%lx): %s", kWp8At,
        want ? "8th entry written (label +296 = text 5240, index 8, description +304 = text 1244, operands of the 7th call)" :
               "back to seven entries (line markers 117 .. 123)");
}
void ValGoldenPda2(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_wp8Want)); }
bool RunGoldenPda2(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_wp8Want != 0);
    InterlockedExchange(&g_wp8Want, on ? 1 : 0);
    Out(o, n, "golden.pda2 %d (1 = 'view inventory' -> weapons lists the golden shotgun as entry 8 once it is offered; "
        "written while the PDA is closed; [Golden] PdaPage2 keeps it)", on ? 1 : 0);
    return true;
}

// ---- 0.23.26 (GS8 B6; workspace docs\Befund-GS8-0612.md, docs\Befund-GS8A-0612.md, docs\Befund-GS8-0912.md) ----
// The loading screen's weapon menu (generalbank 8:6). The loading-screen manager [0xa13f4c] (made once by 0x4ccce0:
// vtable 0x847ce8, +8 = class id GlobalInfo+0xdc = 6) creates an instance only while its handle +4 is 0 (open 0x4c52c0);
// 8:6 f4 calls stdscreenmgr f1 = close 0x4bdd20 = destroy 0x4c7c40 at the end of its fade-out, so every loading screen
// after a closed one is a new instance whose member construction builds the uimenu +476 list (0x4ca180) from the init
// words of the resident section 8:6: count +0xed2c, packed list +0xed30 ({u32 n, u32 ptr, u16 name}, 12 bytes; names
// 353 .. 357). Sub-module Unlock, golden.loadmenu / [Golden] LoadMenu (owner 2026-12-09, E18 "yes, once unlocked"):
// once unlocked (bit 219 or [Golden] Unlocked) +0xed30 points to TruMenu's list 353 .. 357, 16896 (16896 = the golden
// item m55 +504) and the count is 6; 8:6 f5 then writes object id 884 to [0xe7f204] when it is chosen. Sub-module Port,
// golden.loadrows / [Golden] LoadMenuRows6 (owner 2026-12-09, E23 "the TU counts here for the port, so 6; a fix"): the
// rows word +0xed20 = 6 as in the TU (PC 5); the data step comes later, an exe / generalbank that has 6 already is taken
// as it is. The label binding of the golden item: path +0x10cfc [16897, 363] and count +0xeda4 = 1 (PFX data); an old
// generalbank with the TU name 16417 and 0 gets both as the port fallback, put back when switched off (never back to
// 16417 when the file has 16897). Memory only, every word checked; a loading screen that stays open keeps its list.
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
            kLmPath = 0x10cfc;
const DWORD kLmPathTu = 0x016b4021, kLmPathPc = 0x016b4201, kLmRowsTu = 6, kGoldenObjectId = 884;
const WORD kLmNames[6] = {353, 354, 355, 356, 357, 16896};
DWORD g_lmList[18] = {};                     // 6 x {n = 1, ptr -> name, name}; built once
volatile LONG g_lmWant = 1, g_lrWant = 1, g_lmOn = 0, g_lrOn = 0;
int g_lmOk = -1, g_lmRefused = 0;
DWORD g_lmTick = 0, g_lmData = 0, g_lmRowsOrig = 5;
bool g_lmFallback = false;                   // the path / binding were written by us (old generalbank)
DWORD g_lsHandle = 0, g_lsBuilds = 0, g_lsChoiceAtNew = 0;
int g_lsState = -1;                          // -1 not checked, 0 manager not as expected, 1 watching
bool LmWordIs(DWORD at, DWORD value) {
    DWORD v = 0;
    return ReadDword(at, &v) && v == value;
}
bool LmCheck() {
    if (g_lmOk >= 0) return g_lmOk == 1;
    for (const ChCheck &k : kLmChecks) {
        if (HexBytesAt(k.at, k.hex)) continue;
        g_lmOk = 0;
        Log(0, "[Golden] loading screen: code differs at 0x%08lx - golden.loadmenu / golden.loadrows off", k.at);
        return false;
    }
    g_lmOk = 1;
    Log(1, "[Golden] loading screen: %d byte checks ok (manager 0x%08lx, menu list 0x4ca180)",
        static_cast<int>(_countof(kLmChecks)), kLsManager);
    return true;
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
        if (!LmWordIs(e, 1) || !LmWordIs(e + 4, e + 8) || !LmWordIs(e + 8, 353 + i)) return false;
    }
    return LmWordIs(list + 60, 0);
}
// fixed context words of the menu init and the golden item's binding (pointers resolved in memory)
bool LmContextOk(DWORD data) {
    return LmWordIs(data + 0xed1c, 1) && LmWordIs(data + 0xed24, 1) && LmWordIs(data + 0xed28, 0) &&
           LmWordIs(data + 0xeda0, data + kLmBind) && LmWordIs(data + 0xeda8, data + 0x10cf0) &&
           LmWordIs(data + 0x10cf0, 0xffffffff) && LmWordIs(data + 0x10cf4, 2) &&
           LmWordIs(data + 0x10cf8, data + kLmPath) && LmOrigListOk(data);
}
struct LmWords { DWORD rows, count, list, bind, path; };
bool LmRead(DWORD data, LmWords *w) {
    return ReadDword(data + kLmRows, &w->rows) && ReadDword(data + kLmCount, &w->count) &&
           ReadDword(data + kLmList, &w->list) && ReadDword(data + kLmBind, &w->bind) && ReadDword(data + kLmPath, &w->path);
}
bool LmBindPc(const LmWords &w) { return w.path == kLmPathPc && w.bind == 1; }
bool LmBindOld(const LmWords &w) { return w.path == kLmPathTu && w.bind == 0; }
// list state: 0 = the original 5 entries, 1 = ours, -1 = other words (refused); rows 5 or 6 either way
int LmState(DWORD data, LmWords *w) {
    if (!LmContextOk(data) || !LmRead(data, w)) return -1;
    if (w->rows != 5 && w->rows != kLmRowsTu) return -1;
    const bool orig = w->count == 5 && w->list == data + kLmOrigList && (LmBindPc(*w) || LmBindOld(*w));
    const bool ours = w->count == 6 && w->list == reinterpret_cast<DWORD>(&g_lmList[0]) && LmBindPc(*w);
    return ours ? 1 : (orig ? 0 : -1);
}
void LmRefuse(const char *why) {
    if (g_lmRefused++) return;
    Log(0, "[Golden] loading-screen menu (generalbank 8:6): %s - nothing written", why);
}
// order: on = list first, then the count (a count of 6 never meets the 5-entry list); off = count first
bool LmWriteList(DWORD data, bool on, const LmWords &w) {
    const DWORD count = on ? 6 : 5, list = on ? reinterpret_cast<DWORD>(&g_lmList[0]) : data + kLmOrigList;
    if (on) {
        if (LmBindOld(w)) {                  // port fallback: an old generalbank without the PFX words
            const DWORD path = kLmPathPc, bind = 1;
            if (!WriteBytes(data + kLmPath, &path, 4) || !WriteBytes(data + kLmBind, &bind, 4)) return false;
            g_lmFallback = true;
        }
        return WriteBytes(data + kLmList, &list, 4) && WriteBytes(data + kLmCount, &count, 4);
    }
    if (!WriteBytes(data + kLmCount, &count, 4) || !WriteBytes(data + kLmList, &list, 4)) return false;
    if (!g_lmFallback) return true;          // never back to 16417 when the file has 16897
    const DWORD path = kLmPathTu, bind = 0;
    g_lmFallback = false;
    return WriteBytes(data + kLmBind, &bind, 4) && WriteBytes(data + kLmPath, &path, 4);
}
// a new section copy (first sight, or the generalbank was loaded again): its rows word is the file's value
void LmNewSection(DWORD data, int st, const LmWords &w) {
    if (data == g_lmData) return;
    g_lmData = data;
    g_lmFallback = false;
    g_lmRowsOrig = w.rows;
    Log(1, "[Golden] loading-screen menu: script 8:%lu section 0x%08lx, %s, rows %lu; golden label binding %s", kLmScript,
        data, st ? "6 entries (ours)" : "5 entries (original)", w.rows,
        LmBindPc(w) ? "[16897, 363] / 1 (PFX data)" : "[16417, 363] / 0 (old generalbank: port fallback when on)");
}
void LmRowsApply(DWORD data, const LmWords &w) {
    const DWORD rows = g_lrWant ? kLmRowsTu : g_lmRowsOrig;
    InterlockedExchange(&g_lrOn, w.rows == kLmRowsTu ? 1 : 0);
    if (w.rows == rows) return;
    if (!WriteBytes(data + kLmRows, &rows, 4)) { LmRefuse("rows write failed"); return; }
    InterlockedExchange(&g_lrOn, rows == kLmRowsTu ? 1 : 0);
    Log(1, "[Golden] loading-screen menu (8:6 +0xed20): rows %lu -> %lu (%s)", w.rows, rows,
        rows == kLmRowsTu ? "TU value, port fix E23" : "the file's value");
}
// game thread (GoldenTick), once a second; also outside a level (a loading screen from the main menu)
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
    LmNewSection(data, st, w);
    LmRowsApply(data, w);
    InterlockedExchange(&g_lmOn, st);
    LiApply(data, st == 1);                  // 0.23.50 (GS8c): the picture words follow our list
    const bool want = g_lmWant && (RewardBit(kGoldenIndex) == 1 || g_goldenUnlocked);
    if ((st == 1) == want) return;
    LmBuildList();
    if (!LmWriteList(data, want, w)) { LmRefuse("write failed"); return; }
    InterlockedExchange(&g_lmOn, want ? 1 : 0);
    Log(1, "[Golden] loading-screen menu (8:6 +0xed2c / +0xed30%s): %s - %s", g_lmFallback ? " / +0xeda4 / +0x10cfc port "
        "fallback" : "", want ? "6 entries, golden shotgun 6th (item 16896)" : "back to 5 entries",
        g_lsHandle ? "a loading screen is open now and keeps its list; the next new one shows it" :
                     "the next loading screen shows it");
}
// the loading-screen instance (read only, every frame): every change of [[0xa13f4c]+4] with the build count and
// [0xe7f204] (the chosen start weapon, 884 = wp_dlc_gold_shotgun) - the live evidence of "new instance per screen"
bool LsManager(DWORD *manager) {
    DWORD vt = 0, cls = 0;
    return ReadDword(kLsManager, manager) && *manager && ReadDword(*manager, &vt) && vt == kLsManagerVt &&
           ReadDword(*manager + 8, &cls) && cls == kLmScript;
}
void LsNoteEnd(DWORD choice) {
    Log(1, "[Golden] loading screen ended, [0xe7f204] %lu -> %lu%s", g_lsChoiceAtNew, choice,
        choice == g_lsChoiceAtNew ? " (unchanged)" : (choice == kGoldenObjectId ? " = the golden shotgun chosen" :
                                                                                  " (another weapon chosen)"));
}
void LsWatchTick() {
    DWORD manager = 0, handle = 0, choice = 0;
    if (g_lmOk != 1) return;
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
    Log(1, "[Golden] loading screen 8:6: instance handle 0x%08lx -> 0x%08lx (%s, build #%lu of this run); menu words %s, "
           "rows %s; [0xe7f204] = %lu%s", g_lsHandle, handle, handle ? (g_lsHandle ? "replaced" : "NEW instance - its "
           "menu list is built now") : "destroyed", g_lsBuilds, g_lmOn == 1 ? "ours (6)" : "original (5)",
        g_lrOn == 1 ? "6" : "5", choice, choice == kGoldenObjectId ? " (wp_dlc_gold_shotgun)" : "");
    if (handle && !g_lsHandle) g_lsChoiceAtNew = choice;
    if (!handle && g_lsHandle) LsNoteEnd(choice);
    g_lsHandle = handle;
}

// ---- 0.23.50 (GS8c; workspace docs\Befund-GS8b-1012.md section GS8c) ----
// The picture of loading-screen entry 6. The weapon pictures of 8:6 are uibitmap members (class 8:86, init: position
// 0.46 / 0.48, size 0.2 x 0.2, colour 0x00ffffff = invisible, the middle pointer = the picture name): m66 +608
// loading_rifle, m67 +616 loading_shotgun, m68 +624 loading_speargun, m69 +632 loading_uzi, m70 +640 loading_rifle
// (a second copy), m71 +648 loading_tranq. The menu items (8:88) hold no picture: 8:6 f13 (gain focus) / f14 (lose
// focus) ask every item (8:88 f14 -> 8:94 f0) and play one colour timeline (8:83 f13) per item whose path is
// [picture, 305] with the keys 0 -> 0.25 s 0x00ffffff -> 0xffffffff (f13) or back (f14). Fifteen items have such a
// block; the golden item m55 (+504, name 16896) has none - so entry 6 shows no picture. Item m59 (+536, name 368) has
// a block (f13 +0x12f8 .. +0x1328 timeline m135 +1220, f14 +0x1adc .. +0x1b0c timeline m136 +1228, both [380 = m70,
// 305]) but is not in the packed list (5 entries 353 .. 357 / ours with 16896), so it never takes the focus. Sub-module
// Unlock, golden.loadimage / [Golden] LoadoutImage: the item operand of both m59 blocks becomes m55 (0x0f000218 ->
// 0x0f0001f8) and the picture name pointer of m70 (init +0xf41c) points to m67's name loading_shotgun (+0x11200), so
// the golden entry fades in its own bitmap m70 with the shotgun picture (the fallback); mode 1 then sets m70's texture
// (0.23.80: replaced by the picture name pda_gold_shotgun, see below) to 7036 (the HUD symbol of the golden shotgun, 128 x 64) when it is in the texture hash, size 0.2 x 0.1 (2 : 1 as the
// texture). Memory only, every word and context word checked, written only while no loading screen is open (the name
// is read when the instance is built). 0 = off (the original words), 2 = the shotgun picture only.
const DWORD kLiF13Item = 0x12fc, kLiF14Item = 0x1ae0, kLiName70 = 0xf41c, kLiNameShotgun = 0x11200,
            kLiNameRifle2 = 0x11240;
const DWORD kLiItemM59 = 0x0f000218, kLiItemM55 = 0x0f0001f8;
// 0.23.80 (TMB3 GSF1; workspace docs\Befund-GSI1-1213.md 2.3, docs\Befund-TMB3-1213.md): mode 1 = the golden shotgun's own
// picture. m70's name pointer (+0xf41c) -> TruMenu's string kLiGoldName "pda_gold_shotgun" (an absolute pointer; the
// PDA picture of pack10, 480 x 185, the only picture of the golden shotgun in any source - GSI1 imgrecords), m70's size
// (init words +0xf408 / +0xf40c, 0.2 / 0.2 as the five other pictures) -> [Golden] LoadoutImageSizeX / SizeY in
// thousandths (default 240 x 165 = 480 : 185 in the same box; 0 = keep 0.2). Guard ([Golden] LoadoutImageFileCheck=1):
// the file mods\image\pda_gold_shotgun.raw next to tru.exe (tools/dlc_media_build.py copies image\ of all packs into the
// mods tree), else the shotgun's picture with one log line. The pointer leads into TruMenu.asi: every way out writes the
// original words back (mode 0, list back to 5, DLL unload in GoldenShutdown). The 0.23.50 texture 7036 way is gone - it
// never took (no six bitmaps at [handle+0xc], GSI1 2.1). TODO: not seen live yet - that the game finds the file while
// the loading screen is built from the main menu / another part, and the size values (log lines below show both).
const char kLiGoldName[] = "pda_gold_shotgun";
const DWORD kLiSizeX = 0xf408, kLiSizeY = 0xf40c, kLiSizeOrig = 0x3e4ccccd;   // 0.2f
const char kLiGoldFile[] = "mods\\image\\pda_gold_shotgun.raw";
struct LiWord { DWORD at, value; };
// context words of the two m59 blocks (op09 / op65 / op06 / op64 around the item, the timeline operand) and of the
// pictures: both timelines of m59 drive m70 (path [380, 305]), the two name strings
const LiWord kLiContext[] = {
    {0x12f8, 0x09000070}, {0x1300, 0x65000000}, {0x1308, 0x09000070}, {0x1318, 0x0600006c}, {0x131c, 0x64000004},
    {0x1324, 0x0f0004c4},
    {0x1adc, 0x09000070}, {0x1ae4, 0x65000000}, {0x1aec, 0x09000070}, {0x1afc, 0x0600006c}, {0x1b00, 0x64000004},
    {0x1b08, 0x0f0004cc},
    {0x10b18, 0x0131017c}, {0x10b28, 0x0131017c},
    {0x11200, 0x64616f6c}, {0x11204, 0x5f676e69}, {0x11208, 0x746f6873}, {0x1120c, 0x006e7567},   // loading_shotgun
    {0x11240, 0x64616f6c}, {0x11244, 0x5f676e69}, {0x11248, 0x6c666972}, {0x1124c, 0x00000065},   // loading_rifle
};
volatile LONG g_liMode = 1, g_liOn = 0;      // [Golden] LoadoutImage; words ours (1) / original (0) / refused (-1)
volatile LONG g_liSizeX = 240, g_liSizeY = 165, g_liFileCheck = 1;   // 0.23.80 (GSF1): [Golden] LoadoutImageSize* / FileCheck
DWORD g_liData = 0;
int g_liRefused = 0, g_liGoldFile = -1;      // 0.23.80: the file - -1 not looked, 0 missing, 1 there
char g_liPicNote[120] = "";                  // 0.23.80: the last write (name, size)
bool LiContextOk(DWORD data) {
    for (const LiWord &k : kLiContext) {
        if (!LmWordIs(data + k.at, k.value)) return false;
    }
    return LmWordIs(data + 0xf418, data + 0x116e0) && LmWordIs(data + 0xf420, data + 0x10ed0);
}
DWORD LiGoldPtr() { return reinterpret_cast<DWORD>(kLiGoldName); }
// 1 = ours (m55 operands, m70 = loading_shotgun or TruMenu's golden name), 0 = original, -1 = other words
int LiState(DWORD data) {
    if (!LiContextOk(data)) return -1;
    const bool orig = LmWordIs(data + kLiF13Item, kLiItemM59) && LmWordIs(data + kLiF14Item, kLiItemM59) &&
                      LmWordIs(data + kLiName70, data + kLiNameRifle2);
    const bool ours = LmWordIs(data + kLiF13Item, kLiItemM55) && LmWordIs(data + kLiF14Item, kLiItemM55) &&
                      (LmWordIs(data + kLiName70, data + kLiNameShotgun) || LmWordIs(data + kLiName70, LiGoldPtr()));
    return ours ? 1 : (orig ? 0 : -1);
}
// 0.23.80 (GSF1): the golden picture file next to tru.exe, looked once per start ([Golden] LoadoutImageFileCheck=0: trusted)
bool LiGoldOk() {
    if (!g_liFileCheck) return true;
    if (g_liGoldFile < 0) {
        char path[MAX_PATH] = "";
        TmGameFile(kLiGoldFile, path, sizeof(path));
        const DWORD a = path[0] ? GetFileAttributesA(path) : INVALID_FILE_ATTRIBUTES;
        g_liGoldFile = (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) ? 1 : 0;
        Log(g_liGoldFile ? 1 : 0, "[Golden] loading-screen picture (GSF1): %s %s - mode 1 %s", kLiGoldFile,
            g_liGoldFile ? "found" : "MISSING", g_liGoldFile ? "shows the golden shotgun's picture (pda_gold_shotgun)"
                                                             : "falls back to the shotgun's picture (loading_shotgun)");
    }
    return g_liGoldFile == 1;
}
DWORD LiFloatWord(LONG thousandths) {
    const float f = static_cast<float>(thousandths) / 1000.0f;
    DWORD w = 0;
    memcpy(&w, &f, 4);
    return w;
}
// the words wanted now: on (the m55 operands), the m70 name pointer, the m70 size (0.2 unless the golden picture is sized)
struct LiWant { bool on, gold; DWORD name, sx, sy; };
LiWant LiWanted(DWORD data, bool listOurs) {
    LiWant w = {};
    w.on = g_liMode != 0 && listOurs;
    w.gold = w.on && g_liMode == 1 && LiGoldOk();
    w.name = !w.on ? data + kLiNameRifle2 : (w.gold ? LiGoldPtr() : data + kLiNameShotgun);
    const bool sized = w.gold && g_liSizeX > 0 && g_liSizeY > 0;
    w.sx = sized ? LiFloatWord(g_liSizeX) : kLiSizeOrig;
    w.sy = sized ? LiFloatWord(g_liSizeY) : kLiSizeOrig;
    return w;
}
// the size words may be written only while they hold the original 0.2 or the value this module wrote last
DWORD g_liSizeOurs[2] = {kLiSizeOrig, kLiSizeOrig};
bool LiSizeOk(DWORD data) {
    DWORD x = 0, y = 0;
    return ReadDword(data + kLiSizeX, &x) && ReadDword(data + kLiSizeY, &y) &&
           (x == kLiSizeOrig || x == g_liSizeOurs[0]) && (y == kLiSizeOrig || y == g_liSizeOurs[1]);
}
bool LiIs(DWORD data, const LiWant &w, bool sizeToo) {
    const DWORD item = w.on ? kLiItemM55 : kLiItemM59;
    const bool words = LmWordIs(data + kLiName70, w.name) && LmWordIs(data + kLiF13Item, item) &&
                       LmWordIs(data + kLiF14Item, item);
    return words && (!sizeToo || (LmWordIs(data + kLiSizeX, w.sx) && LmWordIs(data + kLiSizeY, w.sy)));
}
// sized = the size words were written (else they hold other words and stay)
bool LiWrite(DWORD data, const LiWant &w, bool *sized) {
    const DWORD item = w.on ? kLiItemM55 : kLiItemM59;
    *sized = LiSizeOk(data);
    if (*sized) {
        if (!WriteBytes(data + kLiSizeX, &w.sx, 4) || !WriteBytes(data + kLiSizeY, &w.sy, 4)) return false;
        g_liSizeOurs[0] = w.sx;
        g_liSizeOurs[1] = w.sy;
    }
    return WriteBytes(data + kLiName70, &w.name, 4) && WriteBytes(data + kLiF13Item, &item, 4) &&
           WriteBytes(data + kLiF14Item, &item, 4);
}
void LiNote(const LiWant &w, bool sized) {
    if (!w.on) Out(g_liPicNote, sizeof(g_liPicNote), "original words (m59 block, m70 loading_rifle, size 0.2 x 0.2)");
    else if (w.gold && w.sx != kLiSizeOrig)
        Out(g_liPicNote, sizeof(g_liPicNote), "entry 6 fades in m70 = pda_gold_shotgun, size %.3f x %.3f%s",
            g_liSizeX / 1000.0, g_liSizeY / 1000.0, sized ? "" : " (size words not ours - kept)");
    else Out(g_liPicNote, sizeof(g_liPicNote), "entry 6 fades in m70 = %s, size 0.2 x 0.2%s",
             w.gold ? "pda_gold_shotgun" : "loading_shotgun", sized ? "" : " (size words not ours - kept)");
}
// game thread, from LmTick (once a second, also from pollTick): the words follow the mode and the golden list
void LiApply(DWORD data, bool listOurs) {
    if (data != g_liData) {                  // a new section copy holds the file's words
        g_liData = data;
        g_liRefused = 0;
        g_liSizeOurs[0] = g_liSizeOurs[1] = kLiSizeOrig;
    }
    const int st = LiState(data);
    if (st < 0) {
        InterlockedExchange(&g_liOn, -1);
        if (!g_liRefused++)
            Log(0, "[Golden] loading-screen picture (8:6 f13 +0x12fc / f14 +0x1ae0 / m70 +0xf41c): words are neither the "
                   "original nor ours - nothing written (GS8c)");
        return;
    }
    InterlockedExchange(&g_liOn, st);
    const LiWant w = LiWanted(data, listOurs);
    if (LiIs(data, w, LiSizeOk(data)) || g_lsHandle) return;   // a loading screen open: its pictures are built, wait
    bool sized = false;
    if (!LiWrite(data, w, &sized)) { Log(0, "[Golden] loading-screen picture: write failed (GSF1)"); return; }
    InterlockedExchange(&g_liOn, w.on ? 1 : 0);
    LiNote(w, sized);
    Log(1, "[Golden] loading-screen picture (8:6 f13 +0x12fc, f14 +0x1ae0, m70 name +0xf41c, size +0xf408 / +0xf40c): %s "
           "(GSF1, mode %ld)", g_liPicNote, static_cast<LONG>(g_liMode));
}
// 0.23.80 (GSF1): DLL unload - m70's name may point into TruMenu.asi: the original words back (loading screen open or not)
void LiRestore(const char *why) {
    const DWORD data = g_liData;
    if (!data || LiState(data) != 1) return;
    LiWant w = {};
    w.name = data + kLiNameRifle2;
    w.sx = w.sy = kLiSizeOrig;
    bool sized = false;
    const bool ok = LiWrite(data, w, &sized);
    Log(ok ? 1 : 0, "[Golden] loading-screen picture: original words back (%s)%s", why, ok ? "" : " - write FAILED");
}
void ValGoldenLoadImage(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_liMode)); }
bool RunGoldenLoadImage(const char *arg, char *o, size_t n) {   // 0.23.50 (GS8c)
    if (!arg || !arg[0]) {
        Out(o, n, "golden.loadimage %ld (0 off, 1 the golden shotgun's picture pda_gold_shotgun if %s is there else the "
            "shotgun's, 2 the shotgun's picture); file %s; words %s, last write: %s", static_cast<LONG>(g_liMode),
            kLiGoldFile, g_liGoldFile < 0 ? "not looked yet" : (g_liGoldFile ? "there" : "missing"), g_liOn == 1 ? "ours" :
            (g_liOn < 0 ? "refused" : "original"), g_liPicNote[0] ? g_liPicNote : "-");
        return true;
    }
    LONG mode = atol(arg);
    mode = mode < 0 ? 0 : (mode > 2 ? 2 : mode);
    InterlockedExchange(&g_liMode, mode);
    IniKeepInt("Golden", "LoadoutImage", mode);
    Log(1, "[Golden] golden.loadimage %ld ([Golden] LoadoutImage written)", mode);
    Out(o, n, "golden.loadimage %ld (0 off, 1 the golden shotgun's picture if the file is there else the shotgun's, 2 the "
        "shotgun's picture; written within a second while no loading screen is open, the next one shows it)", mode);
    return true;
}
// 0.23.80 (GSF1): size of the golden picture (thousandths of the screen; 0 = 0.2 as the other pictures)
void ValGoldenLoadImgSize(char *o, size_t n) {
    Out(o, n, "%ld %ld", static_cast<LONG>(g_liSizeX), static_cast<LONG>(g_liSizeY));
}
LONG LiClampSize(LONG v) { return v < 0 ? 0 : (v > 1000 ? 1000 : v); }
bool RunGoldenLoadImgSize(const char *arg, char *o, size_t n) {
    if (!arg || !arg[0]) {
        Out(o, n, "golden.loadimgsize %ld %ld (thousandths, x y; 0 = 0.2 as the other pictures; the picture is 480 x 185)",
            static_cast<LONG>(g_liSizeX), static_cast<LONG>(g_liSizeY));
        return true;
    }
    char *end = nullptr;
    const LONG x = LiClampSize(strtol(arg, &end, 10));
    const LONG y = (end && *end) ? LiClampSize(strtol(end, nullptr, 10)) : x;
    InterlockedExchange(&g_liSizeX, x);
    InterlockedExchange(&g_liSizeY, y);
    IniKeepInt("Golden", "LoadoutImageSizeX", x);
    IniKeepInt("Golden", "LoadoutImageSizeY", y);
    Log(1, "[Golden] golden.loadimgsize %ld %ld ([Golden] LoadoutImageSizeX / SizeY)", x, y);
    Out(o, n, "golden.loadimgsize %ld %ld (written within a second while no loading screen is open; the next one shows it)",
        x, y);
    return true;
}
void ValGoldenLoadImgCheck(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_liFileCheck)); }
bool RunGoldenLoadImgCheck(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_liFileCheck != 0);
    InterlockedExchange(&g_liFileCheck, on ? 1 : 0);
    g_liGoldFile = -1;                       // look again
    IniKeepInt("Golden", "LoadoutImageFileCheck", on ? 1 : 0);
    Out(o, n, "golden.loadimgcheck %d (1 = the golden picture only when %s is there, 0 = trust that the game finds it)",
        on ? 1 : 0, kLiGoldFile);
    return true;
}
// 0.23.80 (TMB3 GSF1 / GSW1, workspace docs\Befund-GSI1-1213.md 3.3): while the world stands (main menu, loading screen,
// pause) the core calls pollTick instead of GoldenTick - LmTick / LsWatchTick run from there too, so the 6-entry list is
// in the section before the first loading screen after the main menu (GSW1: level.start from the main menu offered 5
// entries; the first Golden line came after the loading screen). [Golden] LoadMenuPoll=0 = only from GoldenTick (0.23.79).
volatile LONG g_lpWant = 1;
bool g_lpLogged = false;
void GoldenPollTick() {
    if (!g_lpWant) return;
    const LONG was = g_lmOn;
    LmTick();
    LsWatchTick();
    if (g_lpLogged || was == 1 || g_lmOn != 1) return;
    g_lpLogged = true;
    Log(1, "[Golden] loading-screen menu written from pollTick (world stands: main menu / loading screen / pause) - GSW1, "
           "line once per start");
}
void ValGoldenLoadPoll(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_lpWant)); }
bool RunGoldenLoadPoll(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_lpWant != 0);
    InterlockedExchange(&g_lpWant, on ? 1 : 0);
    IniKeepInt("Golden", "LoadMenuPoll", on ? 1 : 0);
    Out(o, n, "golden.loadpoll %d (1 = the loading-screen list / picture words are kept also while the world stands - main "
        "menu, loading screen; 0 = only while the game runs, as 0.23.79)", on ? 1 : 0);
    return true;
}
void ValGoldenLoadMenu(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_lmWant)); }
bool RunGoldenLoadMenu(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_lmWant != 0);
    InterlockedExchange(&g_lmWant, on ? 1 : 0);
    Out(o, n, "golden.loadmenu %d (1 = once unlocked the loading screen's weapon menu lists the golden shotgun as entry 6; "
        "written within a second, used by the next loading screen; [Golden] LoadMenu keeps it)", on ? 1 : 0);
    return true;
}
void ValGoldenLoadRows(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_lrWant)); }
bool RunGoldenLoadRows(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_lrWant != 0);
    InterlockedExchange(&g_lrWant, on ? 1 : 0);
    Out(o, n, "golden.loadrows %d (1 = rows word 8:6 +0xed20 = 6 as in the TU, port fix; 0 = the file's value; written "
        "within a second; [Golden] LoadMenuRows6 keeps it)", on ? 1 : 0);
    return true;
}
void ValGoldenLoadState(char *o, size_t n) {
    DWORD manager = 0, choice = 0;
    ReadDword(kLsChoice, &choice);
    Out(o, n, "checks %s, section 0x%08lx, menu %s, rows %s (file %lu)%s, manager %s, handle 0x%08lx, builds %lu, "
        "[0xe7f204] = %lu", g_lmOk > 0 ? "ok" : (g_lmOk < 0 ? "not run yet" : "FAILED"), g_lmData,
        g_lmOn == 1 ? "ours (6)" : "original (5)", g_lrOn == 1 ? "6" : "5", g_lmRowsOrig,
        g_lmFallback ? ", label binding port fallback" : "", LsManager(&manager) ? "ok" : "-", g_lsHandle, g_lsBuilds, choice);
}

// ---- 0.23.2 (GR1, owner 2026-12-07 19:47): golden.reset - the reset in one button ----
// Before it took three commands (weapon.take wp_dlc_gold_shotgun, golden.unlocked 0, reward.reset 219; owner live
// 2026-12-06: the relic prompts again, screen 23339 comes once at the pickup - the owner's workspace status page 6).
// golden.reset (game thread) calls the core items through ItemRunNow, it does not copy them (weapon.take = module plan
// Weapons, reward.reset = Rewards):
//   guard  a level with Lara, main state 1, no costume switch (GoldenPauseWhy), no world pause (stream flags 0x1000),
//          no in-game pause (pause byte 6), no cinematic, [Cheat] Experimental=1 - else nothing is changed
//   1. the golden shotgun in a slot -> weapon.take (the game's slot clear 0x6f5a10); refused / failed -> stop here
//   2. [Golden] Unlocked = 0 (TruMenu.ini) and "declined" = 0, as golden.unlocked 0
//   3. only in DLC 1 (unit-list group of the current unit): reward.reset 219 (bit, counters, the dead bit and the saved
//      blocks of intro 9475, then cp.reload). Outside DLC 1 skipped: the bit and counters are the DLC 1 relic's, and
//      reward.reset finds the dead bit / saved blocks by the intro id alone (no unit test) - in another game part's
//      save 9475 is not the relic, and the reload would throw away the progress since the checkpoint for nothing.
//   end  reward bit 219 still set (step 3 skipped or failed) -> "declined" = 1, so the module does not give it back.
// After the reload one check: the checkpoint's snapshot can hold the weapon (inventory +0x34c, workspace
// docs\Befund-GS8A-0612.md 4.3) - back in a slot -> weapon.take once more; each case one [Golden] line.
struct GrState {
    bool armed, sawPause;                    // armed by step 3; the reload's pause seen (GoldenTick)
    DWORD since;
    char last[200];
};
GrState g_gr = {};
const DWORD kGrReloadWaitMs = 15000;         // no reload pause within this time -> the check after it is dropped
bool GrBlocked(char *why, size_t n) {
    DWORD player = 0, flags = 0;
    BYTE pause = 0;
    if (!g_experimental) { Out(why, n, "experimental off ([Cheat] Experimental=0)"); return true; }
    if (GoldenPauseWhy(&player, why, n) != kGdRun) return true;
    if (ReadDword(kStreamFlags, &flags) && (flags & 0x1000)) { Out(why, n, "world paused (stream flags 0x1000)"); return true; }
    if (ReadByte(kPauseStateByte, &pause) && pause == 6) { Out(why, n, "in-game pause (byte 0x%08lx = 6)", kPauseStateByte); return true; }
    if (CinematicNow()) { Out(why, n, "a cinematic plays"); return true; }
    return false;
}
// step 1 and the check after the reload: 1 = taken, 0 = none in a slot, -1 = refused / failed (o = weapon.take's answer)
int GrTake(char *o, size_t n) {
    if (!GoldenHas()) { Out(o, n, "skipped (no %s in a slot)", kGoldenWeapon); return 0; }
    char r[240];
    const bool ok = ItemRunNow("weapon.take", kGoldenWeapon, r, sizeof(r));
    Out(o, n, "%s (weapon.take: %s)", ok ? "ok" : "FAILED", r);
    return ok ? 1 : -1;
}
// step 2: as golden.unlocked 0, and the choice "declined" forgotten
void GrForget(char *o, size_t n) {
    const LONG unlocked = InterlockedExchange(&g_goldenUnlocked, 0);
    const LONG declined = InterlockedExchange(&g_goldenDeclined, 0);
    IniKeepInt("Golden", "Unlocked", 0);
    g_gd.gives = 0;
    Out(o, n, "ok ([Golden] Unlocked %ld -> 0 written, declined %ld -> 0)", unlocked, declined);
}
// step 3: true = ran (o = reward.reset's answer), false = skipped / failed (o = why)
bool GrRelic(const char *unit, bool *ran, char *o, size_t n) {
    const char *group = UnitGroupOf(unit);
    *ran = false;
    if (!group || strcmp(group, "DLC 1")) {
        Out(o, n, "skipped (unit %s is %s, not DLC 1: the relic 219 is DLC 1's - no reward.reset, no reload)",
            unit[0] ? unit : "?", group ? group : "not in the unit list");
        return true;
    }
    char r[300];
    g_gr.armed = true;                       // before the call: cp.reload may pause the next frame already
    g_gr.sawPause = false;
    g_gr.since = GetTickCount();
    *ran = ItemRunNow("reward.reset", "219", r, sizeof(r));
    if (!*ran) g_gr.armed = false;
    Out(o, n, "%s (reward.reset 219: %s)", *ran ? "ok" : "FAILED", r);
    return *ran;
}
void ValGoldenReset(char *o, size_t n) {
    Out(o, n, "%s%s", g_gr.armed ? "check after the reload pending; " : "", g_gr.last[0] ? g_gr.last : "not run yet");
}
bool RunGoldenReset(const char *, char *o, size_t n) {
    char why[120], unit[64];
    if (GrBlocked(why, sizeof(why))) {
        Out(o, n, "golden.reset: not now - %s; nothing changed", why);
        Log(1, "[Golden] golden.reset refused: %s - nothing changed", why);
        return false;
    }
    CurrentUnit(unit, sizeof(unit));
    char s1[300], s2[120], s3[400];
    if (GrTake(s1, sizeof(s1)) < 0) {
        Out(o, n, "golden.reset: 1 take %s - stopped, steps 2 / 3 not run", s1);
        Log(0, "[Golden] golden.reset in %s: 1 take %s - stopped, unlock and relic unchanged", unit, s1);
        Out(g_gr.last, sizeof(g_gr.last), "stopped at step 1 (take failed)");
        return false;
    }
    GrForget(s2, sizeof(s2));
    bool ran = false;
    const bool ok3 = GrRelic(unit, &ran, s3, sizeof(s3));
    const bool keep = RewardBit(kGoldenIndex) == 1;
    if (keep) InterlockedExchange(&g_goldenDeclined, 1);
    Log(ok3 ? 1 : 0, "[Golden] golden.reset in %s: 1 take %s; 2 unlock %s; 3 relic %s%s", unit, s1, s2, s3,
        keep ? "; reward bit 219 still set -> declined = 1 (not given back)" : "");
    Out(o, n, "golden.reset: 1 take %s; 2 unlock %s; 3 relic %s%s", s1, s2, s3,
        keep ? "; reward bit 219 still set: declined (not given back)" : "");
    Out(g_gr.last, sizeof(g_gr.last), "%s in %s, relic %s", ok3 ? "done" : "step 3 failed", unit[0] ? unit : "?",
        ran ? "reset + reload" : (ok3 ? "skipped (not DLC 1)" : "NOT reset"));
    return ok3;
}
// GoldenTick: the reload's pause (no level / loading / costume)
void GrNotePause() {
    if (g_gr.armed) g_gr.sawPause = true;
}
// GoldenTick, after the pause and the usual wait ([Golden] GiveDelayMs): the weapon back from the snapshot?
void GrAfterReload(DWORD now) {
    if (!g_gr.armed) return;
    if (!g_gr.sawPause) {
        if (now - g_gr.since < kGrReloadWaitMs) return;
        g_gr.armed = false;
        Log(0, "[Golden] golden.reset: no loading pause within %lu ms after reward.reset's cp.reload - no check after "
               "the reload (golden.state shows the slot)", kGrReloadWaitMs);
        return;
    }
    if (static_cast<LONG>(now - g_gd.settleTick) < 0) return;
    g_gr.armed = false;
    char r[300];
    const int took = GrTake(r, sizeof(r));
    if (RewardBit(kGoldenIndex) == 0) InterlockedExchange(&g_goldenDeclined, 0);   // step 2's state again
    Log(took < 0 ? 0 : 1, "[Golden] golden.reset after the reload: %s - %s", took == 0 ? "the checkpoint brought no "
        "golden shotgun back" : (took > 0 ? "the checkpoint's snapshot brought it back, taken again" : "it came back "
        "from the checkpoint and was NOT taken"), r);
    Out(g_gr.last, sizeof(g_gr.last), "done; after the reload %s", took == 0 ? "no weapon back" : (took > 0 ?
        "back from the snapshot, taken again" : "back from the snapshot, NOT taken"));
}

// ---- 0.23.3 (UX2, owner 2026-12-07 22:05; E3 = C): sub-module UnlockStyle - the look of the unlock message ----
// The UX1-A draft (work/ux1a_0612/TruMenu_Golden_Style.cpp, workspace docs\Befund-UX1-0612.md) as a sub-module of
// Golden instead of an own module: no getters, no cross-module hooks. [Golden] UnlockStyle / golden.style:
//   0 = screen 23339 corrected: the heading m1 (weapon name) centred ABOVE the sentence m2 (init words in memory)
//   1 = the game's hint popup generalbank 8:9 in its modal form (DLC 2: box top middle, "Press A to continue")
//   2 = the same popup in its top-right form (main game / DLC 1: no f99, never stops, gone after UnlockHintSec)
//   3 = screen 23339 exactly as 0.23.2 (heading under the sentence; for the photo comparison)
// A switch takes effect at the next unlock message / golden.screen (every open builds a new instance).
// 0.23.4 (GR2, owner 2026-12-07 ~22:30, decision E1 "separate"): whether it stops the game is its own switch
// [Golden] UnlockHold / golden.hold, default 1 = holds until accept (as the original), for styles 0 / 1 / 3; style 2
// (top right) never holds. Independent of hints.nofreeze and hints.unlockscreen (the core's HnSkipScreen asks UstOwner
// first; with UnlockHold=0 the module asks the core for the 0x78bb0a hook through g_hnUnlockWant). UnlockHold=0: the
// world runs and hints.autohide closes it (23339: UsAutoHide calls vt 3; the style-1 popup: UstTick sets its node
// time, the core's HaPopupTick leaves our node alone). 0.23.3's [Golden] UnlockPauseBy (golden.style.pause) is gone:
// without an UnlockHold key ReadOptions takes the old keys once per start (UstHoldFromOld, one log line).
// Data (Befund-UX1 2 / 3): an UI element's init block holds position +0x18 / +0x1c (x, y; 1 unit = 54 px at 1080p,
// centre 0, y down). 23339 m1 sits at (0.5, 0.5): 27 px right of the middle and below the sentence m2, which starts
// at y -2 and grows downwards. The popup 8:9 picks its form in f2: +0x434 jumps to the DLC 2 unit-name stub (test
// 37b), +0x444 `op06 1` pushes its result, `op64 4` -> f8 (modal, f99 = stops) or the top-right path.
struct UstWord { DWORD off, original; };
// style 0 / 3: init words of dlc_dungeon 23339 (written in memory right before an open, like ScreenSentence)
const DWORD kUstTitleX = 0x44c, kUstTitleY = 0x450, kUstSentenceY = 0x560;
const DWORD kUstHalf = 0x3f000000, kUstMinus2 = 0xc0000000;   // 0.5f, -2.0f (the file's values, PC = Xbox)
// context words that must hold before anything is written (snapshot_2911 = PFX file, workspace local_results\gs7_0612)
const UstWord kUstContext23339[] = {
    {0x454, 0x41b80000},   // m1 z 23
    {0x468, 0x3dcccccd},   // m1 box 0.1
    {0x490, 0x00001436},   // m1 text 5174
    {0x4a8, 0x00000008},   // m1 vertical: centre
    {0x55c, 0x00000000},   // m2 x 0
    {0x564, 0x41b80000},   // m2 z 23
};
// style 1 / 2: the hint popup generalbank 8:9 through the popup manager (the uipopupmgr f0 path)
const DWORD kUstGlobalInfo = 0x00e7ee50;     // +0xec = the popup class (9)
const DWORD kUstPopupAdd = 0x004cdee0;       // stdcall (text, name, float seconds): 0x4ccdb0 on [0xa13f5c], frees both
const DWORD kUstStrCopy = 0x004a2a90;        // thiscall (slot, const char *): game-heap copy (0x574940)
const DWORD kUstPopupMgr = 0x00a13f5c;       // manager: +0 list head; node +0x10 time, +0x14 name, +0x18 screen object
const DWORD kUstModeAt = 0x444;              // 8:9 f2: push of the "DLC 2" flag
const DWORD kUstModeOriginal = 0x06000001;   // op06 1 (local 1 = stub result)
const DWORD kUstModeModal = 0x04000001, kUstModeTopRight = 0x04000000;   // op04 1 / op04 0 (test 36 used op04 1 live)
const DWORD kUstUntilAccept = 0xbf800000;    // -1.0f: the node time of a popup that waits for accept
const UstWord kUstContext9[] = {
    {0x434, 0x6300049a},   // op63 -> the DLC 2 unit-name stub (test 37b)
    {0x448, 0x64000004},   // op64 4
    {0x450, 0x68000000},   // op68 -> f8 (modal)
    {0x864, 0x0f000050},   // f8: op0f 80 (the flag member +0x50) ...
    {0x868, 0x04000001},   //     op04 1
    {0x86c, 0x2e000000},   //     op2e = flag 1 once f8 ran
};
const ChCheck kUstChecks[] = {
    {0x004cdee0, "d944240c 56 8b742408 57 8b7c2410 51 8b0d5c3fa100 d91c24 57 56 e8b1eeffff"},   // add, call 0x4ccdb0
    {0x004cdeff, "85f6 7409 56 e8078c0c00"},                                                   // frees text (0x596b10)
    {0x004a2a90, "53 57 8b7c240c 85ff 8bd9 7438 8bc7"},                                        // string copy
    {0x004a2ab1, "e88a1e0d00"},                                                                // its alloc 0x574940
};
const char kUstPopupName[] = "golden_unlock";
const char kUstSentenceText[] = "YOU'VE UNLOCKED THE GOLDEN SHOTGUN!  DAMN YOU'RE GOOD!!";   // 23339 m2 (+0x940)
const DWORD kUstSentenceAt = 0x940;
const DWORD kUstTitleTextId = 5172;          // GOLDEN SHOTGUN in six languages (5174 = the same since GS4 only)
volatile LONG g_ustStyle = 0, g_ustTitleY10 = -16, g_ustSentenceY10 = -10, g_ustHintSec = 8, g_ustHintMark = 1;
volatile LONG g_ustHold = 1;                // 0.23.4 (GR2): [Golden] UnlockHold (0.23.3 had UnlockPauseBy)
// 0.23.30 (GSU1): styles 4 / 5 = the bench box - [Golden] UnlockBoxText / Colour / Image / Sec / Hold / ImageId
volatile LONG g_boxText = 0, g_boxImage = 1, g_boxSec = 0, g_boxHold = 0, g_boxImageId = 0;
char g_boxColour[16] = "gold";
// 0.23.34 (GSU1d, owner 2026-12-09 23:24 / 23:50 "Ja, starte" = default 3): the picture's place in the style-5 box.
// Six layouts (workspace preview local_results\bautest_0912\fps\gold_layout_varianten.png); every value of the table
// is a starting value in UI units, not measured (the box's units per pixel are not read yet) - the live test sets them
// with golden.box.pos / size and they go into this table. Picture position = m9's own position (init -4.1 / -7.025)
// + dx / dy; text = m1 where f10 put it (textF10 1) or where it was before f10 (0) + textDx. Layer: m9's z = m1's z
// -/+ 1 (front / behind 🔶 - whether z orders UI bitmaps is not proven, the live test shows it). Lines: empty lines
// above / below the sentence so the box grows (🔶 the box sizes by its text, as hint.text's "keeps its size" hints).
struct BoxLayout {
    const char *name;
    float dx, dy, w, h;                      // picture offset from m9's init / size (0 = the source's own, GSU1b)
    LONG alpha, layer;                       // percent / 0 front, 1 behind
    bool textF10;                            // text where f10 moved it (picture left) or where it was
    float textDx;
    LONG linesTop, linesBottom;
};
const BoxLayout kBoxLayouts[] = {
    {"left", 0.0f, 0.0f, 0.0f, 0.0f, 100, 0, true, 0.0f, 0, 0},
    {"right", 12.0f, 0.0f, 0.0f, 0.0f, 100, 0, false, -1.0f, 0, 0},
    {"above", 5.5f, -2.0f, 0.0f, 0.0f, 100, 0, false, 0.0f, 2, 0},
    {"below", 5.5f, 2.6f, 0.0f, 0.0f, 100, 0, false, 0.0f, 0, 2},
    {"behind", 5.5f, 0.0f, 6.4f, 3.0f, 35, 1, false, 0.0f, 0, 0},
    {"slightly behind", 0.0f, 0.0f, 0.0f, 0.0f, 60, 1, false, 2.0f, 0, 0},
};
const LONG kBoxLayoutCount = 6, kBoxLayoutDefault = 3;
volatile LONG g_boxLayout = kBoxLayoutDefault;
// fine values over the layout: [Golden] UnlockBoxImagePos "dx dy" / UnlockBoxImageSize "w h" (empty = the layout's),
// UnlockBoxImageAlpha 0 .. 100 / UnlockBoxImageLayer 0 | 1 (-1 = the layout's)
char g_boxPos[32] = "", g_boxSize[32] = "";
volatile LONG g_boxAlpha = -1, g_boxLayer = -1;
bool UstIsBoxStyle(LONG s) { return s == 4 || s == 5; }
int g_ustChecked = 0;                       // 0 = not yet, 1 = ok, -1 = failed
struct UstState {
    DWORD section9;                          // 8:9 bytes whose form word TruMenu wrote (0 = none)
    DWORD wroteAt;                           // tick of that write
    DWORD node, screen;                      // our popup node / its screen object (node +0x18; 0 = not seen yet)
    DWORD since;                             // tick of the add
    LONG style;                              // the style of the popup that is up (1 / 2), 0 = none
    bool timed;                              // style 1: its node time was set for hints.autohide
    // 0.23.4 (GR2): evidence for "style 1 does not close on accept" (coordinator live 2026-12-07 22:43 - 22:48)
    DWORD asked;                             // how often the core's pause walk asked UstOwner about our popup
    int answer;                              // its last answer (1 runs, 0 stops)
    bool watched;                            // the 10 s line was written
    // 0.23.7 (GR3): style 1 - accept leaves the box (live 2026-12-07 owner, 2026-12-08 01:18:20); TruMenu closes it
    bool held, accepted;                     // our popup screen seen holding (UI stack + 0x234) / the accept handled
};
UstState g_ust = {};
DWORD g_ust23339Logged = 0;                  // section whose style-0 / 3 write was logged last
LONG g_ust23339Style = -1;

LONG UstStyleNow() { return g_ustStyle; }
LONG UstHoldNow() { return g_ustHold; }
const char *UstStyleName(LONG s) {
    if (s == 1) return "like the DLC 2 hint (popup, modal)";
    if (s == 2) return "like the main-game hint (popup, top right)";
    if (s == 3) return "screen 23339 as 0.23.2";
    if (s == 4) return "bench box A (only the sentence in a colour, kept until accept)";   // 0.23.30 (GSU1)
    if (s == 5) return "bench box B (A + the HUD picture of the golden shotgun)";
    return "screen 23339 corrected (heading above, centred)";
}
const char *UstHoldName(LONG hold) {
    return hold ? "holds the game until accept (style 2 never)" : "the world runs, hints.autohide closes it";
}
// 0.23.4 (GR2): the message runs (does not stop the game) = golden.hold 0, for 23339 and the popup alike; the hook
// itself is g_hnOn (the core puts it in while g_hnUnlockWant is set)
bool UstRuns(bool) { return g_ustHold == 0; }
// 0.23.30 (GSU1): the box styles 4 / 5 have their own hold ([Golden] UnlockBoxHold); the hook is wanted by either
void UstHookWant() {
    const bool box = UstIsBoxStyle(g_ustStyle) && !g_boxHold;
    InterlockedExchange(&g_hnUnlockWant, !g_ustHold || box ? 1 : 0);
}
bool UstWordsHold(DWORD bytes, const UstWord *w, int n) {
    for (int i = 0; i < n; ++i) {
        DWORD v = 0;
        if (!ReadDword(bytes + w[i].off, &v) || v != w[i].original) return false;
    }
    return true;
}
bool UstChecksOk() {
    if (g_ustChecked) return g_ustChecked > 0;
    int bad = 0;
    for (const ChCheck &k : kUstChecks) {
        if (HexBytesAt(k.at, k.hex)) continue;
        ++bad;
        Log(0, "[Golden] unlock style: 0x%08lx does not match - styles 1 / 2 fall back to screen 23339", k.at);
    }
    g_ustChecked = bad ? -1 : 1;
    if (!bad) Log(1, "[Golden] unlock style: %d byte checks ok (popup add 0x4cdee0 -> 0x4ccdb0, string copy 0x4a2a90)",
                  static_cast<int>(_countof(kUstChecks)));
    return !bad;
}
bool UstWriteFloat(DWORD at, float f) { return WriteBytes(at, &f, 4); }
bool UstWriteDword(DWORD at, DWORD v) { return WriteBytes(at, &v, 4); }

// ---- style 0 / 3: the layout words of 23339 (UsOpenTry, right after UsSentenceApply) ----
void UstLog23339(DWORD bytes, LONG style, const char *what) {
    if (bytes == g_ust23339Logged && style == g_ust23339Style) return;
    g_ust23339Logged = bytes;
    g_ust23339Style = style;
    Log(1, "[Golden] unlock style %ld: screen 23339 (section 0x%08lx) %s", style, bytes, what);
}
void UstApply23339(DWORD bytes) {
    const LONG style = g_ustStyle == 3 ? 3 : 0;   // styles 1 / 2 reach 23339 only as their fallback: the corrected one
    if (!UstWordsHold(bytes, kUstContext23339, static_cast<int>(_countof(kUstContext23339)))) {
        UstLog23339(bytes, style, "NOT changed - the context words (m1 z / box / text 5174 / centre, m2 x / z) differ");
        return;
    }
    if (style == 3) {
        UstWriteDword(bytes + kUstTitleX, kUstHalf);
        UstWriteDword(bytes + kUstTitleY, kUstHalf);
        UstWriteDword(bytes + kUstSentenceY, kUstMinus2);
        UstLog23339(bytes, style, "as 0.23.2: heading (0.5, 0.5) under the sentence (y -2)");
        return;
    }
    // without the sentence the heading takes the middle of the panel
    const float titleY = g_usSentence ? static_cast<float>(g_ustTitleY10) / 10.0f : 0.0f;
    const float sentenceY = static_cast<float>(g_ustSentenceY10) / 10.0f;
    UstWriteFloat(bytes + kUstTitleX, 0.0f);
    UstWriteFloat(bytes + kUstTitleY, titleY);
    UstWriteFloat(bytes + kUstSentenceY, sentenceY);
    char what[160];
    Out(what, sizeof(what), "corrected: heading (0, %.1f) centred above the sentence (0, %.1f); memory only, the file "
        "stays (+0x44c / +0x450 / +0x560)", static_cast<double>(titleY), static_cast<double>(sentenceY));
    UstLog23339(bytes, style, what);
}

// ---- style 1 / 2: the hint popup 8:9 ----
DWORD UstPopupSection(char *err, size_t n) {
    DWORD gi = 0, cls = 0, bytes = 0;
    if (!ReadDword(kUstGlobalInfo, &gi) || !gi || !ReadDword(gi + 0xec, &cls) || !cls) {
        Out(err, n, "popup class [[0xe7ee50]+0xec] not readable");
        return 0;
    }
    const DWORD res = S5ScriptObject(cls);
    if (!res || !ReadDword(res + 8, &bytes) || !bytes) { Out(err, n, "popup script %lu not resident", cls); return 0; }
    if (!UstWordsHold(bytes, kUstContext9, static_cast<int>(_countof(kUstContext9)))) {
        Out(err, n, "popup script %lu: words at +0x434 .. +0x86c are not the test 37b form", cls);
        return 0;
    }
    return bytes;
}
// the sentence of 23339 (+0x940) while dlc_dungeon is loaded, else our copy of it
void UstSentence(char *o, size_t n) {
    const DWORD res = S5ScriptObject(kUsScript);
    DWORD bytes = 0;
    if (res && ReadDword(res + 8, &bytes) && bytes && ReadString(bytes + kUstSentenceAt, o, n) && !strncmp(o, "YOU'VE", 6))
        return;
    strncpy_s(o, n, kUstSentenceText, _TRUNCATE);
}
void UstComposeText(char *o, size_t n) {
    char title[96] = "";
    if (!As3GameText(kUstTitleTextId, title, sizeof(title), nullptr, nullptr) || !title[0])
        strncpy_s(title, sizeof(title), "GOLDEN SHOTGUN", _TRUNCATE);
    const char *mark = g_ustHintMark ? "\033" : "";   // ESC .. ESC: light blue like "BACK" in the main-game hints (unverified)
    if (!g_usSentence) { Out(o, n, "%s%s%s", mark, title, mark); return; }
    char sentence[96] = "";
    UstSentence(sentence, sizeof(sentence));
    Out(o, n, "%s%s%s\n%s", mark, title, mark, sentence);
}
typedef void(__thiscall *UstStrCopyFn)(DWORD *slot, const char *src);
typedef void(__stdcall *UstPopupAddFn)(DWORD text, DWORD name, float seconds);
// 0.23.27 (HB2): the name is a parameter - the unlock message ("golden_unlock") and hint.show ("trumenu_hint") share it
bool PopupAddNamed(const char *text, const char *name, float seconds, char *err, size_t n) {
    DWORD textSlot = 0, nameSlot = 0;
    __try {
        reinterpret_cast<UstStrCopyFn>(kUstStrCopy)(&textSlot, text);
        reinterpret_cast<UstStrCopyFn>(kUstStrCopy)(&nameSlot, name);
        reinterpret_cast<UstPopupAddFn>(kUstPopupAdd)(textSlot, nameSlot, seconds);   // frees both strings
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        Out(err, n, "exception in 0x4a2a90 / 0x4cdee0");
        return false;
    }
    return true;
}
bool UstPopupAdd(const char *text, float seconds, char *err, size_t n) {
    return PopupAddNamed(text, kUstPopupName, seconds, err, n);
}
void UstModeRestore(const char *why) {
    if (!g_ust.section9) return;
    DWORD v = 0;
    const bool ours = ReadDword(g_ust.section9 + kUstModeAt, &v) && (v == kUstModeModal || v == kUstModeTopRight);
    if (ours) UstWriteDword(g_ust.section9 + kUstModeAt, kUstModeOriginal);
    Log(1, "[Golden] unlock style %ld: popup form word 8:9 +0x444 %s (%s, %lu ms after the add)", g_ust.style,
        ours ? "back to op06 1 (the DLC 2 unit-name check decides again)" : "not ours any more - left", why,
        GetTickCount() - g_ust.wroteAt);
    g_ust.section9 = 0;
}
// a node in the manager's list by its name (nullptr = the first node), 0 = none; 0.23.27 (HB2): the name is a parameter
DWORD PopupFindNode(const char *want, DWORD *screen) {
    DWORD mgr = 0, head = 0, node = 0;
    if (!ReadDword(kUstPopupMgr, &mgr) || !mgr || !ReadDword(mgr, &head) || !head || !ReadDword(head, &node)) return 0;
    for (int i = 0; node && node != head && i < 32; ++i) {
        DWORD next = 0, name = 0;
        char text[32] = "";
        if (!ReadDword(node, &next)) return 0;
        const bool named = ReadDword(node + 0x14, &name) && name && ReadString(name, text, sizeof(text));
        if (named && (!want || !strcmp(text, want))) {
            ReadDword(node + 0x18, screen);
            return node;
        }
        node = next;
    }
    return 0;
}
// our node in the manager's list (name "golden_unlock"), 0 = none
DWORD UstFindNode(DWORD *screen) { return PopupFindNode(kUstPopupName, screen); }
// the first sight of our node (UstTick, or the core's pause / auto-hide walk asking UstOwner first)
void UstNoteNode() {
    if (!g_ust.style || g_ust.node) return;
    DWORD screen = 0;
    const DWORD node = UstFindNode(&screen);
    if (!node) return;
    g_ust.node = node;
    g_ust.screen = screen;
    Log(1, "[Golden] unlock style %ld: our popup node 0x%08lx, screen object 0x%08lx", g_ust.style, node, screen);
}
// modal: f8 wrote the flag member (instance data +0x50) = 1
bool UstModalRan(DWORD screenObj) {
    DWORD data = 0;
    BYTE flag = 0;
    return screenObj && ReadDword(screenObj + 0xc, &data) && data && ReadByte(data + 0x50, &flag) && flag == 1;
}
bool UstBoxUp();                             // 0.23.30 (GSU1), sub-module UnlockStyle (box) below
bool UstBusy() { return g_ust.style != 0 || UstBoxUp(); }
// 0.23.7 (GR3, live 2026-12-08 01:16:35 / 01:17:13): golden.hold 0 never reached screen 23339 - the core hands over cls
// from HnScreenClass, a WORD read at root +0x14 that the ScriptType ctor overwrote (0x57850f; the log shows "script
// 36032" for every screen, never 23339 or 9). Our screen is now known by pointer (ScriptUIScreen / NsUIScreen of the
// open one), else by its ScriptType (ScreenIsScript 23339); 0 = by none
const char *Us23339Match(DWORD screen, DWORD scriptObj) {
    if (g_us.slot && screen && screen == g_us.screen) return "by pointer (ScriptUIScreen)";
    if (g_us.slot && scriptObj && scriptObj == g_us.obj) return "by pointer (NsUIScreen)";
    if (screen && ScreenIsScript(screen, kUsScript)) return "by its ScriptType (script 23339)";
    return nullptr;
}
// the pause walk's question about 23339 (runs every frame in the UI update, also while the world stands): one line at
// the first answer, one after 10 s with the game clock - the evidence of golden.hold for the next run
void Us23339Asked(DWORD screen, const char *how, int answer) {
    ++g_us.asked;
    g_us.answer = answer;
    if (!g_us.matchLogged) {
        g_us.matchLogged = true;
        Log(1, "[Golden] 23339 hold %ld: the pause walk found screen 0x%08lx %s -> %s", static_cast<LONG>(g_ustHold),
            screen, how, answer ? "skipped, the world runs (no 0x5d4780(1))" : "counted, the world stops until accept");
    }
    if (g_us.watched || !g_us.since || GetTickCount() - g_us.since < 10000) return;
    g_us.watched = true;
    DWORD clock = 0;
    ReadDword(0x00e7f15c, &clock);
    Log(1, "[Golden] 23339 still up after 10 s: pause walk asked %lu x (last answer %d = %s), game clock 0xe7f15c %lu -> "
           "%lu (%s), golden.hold %ld, hints.autohide %ld ms, hidden by it %s", g_us.asked, answer, answer ? "runs" : "stops",
        g_us.clock0, clock, clock != g_us.clock0 ? "moves" : "STANDS", static_cast<LONG>(g_ustHold),
        static_cast<LONG>(g_haMs), g_us.hid ? "yes" : "no");
}
// TruMenu_Module.h g_unlockOwner: 1 = the unlock message, runs; 0 = it, stops; -1 = another screen
int UstOwner(DWORD screen, DWORD scriptObj, DWORD cls) {
    const char *how = Us23339Match(screen, scriptObj);
    if (!how && cls == kUsScript) how = "by the core's class id";
    if (how) {
        const int answer = UstRuns(false) ? 1 : 0;
        if (screen) Us23339Asked(screen, how, answer);   // screen 0 = the auto-hide walk asking about a popup node
        return answer;
    }
    const int box = UstBoxOwner(screen, scriptObj);   // 0.23.30 (GSU1): styles 4 / 5, the bench box
    if (box >= 0) return box;
    if (!g_ust.style) return -1;
    UstNoteNode();
    if (!g_ust.screen || (scriptObj != g_ust.screen && screen != g_ust.screen)) return -1;
    const int answer = g_ust.style == 2 || UstRuns(true) ? 1 : 0;   // 0.23.4 (GR2): the top-right form never holds
    if (screen) g_ust.held = true;           // 0.23.7 (GR3): the walk asks only about holding screens (stack + 0x234)
    ++g_ust.asked;
    g_ust.answer = answer;
    return answer;
}
// UsOpen (game thread, level ready): styles 1 / 2 add our hint popup; false = screen 23339 (styles 0 / 3 or a failure)
bool UstOpen(const char *why) {
    const LONG style = g_ustStyle;
    if (UstIsBoxStyle(style)) return UstBoxOpen(style, why);   // 0.23.30 (GSU1): the bench box (false = 23339)
    if (style != 1 && style != 2) return false;
    char err[160] = "", text[256] = "";
    if (g_ust.style) {
        Log(1, "[Golden] unlock style %ld (%s): our popup is still up - not added twice", style, why);
        return true;
    }
    if (!UstChecksOk()) { Log(0, "[Golden] unlock style %ld (%s): byte checks failed - screen 23339", style, why); return false; }
    const DWORD bytes = UstPopupSection(err, sizeof(err));
    if (!bytes) { Log(0, "[Golden] unlock style %ld (%s): %s - screen 23339 instead", style, why, err); return false; }
    UstComposeText(text, sizeof(text));
    const DWORD mode = style == 1 ? kUstModeModal : kUstModeTopRight;
    if (!UstWriteDword(bytes + kUstModeAt, mode)) { Log(0, "[Golden] unlock style %ld: +0x444 not written", style); return false; }
    g_ust = UstState{};
    g_ust.section9 = bytes;
    g_ust.wroteAt = GetTickCount();
    g_ust.style = style;
    float seconds = static_cast<float>(g_ustHintSec);
    if (style == 1) memcpy(&seconds, &kUstUntilAccept, 4);   // -1 as hall02 23101 passes it: waits for accept
    if (!UstPopupAdd(text, seconds, err, sizeof(err))) {
        UstModeRestore("add failed");
        g_ust.style = 0;
        Log(0, "[Golden] unlock style %ld (%s): %s - screen 23339 instead", style, why, err);
        return false;
    }
    g_ust.since = GetTickCount();
    const bool runs = g_hnOn && UstRuns(true);
    Log(1, "[Golden] unlock style %ld (%s): hint popup 8:9 '%s' added (0x4cdee0, %s), form word +0x444 = %s; text '%s'; "
           "world: %s", style, why, kUstPopupName, style == 1 ? "time -1 = until accept" : "time [Golden] UnlockHintSec",
        style == 1 ? "op04 1 (modal, like DLC 2)" : "op04 0 (top right, like the main game)", text,
        style == 2 ? "runs (the top-right form never stops it)"
                   : (runs ? "runs (golden.hold 0; hints.autohide closes it)" : "stops until accept (golden.hold)"));
    return true;
}
// style 1, the message runs and hints.autohide > 0: our node's time -1 -> shown + AutoHideMs (as HaPopupTick does)
void UstAutoHide() {
    const LONG ms = g_haMs;
    DWORD time = 0;
    if (g_ust.timed || g_ust.style != 1 || !g_ust.node || !g_hnOn || !UstRuns(true) || ms <= 0 || !HaOk()) return;
    if (!ReadDword(g_ust.node + 0x10, &time) || time != kUstUntilAccept) return;
    const unsigned __int64 now = HaNow();
    if (!now) return;
    g_ust.timed = true;
    HaNodeSet(g_ust.node, now, ms);
}
// 0.23.4 (GR2): coordinator live 2026-12-07 22:43 - 22:48 - style 1 (`golden.screen`) stayed after accept until
// cp.reload. The cause is NOT known (no log copy of that session); this one line 10 s after the add records what the
// next test needs: the node time (-1 = waits for accept; a number = hints.autohide set it), the modal flag f8 wrote,
// the form word now, the main state (1 = the game runs), whether the core's pause walk saw our popup at all (asked = 0:
// it is no pausing screen on the visible list) and its last answer, the hook and golden.hold. golden.close closes it.
int UstHolding();                            // 0.23.7 (GR3), below
void UstWatch(DWORD now) {
    if (g_ust.watched || g_ust.style != 1 || !g_ust.node || now - g_ust.since < 10000) return;
    g_ust.watched = true;
    DWORD time = 0, state = 0, form = 0;
    char err[160] = "";
    const DWORD bytes = UstPopupSection(err, sizeof(err));
    ReadDword(g_ust.node + 0x10, &time);
    ReadDword(kMainState, &state);
    if (bytes) ReadDword(bytes + kUstModeAt, &form);
    Log(1, "[Golden] unlock style 1: popup still up after 10 s - node 0x%08lx time 0x%08lx (%s), modal flag %d, form word "
           "8:9 +0x444 0x%08lx, main state %lu, pause walk asked %lu x (last answer %d = %s), hook 0x78bb0a %ld, "
           "golden.hold %ld, hints.autohide %ld ms, holding seen %s / now %d (0.23.7 accept close); golden.close closes it",
        g_ust.node, time, time == kUstUntilAccept ? "-1 = waits for accept" : "a time (auto-hide set it)",
        UstModalRan(g_ust.screen) ? 1 : 0, form, state, g_ust.asked, g_ust.answer, g_ust.answer ? "runs" : "stops",
        static_cast<LONG>(g_hnOn), static_cast<LONG>(g_ustHold), static_cast<LONG>(g_haMs), g_ust.held ? "yes" : "no",
        UstHolding());
}
// 0.23.4 (GR2): golden.close (game thread) - closes the unlock message that is up through the game's own close paths:
// our popup node -> time = now (the popup tick 0x4ccf20 calls its vt 3 next frame, as hints.autohide does), screen
// 23339 -> its vt 3 (what accept calls, as UsAutoHide does). A tool for the test, not the fix of the accept fault.
bool UstCloseNode(char *o, size_t n) {
    if (!HaOk()) { Out(o, n, "golden.close: popup tick byte checks failed ([Hints] AutoHideMs) - not closed"); return true; }
    const unsigned __int64 now = HaNow();
    if (!now) { Out(o, n, "golden.close: the popup clock 0x597f70 did not answer - not closed"); return true; }
    g_ust.timed = true;
    HaNodeSet(g_ust.node, now, 0);
    Log(1, "[Golden] golden.close: our popup node 0x%08lx (style %ld) time -> now; the popup tick closes it", g_ust.node,
        g_ust.style);
    Out(o, n, "golden.close: our popup (style %ld) closes on the next frame (TruMenu.log [Golden])", g_ust.style);
    return true;
}
bool UstClose23339(char *o, size_t n) {
    char err[160] = "";
    DWORD sid = 0;
    if (!UsCallVt(g_us.obj, 3, &sid, err, sizeof(err))) { Out(o, n, "golden.close: 23339 vt 3 failed - %s", err); return true; }
    g_us.hid = true;
    Log(1, "[Golden] golden.close: screen 23339 (object 0x%08lx) vt 3 of script %lu called (what accept calls)", g_us.obj, sid);
    Out(o, n, "golden.close: screen 23339 closed (vt 3)");
    return true;
}
void ValGoldenClose(char *o, size_t n) {
    Out(o, n, "%s", g_ust.style ? "popup up" : (g_us.slot ? "screen 23339 up" : "nothing up"));
}
bool RunHintClose(const char *arg, char *o, size_t n);   // 0.23.27 (HB2), below
bool RunGoldenClose(const char *, char *o, size_t n) {
    if (UstBoxUp()) return RunHintClose("trumenu_hint", o, n);   // 0.23.30 (GSU1): styles 4 / 5 = the bench box
    if (g_ust.style && g_ust.node) return UstCloseNode(o, n);
    if (g_us.slot && g_us.obj) return UstClose23339(o, n);
    Out(o, n, "golden.close: no unlock message is up (golden.style.state)");
    return true;
}
// 0.23.7 (GR3): style 1 - the accept of the popup script (A) ends the freeze and the "press A" line, but the box stays:
// the node keeps time -1 (node +0x10 = 0xbf800000 after A, live 2026-12-08 01:18:23) and nothing in the popup closes
// the manager's node - the DLC 2 level scripts close their hints themselves with uipopupmgr f8 when a stage moves on
// (workspace docs\Befund-GI1-0612.md). golden.close (time -> now) closed it live. So: once our popup screen was seen
// holding (on the UI stack with +0x234) and holds no more, TruMenu does what golden.close does. Runs in GsFrameTick,
// i.e. once the world runs again after the accept. 1 = holds, 0 = holds no more, -1 = no screen
int UstHolding() {
    DWORD ui = 0;
    BYTE pauses = 0;
    if (!g_ust.screen || !ReadDword(g_ust.screen + 0x20, &ui) || !ui) return -1;   // NsUIScreen +0x20 (ctor 0x4be474)
    return UiStackHas(ui) && ReadByte(ui + 0x234, &pauses) && pauses ? 1 : 0;
}
void UstAcceptTick(DWORD node, DWORD now) {
    if (g_ust.style != 1 || g_ust.accepted) return;
    const int holding = UstHolding();
    if (holding > 0) { g_ust.held = true; return; }
    if (holding < 0 || !g_ust.held) return;
    g_ust.accepted = true;
    DWORD time = 0;
    ReadDword(node + 0x10, &time);
    const unsigned __int64 clock = HaOk() ? HaNow() : 0;
    if (!clock) {
        Log(0, "[Golden] unlock style 1: accepted after %lu ms, but the popup clock / tick checks failed - the box stays "
               "(golden.close)", now - g_ust.since);
        return;
    }
    const bool wasTimed = g_ust.timed;       // golden.hold 0: the auto-hide's own close also leaves the stack
    g_ust.timed = true;
    HaNodeSet(node, clock, 0);
    Log(1, "[Golden] unlock style 1: %s - the popup screen left the UI stack / +0x234 after %lu ms, node 0x%08lx "
           "time was 0x%08lx (%s) - node time set -> closes", wasTimed ? "accepted or auto-hidden" : "accepted",
        now - g_ust.since, node, time, time == kUstUntilAccept ? "-1, nobody closes it" : "auto-hide time");
}
// game thread, every frame: put the form word back as soon as our popup took its form; follow the popup until it is gone
void UstTick() {
    if (!g_ust.style) return;
    const DWORD now = GetTickCount();
    UstNoteNode();
    DWORD screen = 0;
    const DWORD node = UstFindNode(&screen);
    if (g_ust.section9) {
        // style 1: f8 sets the flag member - a proof; style 2: the top-right path leaves no mark (unverified when f2 ran),
        // so the word stays 500 ms after our node appeared; a real hint in that moment would get our form too
        if (g_ust.style == 1 && UstModalRan(screen)) UstModeRestore("f8 ran: modal");
        else if (g_ust.style == 2 && g_ust.node && now - g_ust.wroteAt > 500) UstModeRestore("top right, 500 ms after the add");
        else if (now - g_ust.wroteAt > 1000) UstModeRestore("timeout 1000 ms - check the photo / form");
    }
    if (node) {
        UstAcceptTick(node, now);            // 0.23.7 (GR3): style 1, accept closes the box
        UstAutoHide();
        UstWatch(now);                       // 0.23.4 (GR2): evidence line after 10 s
        return;
    }
    if (now - g_ust.since < 2000) return;
    Log(1, "[Golden] unlock style %ld: our popup is gone (%lu ms after the add)", g_ust.style, now - g_ust.since);
    UstModeRestore("popup gone");
    g_ust = UstState{};
}

// ---- 0.23.27 (HB2): sub-module HintBench - hint.show / hint.text / hint.close / hint.state (a live test bench) ----
// owner 2026-12-09: Claude shows, changes and closes a real game hint on command, so the hint switches (hints.nofreeze,
// hints.autohide, hints.countdown) are tested without walking to a hint. The popup path is the one of the unlock
// styles 1 / 2 above (PopupAddNamed, UstPopupSection, the form word 8:9 +0x444, PopupFindNode) - not copied. Our node
// is named "trumenu_hint"; the core's [Hints] rules treat it as any hint (popup class 9, HnPauseQuery), UstOwner
// answers -1 for it. The text of an open hint: the popup manager hands the text to the new screen with the script
// function whose id is the word [[0xe7ee50]+0x116] (0x4ccec0 .. 0x4cceee: 0x57b380(obj, entry, 1, &text, 0); 8:9 f4 =
// m1 uidebugtext f38) - hint.text calls the same function again on the node's screen object (node +0x18), for our
// hint and the game's alike.
const char kHbName[] = "trumenu_hint";
const DWORD kHbTextVtAt = 0x116;            // [[0xe7ee50]+0x116]: the function id 0x4ccdb0 calls with the text
// the game string of hint.text is NOT freed: the add path frees its text after 0x4ccdb0 (0x4cdeff, 0x596b10), so f38
// should copy it - not proven live; a few bytes per call stay instead of a pointer that might be kept (HB2 F2)
// ---- 0.23.32 (MRG3 A12; GSU1 F2, GSU1b F4): accept on our box as the core's HN5 sees it, not "off the UI stack" ----
// The 8:9 flag member (screen object [+0xc] + 0x50): f8 (modal form) sets it to 1 with the prompt line, func 9 (accept,
// vt 14) clears it. The pause menu clears it too: func 7 'paused' = (8,92) f4, f91 (the screen leaves the UI stack),
// flag 0, f7 (box hidden); 'unpaused' only shows the box again (f6), no f8 (workspace local_results\gs7_0612\gb_9.txt
// func 7 / 8 / 9, docs\Befund-HN5-0912.md section 2). "The box screen left the UI stack" therefore took the pause for an
// accept and closed the box. Now 1 -> 0 counts only while TruMenu looked within 250 ms (as the core's kHaAcceptGapMs)
// and no other pausing screen is up (core HaOtherPauses); else one log line and the box / picture stay. The unlock box
// itself goes by a pad A (variant C, UstBoxTick): after a pause the flag never comes back; this flag watch is left for
// the picture fit of a bench hint (hint.image), whose node the core's HN5 closes by the same flag.
const DWORD kGsAcceptGapMs = 250;
struct AcceptWatch {
    bool modal, decided;                    // flag 1 seen / its 1 -> 0 decided
    DWORD flagAt;                           // GetTickCount of the last look with the flag 1
};
// the 8:9 flag of a popup screen object: 1 = the prompt is up, 0 = not, -1 = not readable
int GsPromptFlag(DWORD screenObj) {
    DWORD data = 0;
    BYTE flag = 0;
    if (!screenObj || !ReadDword(screenObj + 0xc, &data) || !data || !ReadByte(data + 0x50, &flag)) return -1;
    return flag;
}
// one look per frame: 1 = accepted now, -1 = 1 -> 0 by a pause (*why says which), 0 = nothing new; the flag back at 1
// (f8 again) watches afresh
int GsAcceptStep(AcceptWatch &w, DWORD screenObj, const char **why) {
    const int flag = GsPromptFlag(screenObj);
    const DWORD tick = GetTickCount();
    if (flag == 1) {
        w.modal = true;
        w.decided = false;
        w.flagAt = tick;
        return 0;
    }
    if (flag != 0 || !w.modal || w.decided) return 0;
    w.decided = true;
    if (tick - w.flagAt > kGsAcceptGapMs) {
        *why = "no look for > 250 ms";
        return -1;
    }
    if (HaOtherPauses()) {
        *why = "another pausing screen up";
        return -1;
    }
    return 1;
}
struct HbState {
    DWORD section9, wroteAt;                // 8:9 bytes whose form word hint.show wrote (0 = none) / tick of the write
    DWORD node, screen, since;              // our node / its screen object / tick of the add
    LONG style, ms;                         // 1 modal, 2 top right; the time asked for (-1 = until accept)
    DWORD texts;                            // hint.text calls that went through
    bool imagePending;                      // 0.23.28b (HN5): hint.image on - f10 still to call
    DWORD imageId;                          // 0.23.30 (GSU1): the unlock box's own picture (0 = hint.image's)
    // (GSU1b): what the picture fit changed on m9 / m10, to put back while our node still exists
    bool picChanged, scaleSaved, colourSaved;
    AcceptWatch picAccept;                  // 0.23.32 (MRG3 A12): accept puts the fit back, a pause keeps it
    DWORD picBmp, frameBmp, picOldId;
    float scaleOld[3], colourOld[4];
    // 0.23.34 (GSU1c): m9 veiled (alpha 0) until its texture is seen at the next Present; (GSU1d) layout: m9 position /
    // colour and m1 (text) position as they were, for HbPictureBack
    bool veil, picColourSaved, posSaved, textSaved;
    LONG veilFrame, veilLooks;
    DWORD picWant, textW, veilAt;
    float picColourOld[4], posOld[3], textOld[3], textF10[3];
};
HbState g_hb = {};
void HbModeRestore(const char *why) {
    if (!g_hb.section9) return;
    DWORD v = 0;
    const bool ours = ReadDword(g_hb.section9 + kUstModeAt, &v) && (v == kUstModeModal || v == kUstModeTopRight);
    if (ours) UstWriteDword(g_hb.section9 + kUstModeAt, kUstModeOriginal);
    Log(1, "[HintBench] form word 8:9 +0x444 %s (%s, %lu ms after the add)", ours ? "back to op06 1" : "not ours - left",
        why, GetTickCount() - g_hb.wroteAt);
    g_hb.section9 = 0;
}
// ---- 0.23.28b (HN5, owner 2026-12-09 21:05 / 21:12): colour {gold} .. {/} and the picture of the bench hint ----
// Colour: the font flush paints the part between two ESC in ONE colour, the immediate 0x47760e (light blue 63d1f7; live
// 21:04: 40c0f700 = gold). {gold} / {rrggbb} / {/} become ESC; the core's EscColourSet writes the colour as owner "hint
// bench" only while our hint is up (the continue label CL2 owns it in the top main menu - the first owner wins) and
// gives the game's colour back when the hint is gone. Every ESC part on screen takes that colour meanwhile.
// Picture: 8:9 f10 = vt 35 (generalbank 9 prototype +0x113c: +6 = 35, +8 = 18640; workspace local_results\gs7_0612\
// gb_9.txt func 10) shows m9 (uibitmap, instance +0x60, picture 76 = Lara's outline) and m10 (frame, +0x6c) and moves
// m1 right. hint.image <id> sets m9's texture id (B+0x218) only when the id is in the texture hash (core TexLoaded).
DWORD g_hbColour = 0;                       // the colour we hold (0 = none)
LONG g_hbImage = 0;                         // hint.image on: hint.show calls f10 itself
DWORD g_hbImageId = 0;                      // hint.image <id>: the texture for m9 (0 = the game's picture 76)
const WORD kHbVtImage = 35;                 // 8:9 func 10
const DWORD kHbImageMember = 0x60;          // m9 uibitmap
// (GSU1b, workspace docs\Befund-GSU1b-0912.md): m10 (+0x6c, init 8:9 +0xbf0) is a plain white bitmap (no texture,
// colour ffffffff, 0.8 x 1.66) behind m9; picture 76 (32 x 128) is opaque black with Lara's outline transparent, so the
// white shows only as the outline. The HUD picture 7036 (128 x 64, DXT5) is 75 % transparent -> the white ground. m9
// itself is 0.75 x 2.5 (init +0xf68 / +0xf6c) -> a 2 : 1 picture is squeezed. The fit: m9 to the source's own size,
// m10 alpha 0; both back (and the texture) on accept (0.23.32 MRG3 A12: flag +0x50, not a pause; was "the box screen
// left the UI stack"), on hint.close, never after the node.
const DWORD kHbFrameMember = 0x6c;          // m10 uibitmap (the white frame)
const DWORD kHbGamePicture = 76;            // m9's own texture (8:9 init +0xf90)
const float kHudGoldenInitW = 3.2f, kHudGoldenInitH = 1.5f;   // 8:37 m103 init +0xe9a8 / +0xe9ac (file)
float g_hbImageW = 0.0f, g_hbImageH = 0.0f; // hint.image <id> <w> <h>: the size asked for (0 = the source's own)
// "{gold}" / "{rrggbb}" -> ESC (the first colour is kept: one colour for every ESC part), "{/}" -> ESC; else as typed
void HbBraces(const char *in, char *o, size_t n, DWORD *rgb) {
    size_t w = 0;
    for (size_t i = 0; in[i] && w + 1 < n; ++i) {
        const char *close = in[i] == '{' ? strchr(in + i, '}') : nullptr;
        char tok[16] = "";
        const size_t len = close ? static_cast<size_t>(close - in - i - 1) : 0;
        if (close && len < sizeof(tok)) memcpy(tok, in + i + 1, len);
        DWORD c = 0;
        const bool end = close && !strcmp(tok, "/"), colour = close && len && !end && EscColourParse(tok, &c);
        if (!end && !colour) { o[w++] = in[i]; continue; }
        if (colour && !*rgb) *rgb = c;
        o[w++] = '\x1b';
        i += len + 1;
    }
    o[w] = 0;
}
// our hint is up and its text asks for a colour: take the ESC colour (the answer names a refusal)
void HbColourTake(DWORD rgb, char *note, size_t n) {
    if (!rgb) return;
    char err[96] = "";
    if (!EscColourSet(kEscOwnerBench, rgb, "hint bench", err, sizeof(err))) {
        Out(note, n, "; colour not set: %s", err);
        Log(0, "[HintBench] colour %06lx not set: %s", rgb, err);
        return;
    }
    g_hbColour = rgb;
    Out(note, n, "; ESC colour %06lx while our hint is up", rgb);
    Log(1, "[HintBench] ESC colour 0x47760e -> %06lx while our hint is up (owner: hint bench)", rgb);
}
void HbColourBack(const char *why) {
    if (!g_hbColour) return;
    char err[96] = "";
    const bool ok = EscColourSet(kEscOwnerBench, kEscColourGame, why, err, sizeof(err));
    Log(ok ? 1 : 0, "[HintBench] ESC colour back to 63d1f7 (%s)%s%s", why, ok ? "" : " - not written: ", ok ? "" : err);
    g_hbColour = 0;
}
void HbPictureFit(DWORD data, DWORD bmp, DWORD oldId, DWORD id);   // (GSU1b), below
bool HbPictureSize(DWORD id, float *wh, char *src, size_t n);       // (GSU1b), after HudIconId
void HbLayoutApply(DWORD data, const char *why);   // 0.23.34 (GSU1d), below
void HbLayoutBefore(DWORD data, DWORD bmp);        // 0.23.34 (GSU1d), below
void HbVeil(DWORD bmp);                            // 0.23.34 (GSU1c), below
// f10 on our hint (m9 + m10 shown) with m9's texture when hint.image <id> asked for one.
// 0.23.34 (GSU1c, owner 23:23 "für sehr kurze Zeit die Silhouette von Lara"): until 0.23.33 the texture went in AFTER
// f10 (log 23:22:39 .771 texture, .778 'f10 ran'), and f10 = m9 / m10 (8,89) f4 + m1 f25 / f26 sets no texture
// (gb_9.txt func 10) - picture 76 was shown for the frames between. Now: texture + fit while m9 is still hidden (f0
// hid it), m9 veiled (alpha 0), then f10, the texture read again right after f10 (a reset is logged and undone), and
// m9 shown only at a later Present with the texture still ours (HbVeilTick). Every write logs the Present number.
bool HbImageShow(DWORD screen, char *err, size_t n) {
    DWORD sid = 0, data = 0, old = 0, now = 0;
    if (!PullOk()) { Out(err, n, "script call checks failed (puzzle.pull)"); return false; }
    const DWORD want = g_hb.imageId ? g_hb.imageId : g_hbImageId;   // 0.23.30 (GSU1): the unlock box's picture first
    if (!ReadDword(screen + 0xc, &data)) data = 0;
    DWORD bmp = want && data ? RgBitmap(data, kHbImageMember) : 0;
    const bool before = bmp != 0;
    if (g_hb.imageId && data) HbLayoutBefore(data, bmp);   // 0.23.34 (GSU1d): m9 / m1 positions before f10
    if (before) {
        if (!BitmapTexture(bmp, want, &old, err, n)) return false;
        Log(1, "[HintBench] picture m9 (bitmap 0x%08lx): texture %lu -> %lu before f10 (present %ld, m9 still hidden)",
            bmp, old, want, static_cast<LONG>(g_dpFrame));
        if (want != kHbGamePicture) HbPictureFit(data, bmp, old, want);   // (GSU1b)
        HbVeil(bmp);
    }
    if (!UsCallVt(screen, kHbVtImage, &sid, err, n)) return false;
    if (!want) return true;
    if (!before) {
        // m9 had no bitmap before f10 (not seen so far): the old order, veiled at once
        bmp = data ? RgBitmap(data, kHbImageMember) : 0;
        if (!BitmapTexture(bmp, want, &old, err, n)) return false;
        Log(1, "[HintBench] picture m9 (bitmap 0x%08lx): texture %lu -> %lu after f10 (present %ld; no bitmap before)",
            bmp, old, want, static_cast<LONG>(g_dpFrame));
        HbVeil(bmp);
        if (want != kHbGamePicture) HbPictureFit(data, bmp, old, want);
    } else if (BitmapTexture(bmp, 0, &now, err, n) && now != want) {
        Log(1, "[HintBench] picture m9: f10 set the texture back to %lu (present %ld) - %lu again (GSU1c)", now,
            static_cast<LONG>(g_dpFrame), want);
        BitmapTexture(bmp, want, &now, err, n);
    } else {
        Log(1, "[HintBench] picture m9: texture %lu kept through f10 (present %ld, GSU1c)", want,
            static_cast<LONG>(g_dpFrame));
    }
    if (before) {
        // f10's (8,89) f4 shows m9 / m10 - whether it resets their colour is not read: veil and fit once more
        HbVeil(bmp);
        if (want != kHbGamePicture) HbPictureFit(data, bmp, old, want);
    }
    if (g_hb.imageId) HbLayoutApply(data, "f10");   // 0.23.34 (GSU1d): the unlock box only
    return true;
}
// 0.23.34 (GSU1c): m9 alpha 0 (its colour kept for HbPictureBack / the unveil)
void HbVeil(DWORD bmp) {
    char err[96] = "";
    if (!g_hb.picColourSaved) g_hb.picColourSaved = BitmapColourRead(bmp, g_hb.picColourOld);
    if (!g_hb.picColourSaved) { Log(0, "[HintBench] picture veil: m9 colour not readable - not veiled (GSU1c)"); return; }
    const float clear[4] = {g_hb.picColourOld[0], g_hb.picColourOld[1], g_hb.picColourOld[2], 0.0f};
    if (!BitmapColourSet(bmp, clear, err, sizeof(err))) { Log(0, "[HintBench] picture veil: %s (GSU1c)", err); return; }
    g_hb.veil = true;
    g_hb.veilFrame = g_dpFrame;
    g_hb.veilLooks = 0;
    g_hb.picWant = 0;
    if (!BitmapTexture(bmp, 0, &g_hb.picWant, err, sizeof(err))) g_hb.picWant = 0;
    if (!g_hb.picBmp) g_hb.picBmp = bmp;
    g_hb.veilAt = GetTickCount();
    Log(1, "[HintBench] picture veil: m9 alpha 0 at present %ld (texture %lu)", static_cast<LONG>(g_hb.veilFrame),
        g_hb.picWant);
}
// ---- 0.23.34 (GSU1d): the layout of the unlock box's picture (kBoxLayouts + the fine values) ----
const DWORD kHbTextMember = 0x10;           // m1 uidebugtext (f10: op0f 16 -> f25 / f26 = moved right)
void HbLayoutValues(BoxLayout *o, LONG *index) {
    LONG k = g_boxLayout;
    if (k < 1 || k > kBoxLayoutCount) k = kBoxLayoutDefault;
    *index = k;
    *o = kBoxLayouts[k - 1];
    float a = 0.0f, b = 0.0f;
    if (g_boxPos[0] && sscanf_s(g_boxPos, "%f %f", &a, &b) == 2) { o->dx = a; o->dy = b; }
    if (g_boxSize[0] && sscanf_s(g_boxSize, "%f %f", &a, &b) == 2 && a > 0.0f && b > 0.0f && a <= 20.0f && b <= 20.0f) {
        o->w = a;
        o->h = b;
    }
    if (g_boxAlpha >= 0 && g_boxAlpha <= 100) o->alpha = g_boxAlpha;
    if (g_boxLayer == 0 || g_boxLayer == 1) o->layer = g_boxLayer;
}
// m9's alpha when shown: the bench's own colour, the unlock box's times the layout's percent
float HbPictureAlpha() {
    const float own = g_hb.picColourSaved ? g_hb.picColourOld[3] : 1.0f;
    if (!g_hb.imageId) return own;
    BoxLayout l = {};
    LONG k = 0;
    HbLayoutValues(&l, &k);
    return own * static_cast<float>(l.alpha) / 100.0f;
}
// before f10: m9's position (its init) and m1's (where the text stands without a picture)
void HbLayoutBefore(DWORD data, DWORD bmp) {
    const DWORD tw = RgTextWidget(data, kHbTextMember);
    if (bmp && !g_hb.posSaved) g_hb.posSaved = WidgetPosRead(bmp, g_hb.posOld);
    if (tw && !g_hb.textSaved) {
        g_hb.textW = tw;
        g_hb.textSaved = WidgetPosRead(tw, g_hb.textOld);
    }
    Log(1, "[HintBench] layout (GSU1d): before f10 m9 position [B+0x24] %s %.3f %.3f %.3f (init -4.100 -7.025 0.000), "
           "m1 text widget 0x%08lx position %s %.3f %.3f %.3f", g_hb.posSaved ? "reads" : "NOT readable",
        g_hb.posOld[0], g_hb.posOld[1], g_hb.posOld[2], tw, g_hb.textSaved ? "reads" : "NOT readable", g_hb.textOld[0],
        g_hb.textOld[1], g_hb.textOld[2]);
}
// put m9 (position, size, z) and m1 (position) where the layout says; m9's alpha only at the unveil (HbVeilTick)
void HbLayoutApply(DWORD data, const char *why) {
    BoxLayout l = {};
    LONG k = 0;
    HbLayoutValues(&l, &k);
    char err[96] = "", pic[96] = "kept", size[64] = "kept", text[96] = "kept (f10's)";
    const DWORD bmp = RgBitmap(data, kHbImageMember);
    if (!bmp || !g_hb.posSaved) {
        Log(0, "[HintBench] layout %ld '%s' (%s): m9 %s - picture stays where f10 put it", k, l.name, why,
            bmp ? "position not readable" : "has no bitmap");
        return;
    }
    float tz = g_hb.posOld[2];
    if (g_hb.textSaved && g_hb.textW == RgTextWidget(data, kHbTextMember)) {
        float now[3] = {};
        if (WidgetPosRead(g_hb.textW, now)) {
            if (!g_hb.textF10[0] && !g_hb.textF10[1]) memcpy(g_hb.textF10, now, sizeof(now));
            const float *base = l.textF10 ? g_hb.textF10 : g_hb.textOld;
            const float t[3] = {base[0] + l.textDx, base[1], base[2]};
            tz = t[2];
            if (!l.textF10 || l.textDx != 0.0f)
                Out(text, sizeof(text), "%.2f %.2f %s", t[0], t[1], WidgetPosSet(g_hb.textW, t, err, sizeof(err)) ? "set" : err);
        }
    }
    const float p[3] = {g_hb.posOld[0] + l.dx, g_hb.posOld[1] + l.dy, l.layer ? tz + 1.0f : tz - 1.0f};
    Out(pic, sizeof(pic), "%.2f %.2f z %.2f %s", p[0], p[1], p[2], WidgetPosSet(bmp, p, err, sizeof(err)) ? "set" : err);
    if (l.w > 0.0f && l.h > 0.0f && g_hb.scaleSaved) {
        const float wh[3] = {l.w, l.h, g_hb.scaleOld[2]};
        Out(size, sizeof(size), "%.2f x %.2f %s", l.w, l.h, BitmapScaleSet(bmp, wh, err, sizeof(err)) ? "set" : err);
    }
    Log(1, "[HintBench] layout %ld '%s' (%s, present %ld): m9 at %s, size %s, alpha %ld %%, %s; m1 text %s", k, l.name,
        why, static_cast<LONG>(g_dpFrame), pic, size, l.alpha, l.layer ? "behind the text (z +1)" : "in front (z -1)",
        text);
}
// game thread, every frame while veiled: show m9 at a later Present (>= 150 ms after the veil for f10's 0.1 s text
// move) with its texture still ours; a texture not ours is set again and logged with the Present number
void HbVeilTick(DWORD screen) {
    if (!g_hb.veil) return;
    DWORD data = 0, id = 0;
    char err[96] = "";
    const LONG frame = g_dpFrame;
    ++g_hb.veilLooks;
    const bool alive = ReadDword(screen + 0xc, &data) && data && RgBitmap(data, kHbImageMember) == g_hb.picBmp;
    if (!alive) { g_hb.veil = false; return; }
    if (BitmapTexture(g_hb.picBmp, 0, &id, err, sizeof(err)) && g_hb.picWant && id != g_hb.picWant && g_hb.veilLooks < 120) {
        Log(1, "[HintBench] picture veil: texture %lu at present %ld (not %lu) - set again, still veiled (GSU1c)", id,
            frame, g_hb.picWant);
        BitmapTexture(g_hb.picBmp, g_hb.picWant, &id, err, sizeof(err));
        g_hb.veilFrame = frame;
        return;
    }
    const bool early = frame == g_hb.veilFrame || GetTickCount() - g_hb.veilAt < 150;
    if (early && g_hb.veilLooks < 120) return;
    g_hb.veil = false;
    if (g_hb.imageId) HbLayoutApply(data, "unveil");
    const float a = HbPictureAlpha();
    const float rgba[4] = {g_hb.picColourOld[0], g_hb.picColourOld[1], g_hb.picColourOld[2], a};
    const bool ok = BitmapColourSet(g_hb.picBmp, rgba, err, sizeof(err));
    Log(ok ? 1 : 0, "[HintBench] picture shown at present %ld (%ld presents after the veil, %ld looks): texture %lu, "
           "alpha %.2f%s%s (GSU1c)", frame, frame - g_hb.veilFrame, g_hb.veilLooks, id, a, ok ? "" : " - not set: ",
        ok ? "" : err);
}
// (GSU1b) m9 to the source picture's size, m10 (white frame) alpha 0; what was there is kept for HbPictureBack
void HbPictureFit(DWORD data, DWORD bmp, DWORD oldId, DWORD id) {
    char err[96] = "", src[96] = "", size[64] = "kept", frame[64] = "-";
    float wh[2] = {g_hbImageW, g_hbImageH};
    if (wh[0] > 0.0f && wh[1] > 0.0f) Out(src, sizeof(src), "hint.image size");
    else if (!HbPictureSize(id, wh, src, sizeof(src))) wh[0] = 0.0f;
    if (!g_hb.picChanged) {
        g_hb.picBmp = bmp;
        g_hb.picOldId = oldId;
        g_hb.scaleSaved = BitmapScaleRead(bmp, g_hb.scaleOld);
    }
    g_hb.picChanged = true;
    if (wh[0] > 0.0f && g_hb.scaleSaved) {
        const float xyz[3] = {wh[0], wh[1], g_hb.scaleOld[2]};
        if (BitmapScaleSet(bmp, xyz, err, sizeof(err))) Out(size, sizeof(size), "%.2f x %.2f (%s)", wh[0], wh[1], src);
        else Out(size, sizeof(size), "not set: %s", err);
    } else if (wh[0] <= 0.0f) {
        Out(size, sizeof(size), "kept: %s", src);
    }
    const DWORD fr = RgBitmap(data, kHbFrameMember);
    if (fr && !g_hb.colourSaved) {
        g_hb.frameBmp = fr;
        g_hb.colourSaved = BitmapColourRead(fr, g_hb.colourOld);
    }
    if (fr && g_hb.colourSaved) {
        const float clear[4] = {g_hb.colourOld[0], g_hb.colourOld[1], g_hb.colourOld[2], 0.0f};
        Out(frame, sizeof(frame), "%s", BitmapColourSet(fr, clear, err, sizeof(err)) ? "alpha 0" : err);
    }
    Log(1, "[HintBench] picture fit (GSU1b): texture %lu, m9 size %s (was %.2f x %.2f); m10 frame %s", id, size,
        g_hb.scaleSaved ? g_hb.scaleOld[0] : 0.0f, g_hb.scaleSaved ? g_hb.scaleOld[1] : 0.0f, frame);
}
// (GSU1b) put m9 / m10 back while our node and its screen still exist (same bitmaps as at the fit); else nothing written
void HbPictureBack(const char *why) {
    if (!g_hb.picChanged) return;
    g_hb.picChanged = false;
    DWORD screen = 0, data = 0, old = 0;
    char err[96] = "";
    const DWORD node = PopupFindNode(kHbName, &screen);
    const bool alive = node && node == g_hb.node && screen && ReadDword(screen + 0xc, &data) && data &&
                       RgBitmap(data, kHbImageMember) == g_hb.picBmp;
    if (!alive) {
        Log(1, "[HintBench] picture back (%s): our box is gone - nothing written (GSU1b)", why);
        return;
    }
    if (g_hb.scaleSaved) BitmapScaleSet(g_hb.picBmp, g_hb.scaleOld, err, sizeof(err));
    if (g_hb.picOldId) BitmapTexture(g_hb.picBmp, g_hb.picOldId, &old, err, sizeof(err));
    if (g_hb.colourSaved && RgBitmap(data, kHbFrameMember) == g_hb.frameBmp)
        BitmapColourSet(g_hb.frameBmp, g_hb.colourOld, err, sizeof(err));
    // 0.23.34 (GSU1c / GSU1d): m9's colour (veil / layout alpha), position and m1's position as f10 left them
    g_hb.veil = false;
    if (g_hb.picColourSaved) BitmapColourSet(g_hb.picBmp, g_hb.picColourOld, err, sizeof(err));
    if (g_hb.posSaved) WidgetPosSet(g_hb.picBmp, g_hb.posOld, err, sizeof(err));
    if (g_hb.textSaved && (g_hb.textF10[0] || g_hb.textF10[1]) && g_hb.textW == RgTextWidget(data, kHbTextMember))
        WidgetPosSet(g_hb.textW, g_hb.textF10, err, sizeof(err));
    Log(1, "[HintBench] picture back (%s): m9 %.2f x %.2f texture %lu, m10 colour back%s%s (GSU1b)", why,
        g_hb.scaleOld[0], g_hb.scaleOld[1], g_hb.picOldId, err[0] ? "; " : "", err);
}
// "<text> [style 1 | 2] [seconds]": up to two numbers at the end; "\n" in the text = a new line
bool HbNumber(const char *s, size_t len) {
    if (!len || len > 3) return false;
    for (size_t i = 0; i < len; ++i)
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}
size_t HbCutNumber(const char *text, size_t len, LONG *v) {
    while (len && text[len - 1] == ' ') --len;
    size_t start = len;
    while (start && text[start - 1] != ' ') --start;
    if (!start || !HbNumber(text + start, len - start)) return 0;
    *v = atol(text + start);
    return start;
}
void HbCopyText(const char *src, size_t len, char *o, size_t n) {
    size_t w = 0;
    for (size_t i = 0; i < len && w + 1 < n; ++i) {
        if (src[i] == '\\' && i + 1 < len && src[i + 1] == 'n') { o[w++] = '\n'; ++i; continue; }
        // 0.23.28 (HN5): "\e" = ESC, the game's colour switch (text between two ESC in the ESC colour 0x47760e)
        if (src[i] == '\\' && i + 1 < len && src[i + 1] == 'e') { o[w++] = '\x1b'; ++i; continue; }
        o[w++] = src[i];
    }
    while (w && o[w - 1] == ' ') --w;
    o[w] = 0;
}
void HbParse(const char *arg, char *text, size_t n, LONG *style, LONG *sec) {
    size_t len = strlen(arg);
    LONG a = 0, b = 0;
    const size_t cut1 = HbCutNumber(arg, len, &b);
    const size_t cut2 = cut1 ? HbCutNumber(arg, cut1, &a) : 0;
    if (cut2 && (a == 1 || a == 2)) { *style = a; *sec = b; len = cut2; }
    else if (cut1 && (b == 1 || b == 2)) { *style = b; len = cut1; }
    HbCopyText(arg, len, text, n);
}
bool HbRefused(char *o, size_t n) {
    if (!InLevel()) { Out(o, n, "hint: no level"); return true; }
    if (g_ust.style || g_ust.section9) { Out(o, n, "hint: the golden unlock popup is up (golden.close first)"); return true; }
    if (!UstChecksOk()) { Out(o, n, "hint: popup byte checks failed (TruMenu.log [Golden] unlock style)"); return true; }
    return false;
}
void ValHintShow(char *o, size_t n) { Out(o, n, "%s", g_hb.style ? "our hint up" : "none of ours"); }
bool RunHintShow(const char *arg, char *o, size_t n) {
    LONG style = 1, sec = -1;
    char raw[256] = "", text[256] = "", err[160] = "", note[128] = "";
    DWORD rgb = 0;
    HbParse(arg ? arg : "", raw, sizeof(raw), &style, &sec);
    HbBraces(raw, text, sizeof(text), &rgb);     // 0.23.28b (HN5): {gold} .. {/}
    if (!text[0]) {
        Out(o, n, "hint.show <text> [style 1 modal | 2 top right] [seconds 1 .. 60; 1 0 = modal, kept until accept]; "
            "\\n = new line, \\e or {gold} / {rrggbb} .. {/} = coloured part");
        return true;
    }
    if (g_hb.style) { Out(o, n, "hint.show: our hint is still up - hint.text changes it, hint.close closes it"); return true; }
    if (HbRefused(o, n)) return true;
    // 0.23.28 (HN5, owner 2026-12-09 21:00 "lass die ganz da bitte"): style 1 with 0 seconds = no time at all, the core's
    // AutoHideMs leaves our node, accept closes it (independent of [Hints] AutoHideZero)
    const bool keep = style == 1 && sec == 0;
    InterlockedExchange(&g_haKeepBench, keep ? 1 : 0);
    if (sec == 0 || sec > 60) sec = style == 2 ? 8 : -1;
    if (style == 2 && sec < 0) sec = 8;
    const DWORD bytes = UstPopupSection(err, sizeof(err));
    if (!bytes) { Out(o, n, "hint.show: %s", err); return true; }
    if (!UstWriteDword(bytes + kUstModeAt, style == 1 ? kUstModeModal : kUstModeTopRight)) {
        Out(o, n, "hint.show: form word 8:9 +0x444 not written");
        return true;
    }
    g_hb = HbState{};
    g_hb.section9 = bytes;
    g_hb.wroteAt = GetTickCount();
    g_hb.style = style;
    g_hb.ms = sec < 0 ? -1 : sec * 1000;
    float seconds = static_cast<float>(sec);
    if (sec < 0) memcpy(&seconds, &kUstUntilAccept, 4);
    if (!PopupAddNamed(text, kHbName, seconds, err, sizeof(err))) {
        HbModeRestore("add failed");
        g_hb = HbState{};
        Out(o, n, "hint.show: %s", err);
        return true;
    }
    g_hb.since = GetTickCount();
    g_hb.imagePending = g_hbImage != 0;      // 0.23.28b (HN5): f10 once the form is set (HbTick)
    HbColourTake(rgb, note, sizeof(note));
    Log(1, "[HintBench] hint.show: popup 8:9 '%s' added (0x4cdee0), style %ld (%s), time %s; text '%s'; hints.nofreeze %ld",
        kHbName, style, style == 1 ? "modal, like DLC 2" : "top right, like the main game",
        keep ? "-1 kept until accept (0: no hints.autohide)"
             : (sec < 0 ? "-1 = until accept (hints.autohide with nofreeze)" : "seconds as asked"),
        text, static_cast<LONG>(g_hnWant));
    Out(o, n, "hint.show: '%s' style %ld, %s%s%s (hint.state)", kHbName, style,
        keep ? "kept until accept (no time)" : (sec < 0 ? "until accept (hints.autohide with nofreeze)" : "timed"), note,
        g_hbImage ? "; picture on" : "");
    return true;
}
// the node hint.text / hint.close / hint.state act on: an argument names one, else ours, else the first in the list
DWORD HbTarget(const char *want, DWORD *screen) {
    if (want && want[0]) return PopupFindNode(want, screen);
    const DWORD ours = PopupFindNode(kHbName, screen);
    return ours ? ours : PopupFindNode(nullptr, screen);
}
void HbNodeName(DWORD node, char *o, size_t n) {
    DWORD name = 0;
    if (!ReadDword(node + 0x14, &name) || !name || !ReadString(name, o, n)) strncpy_s(o, n, "?", _TRUNCATE);
}
// the screen's text function (vt [[0xe7ee50]+0x116]) with one game string, as 0x4cceee
// the method entry as 0x4cce96 .. 0x4cced6 finds it: res = [obj+8] (as 0x4cd1b6), list [[res+8]+0x38], count at
// list-4, entries 0x1c bytes, [entry]+8 = the word compared with [[0xe7ee50]+0x116]; 0 = none
DWORD HbTextEntry(DWORD obj, WORD id) {
    DWORD res = 0, bytes = 0, list = 0, count = 0;
    if (!ReadDword(obj + 8, &res) || !res || !ReadDword(res + 8, &bytes) || !bytes || !ReadDword(bytes + 0x38, &list) ||
        !list || !ReadDword(list - 4, &count))
        return 0;
    for (DWORD i = 0; i < count && i < 256; ++i) {
        DWORD proto = 0;
        WORD w = 0;
        const DWORD e = list + i * 0x1c;
        if (ReadDword(e, &proto) && proto && ReadWord(proto + 8, &w) && w == id) return e;
    }
    return 0;
}
bool HbCallText(DWORD obj, const char *text, char *err, size_t n) {
    DWORD gi = 0, slot = 0;
    WORD id = 0;
    if (!HexBytesAt(0x004ccec0, "0fb79116010000 8b08 83c108 663911") ||
        !HexBytesAt(0x004cceda, "8b542438 6a00 8d4c2444 51 6a01 50 8bcf 89542450 e88de40a00")) {
        Out(err, n, "byte checks 0x4ccec0 / 0x4cceda (the add's text call) do not match");
        return false;
    }
    if (!ReadDword(kUstGlobalInfo, &gi) || !gi || !ReadWord(gi + kHbTextVtAt, &id) || !id) {
        Out(err, n, "text function id [[0xe7ee50]+0x116] not readable");
        return false;
    }
    const DWORD entry = HbTextEntry(obj, id);
    if (!entry) { Out(err, n, "screen object 0x%08lx has no function %u (the text function of the popup class)", obj, id); return false; }
    __try {
        reinterpret_cast<UstStrCopyFn>(kUstStrCopy)(&slot, text);
        reinterpret_cast<SpCallFn>(0x0057b380)(reinterpret_cast<void *>(obj), entry, 1, reinterpret_cast<DWORD>(&slot), 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        Out(err, n, "exception in 0x4a2a90 / 0x57b380 (function %u entry 0x%08lx)", id, entry);
        return false;
    }
    return true;
}
void ValHintText(char *o, size_t n) { Out(o, n, "%lu text changes", g_hb.texts); }
bool RunHintText(const char *arg, char *o, size_t n) {
    char raw[256] = "", text[256] = "", err[160] = "", name[32] = "", note[128] = "";
    DWORD rgb = 0;
    HbCopyText(arg ? arg : "", arg ? strlen(arg) : 0, raw, sizeof(raw));
    HbBraces(raw, text, sizeof(text), &rgb);     // 0.23.28b (HN5): {gold} .. {/}
    if (!text[0]) {
        Out(o, n, "hint.text <text> - the text of the open hint (ours first, else the first); \\n = new line, {gold} .. {/}");
        return true;
    }
    if (HbRefused(o, n)) return true;
    DWORD screen = 0;
    const DWORD node = HbTarget(nullptr, &screen);
    if (!node || !screen) { Out(o, n, "hint.text: no hint is up (hint.state)"); return true; }
    HbNodeName(node, name, sizeof(name));
    if (!PullOk() || !HbCallText(screen, text, err, sizeof(err))) {
        Log(0, "[HintBench] hint.text: '%s' (node 0x%08lx) not changed - %s", name, node, PullOk() ? err : "puzzle.pull checks failed");
        Out(o, n, "hint.text: not changed - %s", PullOk() ? err : "script call checks failed (puzzle.pull)");
        return true;
    }
    ++g_hb.texts;
    Log(1, "[HintBench] hint.text: '%s' (node 0x%08lx, screen object 0x%08lx) text -> '%s' (script vt [[0xe7ee50]+0x116])",
        name, node, screen, text);
    // 0.23.28b (HN5): the colour only for our own hint (it goes back when ours is gone)
    if (rgb && strcmp(name, kHbName)) Out(note, sizeof(note), "; colour only for our hint (ESC stays 63d1f7)");
    else if (rgb && rgb != g_hbColour) HbColourTake(rgb, note, sizeof(note));
    Out(o, n, "hint.text: '%s' changed (photo: the box keeps its size)%s", name, note);
    return true;
}
void ValHintClose(char *o, size_t n) { ValHintShow(o, n); }
bool RunHintClose(const char *arg, char *o, size_t n) {
    char name[32] = "";
    DWORD screen = 0;
    const DWORD node = HbTarget(arg, &screen);
    if (!node) { Out(o, n, "hint.close: no hint%s%s is up", arg && arg[0] ? " " : "", arg ? arg : ""); return true; }
    if (!HaOk()) { Out(o, n, "hint.close: popup tick byte checks failed ([Hints] AutoHideMs)"); return true; }
    const unsigned __int64 now = HaNow();
    if (!now) { Out(o, n, "hint.close: the popup clock 0x597f70 did not answer"); return true; }
    HbNodeName(node, name, sizeof(name));
    if (node == g_hb.node) HbPictureBack("hint.close");   // (GSU1b): before the node goes
    HaNodeSet(node, now, 0);
    Log(1, "[HintBench] hint.close: '%s' (node 0x%08lx) time -> now; the popup tick closes it (vt 3)", name, node);
    Out(o, n, "hint.close: '%s' closes on the next frame", name);
    return true;
}
// open: name, time left (node time - (clock - start) * 0.001, as 0x4ccf82 .. 0x4ccfaa), holds = its UI screen on the stack
// with +0x234 (what 0x5a9b40 counts); whether the world stops then is the core's [Hints] decision (hints.nofreeze)
void HbStateText(char *o, size_t n) {
    DWORD screen = 0, time = 0, lo = 0, hi = 0, ui = 0;
    char name[32] = "", left[48] = "until accept";
    BYTE pauses = 0;
    const DWORD node = HbTarget(nullptr, &screen);
    if (!node) { Out(o, n, "no hint up (ours: %s)", g_hb.style ? "added, not seen yet" : "none"); return; }
    HbNodeName(node, name, sizeof(name));
    ReadDword(node + 0x10, &time);
    float t = 0.0f;
    memcpy(&t, &time, 4);
    const unsigned __int64 now = HaOk() ? HaNow() : 0;
    if (time != kUstUntilAccept && now && ReadDword(node + 8, &lo) && ReadDword(node + 0xc, &hi)) {
        const unsigned __int64 start = (static_cast<unsigned __int64>(hi) << 32) | lo;
        const double shown = now > start ? static_cast<double>(now - start) * 0.001 : 0.0;
        Out(left, sizeof(left), "%.1f s of %.1f s left", t - shown > 0 ? t - shown : 0.0, static_cast<double>(t));
    }
    const bool stack = screen && ReadDword(screen + 0x20, &ui) && ui && UiStackHas(ui);
    const bool holds = stack && ReadByte(ui + 0x234, &pauses) && pauses;
    Out(o, n, "open '%s'%s (node 0x%08lx), %s, holds %s (UI stack %s, +0x234 %u), hints.nofreeze %ld",
        name, !strcmp(name, kHbName) ? " = ours" : "", node, left, holds ? "yes" : "no", stack ? "yes" : "no", pauses,
        static_cast<LONG>(g_hnWant));
}
void ValHintState(char *o, size_t n) { HbStateText(o, n); }
void HbImagePending(DWORD screen);          // 0.23.28b (HN5), below
// (GSU1b) accept on the box = put the picture fit back while the node lives; 0.23.32 (MRG3 A12): accept = the flag
// +0x50 1 -> 0 that is not a pause (GsAcceptStep) - the pause menu keeps the fit (the box comes back after the pause)
void HbPictureWatch(DWORD screen) {
    const char *why = "";
    const int step = GsAcceptStep(g_hb.picAccept, screen, &why);
    if (step > 0) {
        HbPictureBack("accept: flag +0x50 1 -> 0");
        return;
    }
    if (step < 0)
        Log(1, "[HintBench] picture fit kept: flag +0x50 1 -> 0 with %s - not an accept (pause menu 'paused', 8:9 "
               "func 7)", why);
}
// game thread, every frame (GoldenTick): put the form word back once our popup took its form; forget it when gone
void HbTick() {
    if (!g_hb.style) return;
    const DWORD now = GetTickCount();
    DWORD screen = 0;
    const DWORD node = PopupFindNode(kHbName, &screen);
    if (node && !g_hb.node) {
        g_hb.node = node;
        g_hb.screen = screen;
        Log(1, "[HintBench] our node 0x%08lx, screen object 0x%08lx (%lu ms after the add)", node, screen, now - g_hb.since);
    }
    if (g_hb.section9) {
        if (g_hb.style == 1 && UstModalRan(screen)) HbModeRestore("f8 ran: modal");
        else if (g_hb.style == 2 && g_hb.node && now - g_hb.wroteAt > 500) HbModeRestore("top right, 500 ms after the add");
        else if (now - g_hb.wroteAt > 1000) HbModeRestore("timeout 1000 ms");
    }
    if (node && g_hb.imagePending && !g_hb.section9) HbImagePending(screen);   // 0.23.28b: after f8 set the form
    if (node && g_hb.veil) HbVeilTick(screen);                                 // 0.23.34 (GSU1c)
    if (node && g_hb.picChanged) HbPictureWatch(screen);                       // (GSU1b)
    if (node || now - g_hb.since < 2000) return;
    Log(1, "[HintBench] our hint is gone (%lu ms after the add, %lu text changes)", now - g_hb.since, g_hb.texts);
    HbPictureBack("popup gone");             // (GSU1b): only a log line - the node is gone, nothing is written
    InterlockedExchange(&g_haKeepBench, 0);  // 0.23.28 (HN5)
    HbColourBack("our hint is gone");        // 0.23.28b (HN5)
    HbModeRestore("popup gone");
    g_hb = HbState{};
}
// 0.23.28b (HN5): f10 once (f8 moves m1 back, so not before the form is set)
void HbImagePending(DWORD screen) {
    char err[160] = "";
    g_hb.imagePending = false;
    const bool ok = HbImageShow(screen, err, sizeof(err));
    Log(ok ? 1 : 0, "[HintBench] picture: 8:9 f10 (vt 35) %s%s%s", ok ? "ran - m9 / m10 shown" : "not run: ", ok ? "" : err,
        g_hb.imageId || g_hbImageId ? " (texture asked for)" : " (picture 76)");
}
void ValHintImage(char *o, size_t n) {
    if (g_hbImageId) Out(o, n, "%s, texture %lu", g_hbImage ? "on" : "off", g_hbImageId);
    else Out(o, n, "%s (picture 76)", g_hbImage ? "on" : "off");
}
DWORD UstBoxImageId(char *why, size_t n);   // 0.23.30 (GSU1), below
// hint.image on | off | <id> | golden: on = our next hint (and the open one) shows m9 / m10 through f10
// (GSU1b) "<word> [w h]": the size after the first word (both > 0 and <= 20, else none); *word gets the first word
void HbImageArgs(const char *arg, char *word, size_t n) {
    float w = 0.0f, h = 0.0f;
    char rest[8] = "";
    g_hbImageW = g_hbImageH = 0.0f;
    word[0] = 0;
    const int got = sscanf_s(arg, "%31s %f %f %7s", word, static_cast<unsigned>(n), &w, &h, rest,
                             static_cast<unsigned>(sizeof(rest)));
    if (got == 3 && w > 0.0f && h > 0.0f && w <= 20.0f && h <= 20.0f) { g_hbImageW = w; g_hbImageH = h; }
}
bool RunHintImage(const char *full, char *o, size_t n) {
    char err[160] = "", arg[32] = "";
    if (!full || !full[0]) {
        Out(o, n, "hint.image on | off | <texture id> | golden | pda [w h] - the picture left in our hint (8:9 f10, m9)");
        return true;
    }
    HbImageArgs(full, arg, sizeof(arg));
    // (GSU1b): pda = the PDA weapon page's picture of the golden shotgun (g_pda 3360 m38 +324, class 8:86, image name
    // "pda_gold_shotgun"); its texture id is not proven (the name is resolved at run time) - refused, nothing guessed
    if (!_stricmp(arg, "pda")) {
        Out(o, n, "hint.image pda: no proven texture id - the PDA weapon page 3360 names its picture "
                  "'pda_gold_shotgun' (m38, class 8:86), the id behind the name is not read yet (nothing guessed)");
        return true;
    }
    // 0.23.30 (GSU1): golden = [Golden] UnlockBoxImageId, else the HUD symbol's own texture (8:37 +0x3ac) while the golden
    // shotgun is in a slot (UstBoxImageId; one log line); no proven id = refused with the reason, nothing guessed
    DWORD golden = 0;
    if (!_stricmp(arg, "golden")) {
        golden = UstBoxImageId(err, sizeof(err));
        if (!golden) { Out(o, n, "hint.image golden: no proven texture id - %s (nothing guessed)", err); return true; }
    }
    if (!_stricmp(arg, "off")) {
        g_hbImage = 0;
        g_hbImageId = 0;
        Out(o, n, "hint.image off: the next hint has no picture (an open one keeps it: 8:9 hides it only in f0)");
        return true;
    }
    const bool on = !_stricmp(arg, "on");
    char *end = nullptr;
    const unsigned long id = golden ? golden : (on ? 0 : strtoul(arg, &end, 0));
    if (!golden && !on && (!end || *end || !id)) { Out(o, n, "hint.image: on, off, golden or a texture id"); return true; }
    if (id && !TexLoaded(id, err, sizeof(err))) { Out(o, n, "hint.image %lu refused: %s", id, err); return true; }
    g_hbImage = 1;
    if (id) g_hbImageId = id;
    DWORD screen = 0;
    const DWORD node = g_hb.style ? PopupFindNode(kHbName, &screen) : 0;
    if (!node || !screen || g_hb.section9) {
        Out(o, n, "hint.image %s: for the next hint.show%s", arg, g_hb.style ? " (ours is not ready yet)" : "");
        if (g_hb.style) g_hb.imagePending = true;
        return true;
    }
    const bool ok = HbImageShow(screen, err, sizeof(err));
    Log(ok ? 1 : 0, "[HintBench] hint.image %s on the open hint: %s", arg, ok ? "f10 ran" : err);
    Out(o, n, "hint.image %s: %s", arg, ok ? "shown on our hint" : err);
    return true;
}

// ---- 0.23.30 (GSU1, owner live 2026-12-09 21:00 - 21:15): unlock styles 4 / 5 = the bench box as the unlock message ----
// Style 4 (variant A): the hint bench's modal box (RunHintShow with "<text> 1 <seconds>", not copied) with only the
// sentence (optionally the weapon name above it) in one colour ({gold} / {rrggbb} .. {/}), no heading, kept until accept
// ([Golden] UnlockBoxSec 0) and the world runs ([Golden] UnlockBoxHold 0). Style 5 (variant B): the same plus the picture
// left (8:9 f10 = vt 35, m9) with the golden shotgun's HUD texture - only a proven id: [Golden] UnlockBoxImageId, else
// the HUD symbol's own texture while the golden shotgun is in a slot (logged); none = style 4 and one log line.
// The node belongs to Golden (UstOwner answers for it, so the core's AutoHideMs / AcceptCloses leave it): accept closes
// it here (0.23.32 MRG3 A12 C: a pad A after the prompt was up, outside a pausing screen, UstBoxTick -> node time now,
// as golden.close does; until 0.23.31 "its screen seen on the UI stack, then off it", which the pause menu also did).
// HUD (workspace docs\Befund-GSU1-0912.md): generalbank 8:37 f16 asks the current weapon name (uigamedata native 0x20 =
// 0x7a0db0 -> 0x77bd80) and shows one uibitmap member per name (f18 + f4 of class (8,89)): wp_handgun +0x37c,
// wp_thorhammer +0x388, wp_uzi +0x394, wp_shotgun +0x3a0, wp_dlc_gold_shotgun +0x3ac (m103, file init picture 7036),
// wp_assault_rifle +0x3b8, wp_tranq +0x3c4, wp_speargun +0x3d0.
struct HudIcon { const char *name; DWORD member; };
const HudIcon kHudIcons[] = {
    {"wp_handgun", 0x37c}, {"wp_thorhammer", 0x388}, {"wp_uzi", 0x394}, {"wp_shotgun", 0x3a0},
    {"wp_dlc_gold_shotgun", 0x3ac}, {"wp_assault_rifle", 0x3b8}, {"wp_tranq", 0x3c4}, {"wp_speargun", 0x3d0},
};
const DWORD kHudScript = 37, kHudGolden = 0x3ac, kHudGoldenFileId = 7036;
const DWORD kGsUiStackHead = 0x00cdc9fc, kGsUiVisibleHead = 0x00cdc9e0, kGsUiListEnd = 0x00cdcc3c;
struct BoxState {
    bool on, accepted;
    // 0.23.32 (MRG3 A12 C): was onStack (the screen seen on the UI stack); now the pad A edges after the prompt was up
    bool prompt, promptGone;                // the 8:9 flag was 1 once (f8 ran) / it went 0 without our A (noted once)
    LONG edges, paused;                     // core g_apEdges / g_apPaused, taken when the prompt was first seen
    LONG style;
    DWORD since, imageId;
};
BoxState g_box = {};
DWORD g_hudLastId = 0;                      // hud.weaponicon: the golden symbol's texture of the last read
bool UstBoxUp() { return g_box.on; }
// one UI list {next, screen}: the first screen of the HUD script 8:37 (0 = none); *count = screens seen
DWORD HudFindIn(DWORD head, int *count) {
    DWORD node = 0, end = 0;
    *count = 0;
    if (!ReadDword(head, &node) || !ReadDword(kGsUiListEnd, &end)) return 0;
    for (int i = 0; node && node != end && i < 256; ++i) {
        DWORD screen = 0, next = 0;
        if (!ReadDword(node + 4, &screen) || !ReadDword(node, &next)) return 0;
        node = next;
        ++*count;
        if (screen && ScreenIsScript(screen, kHudScript)) return screen;
    }
    return 0;
}
// the HUD's member data [[screen+0x240]+0xc] (visible list first, then the UI stack); 0 = none, why says it
DWORD HudData(char *why, size_t n) {
    int stack = 0, visible = 0;
    DWORD screen = HudFindIn(kGsUiVisibleHead, &visible), so = 0, data = 0;
    if (!screen) screen = HudFindIn(kGsUiStackHead, &stack);
    if (!screen) {
        Out(why, n, "%s (visible list %d, UI stack %d screens)", S5ScriptObject(kHudScript) ?
            "no screen of the HUD script 8:37 is up" : "the HUD script 8:37 is not resident", visible, stack);
        return 0;
    }
    if (!ReadDword(screen + 0x240, &so) || !so || !ReadDword(so + 0xc, &data) || !data) {
        Out(why, n, "HUD screen 0x%08lx has no member data ([[screen+0x240]+0xc])", screen);
        return 0;
    }
    return data;
}
// the texture id of one HUD symbol (B+0x218 through BitmapTexture with id 0 = read only); 0 = no bitmap / property
DWORD HudIconId(DWORD data, DWORD member, DWORD *bmp) {
    DWORD id = 0;
    char err[96] = "";
    *bmp = RgBitmap(data, member);
    return *bmp && BitmapTexture(*bmp, 0, &id, err, sizeof(err)) ? id : 0;
}
// (GSU1b) the size a picture has where the game shows it: the live HUD symbol 8:37 +0x3ac when it carries this texture
// (its scale property), else for the golden file picture 7036 the HUD init 3.2 x 1.5 (8:37 m103 +0xe9a8 / +0xe9ac);
// any other id has no proven size (false, m9 keeps its own)
bool HbPictureSize(DWORD id, float *wh, char *src, size_t n) {
    char why[96] = "";
    DWORD bmp = 0;
    float xyz[3] = {};
    const DWORD data = HudData(why, sizeof(why));
    if (data && HudIconId(data, kHudGolden, &bmp) == id && BitmapScaleRead(bmp, xyz) && xyz[0] > 0.0f && xyz[1] > 0.0f) {
        wh[0] = xyz[0];
        wh[1] = xyz[1];
        Out(src, n, "HUD symbol 8:37 +0x3ac live");
        return true;
    }
    if (id == kHudGoldenFileId) {
        wh[0] = kHudGoldenInitW;
        wh[1] = kHudGoldenInitH;
        Out(src, n, "HUD init 8:37 m103");
        return true;
    }
    Out(src, n, "no proven size for texture %lu (hint.image %lu <w> <h>)", id, id);
    return false;
}
// the golden shotgun's picture id: [Golden] UnlockBoxImageId (loaded), else the HUD symbol 8:37 +0x3ac while the weapon
// is in a slot (logged); 0 = no proven id (why says it)
DWORD UstBoxImageId(char *why, size_t n) {
    char err[160] = "";
    const DWORD ini = static_cast<DWORD>(g_boxImageId);
    if (ini) {
        if (TexLoaded(ini, err, sizeof(err))) { Out(why, n, "[Golden] UnlockBoxImageId %lu", ini); return ini; }
        Out(why, n, "[Golden] UnlockBoxImageId %lu: %s", ini, err);
        return 0;
    }
    if (!GoldenHas()) {
        Out(why, n, "[Golden] UnlockBoxImageId is empty and the golden shotgun is in no slot (HUD symbol not taken)");
        return 0;
    }
    const DWORD data = HudData(err, sizeof(err));
    if (!data) { Out(why, n, "[Golden] UnlockBoxImageId is empty; %s", err); return 0; }
    DWORD bmp = 0;
    const DWORD id = HudIconId(data, kHudGolden, &bmp);
    if (!id) {
        Out(why, n, "[Golden] UnlockBoxImageId is empty; HUD symbol 8:37 +0x3ac has no texture yet (bitmap 0x%08lx)", bmp);
        return 0;
    }
    if (!TexLoaded(id, err, sizeof(err))) { Out(why, n, "HUD symbol 8:37 +0x3ac texture %lu: %s", id, err); return 0; }
    Log(1, "[Golden] golden picture: texture %lu taken from the HUD symbol 8:37 +0x3ac (bitmap 0x%08lx, the golden shotgun "
           "in a slot; file init %lu) - [Golden] UnlockBoxImageId stays empty", id, bmp, kHudGoldenFileId);
    Out(why, n, "HUD symbol 8:37 +0x3ac texture %lu", id);
    return id;
}
// hud.weaponicon (game thread, read only): the texture ids of the 8 HUD weapon symbols, the golden one in front
void ValHudWeaponIcon(char *o, size_t n) {
    if (g_hudLastId) Out(o, n, "golden %lu (last read)", g_hudLastId);
    else Out(o, n, "not read yet");
}
bool RunHudWeaponIcon(const char *, char *o, size_t n) {
    char why[160] = "", list[400] = "", loaded[160] = "";
    const DWORD data = HudData(why, sizeof(why));
    if (!data) {
        Log(1, "[Golden] hud.weaponicon: %s - nothing read", why);
        Out(o, n, "hud.weaponicon: %s", why);
        return true;
    }
    size_t w = 0;
    DWORD golden = 0, goldenBmp = 0;
    for (const HudIcon &h : kHudIcons) {
        DWORD bmp = 0;
        const DWORD id = HudIconId(data, h.member, &bmp);
        if (h.member == kHudGolden) { golden = id; goldenBmp = bmp; }
        const int k = _snprintf_s(list + w, sizeof(list) - w, _TRUNCATE, "%s%s %lu", w ? ", " : "", h.name + 3, id);
        if (k > 0) w += static_cast<size_t>(k);
    }
    const bool ok = golden && TexLoaded(golden, loaded, sizeof(loaded));
    g_hudLastId = golden;
    Log(1, "[Golden] hud.weaponicon: HUD 8:37 data 0x%08lx, textures (bitmap +0x218) %s; golden +0x3ac bitmap 0x%08lx "
           "texture %lu (%s; file init %lu; golden shotgun in a slot %s)", data, list, goldenBmp, golden,
        ok ? "loaded" : (golden ? loaded : "no bitmap yet"), kHudGoldenFileId, GoldenHas() ? "yes" : "no");
    Out(o, n, "hud.weaponicon: golden %lu (%s, file %lu); %s", golden, ok ? "loaded" : "not loaded / none",
        kHudGoldenFileId, list);
    return true;
}
int UstBoxOwner(DWORD screen, DWORD scriptObj) {
    if (!g_box.on || !g_hb.screen) return -1;
    if (scriptObj != g_hb.screen && screen != g_hb.screen) return -1;
    return g_boxHold ? 0 : 1;                // 1 = runs, 0 = stops until accept
}
// the hint.show argument: "{c}<sentence>{/} 1 <s>" or "{c}<name>{/}\n{c}<sentence>{/} 1 <s>"
// 0.23.34 (GSU1d): with a picture, the layout's empty lines above / below (the box grows with its text 🔶)
void UstBoxLines(LONG count, char *o, size_t n) {
    size_t w = 0;
    for (LONG i = 0; i < count && i < 6 && w + 2 < n; ++i) o[w++] = '\n';
    o[w] = 0;
}
void UstBoxCompose(char *o, size_t n, bool picture) {
    char sentence[96] = "", title[96] = "", colour[16] = "gold", top[8] = "", bottom[8] = "";
    DWORD rgb = 0;
    if (picture) {
        BoxLayout l = {};
        LONG k = 0;
        HbLayoutValues(&l, &k);
        UstBoxLines(l.linesTop, top, sizeof(top));
        UstBoxLines(l.linesBottom, bottom, sizeof(bottom));
    }
    if (EscColourParse(g_boxColour, &rgb)) strncpy_s(colour, sizeof(colour), g_boxColour, _TRUNCATE);
    UstSentence(sentence, sizeof(sentence));
    const LONG sec = g_boxSec;
    if (!g_boxText) { Out(o, n, "%s{%s}%s{/}%s 1 %ld", top, colour, sentence, bottom, sec); return; }
    if (!As3GameText(kUstTitleTextId, title, sizeof(title), nullptr, nullptr) || !title[0])
        strncpy_s(title, sizeof(title), "GOLDEN SHOTGUN", _TRUNCATE);
    Out(o, n, "%s{%s}%s{/}\n{%s}%s{/}%s 1 %ld", top, colour, title, colour, sentence, bottom, sec);
}
bool UstBoxOpen(LONG style, const char *why) {
    if (g_box.on) { Log(1, "[Golden] unlock style %ld (%s): our box is still up - not added twice", style, why); return true; }
    if (g_hb.style) {
        Log(0, "[Golden] unlock style %ld (%s): a bench hint is up (hint.close first) - screen 23339 instead", style, why);
        return false;
    }
    DWORD imageId = 0;
    char reason[200] = "", arg[300] = "", answer[256] = "";
    if (style == 5 && g_boxImage) {
        imageId = UstBoxImageId(reason, sizeof(reason));
        if (!imageId)
            Log(1, "[Golden] unlock style 5 (%s): no proven picture id of the golden shotgun - %s; shown as style 4 "
                   "(nothing guessed)", why, reason);
    }
    UstBoxCompose(arg, sizeof(arg), imageId != 0);
    RunHintShow(arg, answer, sizeof(answer));
    if (!g_hb.style) {
        Log(0, "[Golden] unlock style %ld (%s): the box was not added - %s; screen 23339 instead", style, why, answer);
        return false;
    }
    g_hb.imageId = imageId;                  // style 4 / no id: no picture, whatever hint.image says
    g_hb.imagePending = imageId != 0;
    g_box = BoxState{};
    g_box.on = true;
    g_box.style = style;
    g_box.since = GetTickCount();
    g_box.imageId = imageId;
    Log(1, "[Golden] unlock style %ld (%s): bench box added - %s, colour %s, %s, world %s, picture %s (%s); hook "
           "0x78bb0a %ld", style, why, g_boxText ? "name + sentence" : "sentence only", g_boxColour,
        g_boxSec ? "timed (UnlockBoxSec)" : "kept until accept", g_boxHold ? "stops until accept" : "runs",
        imageId ? "on" : "off", imageId ? reason : (style == 5 ? "no proven id" : "style 4"), static_cast<LONG>(g_hnOn));
    return true;
}
// 0.23.32 (MRG3 A12 C): the A counts only once the game showed the prompt (8:9 f8 set the flag +0x50 = 1, as its own
// accept needs it); then the core's A counters are taken as the base. A flag back at 0 without our A (pause menu
// 'paused', or an accept by keyboard, which the pad counters do not see) = one line, the box stays for the pad A
bool UstBoxPromptSeen() {
    const int flag = GsPromptFlag(g_hb.screen);
    if (!g_box.prompt) {
        if (flag != 1) return false;
        g_box.prompt = true;
        g_box.edges = g_apEdges;
        g_box.paused = g_apPaused;
        InterlockedExchange(&g_apBoxNode, static_cast<LONG>(g_hb.node));   // HN5b AcceptNoJump arms for it
        return false;
    }
    if (flag == 0 && !g_box.promptGone && g_apEdges == g_box.edges) {   // a pad A comes before the game's func 9
        g_box.promptGone = true;
        Log(1, "[Golden] unlock style %ld: the box's A line went away without a pad A (pause menu 'paused' = 8:9 func 7, "
               "or a key) - the box stays; a pad A outside the pause closes it", g_box.style);
    }
    return true;
}
// A presses while a pausing screen was up (the pause menu, the PDA): never an accept - one line per press
void UstBoxPauseNotes() {
    const LONG paused = g_apPaused;
    if (paused == g_box.paused) return;
    Log(1, "[Golden] unlock style %ld: %ld pad A press%s in a pausing screen (pause menu / PDA) - not an accept, the box "
           "stays", g_box.style, static_cast<LONG>(paused - g_box.paused), paused - g_box.paused == 1 ? "" : "es");
    g_box.paused = paused;
}
// game thread, every frame (GoldenTick, after HbTick): accept closes the box; the box gone = forgotten
void UstBoxTick() {
    if (!g_box.on) return;
    const DWORD now = GetTickCount();
    if (!g_hb.style) {
        Log(1, "[Golden] unlock style %ld: the box is gone (%lu ms after the add; %s)", g_box.style, now - g_box.since,
            g_box.accepted ? "after accept" : "its time, hint.close / golden.close or a stage change");
        InterlockedExchange(&g_apBoxNode, 0);
        g_box = BoxState{};
        return;
    }
    if (!g_hb.screen || !g_hb.node || g_box.accepted) return;
    // 0.23.32 (MRG3 A12, variant C): accept = a pad A press (core ApPadTick) after the prompt was up, with no pausing
    // screen up at the press - not "the screen left the UI stack" (the pause menu did that too, func 7 'paused', and
    // closed the box) and not the flag +0x50 (the pause clears it as well, and after a pause it never comes back)
    if (!UstBoxPromptSeen()) return;
    UstBoxPauseNotes();
    const LONG edges = g_apEdges;
    if (edges == g_box.edges) return;
    g_box.accepted = true;
    InterlockedExchange(&g_apBoxNode, 0);
    HbPictureBack("accept: pad A");          // (GSU1b) before the node goes, also after a pause
    const unsigned __int64 clock = HaOk() ? HaNow() : 0;
    if (!clock) {
        Log(0, "[Golden] unlock style %ld: accepted after %lu ms, but the popup clock / tick checks failed - the box stays "
               "(golden.close)", g_box.style, now - g_box.since);
        return;
    }
    HaNodeSet(g_hb.node, clock, 0);
    Log(1, "[Golden] unlock style %ld: accepted after %lu ms - pad A (%ld press%s since the prompt), node 0x%08lx time -> "
           "now (closes next frame)", g_box.style, now - g_box.since, static_cast<LONG>(edges - g_box.edges),
        edges - g_box.edges == 1 ? "" : "es", g_hb.node);
}
// the box settings (sub-module UnlockStyle): bools and the colour / id as text
void ValBoxText(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_boxText)); }
bool RunBoxBool(volatile LONG *var, const char *key, const char *what, const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, *var != 0);
    InterlockedExchange(var, on ? 1 : 0);
    IniKeepInt("Golden", key, on ? 1 : 0);
    UstHookWant();
    Log(1, "[Golden] %s = %d (%s; next golden.screen / unlock)", key, on ? 1 : 0, what);
    Out(o, n, "[Golden] %s = %d (%s; next golden.screen / unlock)", key, on ? 1 : 0, what);
    return true;
}
bool RunBoxText(const char *a, char *o, size_t n) {
    return RunBoxBool(&g_boxText, "UnlockBoxText", "styles 4 / 5: 1 = name + sentence, 0 = sentence only", a, o, n);
}
void ValBoxImage(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_boxImage)); }
bool RunBoxImage(const char *a, char *o, size_t n) {
    return RunBoxBool(&g_boxImage, "UnlockBoxImage", "style 5: the golden shotgun's picture left", a, o, n);
}
void ValBoxHold(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_boxHold)); }
bool RunBoxHold(const char *a, char *o, size_t n) {
    return RunBoxBool(&g_boxHold, "UnlockBoxHold", "styles 4 / 5: 1 = the world stops until accept", a, o, n);
}
void ValBoxSec(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_boxSec)); }
bool UstRunInt(volatile LONG *var, const char *key, LONG lo, LONG hi, const char *arg, char *o, size_t n);   // below
bool RunBoxSec(const char *a, char *o, size_t n) { return UstRunInt(&g_boxSec, "UnlockBoxSec", 0, 60, a, o, n); }
void ValBoxColour(char *o, size_t n) { Out(o, n, "%s", g_boxColour); }
bool RunBoxColour(const char *arg, char *o, size_t n) {
    DWORD rgb = 0;
    const char *kinds = "gold, blue, green, red, white, violet, orange or rrggbb";
    if (!arg || !arg[0]) { Out(o, n, "[Golden] UnlockBoxColour = %s (%s)", g_boxColour, kinds); return true; }
    if (!EscColourParse(arg, &rgb)) { Out(o, n, "golden.box.colour: %s", kinds); return true; }
    strncpy_s(g_boxColour, sizeof(g_boxColour), arg, _TRUNCATE);
    IniKeep("Golden", "UnlockBoxColour", g_boxColour);
    Log(1, "[Golden] UnlockBoxColour = %s (%06lx; next golden.screen / unlock)", g_boxColour, rgb);
    Out(o, n, "[Golden] UnlockBoxColour = %s (%06lx; next golden.screen / unlock)", g_boxColour, rgb);
    return true;
}
void ValBoxImageId(char *o, size_t n) {
    if (g_boxImageId) Out(o, n, "%ld", static_cast<LONG>(g_boxImageId));
    else Out(o, n, "0 (the HUD symbol's own texture)");
}
// golden.box.imageid <id> | off: an id only when it is in the texture hash now (measured live, nothing guessed)
bool RunBoxImageId(const char *arg, char *o, size_t n) {
    char err[160] = "", *end = nullptr;
    if (!arg || !arg[0]) { ValBoxImageId(o, n); return true; }
    if (!_stricmp(arg, "off") || !strcmp(arg, "0")) {
        // 0.23.32 (MRG3): "0", not empty - an empty key would read back as the default 7036 at the next start
        InterlockedExchange(&g_boxImageId, 0);
        IniKeepInt("Golden", "UnlockBoxImageId", 0);
        Out(o, n, "[Golden] UnlockBoxImageId = 0 (style 5 takes the HUD symbol while the golden shotgun is in a slot)");
        return true;
    }
    const unsigned long id = strtoul(arg, &end, 0);
    if (!end || *end || !id || id > 0x7fffffff) { Out(o, n, "golden.box.imageid <texture id> | off"); return true; }
    if (!TexLoaded(id, err, sizeof(err))) { Out(o, n, "golden.box.imageid %lu refused: %s", id, err); return true; }
    InterlockedExchange(&g_boxImageId, static_cast<LONG>(id));
    IniKeepInt("Golden", "UnlockBoxImageId", static_cast<long>(id));
    Log(1, "[Golden] UnlockBoxImageId = %lu (loaded now; style 5 and hint.image golden take it)", id);
    Out(o, n, "[Golden] UnlockBoxImageId = %lu (style 5 / hint.image golden)", id);
    return true;
}
// ---- 0.23.34 (GSU1d): golden.box.layout / pos / size / alpha / layer - at once on an open style-5 box ----
// the open unlock box with its picture: layout and alpha again (empty lines only at the next box); text for the answer
void BoxLayoutNow(char *note, size_t n) {
    DWORD screen = 0, data = 0;
    char err[96] = "";
    const DWORD node = g_box.on && g_hb.imageId ? PopupFindNode(kHbName, &screen) : 0;
    if (!node || node != g_hb.node || !screen || !ReadDword(screen + 0xc, &data) || !data || !g_hb.picBmp) {
        Out(note, n, "next golden.screen / unlock");
        return;
    }
    HbLayoutApply(data, "setting changed");
    if (g_hb.veil) { Out(note, n, "open box: applied (picture still veiled)"); return; }
    const float rgba[4] = {g_hb.picColourOld[0], g_hb.picColourOld[1], g_hb.picColourOld[2], HbPictureAlpha()};
    const bool ok = !g_hb.picColourSaved || BitmapColourSet(g_hb.picBmp, rgba, err, sizeof(err));
    Out(note, n, "open box: applied%s%s; empty lines from the next box", ok ? "" : ", alpha not set: ", ok ? "" : err);
}
void ValBoxLayout(char *o, size_t n) {
    BoxLayout l = {};
    LONG k = 0;
    HbLayoutValues(&l, &k);
    Out(o, n, "%ld %s", k, l.name);
}
bool RunBoxLayout(const char *arg, char *o, size_t n) {
    char note[128] = "";
    if (!arg || !arg[0]) {
        Out(o, n, "golden.box.layout 1 left | 2 right | 3 above (default) | 4 below | 5 behind 35 %% | 6 slightly behind 60 %%");
        return true;
    }
    const LONG v = atol(arg);
    if (v < 1 || v > kBoxLayoutCount) { Out(o, n, "golden.box.layout: 1 .. 6"); return true; }
    InterlockedExchange(&g_boxLayout, v);
    IniKeepInt("Golden", "UnlockBoxLayout", v);
    BoxLayoutNow(note, sizeof(note));
    Log(1, "[Golden] UnlockBoxLayout = %ld '%s' (%s)", v, kBoxLayouts[v - 1].name, note);
    Out(o, n, "[Golden] UnlockBoxLayout = %ld %s (%s)", v, kBoxLayouts[v - 1].name, note);
    return true;
}
// "a b" (two numbers) or "off" / empty = the layout's value
bool RunBoxPair(char *var, size_t size, const char *key, const char *arg, char *o, size_t n) {
    char note[128] = "";
    float a = 0.0f, b = 0.0f;
    if (!arg || !arg[0]) { Out(o, n, "[Golden] %s = %s (two numbers, off = the layout's)", key, var[0] ? var : "layout"); return true; }
    const bool off = !_stricmp(arg, "off");
    if (!off && sscanf_s(arg, "%f %f", &a, &b) != 2) { Out(o, n, "golden.box: %s needs two numbers or off", key); return true; }
    if (off) var[0] = 0;
    else Out(var, size, "%.2f %.2f", a, b);
    IniKeep("Golden", key, var);
    BoxLayoutNow(note, sizeof(note));
    Log(1, "[Golden] %s = '%s' (%s)", key, var, note);
    Out(o, n, "[Golden] %s = %s (%s)", key, var[0] ? var : "layout", note);
    return true;
}
void ValBoxPos(char *o, size_t n) { Out(o, n, "%s", g_boxPos[0] ? g_boxPos : "layout"); }
bool RunBoxPos(const char *a, char *o, size_t n) { return RunBoxPair(g_boxPos, sizeof(g_boxPos), "UnlockBoxImagePos", a, o, n); }
void ValBoxSize(char *o, size_t n) { Out(o, n, "%s", g_boxSize[0] ? g_boxSize : "layout"); }
bool RunBoxSize(const char *a, char *o, size_t n) {
    return RunBoxPair(g_boxSize, sizeof(g_boxSize), "UnlockBoxImageSize", a, o, n);
}
bool RunBoxIntNow(volatile LONG *var, const char *key, LONG lo, LONG hi, const char *arg, char *o, size_t n) {
    char note[128] = "";
    if (!arg || !arg[0]) { Out(o, n, "[Golden] %s = %ld (%ld .. %ld, -1 = the layout's)", key, static_cast<LONG>(*var), lo, hi); return true; }
    const LONG v = atol(arg);
    if (v < lo || v > hi) { Out(o, n, "[Golden] %s: %ld .. %ld", key, lo, hi); return true; }
    InterlockedExchange(var, v);
    IniKeepInt("Golden", key, v);
    BoxLayoutNow(note, sizeof(note));
    Log(1, "[Golden] %s = %ld (%s)", key, v, note);
    Out(o, n, "[Golden] %s = %ld (%s)", key, v, note);
    return true;
}
void ValBoxAlpha(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_boxAlpha)); }
bool RunBoxAlpha(const char *a, char *o, size_t n) { return RunBoxIntNow(&g_boxAlpha, "UnlockBoxImageAlpha", -1, 100, a, o, n); }
void ValBoxLayer(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_boxLayer)); }
bool RunBoxLayer(const char *a, char *o, size_t n) { return RunBoxIntNow(&g_boxLayer, "UnlockBoxImageLayer", -1, 1, a, o, n); }
bool HbIsItem(const char *id) { return !_strnicmp(id, "hint.", 5); }
bool HbItemWhy(const char *, char *why, size_t n) {
    if (g_ustChecked >= 0) return false;
    Out(why, n, "HintBench: popup byte checks failed (TruMenu.log [Golden] unlock style)");
    return true;
}
// 0.23.4 (GR2): no [Golden] UnlockHold in TruMenu.ini - the 0.23.3 keys say what the owner had: UnlockPauseBy 1 =
// the message ran with [Hints] NoFreeze, 0 / 2 (or none) = with [Hints] UnlockScreen (23339, the default style).
// Neither key = the default 1. One log line; nothing is written (golden.hold writes UnlockHold).
const int kUstAbsent = 987654;              // "no such key" (positive: GetPrivateProfileInt and negative values)
LONG UstHoldFromOld(const char *ini) {
    const int by = static_cast<int>(GetPrivateProfileIntA("Golden", "UnlockPauseBy", kUstAbsent, ini));
    const int screen = static_cast<int>(GetPrivateProfileIntA("Hints", "UnlockScreen", kUstAbsent, ini));
    if (by == kUstAbsent && screen == kUstAbsent) return 1;
    const bool byNoFreeze = by == 1;
    const int runs = byNoFreeze ? OptInt(ini, "Hints", "NoFreeze") : (screen == kUstAbsent ? 0 : screen);
    const LONG hold = runs ? 0 : 1;
    Log(1, "[Golden] UnlockHold not in TruMenu.ini - taken from the old keys: UnlockPauseBy %s, [Hints] %s = %d -> "
           "UnlockHold %ld (%s); golden.hold writes the new key, the old ones are no longer read",
        by == kUstAbsent ? "none" : (byNoFreeze ? "1" : "0 / 2"), byNoFreeze ? "NoFreeze" : "UnlockScreen", runs, hold,
        UstHoldName(hold));
    return hold;
}
void UstReadOptions(const char *ini) {
    LONG style = OptInt(ini, "Golden", "UnlockStyle");
    LONG sec = OptInt(ini, "Golden", "UnlockHintSec");
    LONG hold = static_cast<LONG>(GetPrivateProfileIntA("Golden", "UnlockHold", kUstAbsent, ini));
    if (hold == kUstAbsent) hold = UstHoldFromOld(ini);
    InterlockedExchange(&g_ustStyle, style < 0 || style > 5 ? 0 : style);   // 0.23.30 (GSU1): 4 / 5 = the bench box
    InterlockedExchange(&g_ustHold, hold != 0 ? 1 : 0);
    InterlockedExchange(&g_boxText, OptInt(ini, "Golden", "UnlockBoxText") != 0 ? 1 : 0);
    InterlockedExchange(&g_boxImage, OptInt(ini, "Golden", "UnlockBoxImage") != 0 ? 1 : 0);
    InterlockedExchange(&g_boxHold, OptInt(ini, "Golden", "UnlockBoxHold") != 0 ? 1 : 0);
    const LONG boxSec = OptInt(ini, "Golden", "UnlockBoxSec"), boxId = OptInt(ini, "Golden", "UnlockBoxImageId");
    InterlockedExchange(&g_boxSec, boxSec < 0 || boxSec > 60 ? 0 : boxSec);
    InterlockedExchange(&g_boxImageId, boxId > 0 ? boxId : 0);   // empty = unknown
    char colour[16] = "";
    DWORD rgb = 0;
    OptString(ini, "Golden", "UnlockBoxColour", colour, sizeof(colour));
    strncpy_s(g_boxColour, sizeof(g_boxColour), EscColourParse(colour, &rgb) ? colour : "gold", _TRUNCATE);
    // 0.23.34 (GSU1d): the picture's layout and fine values
    const LONG layout = OptInt(ini, "Golden", "UnlockBoxLayout");
    const LONG alpha = OptInt(ini, "Golden", "UnlockBoxImageAlpha"), layer = OptInt(ini, "Golden", "UnlockBoxImageLayer");
    InterlockedExchange(&g_boxLayout, layout < 1 || layout > kBoxLayoutCount ? kBoxLayoutDefault : layout);
    InterlockedExchange(&g_boxAlpha, alpha < -1 || alpha > 100 ? -1 : alpha);
    InterlockedExchange(&g_boxLayer, layer < -1 || layer > 1 ? -1 : layer);
    OptString(ini, "Golden", "UnlockBoxImagePos", g_boxPos, sizeof(g_boxPos));
    OptString(ini, "Golden", "UnlockBoxImageSize", g_boxSize, sizeof(g_boxSize));
    UstHookWant();
    InterlockedExchange(&g_ustHintSec, sec < 2 || sec > 60 ? 8 : sec);
    InterlockedExchange(&g_ustTitleY10, OptInt(ini, "Golden", "UnlockTitleY10"));
    InterlockedExchange(&g_ustSentenceY10, OptInt(ini, "Golden", "UnlockSentenceY10"));
    InterlockedExchange(&g_ustHintMark, OptInt(ini, "Golden", "UnlockHintMark") != 0 ? 1 : 0);
}
// an int key of the sub-module: no argument = show it, else range-checked and written to TruMenu.ini
bool UstRunInt(volatile LONG *var, const char *key, LONG lo, LONG hi, const char *arg, char *o, size_t n) {
    if (!arg || !arg[0]) { Out(o, n, "[Golden] %s = %ld (%ld .. %ld)", key, static_cast<LONG>(*var), lo, hi); return true; }
    const LONG v = atol(arg);
    if (v < lo || v > hi) { Out(o, n, "[Golden] %s: %ld .. %ld", key, lo, hi); return true; }
    InterlockedExchange(var, v);
    IniKeepInt("Golden", key, v);
    Log(1, "[Golden] %s = %ld (TruMenu.ini; next golden.screen / unlock)", key, v);
    Out(o, n, "[Golden] %s = %ld (next golden.screen / unlock)", key, v);
    return true;
}
void ValUstStyle(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_ustStyle)); }
bool RunUstStyle(const char *arg, char *o, size_t n) {
    const LONG v = arg && arg[0] ? atol(arg) : (g_ustStyle + 1) % 6;   // no argument = the next style
    if (v < 0 || v > 5) { Out(o, n, "golden.style <0 .. 5>"); return true; }
    InterlockedExchange(&g_ustStyle, v);
    UstHookWant();                           // 0.23.30 (GSU1): styles 4 / 5 follow [Golden] UnlockBoxHold
    IniKeepInt("Golden", "UnlockStyle", v);
    Log(1, "[Golden] unlock style -> %ld (%s); takes effect at the next unlock message / golden.screen", v, UstStyleName(v));
    Out(o, n, "golden.style %ld = %s (next golden.screen / unlock)", v, UstStyleName(v));
    return true;
}
// 0.23.4 (GR2): golden.hold - a bool (no argument toggles, as every bool; menu get golden.hold reads it)
void ValUstHold(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_ustHold)); }
bool RunUstHold(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_ustHold != 0);
    InterlockedExchange(&g_ustHold, on ? 1 : 0);
    UstHookWant();
    IniKeepInt("Golden", "UnlockHold", on ? 1 : 0);
    Log(1, "[Golden] golden.hold %d: the unlock message %s (style %ld)", on ? 1 : 0, UstHoldName(on ? 1 : 0),
        static_cast<LONG>(g_ustStyle));
    Out(o, n, "golden.hold %d = %s; [Golden] UnlockHold written; style %ld%s", on ? 1 : 0, UstHoldName(on ? 1 : 0),
        static_cast<LONG>(g_ustStyle), g_ustStyle == 2 ? " (top right: never holds)" : "");
    return true;
}
void ValUstTitleY(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_ustTitleY10)); }
bool RunUstTitleY(const char *a, char *o, size_t n) { return UstRunInt(&g_ustTitleY10, "UnlockTitleY10", -80, 80, a, o, n); }
void ValUstSentenceY(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_ustSentenceY10)); }
bool RunUstSentenceY(const char *a, char *o, size_t n) {
    return UstRunInt(&g_ustSentenceY10, "UnlockSentenceY10", -80, 80, a, o, n);
}
void ValUstHintSec(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_ustHintSec)); }
bool RunUstHintSec(const char *a, char *o, size_t n) { return UstRunInt(&g_ustHintSec, "UnlockHintSec", 2, 60, a, o, n); }
void ValUstState(char *o, size_t n) {
    // 0.23.7 (GR3): "23339 runs" was the switch only; the walk's own count / last answer for the open 23339 now beside it
    Out(o, n, "style %ld (%s); golden.hold %ld: %s - now 23339 %s, popup %s; popup %s (node 0x%08lx, screen 0x%08lx), "
        "form word %s; checks %s; 23339 %s, pause walk asked %lu x, last answer %d", static_cast<LONG>(g_ustStyle),
        UstStyleName(g_ustStyle), static_cast<LONG>(g_ustHold),
        UstHoldName(g_ustHold), g_hnOn && UstRuns(false) ? "runs" : "stops",
        g_ustStyle == 2 || (g_hnOn && UstRuns(true)) ? "runs" : "stops",
        g_ust.style ? "up" : "none", g_ust.node, g_ust.screen, g_ust.section9 ? "ours" : "original",
        g_ustChecked > 0 ? "ok" : (g_ustChecked < 0 ? "FAILED" : "not run yet"), g_us.slot ? "open" : "closed", g_us.asked,
        g_us.answer);
}
// greyed rows: the heights only for style 0, the seconds only for style 2 (switch the style first)
bool UstItemWhy(const char *id, char *why, size_t n) {
    const bool layout = !_stricmp(id, "golden.style.titley") || !_stricmp(id, "golden.style.sentencey");
    if (layout && g_ustStyle != 0) { Out(why, n, "UnlockStyle: only style 0 (screen 23339 corrected)"); return true; }
    if (!_stricmp(id, "golden.style.hintsec") && g_ustStyle != 2) { Out(why, n, "UnlockStyle: only style 2 (top right)"); return true; }
    return false;                            // 0.23.30 (GSU1): the box rows stay usable before the style is 4 / 5
}
bool UstIsItem(const char *id) {
    return !_strnicmp(id, "golden.style", 12) || !_stricmp(id, "golden.hold") || !_strnicmp(id, "golden.box.", 11);
}
void GoldenShutdown() {
    LiRestore("shutdown");                   // 0.23.80 (GSF1): m70's name may point into TruMenu.asi
    UstModeRestore("shutdown");
    HbModeRestore("shutdown");               // 0.23.27 (HB2)
    HbColourBack("shutdown");                // 0.23.28b (HN5)
}

// ---- 0.23.4 (GR2, owner 2026-12-07 20:53 - 21:00): status row, switch rows with their state ----
// The bar shows a switch row's value = the switch (what golden.pda / golden.hud write); the state of the work behind it
// comes from GoldenRowNote in brackets ("on (waits for unlock)"); the status row golden.status shows its text in the
// row itself. Reads only flags and the 15 weapon slots / reward bit 219 (guarded reads, any thread).
bool GoldenUnlockedNow() { return g_goldenUnlocked != 0 || RewardBit(kGoldenIndex) == 1; }
const char *GoldenPdaWord(bool de) {
    if (!g_wp6Want) return de ? "aus" : "off";
    if (g_wp6On == 1) return de ? "an" : "on";
    return de ? "wartet" : "waits";
}
// 0.23.7 (GR3, owner #tgr2): "unlocked yes" (bit 219 or the INI) beside the row "unlocked (all saves) off" read as a
// contradiction - the two sources are named apart now: the relic of this save (reward bit 219) and the INI for all saves
void GoldenStatusText(bool de, char *o, size_t n) {
    const int bit = RewardBit(kGoldenIndex);
    const bool all = g_goldenUnlocked != 0, has = GoldenHas();
    const char *relic = bit < 0 ? "?" : (bit ? (de ? "ja" : "yes") : (de ? "nein" : "no"));
    if (de) {
        Out(o, n, "Relikt in diesem Spielstand aufgenommen %s \302\267 f\303\274r alle Spielst\303\244nde (INI) %s \302\267 "
            "im Platz %s \302\267 PDA-Eintrag %s", relic, all ? "ja" : "nein", has ? "ja" : "nein", GoldenPdaWord(true));
        return;
    }
    Out(o, n, "relic picked up in this save %s \302\267 unlocked for all saves (INI) %s \302\267 in slot %s \302\267 PDA "
        "entry %s", relic, all ? "yes" : "no", has ? "yes" : "no", GoldenPdaWord(false));
}
void ValGoldenStatus(char *o, size_t n) { GoldenStatusText(false, o, n); }
bool GoldenPdaNote(bool de, char *o, size_t n) {
    if (!g_wp6Want) return false;
    if (g_wp6On == 1) Out(o, n, "%s", de ? "im PDA" : "in the PDA");
    else if (!GoldenPdaOffered()) Out(o, n, "%s", g_wp6Owned ? (de ? "wartet auf Freischaltung / Waffe" : "waits for unlock / "
                                                                 "weapon") : (de ? "wartet auf Freischaltung" : "waits for unlock"));
    else Out(o, n, "%s", de ? "wartet: PDA zu / geladen" : "waits: PDA closed / loaded");
    return true;
}
// 0.23.49 (GS8b 4, B5)
bool GoldenPda2Note(bool de, char *o, size_t n) {
    if (!g_wp8Want) return false;
    if (g_wp8Refused) Out(o, n, "%s", de ? "abgelehnt" : "refused");
    else if (g_wp8On == 1) Out(o, n, "%s", de ? "im Inventar" : "in the inventory");
    else if (!GoldenPdaOffered()) Out(o, n, "%s", de ? "wartet auf Freischaltung / Waffe" : "waits for unlock / weapon");
    else Out(o, n, "%s", de ? "wartet: PDA zu / geladen" : "waits: PDA closed / loaded");
    return true;
}
bool GoldenHudNote(bool de, char *o, size_t n) {
    if (g_wnExe) { Out(o, n, "%s", de ? "in der exe" : "in exe"); return true; }   // 0.23.26 (GS8)
    if (g_wnRefused) { Out(o, n, "%s", de ? "abgelehnt" : "refused"); return true; }
    if (g_wnWant == g_wnOn) return false;
    Out(o, n, "%s", g_wnWant ? (de ? "wartet" : "waits") : (de ? "noch aktiv" : "still on"));
    return true;
}
// 0.23.26 (GS8 B6)
bool GoldenLoadMenuNote(bool de, char *o, size_t n) {
    if (!g_lmWant) return false;
    if (g_lmRefused) Out(o, n, "%s", de ? "abgelehnt" : "refused");
    else if (g_lmOn == 1) Out(o, n, "%s", de ? "6 Eintr\303\244ge" : "6 entries");
    else if (!GoldenUnlockedNow()) Out(o, n, "%s", de ? "wartet auf Freischaltung" : "waits for unlock");
    else Out(o, n, "%s", de ? "wartet auf Ladebildschirm-Daten" : "waits for the loading-screen data");
    return true;
}
bool GoldenLoadRowsNote(bool de, char *o, size_t n) {
    if (g_lmRefused) { Out(o, n, "%s", de ? "abgelehnt" : "refused"); return true; }
    if (!g_lmData) return false;
    Out(o, n, de ? "Zeilen %s (Datei %lu)" : "rows %s (file %lu)", g_lrOn == 1 ? "6" : "5", g_lmRowsOrig);
    return true;
}
bool GoldenEnabledNote(bool de, char *o, size_t n) {
    if (!g_goldenOn) return false;
    if (GoldenHas()) Out(o, n, "%s", de ? "im Platz" : "in slot");
    else if (GoldenUnlockedNow()) Out(o, n, "%s", de ? "wartet auf Geben" : "waits to give");
    else Out(o, n, "%s", de ? "wartet auf Relikt" : "waits for the relic");
    return true;
}
bool GoldenHoldNote(bool de, char *o, size_t n) {
    if (g_ustStyle == 2) { Out(o, n, "%s", de ? "Stil 2 h\303\244lt nie" : "style 2 never holds"); return true; }
    if (g_ustHold || g_hnOn) return false;
    Out(o, n, "%s", de ? "Haken 0x78bb0a fehlt" : "hook 0x78bb0a not in");
    return true;
}
// TruMenu_Module.h g_qbRowNote: the state text of a module row, false = none
bool GoldenRowNote(const char *id, bool de, char *o, size_t n) {
    if (!_stricmp(id, "golden.status")) { GoldenStatusText(de, o, n); return true; }
    if (!_stricmp(id, "golden.pda")) return GoldenPdaNote(de, o, n);
    if (!_stricmp(id, "golden.pda2")) return GoldenPda2Note(de, o, n);   // 0.23.49 (GS8b 4)
    if (!_stricmp(id, "golden.hud")) return GoldenHudNote(de, o, n);
    if (!_stricmp(id, "golden.enabled")) return GoldenEnabledNote(de, o, n);
    if (!_stricmp(id, "golden.hold")) return GoldenHoldNote(de, o, n);
    if (!_stricmp(id, "golden.loadmenu")) return GoldenLoadMenuNote(de, o, n);   // 0.23.26 (GS8 B6)
    if (!_stricmp(id, "golden.loadrows")) return GoldenLoadRowsNote(de, o, n);
    return false;
}

// ---- MOD1: the module's interface to the core ----
// ReadOptions (start, settings.reset): the [Golden] keys (0.22.97 .. 0.23.0, moved unchanged from the core's ReadOptions)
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
    InterlockedExchange(&g_usSentence, OptInt(ini, "Golden", "ScreenSentence") != 0 ? 1 : 0); // 0.23.0 (GI1)
    InterlockedExchange(&g_wp6Want, OptInt(ini, "Golden", "PdaEntry") != 0 ? 1 : 0);          // 0.22.99 (GS7, B3)
    InterlockedExchange(&g_lmWant, OptInt(ini, "Golden", "LoadMenu") != 0 ? 1 : 0);           // 0.23.26 (GS8 B6, E18)
    InterlockedExchange(&g_lrWant, OptInt(ini, "Golden", "LoadMenuRows6") != 0 ? 1 : 0);      // 0.23.26 (GS8 B6, E23)
    InterlockedExchange(&g_paWant, OptInt(ini, "Golden", "PdaAmmo") != 0 ? 1 : 0);            // 0.23.26 (GS8 B4, E24)
    {                                                                                          // 0.23.49 (GS8b 1)
        const int mode = OptInt(ini, "Golden", "GiveAmmo");
        InterlockedExchange(&g_gaMode, mode < 0 ? 0 : (mode > 2 ? 2 : mode));
    }
    InterlockedExchange(&g_wp6Owned, OptInt(ini, "Golden", "PdaOwned") != 0 ? 1 : 0);         // 0.23.49 (GS8b 3)
    InterlockedExchange(&g_wp8Want, OptInt(ini, "Golden", "PdaPage2") != 0 ? 1 : 0);          // 0.23.49 (GS8b 4, B5, E25)
    {                                                                                          // 0.23.50 (GS8c)
        const int mode = OptInt(ini, "Golden", "LoadoutImage");
        InterlockedExchange(&g_liMode, mode < 0 ? 0 : (mode > 2 ? 2 : mode));
    }
    InterlockedExchange(&g_liSizeX, LiClampSize(OptInt(ini, "Golden", "LoadoutImageSizeX")));   // 0.23.80 (GSF1)
    InterlockedExchange(&g_liSizeY, LiClampSize(OptInt(ini, "Golden", "LoadoutImageSizeY")));
    InterlockedExchange(&g_liFileCheck, OptInt(ini, "Golden", "LoadoutImageFileCheck") != 0 ? 1 : 0);
    g_liGoldFile = -1;
    InterlockedExchange(&g_lpWant, OptInt(ini, "Golden", "LoadMenuPoll") != 0 ? 1 : 0);        // 0.23.80 (GSF1 / GSW1)
    UstReadOptions(ini);                                                                       // 0.23.3 (UX2)
    g_unlockOwner = UstOwner;                // the core's [Hints] pause / auto-hide walk asks the sub-module
    g_qbRowNote = GoldenRowNote;             // 0.23.4 (GR2): the state beside the switch rows, the status row
}
// weapon.give (given) / weapon.take (taken), game thread
void GoldenWeaponNote(const char *name, bool given) {
    if (given) GoldenNoteGiven(name);
    else GoldenNoteTaken(name);
}
// the sub-module of an item: Port = golden.hud, Unlock = every other golden.* item
bool GoldenIsPort(const char *id) { return !_stricmp(id, "golden.hud"); }
// 0.23.26 (GS8 B6): both loading-screen items (Unlock golden.loadmenu, Port golden.loadrows) need the 9 byte checks
bool GoldenIsLoadMenu(const char *id) {
    return !_stricmp(id, "golden.loadmenu") || !_stricmp(id, "golden.loadrows") || !_stricmp(id, "golden.loadimage") ||
           !_stricmp(id, "golden.loadimgsize") || !_stricmp(id, "golden.loadimgcheck") ||
           !_stricmp(id, "golden.loadpoll");   // 0.23.80 (GSF1)
}
const char *GoldenUnlockWhy() {
    if (!g_weaponOk) return "Unlock: byte check of WM::GiveWeaponByName / main state failed (TruMenu.log '0.3 checks')";
    if (!g_slotsOk) return "Unlock: byte checks of the weapon slots failed (TruMenu.log '0.4 checks')";
    if (!g_p5Ok) return "Unlock: byte checks of the debug view P5 failed (reward bit; TruMenu.log '0.22.37')";
    return "";
}
// true + reason = the item's sub-module has no state now (rows greyed, commands refused); cheap (flags only)
bool GoldenItemWhy(const char *id, char *why, size_t n) {
    if (UstIsItem(id)) return UstItemWhy(id, why, n);   // 0.23.3 (UX2): sub-module UnlockStyle
    if (!_stricmp(id, "hud.weaponicon")) return false;  // 0.23.30 (GSU1): read only, answers itself when no HUD is up
    if (HbIsItem(id)) return HbItemWhy(id, why, n);     // 0.23.27 (HB2): sub-module HintBench
    if (GoldenIsLoadMenu(id) && g_lmOk == 0) {
        Out(why, n, "Loading screen: byte checks of the 8:6 manager / menu list failed (TruMenu.log [Golden] loading screen)");
        return true;
    }
    if (!_stricmp(id, "golden.loadrows")) return false;   // Port part: needs only the loading-screen checks
    if (GoldenIsPort(id)) {
        if (g_wnExe || !g_wnRefused) return false;   // 0.23.26 (GS8): in the exe = not greyed, the note says so
        Out(why, n, "Port: bytes at 0x%08lx are neither the original nor ours (TruMenu.log [Golden] HUD name)", kWnCmp);
        return true;
    }
    const char *unlock = GoldenUnlockWhy();
    if (!unlock[0]) return false;
    Out(why, n, "%s", unlock);
    return true;
}
void GoldenModuleState(char *o, size_t n) {
    const char *unlock = GoldenUnlockWhy();
    Out(o, n, "Port (HUD name kind 5) %s, patched %ld, loading-screen rows %s; Unlock (relic %d) %s, screen 23339 checks "
        "%s, PDA entry 6 %ld, loading-screen entry 6 %ld (checks %s); UnlockStyle %ld, hold %ld, popup checks %s",
        g_wnExe ? "in exe (ours.tu77bd80)" : (g_wnRefused ? "refused (foreign bytes)" : (g_wnWant ? "wanted" : "off")),
        static_cast<LONG>(g_wnOn), g_lrOn == 1 ? "6" : "5", kGoldenIndex,
        unlock[0] ? unlock : (g_goldenOn ? "on" : "off"),
        g_usChecked > 0 ? "ok" : (g_usChecked < 0 ? "FAILED (toast)" : "not run yet"), static_cast<LONG>(g_wp6On),
        static_cast<LONG>(g_lmOn), g_lmOk > 0 ? "ok" : (g_lmOk < 0 ? "not run yet" : "FAILED"),
        static_cast<LONG>(g_ustStyle), static_cast<LONG>(g_ustHold),
        g_ustChecked > 0 ? "ok" : (g_ustChecked < 0 ? "FAILED (23339)" : "not run yet"));
}

}  // namespace

// ---- MOD1: the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kGoldenOpts[] = {   TRUMENU_MODULE_TABLE(Golden, OPTS)
    {"Golden", "Enabled", "1", "0.22.97 (GS4, golden.enabled): 1 = once per second in a level TruMenu reads reward bit 219 "
                               "(the DLC 1 relic, intro 9475 in\ndlc_dungeon); set and wp_dlc_gold_shotgun in none of "
                               "the 15 weapon slots -> it gives the weapon (WM::GiveWeaponByName,\nloads it); the pickup "
                               "shows a toast. A new build, no original trigger; never a second one; 0 = off"},
    {"Golden", "HudName", "1", "0.22.97 (GS4, golden.hud): 1 = the HUD names weapon kind 5 'wp_dlc_gold_shotgun' (port of "
                               "the title update's sixth case of 0x77bd80;\nmemory only, bytes checked; 0 = the PC's five "
                               "cases, kind 5 shows as the pistol)"},
    {"Golden", "Unlocked", "0", "0.22.98 (GS6, golden.unlocked): written 1 by TruMenu at the first pickup of the relic - "
                                "the unlock then counts across saves\n(the weapon in every save and game part, no second "
                                "message); 0 = only saves with reward bit 219"},
    {"Golden", "GiveDelayMs", "500", "0.22.99 (GS7, golden.delay): the wait in ms (0 .. 5000) before the golden shotgun "
                                     "is given after a pause (death, load,\ncostume switch) or a new player; was a fixed "
                                     "3000"},
    {"Golden", "Screen", "1", "0.22.99 (GS7, golden.unlockscreen): 1 = the first unlock opens the game's own screen 23339 "
                              "(dlc_dungeon) the way the popup\nmanager opens its screens, it stops the game until accept; "
                              "the toast only when that fails; 0 = the toast"},
    {"Golden", "ScreenTitle", "1", "0.22.99 (GS7, golden.title): 1 = screen 23339 shows its heading (text 5174, the weapon "
                                   "name since GS4); 0 = hidden as the\noriginal constructor does"},
    {"Golden", "ScreenSentence", "1", "0.23.0 (GI1, golden.sentence): 1 = screen 23339 shows its developer sentence - the "
                                      "init words of m2 (uidebugtext, 10 words\nthe converter wrote wrong) as on the Xbox, "
                                      "memory only, each word checked; 0 = the installed words (the sentence stays\ninvisible)"},
    {"Golden", "PdaEntry", "1", "0.22.99 (GS7, golden.pda): 1 = once unlocked the PDA weapon page (g_pda 3360) lists the "
                                "golden shotgun as entry 6 (memory\nonly, words checked, written while the PDA is closed); "
                                "0 = five entries as the original"},
    // 0.23.26 (GS8 B6): the loading screen's weapon menu (generalbank 8:6)
    {"Golden", "LoadMenu", "1", "0.23.26 (GS8, golden.loadmenu): 1 = once unlocked the loading screen's weapon menu "
                                "(generalbank 8:6) lists the golden shotgun as\nentry 6 (memory only, words checked; the next "
                                "new loading screen shows it); 0 = five entries as the original"},
    {"Golden", "LoadMenuRows6", "1", "0.23.26 (GS8, golden.loadrows): 1 = the rows word of that menu (8:6 +0xed20) is 6 as "
                                     "in the title update (port fix; the PC\nfile has 5); 0 = the file's value"},
    {"Golden", "PdaAmmo", "1", "0.23.26 (GS8, golden.pdaammo): 1 = the PDA weapon page shows the golden shotgun's shells "
                               "(ammo type 1; the original asks type 5,\nwhich shows 10000); memory only, words checked, "
                               "written while the PDA is closed; 0 = as the original"},
    // 0.23.49 (GS8b): ammo with the give, the PDA entries while owned, the PDA inventory list
    {"Golden", "GiveAmmo", "1", "0.23.49 (GS8b, golden.giveammo): ammo with every give of the golden shotgun (relic, "
                                "give-back, weapon.give) - 0 = off, 1 = an empty\nshotgun reserve (ammo type 1) gets "
                                "MaxAmmo(1), 2 = the reserve is filled to MaxAmmo(1) at every give; the weapon\nselector "
                                "skips a weapon without ammo"},
    {"Golden", "PdaOwned", "1", "0.23.49 (GS8b, golden.pdaowned): 1 = the PDA lists the golden shotgun (weapon page entry "
                                "6, inventory entry 8) while it is in a\nweapon slot, also without the unlock; 0 = only "
                                "once unlocked"},
    {"Golden", "PdaPage2", "1", "0.23.49 (GS8b, golden.pda2): 1 = the PDA inventory list (g_pda 3384, 'view inventory' "
                                "-> weapons) lists the golden shotgun as\nentry 8 (label 5240, description 1244 = the "
                                "shotgun's); memory only, words checked, written while the PDA is closed;\n0 = seven "
                                "entries as the original"},
    // 0.23.50 (GS8c): the picture of loading-screen entry 6
    {"Golden", "LoadoutImage", "1", "0.23.50 (GS8c, golden.loadimage): the picture of the golden shotgun in the loading "
                                    "screen's weapon menu (8:6 entry 6) - 0 = none\n(original), 1 = the golden shotgun's "
                                    "picture pda_gold_shotgun (0.23.80 GSF1; the PDA picture, when the file is there)\nelse "
                                    "the shotgun's picture, 2 = the shotgun's picture; memory only (8:6 f13 / f14 item "
                                    "operand, m70 picture name\nand size), words checked, written while no loading screen "
                                    "is open"},
    // 0.23.80 (TMB3 GSF1 / GSW1)
    {"Golden", "LoadoutImageSizeX", "240", "0.23.80 (GSF1, golden.loadimgsize): width of the golden picture in the loading "
                                           "screen, thousandths of the screen\n(the other pictures 200; the picture is 480 x "
                                           "185); 0 = 200 as the others"},
    {"Golden", "LoadoutImageSizeY", "165", "0.23.80 (GSF1, golden.loadimgsize): height of the golden picture, thousandths of "
                                           "the screen (the others 200); 0 = 200"},
    {"Golden", "LoadoutImageFileCheck", "1", "0.23.80 (GSF1, golden.loadimgcheck): 1 = the golden picture only when "
                                             "mods\\image\\pda_gold_shotgun.raw is next to tru.exe,\nelse the shotgun's "
                                             "picture; 0 = trust that the game finds it"},
    {"Golden", "LoadMenuPoll", "1", "0.23.80 (GSF1 / GSW1, golden.loadpoll): 1 = the loading-screen list (6 entries) and "
                                    "the picture words are kept also while\nthe world stands (main menu, loading screen, "
                                    "pause: pollTick) - the list is there for a mission started from the\nmain menu; 0 = "
                                    "only while the game runs (as 0.23.79)"},
    // 0.23.3 (UX2): sub-module UnlockStyle
    {"Golden", "UnlockStyle", "0", "0.23.3 (UX2, golden.style): the look of the unlock message - 0 = screen 23339 corrected "
                                   "(weapon name above the sentence, both\ncentred), 1 = like the DLC 2 hint (the game's "
                                   "hint popup, modal box), 2 = like the main-game hint (the same popup top\nright, never "
                                   "stops, gone after UnlockHintSec), 3 = screen 23339 as 0.23.2; golden.screen shows it"},
    {"Golden", "UnlockHold", "1", "0.23.4 (GR2, golden.hold): 1 = the golden shotgun's unlock message holds the game until "
                                  "accept (as the original; styles 0 / 1 / 3,\nstyle 2 never holds); 0 = the world runs and "
                                  "hints.autohide closes it. Only this weapon, independent of\nhints.nofreeze / "
                                  "hints.unlockscreen. Missing = taken once from 0.23.3's UnlockPauseBy / [Hints] UnlockScreen"},
    {"Golden", "UnlockTitleY10", "-16", "0.23.3 (UX2, golden.style.titley): style 0 - height of the weapon name in 1/10 UI "
                                        "unit (1 unit = 54 px at 1080p, 0 = middle,\nminus = up); the original is +5"},
    {"Golden", "UnlockSentenceY10", "-10", "0.23.3 (UX2, golden.style.sentencey): style 0 - top of the sentence in 1/10 UI "
                                           "unit; the original is -20"},
    {"Golden", "UnlockHintSec", "8", "0.23.3 (UX2, golden.style.hintsec): style 2 - seconds the top-right hint stays (2 .. 60)"},
    {"Golden", "UnlockHintMark", "1", "0.23.3 (UX2): styles 1 / 2 - 1 = the weapon name in the hint's highlight colour (ESC "
                                      "marks), 0 = plain white"},
    // 0.23.30 (GSU1): styles 4 / 5 = the hint bench's box as the unlock message
    {"Golden", "UnlockBoxText", "0", "0.23.30 (GSU1, golden.box.text): styles 4 / 5 - 0 = only the sentence, 1 = the weapon "
                                     "name above the sentence"},
    {"Golden", "UnlockBoxColour", "gold", "0.23.30 (GSU1, golden.box.colour): styles 4 / 5 - the colour of the text: gold, "
                                          "blue, green, red, white, violet,\norange or rrggbb (the ESC colour 0x47760e "
                                          "while the box is up)"},
    {"Golden", "UnlockBoxImage", "1", "0.23.30 (GSU1, golden.box.image): style 5 - 1 = the golden shotgun's picture left in "
                                      "the box, 0 = none (as style 4)"},
    {"Golden", "UnlockBoxSec", "0", "0.23.30 (GSU1, golden.box.sec): styles 4 / 5 - 0 = the box stays until accept, 1 .. 60 "
                                    "= seconds"},
    {"Golden", "UnlockBoxHold", "0", "0.23.30 (GSU1, golden.box.hold): styles 4 / 5 - 0 = the world runs, 1 = it stops "
                                     "until accept (golden.hold is for styles 0 - 3)"},
    {"Golden", "UnlockBoxImageId", "7036", "0.23.30 (GSU1, golden.box.imageid): style 5 / hint.image golden - the texture "
                                           "id of the golden shotgun's picture\n(0.23.32 MRG3: default 7036 = the HUD "
                                           "symbol's texture, live 2026-12-09 hint.image 7036; taken only while it is in "
                                           "the\ntexture hash); 0 = the HUD symbol's own texture (8:37 +0x3ac, read while "
                                           "the weapon is in a slot), else no picture"},
    // 0.23.34 (GSU1d): the picture's place in the style-5 box
    {"Golden", "UnlockBoxLayout", "3", "0.23.34 (GSU1d, golden.box.layout): style 5 - where the picture goes: 1 left, 2 "
                                       "right, 3 above, 4 below (under the\nbutton line), 5 behind (big, 35 %), 6 slightly "
                                       "behind (free left, then behind the text, 60 %); at once on an open box"},
    {"Golden", "UnlockBoxImagePos", "", "0.23.34 (GSU1d, golden.box.pos): style 5 - 'dx dy' offset of the picture from its "
                                        "own place (UI units); empty = the layout's"},
    {"Golden", "UnlockBoxImageSize", "", "0.23.34 (GSU1d, golden.box.size): style 5 - 'w h' size of the picture (UI units, "
                                         "0 .. 20); empty = the layout's (3.2 x 1.5 = the HUD symbol's)"},
    {"Golden", "UnlockBoxImageAlpha", "-1", "0.23.34 (GSU1d, golden.box.alpha): style 5 - opacity of the picture in "
                                            "percent 0 .. 100; -1 = the layout's"},
    {"Golden", "UnlockBoxImageLayer", "-1", "0.23.34 (GSU1d, golden.box.layer): style 5 - 0 = picture in front of the "
                                            "text, 1 = behind it; -1 = the layout's"},
};
const Item kGoldenItems[] = {   TRUMENU_MODULE_TABLE(Golden, ITEMS)
    {"golden.enabled", "bool", "0.22.97 [Golden] Enabled: 1 = reward bit 219 (DLC 1 relic) set and no golden shotgun in "
                               "a slot -> WM::GiveWeaponByName once; toast at the pickup (a new build, no original "
                               "trigger)", false, ValGoldenOn, RunGoldenOn,
     kTmSet, "Golden:Enabled"},              // 0.23.13 (ST2): the start key, written after a run (Item::ini)
    {"golden.state", "info", "0.22.97: [Golden] on / off, reward bit 219, golden shotgun in a slot, gives of this player "
                             "instance, the last action", false, ValGoldenState, nullptr},
    {"golden.hud", "bool", "0.22.97 [Golden] HudName: 1 = 0x77bd80 names weapon kind 5 'wp_dlc_gold_shotgun' (TU case 5; "
                           "memory only, bytes checked, written on the game thread)", false, ValGoldenHud, RunGoldenHud,
     kTmSet, "Golden:HudName"},              // 0.23.13 (ST2)
    {"golden.unlocked", "bool", "0.22.98 [Golden] Unlocked (TruMenu.ini, written at the first pickup): 1 = the golden "
                                "shotgun in every save, no second message; 0 = forget it", false, ValGoldenUnlocked,
     RunGoldenUnlocked},
    {"golden.delay", "int", "0.22.99 [Golden] GiveDelayMs <0 .. 5000>: the wait of the golden shotgun's give after a "
                            "pause (death, load) or a new player, default 500 ms (was 3 s)", false, ValGoldenDelay,
     RunGoldenDelay},
    {"golden.unlockscreen", "bool", "0.22.99 [Golden] Screen: 1 = the first unlock opens the game's own screen 23339 "
                                    "(dlc_dungeon; the popup manager's steps, vt 2, it stops the game until accept), the "
                                    "toast only when that fails; 0 = the toast", false, ValGoldenScreenOn, RunGoldenScreenOn,
     kTmSet, "Golden:Screen"},               // 0.23.13 (ST2)
    {"golden.screen", "action", "0.22.99: open screen 23339 now (test, as at the pickup; needs dlc_dungeon loaded)", false,
     ValGoldenScreen, RunGoldenScreen},
    {"golden.title", "bool", "0.22.99 [Golden] ScreenTitle: 1 = screen 23339 shows its heading (text 5174, the weapon name "
                             "since GS4) with uitext f3; 0 = hidden as the original constructor f0 does", false,
     ValGoldenTitle, RunGoldenTitle, kTmSet, "Golden:ScreenTitle"},   // 0.23.13 (ST2)
    {"golden.pda", "bool", "0.22.99 [Golden] PdaEntry: 1 = once unlocked the PDA weapon page (g_pda 3360 f8) adds the golden "
                           "shotgun as entry 6 (7 words in its empty line markers, memory only, words checked)", false,
     ValGoldenPda, RunGoldenPda, kTmSet, "Golden:PdaEntry"},   // 0.23.13 (ST2)
    // 0.23.26 (GS8 B6): the loading screen's weapon menu (generalbank 8:6)
    {"golden.loadmenu", "bool", "0.23.26 [Golden] LoadMenu: 1 = once unlocked the loading screen's weapon menu (8:6) lists "
                                "the golden shotgun as entry 6 (count +0xed2c 6, list +0xed30 ours; memory only, words "
                                "checked; the next new loading screen shows it)", false, ValGoldenLoadMenu,
     RunGoldenLoadMenu, kTmSet, "Golden:LoadMenu"},
    {"golden.loadrows", "bool", "0.23.26 [Golden] LoadMenuRows6: 1 = rows word 8:6 +0xed20 = 6 as in the title update "
                                "(port fix, PC file 5); 0 = the file's value", false, ValGoldenLoadRows, RunGoldenLoadRows,
     kTmSet, "Golden:LoadMenuRows6"},
    {"golden.pdaammo", "bool", "0.23.26 [Golden] PdaAmmo: 1 = the PDA weapon page (g_pda 3360 f13) asks ammo type 1 for "
                               "entry 6 (the golden shotgun's shells) instead of type 5 (an original error; memory only, "
                               "words checked)", false, ValGoldenPdaAmmo, RunGoldenPdaAmmo, kTmSet, "Golden:PdaAmmo"},
    // 0.23.49 (GS8b)
    {"golden.giveammo", "action", "0.23.49 [Golden] GiveAmmo <0 .. 2>: ammo with a give of the golden shotgun - 0 off, 1 "
                                  "an empty shotgun reserve (type 1) gets MaxAmmo(1), 2 filled to MaxAmmo(1) at every give",
     false, ValGoldenGiveAmmo, RunGoldenGiveAmmo},
    {"golden.pdaowned", "bool", "0.23.49 [Golden] PdaOwned: 1 = the PDA entries of the golden shotgun also while it is in a "
                                "slot without the unlock (weapon.give); 0 = only once unlocked", false, ValGoldenPdaOwned,
     RunGoldenPdaOwned, kTmSet, "Golden:PdaOwned"},
    {"golden.pda2", "bool", "0.23.49 [Golden] PdaPage2: 1 = the PDA inventory list (g_pda 3384 f8) adds the golden shotgun "
                            "as entry 8 (7 words in its empty line markers, memory only, words checked)", false,
     ValGoldenPda2, RunGoldenPda2, kTmSet, "Golden:PdaPage2"},
    // 0.23.50 (GS8c)
    {"golden.loadimage", "action", "0.23.50 [Golden] LoadoutImage <0 .. 2>: picture of loading-screen entry 6 (8:6) - 0 "
                                   "none, 1 the golden shotgun's picture pda_gold_shotgun when its file is there (0.23.80) "
                                   "else the shotgun's picture, 2 the shotgun's picture (memory only, words checked, the "
                                   "next new loading screen)", false, ValGoldenLoadImage, RunGoldenLoadImage},
    // 0.23.80 (TMB3 GSF1 / GSW1)
    {"golden.loadimgsize", "action", "0.23.80 [Golden] LoadoutImageSizeX / SizeY '<x> [<y>]': size of the golden picture "
                                     "in the loading screen, thousandths (240 165; 0 = 200 as the others)", false,
     ValGoldenLoadImgSize, RunGoldenLoadImgSize},
    {"golden.loadimgcheck", "bool", "0.23.80 [Golden] LoadoutImageFileCheck: 1 = the golden picture only when "
                                    "mods\\image\\pda_gold_shotgun.raw is there, else the shotgun's", false,
     ValGoldenLoadImgCheck, RunGoldenLoadImgCheck},
    {"golden.loadpoll", "bool", "0.23.80 [Golden] LoadMenuPoll: 1 = loading-screen list / picture also while the world "
                                "stands (main menu: a mission start offers the golden shotgun)", false, ValGoldenLoadPoll,
     RunGoldenLoadPoll},
    {"golden.loadstate", "info", "0.23.26: loading-screen menu 8:6 - byte checks, section, entries, rows, label binding, "
                                 "manager handle, instances built, [0xe7f204] (884 = golden shotgun chosen)", false,
     ValGoldenLoadState, nullptr},
    {"golden.sentence", "bool", "0.23.0 [Golden] ScreenSentence: 1 = the developer sentence of screen 23339 shows - the 10 "
                                "init words of m2 (uidebugtext) as on the Xbox before the screen is created (memory only, "
                                "checked); 0 = the installed words", false, ValGoldenSentence, RunGoldenSentence,
     kTmSet, "Golden:ScreenSentence"},       // 0.23.13 (ST2)
    {"golden.reset", "action", "0.23.2: reset the golden shotgun - weapon.take of it, [Golden] Unlocked 0, in DLC 1 "
                               "reward.reset 219 (the relic prompts again, its pickup shows screen 23339 again; reloads "
                               "the last checkpoint); outside DLC 1 step 3 is skipped", true, ValGoldenReset,
     RunGoldenReset},
    // 0.23.3 (UX2): sub-module UnlockStyle
    {"golden.style", "int", "0.23.3 [Golden] UnlockStyle <0 .. 5>: 0 = 23339 corrected, 1 = like the DLC 2 hint, 2 = "
                            "like the main-game hint, 3 = 23339 as 0.23.2, 4 = bench box (sentence), 5 = 4 + picture "
                            "(0.23.30; no argument = next); golden.screen shows it",
     false, ValUstStyle, RunUstStyle},
    // 0.23.30 (GSU1): the box of styles 4 / 5 and the HUD weapon symbols
    {"golden.box.text", "bool", "0.23.30 [Golden] UnlockBoxText: 1 = weapon name above the sentence, 0 = only the sentence "
                                "(styles 4 / 5)", false, ValBoxText, RunBoxText},
    {"golden.box.colour", "action", "0.23.30 [Golden] UnlockBoxColour <gold | blue | green | red | white | violet | orange | "
                                    "rrggbb>: the text colour of the box (styles 4 / 5)", false, ValBoxColour, RunBoxColour},
    {"golden.box.image", "bool", "0.23.30 [Golden] UnlockBoxImage: 1 = style 5 shows the golden shotgun's picture left (a "
                                 "proven texture id only), 0 = none", false, ValBoxImage, RunBoxImage},
    {"golden.box.sec", "int", "0.23.30 [Golden] UnlockBoxSec <0 .. 60>: 0 = the box stays until accept, else seconds "
                              "(styles 4 / 5)", false, ValBoxSec, RunBoxSec},
    {"golden.box.hold", "bool", "0.23.30 [Golden] UnlockBoxHold: 1 = the box stops the world until accept, 0 = it runs "
                                "(styles 4 / 5)", false, ValBoxHold, RunBoxHold},
    {"golden.box.imageid", "action", "0.23.30 [Golden] UnlockBoxImageId <texture id | off>: the golden picture's texture "
                                     "(only an id in the texture hash now; default 7036); off / 0 = the HUD symbol's own",
                                     false,
     ValBoxImageId, RunBoxImageId},
    // 0.23.34 (GSU1d)
    {"golden.box.layout", "action", "0.23.34 [Golden] UnlockBoxLayout <1 .. 6>: style 5 picture place - 1 left, 2 right, 3 "
                                    "above (default), 4 below, 5 behind 35 %, 6 slightly behind 60 %; at once on an open "
                                    "box", false, ValBoxLayout, RunBoxLayout},
    {"golden.box.pos", "action", "0.23.34 [Golden] UnlockBoxImagePos <dx dy | off>: picture offset from its own place (UI "
                                 "units); off = the layout's", false, ValBoxPos, RunBoxPos},
    {"golden.box.size", "action", "0.23.34 [Golden] UnlockBoxImageSize <w h | off>: picture size (UI units); off = the "
                                  "layout's", false, ValBoxSize, RunBoxSize},
    {"golden.box.alpha", "action", "0.23.34 [Golden] UnlockBoxImageAlpha <-1 .. 100>: picture opacity in percent; -1 = the "
                                   "layout's", false, ValBoxAlpha, RunBoxAlpha},
    {"golden.box.layer", "action", "0.23.34 [Golden] UnlockBoxImageLayer <-1 | 0 | 1>: 0 picture in front of the text, 1 "
                                   "behind; -1 = the layout's", false, ValBoxLayer, RunBoxLayer},
    {"hud.weaponicon", "action", "0.23.30: read the HUD weapon symbols (generalbank 8:37 +0x37c .. +0x3d0, bitmap +0x218), "
                                 "the golden one (+0x3ac) first; read only, a reason when no HUD is up", true,
     ValHudWeaponIcon, RunHudWeaponIcon, kTmSession},
    {"golden.hold", "bool", "0.23.4 [Golden] UnlockHold: 1 = the golden shotgun's unlock message holds the game until accept "
                            "(styles 0 / 1 / 3; style 2 never); 0 = the world runs, hints.autohide closes it; independent of "
                            "the hints switches (replaces golden.style.pause)", false, ValUstHold, RunUstHold},
    {"golden.close", "action", "0.23.4: close the unlock message that is up - our hint popup (node time -> now, the game's "
                               "popup tick closes it) or screen 23339 (its vt 3, what accept calls); a test tool", true,
     ValGoldenClose, RunGoldenClose},
    // 0.23.4 (GR2): the status row (read only)
    {"golden.status", "info", "0.23.4: relic picked up in this save yes / no (reward bit 219; 0.23.7), unlocked for all "
                              "saves (INI, [Golden] Unlocked) yes / no, in a weapon slot yes / no, PDA entry 6 on / waits "
                              "/ off", false, ValGoldenStatus, nullptr},
    {"golden.style.titley", "int", "0.23.3 [Golden] UnlockTitleY10 <-80 .. 80>: style 0 weapon-name height (1/10 unit)", false,
     ValUstTitleY, RunUstTitleY},
    {"golden.style.sentencey", "int", "0.23.3 [Golden] UnlockSentenceY10 <-80 .. 80>: style 0 sentence top (1/10 unit)", false,
     ValUstSentenceY, RunUstSentenceY},
    {"golden.style.hintsec", "int", "0.23.3 [Golden] UnlockHintSec <2 .. 60>: style 2 display time", false, ValUstHintSec,
     RunUstHintSec},
    {"golden.style.state", "info", "0.23.3: unlock style, which switch stops it, our popup (node / screen), form word 8:9 "
                                   "+0x444, byte checks", false, ValUstState, nullptr},
    // 0.23.27 (HB2): sub-module HintBench - a real game hint on command (live tests of the hint switches)
    {"hint.show", "action", "0.23.27 hint.show <text> [style 1 modal, 2 top right] [seconds 1 .. 60]: a real hint popup 8:9 "
                            "'trumenu_hint' through the popup manager (0x4cdee0); style 1 without seconds waits for accept "
                            "(hints.nofreeze / hints.autohide decide as for any hint); \\n = new line", true, ValHintShow,
     RunHintShow, kTmSession},
    {"hint.text", "action", "0.23.27 hint.text <text>: the text of the open hint (ours first, else the game's first) - the "
                            "popup class's own text function again (id [[0xe7ee50]+0x116], as 0x4cceee)", true, ValHintText,
     RunHintText, kTmSession},
    {"hint.close", "action", "0.23.27 hint.close [name]: close the open hint (ours first, else the first; a name picks one) - "
                             "node time -> now, the game's popup tick closes it (vt 3, as hints.autohide)", true,
     ValHintClose, RunHintClose, kTmSession},
    {"hint.state", "info", "0.23.27: the open hint - name, time left, holds (UI stack + 0x234), hints.nofreeze", false,
     ValHintState, nullptr, kTmReading},
    {"hint.image", "action", "0.23.28b hint.image on | off | <texture id> | golden: the picture left in our hint (8:9 f10 = "
                             "vt 35 shows m9 / m10, picture 76); an id only when it is in the texture hash [0xc56fdc]; "
                             "golden answers why not yet", true, ValHintImage, RunHintImage, kTmSession},
};
const QbRow kGoldenRows[] = {   TRUMENU_MODULE_TABLE(Golden, ROWS)
    // 0.23.4 (GR2): every golden row in one collapsible group ([Quick] Closed key "golden"), the status row on top; the
    // core puts the module's rows at the end of page Level data so the group holds nothing else
    {"Goldene Schrotflinte", "Golden shotgun", "-", "golden", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Stand", "State", "golden.status", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"Goldene Schrotflinte am Relikt", "Golden shotgun at the relic", "golden.enabled", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"HUD-Name Goldene Schrotflinte", "HUD name golden shotgun", "golden.hud", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    // 0.22.98 (GS6, plan 5.1b A15 / A2): take the golden shotgun back, reset the relic (bit, counters, dead bit, reload)
    {"Goldene Schrotflinte wegnehmen", "Take the golden shotgun", "weapon.take", "wp_dlc_gold_shotgun", kQbAction, -1,
     kQcNone, 0, kQbCheat, 0},
    // 0.23.7 (GR3): named apart from the status row's relic of this save
    {"Goldene f\303\274r alle Spielst\303\244nde freigeschaltet (INI)", "Golden shotgun unlocked for all saves (INI)",
     "golden.unlocked", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    // 0.23.2 (GR1, owner 2026-12-07 19:47): the three steps above in one button
    {"Goldene Schrotflinte zur\303\274cksetzen", "Reset the golden shotgun", "golden.reset", "", kQbAction, -1, kQcNone, 0,
     kQbCheat, kQfConfirm},
    // 0.22.99 (GS7, plan 5.1b A14 / GS5 B3): the game's own unlock screen 23339, its heading, the PDA entry 6
    {"Goldene: Wartezeit nach Pause (ms)", "Golden shotgun: wait after a pause (ms)", "golden.delay", "", kQbValue, -1,
     kQcNone, kQvGiveDelay, kQbWhite, 0},
    {"Freischalt-Bildschirm 23339 (statt Toast)", "Unlock screen 23339 (instead of the toast)", "golden.unlockscreen", "",
     kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Freischalt-Bildschirm jetzt zeigen (Test)", "Show the unlock screen now (test)", "golden.screen", "", kQbAction, -1,
     kQcNone, 0, kQbWhite, 0},
    // 0.23.4 (GR2, coordinator live 22:43 - 22:48: style 1 stayed after accept)
    {"Freischalt-Meldung schlie\303\237en (Test)", "Close the unlock message (test)", "golden.close", "", kQbAction, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Freischalt-Bildschirm: \303\234berschrift zeigen", "Unlock screen: show the heading", "golden.title", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Freischalt-Bildschirm: Entwickler-Satz zeigen", "Unlock screen: show the developer sentence", "golden.sentence", "",
     kQbBool, -1, kQcNone, 0, kQbWhite, 0},                       // 0.23.0 (GI1)
    // 0.23.3 (UX2): sub-module UnlockStyle - the style (left / right 0 .. 3), the layout values; 0.23.4 (GR2): golden.hold
    // in place of golden.style.pause
    {"Stil der Freischalt-Meldung", "Unlock message style 0 - 5", "golden.style", "", kQbValue, -1, kQcNone, kQvUnlockStyle,
     kQbWhite, 0},
    // 0.23.30 (GSU1): the box of styles 4 / 5 (variant A = sentence, B = + picture) - its own settings
    {"Freischalt-Kasten: Name + Satz", "Unlock box: name + sentence", "golden.box.text", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Freischalt-Kasten: Farbe (gold / rrggbb)", "Unlock box: colour (gold / rrggbb)", "golden.box.colour", "", kQbAction,
     -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Freischalt-Kasten: Bild der Goldenen (Stil 5)", "Unlock box: golden picture (style 5)",
     "golden.box.image", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Freischalt-Kasten: Sekunden (0 = bis Best\303\244tigen)", "Unlock box: seconds (0 = until accept)",
     "golden.box.sec", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Freischalt-Kasten: h\303\244lt das Spiel an", "Unlock box: holds the game", "golden.box.hold", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Freischalt-Kasten: Bild-Id (leer = HUD)", "Unlock box: picture id (empty = HUD)", "golden.box.imageid", "", kQbAction,
     -1, kQcNone, 0, kQbWhite, kQfLine},
    // 0.23.34 (GSU1d)
    {"Freischalt-Kasten: Lage des Bildes (1 - 6)", "Unlock box: picture layout (1 - 6)", "golden.box.layout", "",
     kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"HUD-Waffensymbole lesen (Test)", "Read the HUD weapon symbols (test)", "hud.weaponicon", "", kQbAction, -1, kQcNone,
     0, kQbWhite, 0},
    {"Goldene: Freischalt-Meldung h\303\244lt das Spiel an",
     "Golden shotgun: unlock message holds the game", "golden.hold", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Freischalt-Bildschirm: H\303\266he Name (1/10)", "Unlock screen: name height (1/10 unit)", "golden.style.titley", "",
     kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Freischalt-Bildschirm: H\303\266he Satz (1/10)", "Unlock screen: sentence height (1/10 unit)", "golden.style.sentencey",
     "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Freischalt-Hinweis oben rechts: Sekunden", "Unlock hint top right: seconds", "golden.style.hintsec", "", kQbAction, -1,
     kQcNone, 0, kQbWhite, kQfLine},
    {"Freischalt-Meldung: Stand", "Unlock message: state", "golden.style.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"PDA-Waffenseite: Goldene als 6. Eintrag", "PDA weapon page: golden shotgun as entry 6", "golden.pda", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    // 0.23.26 (GS8 B4 / B6): the PDA ammo of entry 6, the loading screen's weapon menu
    {"PDA-Waffenseite: Munition der Goldenen", "PDA weapon page: golden shotgun ammo", "golden.pdaammo", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    // 0.23.49 (GS8b): PDA while owned, the PDA inventory list, ammo with the give
    {"PDA: Goldene schon, wenn im Besitz", "PDA: golden shotgun once owned", "golden.pdaowned", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"PDA-Inventar: Goldene als 8. Eintrag", "PDA inventory: golden shotgun as entry 8", "golden.pda2", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Goldene: Munition beim Geben (0 - 2)", "Golden shotgun: ammo with the give (0 - 2)", "golden.giveammo", "", kQbAction,
     -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Ladebildschirm: Goldene als 6. Eintrag", "Loading screen: golden shotgun as entry 6", "golden.loadmenu", "", kQbBool,
     -1, kQcNone, 0, kQbWhite, 0},
    {"Ladebildschirm: 6 Zeilen wie TU (Port)", "Loading screen: 6 rows as the TU (port)", "golden.loadrows", "", kQbBool,
     -1, kQcNone, 0, kQbWhite, 0},
    // 0.23.50 (GS8c)
    {"Ladebildschirm: Bild der Goldenen (0 - 2)", "Loading screen: golden shotgun picture (0 - 2)",
     "golden.loadimage", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    // 0.23.80 (TMB3 GSF1 / GSW1)
    {"Ladebildschirm: Gr\303\266\303\237e des Bilds (x y, Tausendstel)", "Loading screen: picture size (x y, thousandths)",
     "golden.loadimgsize", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Ladebildschirm: Bild nur, wenn die Datei da ist", "Loading screen: picture only when its file is there",
     "golden.loadimgcheck", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Ladebildschirm: Liste auch im Hauptmen\303\274 schreiben", "Loading screen: write the list also in the main menu",
     "golden.loadpoll", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Ladebildschirm-Men\303\274: Stand", "Loading-screen menu: state", "golden.loadstate", "", kQbInfo, -1, kQcNone, 0,
     kQbWhite, 0},
    // 0.23.27 (HB2): sub-module HintBench - inside the module's group (a group of its own needs a [Quick] Closed slot
    // more than g_qbClosed holds, Q02225)
    {"Hinweis-Werkbank: Stand", "Hint bench: state", "hint.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"Hinweis-Werkbank: Hinweis zeigen (Text)", "Hint bench: show a hint (text)", "hint.show", "", kQbAction, -1, kQcNone,
     0, kQbWhite, kQfLine},
    {"Hinweis-Werkbank: Text \303\244ndern", "Hint bench: change the text", "hint.text", "", kQbAction, -1, kQcNone, 0,
     kQbWhite, kQfLine},
    {"Hinweis-Werkbank: Hinweis schlie\303\237en", "Hint bench: close the hint", "hint.close", "", kQbAction, -1, kQcNone,
     0, kQbWhite, 0},
    {"Hinweis-Werkbank: Bild links (an)", "Hint bench: picture left (on)", "hint.image", "on", kQbAction, -1, kQcNone, 0,
     kQbWhite, 0},                                                // 0.23.28b (HN5)
};
const QbHelp kGoldenHelp[] = {   TRUMENU_MODULE_TABLE(Golden, HELP)
    // 0.23.0 (GI1)
    {"golden.sentence", "", "Satz \"YOU'VE UNLOCKED ...\" wie auf der Xbox|Sentence \"YOU'VE UNLOCKED ...\" as on the Xbox"},
    {"golden.unlockscreen", "", "Spiel-eigener Bildschirm beim Freischalten; aus = Toast|The game's own screen at the "
                                "unlock; off = toast"},
    {"golden.screen", "", "\303\226ffnet Bildschirm 23339 (nur in dlc_dungeon)|Opens screen 23339 (only in dlc_dungeon)"},
    {"golden.title", "", "Zeigt die \303\234berschrift (Waffenname); aus = wie das Original|Shows the heading (weapon name); "
                         "off = as the original"},
    {"golden.pda", "", "Nach dem Freischalten 6. Eintrag auf der PDA-Waffenseite|After the unlock entry 6 on the PDA "
                       "weapon page"},
    {"golden.delay", "", "Wartezeit, bis die Goldene nach Tod / Laden zur\303\274ckkommt|Wait until the golden shotgun "
                         "returns after a death / load"},
    // 0.23.2 (GR1; owner 19:47: the artefact message belongs to it)
    // (help rows hold at most 60 characters - the long form is the item label and README 0.23.2)
    {"golden.reset", "", "Weg, l\303\244dt Checkpoint; Artefakt + Freischalt-Meldung neu|Gone, reloads checkpoint; relic + "
                         "unlock message again"},
    // 0.23.3 (UX2): sub-module UnlockStyle (at most 60 characters per language)
    {"golden.style", "", "0 korr., 1 DLC 2, 2 oben re., 3 alt, 4 Kasten, 5 + Bild|0 corr., 1 DLC 2, 2 top right, 3 old, "
                         "4 box, 5 + picture"},
    // 0.23.30 (GSU1): the box of styles 4 / 5
    {"golden.box.text", "", "An: Waffenname \303\274ber dem Satz (Stil 4 / 5)|On: weapon name above the sentence (4 / 5)"},
    {"golden.box.colour", "", "Textfarbe: gold, blue, ... oder rrggbb|Text colour: gold, blue, ... or rrggbb"},
    {"golden.box.image", "", "Stil 5: Bild der Goldenen links (nur belegte Id)|Style 5: golden picture left (proven id only)"},
    {"golden.box.sec", "", "0 = bleibt bis Best\303\244tigen, sonst Sekunden|0 = stays until accept, else seconds"},
    {"golden.box.hold", "", "An: Welt steht bis Best\303\244tigen (Stil 4 / 5)|On: the world stops until accept (4 / 5)"},
    {"golden.box.imageid", "", "Textur-Id des Bildes; leer = HUD-Symbol|Texture id of the picture; empty = HUD symbol"},
    {"golden.box.layout", "", "1 li., 2 re., 3 dar\303\274ber, 4 drunter, 5/6 dahinter|1 left, 2 right, 3 above, 4 below, "
                              "5/6 behind"},
    {"hud.weaponicon", "", "Nur lesen: Textur-Ids der HUD-Waffensymbole|Read only: texture ids of the HUD weapon symbols"},
    // 0.23.4 (GR2)
    {"golden.hold", "", "An: Meldung h\303\244lt an bis Best\303\244tigen; Stil 2 nie|On: message holds until accept; "
                        "style 2 never"},
    // 0.23.7 (GR3): the two sources of "unlocked" named apart
    {"golden.status", "", "Nur lesen: Relikt (Spielstand), INI (alle), Platz, PDA|Read only: relic (this save), INI (all), "
                          "slot, PDA"},
    {"golden.unlocked", "", "An: f\303\274r alle Spielst\303\244nde frei (TruMenu.ini)|On: unlocked for all saves "
                            "(TruMenu.ini)"},
    {"golden.close", "", "Schlie\303\237t die Meldung jetzt (Pop-up / 23339)|Closes the message now (popup / 23339)"},
    {"golden.style.titley", "", "Nur Stil 0: H\303\266he des Waffennamens, minus = oben|Style 0 only: weapon-name height, "
                                "minus = up"},
    {"golden.style.sentencey", "", "Nur Stil 0: Oberkante des Satzes|Style 0 only: top of the sentence"},
    {"golden.style.hintsec", "", "Nur Stil 2: Anzeigedauer oben rechts|Style 2 only: display time top right"},
    // 0.23.26 (GS8 B4 / B6)
    {"golden.pdaammo", "", "PDA zeigt die Patronen der Goldenen statt 10000|PDA shows the golden shotgun's shells, not "
                           "10000"},
    {"golden.loadmenu", "", "Nach dem Freischalten 6. Eintrag beim Ladebildschirm|After the unlock entry 6 at the "
                            "loading screen"},
    // 0.23.49 (GS8b)
    {"golden.giveammo", "", "0 aus, 1 leerer Vorrat = voll, 2 immer voll|0 off, 1 empty reserve = full, 2 always full"},
    {"golden.pdaowned", "", "PDA zeigt sie schon, wenn sie im Platz ist|PDA shows it once it is in a slot"},
    {"golden.pda2", "", "8. Eintrag in PDA-Inventar -> Waffen|Entry 8 in PDA inventory -> weapons"},
    {"golden.loadrows", "", "Zeilen-Wort 6 wie die TU (Port-Fix); aus = Datei|Rows word 6 as the TU (port fix); off = "
                            "file"},
    // 0.23.50 (GS8c)
    {"golden.loadimage", "", "0 aus, 1 Bild der Goldenen, 2 Schrotflinte|0 off, 1 golden picture, 2 shotgun picture"},
    // 0.23.80 (TMB3 GSF1 / GSW1)
    {"golden.loadimgsize", "", "Breite H\303\266he in Tausendstel, z. B. 240 165|Width height in thousandths, e.g. 240 165"},
    {"golden.loadimgcheck", "", "Aus = Datei nicht pr\303\274fen|Off = do not check the file"},
    {"golden.loadpoll", "", "Liste schon im Hauptmen\303\274 (Missionsstart)|List already in the main menu (mission start)"},
    // 0.23.27 (HB2): sub-module HintBench (at most 60 characters per language)
    {"hint.show", "", "Text [1 modal, 2 oben rechts] [Sekunden]|Text [1 modal, 2 top right] [seconds]"},
    {"hint.text", "", "Neuer Text f\303\274r den offenen Hinweis|New text for the open hint"},
    {"hint.close", "", "Schlie\303\237t den offenen Hinweis (wie Ausblenden)|Closes the open hint (as auto-hide)"},
    {"hint.state", "", "Nur lesen: Name, Restzeit, h\303\244lt an|Read only: name, time left, holds"},
    {"hint.image", "*", "Bild links im Werkbank-Kasten (Bild 76 oder geladene Id)|Picture left in the bench box (76 or a "
                       "loaded id)"},
};
const TmSub kGoldenSubs[] = {
    {"Port", "Port: HUD-Name Waffenart 5, Ladebildschirm 6 Zeilen", "Port: HUD name weapon kind 5, loading screen 6 rows"},
    {"Unlock", "Freischaltung: Relikt, Bildschirm 23339, Nachgabe, PDA-Eintrag 6, Ladebildschirm-Eintrag 6",
     "Unlock: relic, screen 23339, give-back, PDA entry 6, loading-screen entry 6"},
    {"UnlockStyle", "Freischalt-Meldung: Stil 0 - 5 (23339 / wie Hinweis / Kasten), Anhalten (golden.hold)",
     "Unlock message: style 0 - 5 (23339 / like a hint / box), hold (golden.hold)"},   // 0.23.3 (UX2) .. 0.23.30 (GSU1)
    {"HintBench", "Hinweis-Werkbank: hint.show / text / close / state (Test)",
     "Hint bench: hint.show / text / close / state (test)"},   // 0.23.27 (HB2)
};
const TmModule kGoldenModule = {
    "Golden", "Goldene Schrotflinte", "Golden shotgun",
    kGoldenSubs, static_cast<int>(_countof(kGoldenSubs)),
    kGoldenOpts, static_cast<int>(_countof(kGoldenOpts)),
    kGoldenItems, static_cast<int>(_countof(kGoldenItems)),
    kGoldenRows, static_cast<int>(_countof(kGoldenRows)),
    kGoldenHelp, static_cast<int>(_countof(kGoldenHelp)),
    GoldenReadOptions, nullptr, GoldenTick, GoldenShutdown, GoldenWeaponNote, GoldenItemWhy, GoldenModuleState,
    nullptr, nullptr,                        // beforeRestart, liveRepair
    GoldenPollTick,                          // 0.23.80 (TMB3 GSF1 / GSW1): the loading-screen list while the world stands
};
TmRegistrar g_goldenRegistrar(kGoldenModule);

}  // namespace trumenu
