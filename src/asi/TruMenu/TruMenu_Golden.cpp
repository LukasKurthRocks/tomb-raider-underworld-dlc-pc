// TruMenu module "Golden" - the golden shotgun (MOD1, TruMenu 0.23.1). The code is the [Golden] code of TruMenu.cpp
// 0.22.97 .. 0.23.0 (GS4 - GS7, GI1), moved here unchanged; interface: TruMenu_Module.h, README "Modules".
// Sub-modules:
//   Port   - what the title update has itself: the HUD name of weapon kind 5 (section "HUD name of weapon kind 5").
//   Unlock - our new build: the trigger at the DLC 1 relic (reward bit 219), the unlock screen 23339 (or the toast),
//            the give and give-back (pause, the player's choice, [Golden] GiveDelayMs), the PDA weapon page entry 6.
//            0.23.2 (GR1): golden.reset - take it, forget the unlock, reset the relic (the core items, called).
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
// game thread (GoldenTick): applies golden.hud / [Golden] HudName once per change
void WnTick() {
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
void ValGoldenHud(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_wnOn)); }
bool RunGoldenHud(const char *arg, char *o, size_t n) {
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
// 0.22.99 (GS7), section "unlock screen 23339" below
void UsAnnounce(const char *why, bool force);
void UsTick();
void Wp6Tick();
void GrNotePause();                          // 0.23.2 (GR1), section "golden.reset" below
void GrAfterReload(DWORD now);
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
// game thread, once per game frame (PadHook); the pause reasons every frame, the bit once per second. MOD1: [DLC2]
// DPad (DpadTick), [Hints] NoFreeze (HnTick) and the give lists' .drm check (WvDrmTick) are core ticks now
// (GsFrameTick in TruMenu.cpp, run right before this module tick)
void GoldenTick() {
    WnTick();
    UsTick();                                // 0.22.99 (GS7): unlock screen 23339 (request, open, release)
    Wp6Tick();                               // 0.22.99 (GS7): [Golden] PdaEntry, once a second, PDA closed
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
           "(f1: push f90, show f6, fade-in m5); on the UI stack: %s, pauses the game (+0x234): %u; heading (text 5174) %s",
        why, obj, screen, sid, g_us.seen ? "yes" : "not yet", pauses,
        title ? "shown (uitext f3 on m1)" : (g_usTitle ? "NOT shown (m1 / m4 check)" : "hidden as the original f0 does"));
    return true;
}
void UsOpen(const char *why) {
    char err[160] = "";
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
// 0.23.0 (GI1), moved from the core's section "[Hints] AutoHideMs" (it acts on our screen 23339 with the hints' switches)
// game thread (UsTick): screen 23339 open, on the stack, [Hints] UnlockScreen on - vt 3 after AutoHideMs (its accept path)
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
    const bool unlocked = RewardBit(kGoldenIndex) == 1 || g_goldenUnlocked;
    const bool want = g_wp6Want && unlocked && !(CosDoppelFlag() && !g_dpad);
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
}
// weapon.give (given) / weapon.take (taken), game thread
void GoldenWeaponNote(const char *name, bool given) {
    if (given) GoldenNoteGiven(name);
    else GoldenNoteTaken(name);
}
// the sub-module of an item: Port = golden.hud, Unlock = every other golden.* item
bool GoldenIsPort(const char *id) { return !_stricmp(id, "golden.hud"); }
const char *GoldenUnlockWhy() {
    if (!g_weaponOk) return "Unlock: byte check of WM::GiveWeaponByName / main state failed (TruMenu.log '0.3 checks')";
    if (!g_slotsOk) return "Unlock: byte checks of the weapon slots failed (TruMenu.log '0.4 checks')";
    if (!g_p5Ok) return "Unlock: byte checks of the debug view P5 failed (reward bit; TruMenu.log '0.22.37')";
    return "";
}
// true + reason = the item's sub-module has no state now (rows greyed, commands refused); cheap (flags only)
bool GoldenItemWhy(const char *id, char *why, size_t n) {
    if (GoldenIsPort(id)) {
        if (!g_wnRefused) return false;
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
    Out(o, n, "Port (HUD name kind 5) %s, patched %ld; Unlock (relic %d) %s, screen 23339 checks %s, PDA entry 6 %ld",
        g_wnRefused ? "refused (foreign bytes)" : (g_wnWant ? "wanted" : "off"), static_cast<LONG>(g_wnOn), kGoldenIndex,
        unlock[0] ? unlock : (g_goldenOn ? "on" : "off"),
        g_usChecked > 0 ? "ok" : (g_usChecked < 0 ? "FAILED (toast)" : "not run yet"), static_cast<LONG>(g_wp6On));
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
};
const Item kGoldenItems[] = {   TRUMENU_MODULE_TABLE(Golden, ITEMS)
    {"golden.enabled", "bool", "0.22.97 [Golden] Enabled: 1 = reward bit 219 (DLC 1 relic) set and no golden shotgun in "
                               "a slot -> WM::GiveWeaponByName once; toast at the pickup (a new build, no original "
                               "trigger)", false, ValGoldenOn, RunGoldenOn},
    {"golden.state", "info", "0.22.97: [Golden] on / off, reward bit 219, golden shotgun in a slot, gives of this player "
                             "instance, the last action", false, ValGoldenState, nullptr},
    {"golden.hud", "bool", "0.22.97 [Golden] HudName: 1 = 0x77bd80 names weapon kind 5 'wp_dlc_gold_shotgun' (TU case 5; "
                           "memory only, bytes checked, written on the game thread)", false, ValGoldenHud, RunGoldenHud},
    {"golden.unlocked", "bool", "0.22.98 [Golden] Unlocked (TruMenu.ini, written at the first pickup): 1 = the golden "
                                "shotgun in every save, no second message; 0 = forget it", false, ValGoldenUnlocked,
     RunGoldenUnlocked},
    {"golden.delay", "int", "0.22.99 [Golden] GiveDelayMs <0 .. 5000>: the wait of the golden shotgun's give after a "
                            "pause (death, load) or a new player, default 500 ms (was 3 s)", false, ValGoldenDelay,
     RunGoldenDelay},
    {"golden.unlockscreen", "bool", "0.22.99 [Golden] Screen: 1 = the first unlock opens the game's own screen 23339 "
                                    "(dlc_dungeon; the popup manager's steps, vt 2, it stops the game until accept), the "
                                    "toast only when that fails; 0 = the toast", false, ValGoldenScreenOn, RunGoldenScreenOn},
    {"golden.screen", "action", "0.22.99: open screen 23339 now (test, as at the pickup; needs dlc_dungeon loaded)", false,
     ValGoldenScreen, RunGoldenScreen},
    {"golden.title", "bool", "0.22.99 [Golden] ScreenTitle: 1 = screen 23339 shows its heading (text 5174, the weapon name "
                             "since GS4) with uitext f3; 0 = hidden as the original constructor f0 does", false,
     ValGoldenTitle, RunGoldenTitle},
    {"golden.pda", "bool", "0.22.99 [Golden] PdaEntry: 1 = once unlocked the PDA weapon page (g_pda 3360 f8) adds the golden "
                           "shotgun as entry 6 (7 words in its empty line markers, memory only, words checked)", false,
     ValGoldenPda, RunGoldenPda},
    {"golden.sentence", "bool", "0.23.0 [Golden] ScreenSentence: 1 = the developer sentence of screen 23339 shows - the 10 "
                                "init words of m2 (uidebugtext) as on the Xbox before the screen is created (memory only, "
                                "checked); 0 = the installed words", false, ValGoldenSentence, RunGoldenSentence},
    {"golden.reset", "action", "0.23.2: reset the golden shotgun - weapon.take of it, [Golden] Unlocked 0, in DLC 1 "
                               "reward.reset 219 (the relic prompts again, its pickup shows screen 23339 again; reloads "
                               "the last checkpoint); outside DLC 1 step 3 is skipped", true, ValGoldenReset,
     RunGoldenReset},
};
const QbRow kGoldenRows[] = {   TRUMENU_MODULE_TABLE(Golden, ROWS)
    {"Goldene Schrotflinte am Relikt", "Golden shotgun at the relic", "golden.enabled", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"HUD-Name Goldene Schrotflinte", "HUD name golden shotgun", "golden.hud", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    // 0.22.98 (GS6, plan 5.1b A15 / A2): take the golden shotgun back, reset the relic (bit, counters, dead bit, reload)
    {"Goldene Schrotflinte wegnehmen", "Take the golden shotgun", "weapon.take", "wp_dlc_gold_shotgun", kQbAction, -1,
     kQcNone, 0, kQbCheat, 0},
    {"Goldene freigeschaltet (alle Spielst\303\244nde)", "Golden shotgun unlocked (all saves)", "golden.unlocked", "",
     kQbBool, -1, kQcNone, 0, kQbWhite, 0},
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
    {"Freischalt-Bildschirm: \303\234berschrift zeigen", "Unlock screen: show the heading", "golden.title", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Freischalt-Bildschirm: Entwickler-Satz zeigen", "Unlock screen: show the developer sentence", "golden.sentence", "",
     kQbBool, -1, kQcNone, 0, kQbWhite, 0},                       // 0.23.0 (GI1)
    {"PDA-Waffenseite: Goldene als 6. Eintrag", "PDA weapon page: golden shotgun as entry 6", "golden.pda", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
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
};
const TmSub kGoldenSubs[] = {
    {"Port", "Port: HUD-Name Waffenart 5", "Port: HUD name weapon kind 5"},
    {"Unlock", "Freischaltung: Relikt, Bildschirm 23339, Nachgabe, PDA-Eintrag 6",
     "Unlock: relic, screen 23339, give-back, PDA entry 6"},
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
