// TruMenu module "Respawn" - respawn instead of death (RS1 draft 2026-12-07; NOT BUILT, NOT IN src/asi/TruMenu).
// Idea of the owner (2026-12-03): "when Lara dies, blink briefly and go back to the last ground she stood on".
// Switch default OFF. Interface: TruMenu_Module.h (MOD1); the core exports this draft needs are listed below under
// "PROPOSED core exports" - they are not in the header yet.
//
// How the game kills Lara (static, tools/pe_dis.py / pe_callers.py on the PC exe, RS1 2026-12-07; ENGINE "Lara's death
// path: ProcessHealth -> DeathState -> restart request"):
//   1. Damage lowers LP [T+0x628] (T = [0xfadb58]): hits / drowning / crush / script natives through 0x6f5030, the
//      lethal landing height branch and message 0xd directly through 0x6f4f70. Nothing of that kills by itself
//      (0x75d080 only skips its "survived" block at 0x75d1ec when the landing was lethal).
//   2. ProcessHealth 0x6f5160 (only caller 0x721c9a in the player process, skipped while [0xfada74] & 0x20000):
//      0 >= LP and `[[[inst+0x2d0]]+0x2ec]+4` -> +4 != 8 (🔶 = "not already in control state 8") ->
//      INSTANCE_Post(Lara, 4, bool chart param 0x898) (0x6f5221) = the die message.
//   3. The die message switches the player control to state 8 = DeathState (creator 0x713c90 in slot +0x508 =
//      +0x4e8 + 4 x 8; vtable 0x85e0c0; the hop message 4 -> state change is not traced 🔶, DeathState's own handler
//      ignores further messages 4). Entry 0x75aa50 sets [0xfada74] |= 0x10408, a timer T+0x888 (1800 / 210 / 90
//      frames by kind), an animation / ragdoll, and starts fade channel 10 -> 100 (0x52e8b0(10, 100, frames)).
//   4. DeathState::Process 0x75af90: once fade channel 10 has reached its target -> 0x6f55a0 = streamFlags |= 0x80000
//      -> the game frame 0x5dfcba restarts at the last checkpoint (0x5de480 in place or 0x5df760(6) full load).
//      Messages 0x15 / 0x8a to DeathState call 0x6f55a0 at once (0x75b093).
// Where this module steps in: between 1 and 2. The one call of ProcessHealth (0x721c9a) is redirected to a gate that,
// when LP <= 0 and a respawn is allowed, gives LP back BEFORE ProcessHealth runs - so no die message, no DeathState, no
// fade, no reload. The teleport to the safe-ground ring and the blink follow in the next game tick.
// Not caught on purpose (the game's death runs): deaths that enter DeathState without LP <= 0 (scripts, kill volumes,
// player.die, messages 0x15 / 0x8a), everything while [0xfada74] & 0x20000 (PuppetShowState 0x75a430 writes 0x40020208,
// so scripted puppet sequences never reach the gate), and the block reasons in RsMayRespawn.
// Difference to player.invincible (InvincibleTick): that tick writes LP = max once per game frame in PadHook, BEFORE
// GAMELOOP_Process - damage and ProcessHealth in the same game frame still kill (a lethal landing, a crush with amount =
// LP); Lara also stays where she is. The gate runs inside the frame, right before the death check.
#include "TruMenu_Module.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

namespace trumenu {

// ---- PROPOSED core exports (add to TruMenu_Module.h; small wrappers in TruMenu.cpp; NOT there yet) ----
struct RsSpot { float p[3]; float yaw; DWORD tick; char unit[40]; };
// newest ring entry of g_safe (SafeGroundTick) whose unit is `unit`, at least minAgeMs old, at least minDist units
// from `from` and older than `olderThan` (0 = any) - read under g_safeLock as RunUnstuck / FwNewestSafe do
bool SafeSpotPick(const char *unit, const float *from, DWORD minAgeMs, float minDist, DWORD olderThan, RsSpot *out);
// UnstuckPlace (position, yaw, fall start, velocity) + BodyFollow (the collision body to Lara; without it the move
// step 0x713ef0 can drag her back to the body, ENGINE "Collision body in flight ...")
bool RespawnPlace(DWORD player, const float *to, float yaw, const char *why);
bool CinematicNow();                           // exists (TruMenu.cpp, 0.10.2): tru+0x53f00 by reads
bool PlayerControlOff();                       // new wrapper: g_controlOk && byte kPlayerControl == 0
bool FlightOn();                               // new wrapper: g_flight
void CurrentUnit(char *out, size_t size);      // exists
bool ReadFloats(DWORD address, float *out, int count);   // exists
extern int g_experimental;                     // exists ([Cheat] Experimental)
// the [Death] hit ring (B1 5a, DhHitHook): newest hit through 0x6f5030 not older than maxAgeMs (return address, kind)
bool DeathLastHit(DWORD maxAgeMs, DWORD *ret, int *kind);

namespace {

// ---- addresses and byte checks (PC exe, read 2026-12-07 with tools/pe_dis.py) ----
const DWORD kRsTracker = 0x00fadb58;           // player tracker T: LP T+0x628, hit / regen timer T+0x638 (frames)
const DWORD kRsModeWord = 0x00fada74;          // 0x10000 = DeathState entered (0x75aa69), 0x20000 = no damage
const DWORD kRsCallSite = 0x00721c9a;          // call ProcessHealth - its only caller (pe_callers.py)
const DWORD kRsProcessHealth = 0x006f5160;
const DWORD kRsMaxHealth = 0x006e7990;         // MaxHealth (cdecl, float)
const DWORD kRsInstPost = 0x005b3750;          // INSTANCE_Post (cdecl inst, msg, data; synchronous)
const DWORD kRsReloadBit = 0x00080000;         // streamFlags bit of 0x6f55a0 (death restart request)
const DWORD kRsPauseBit = 0x00001000;
const DWORD kRsDeathBit = 0x00010000;
const BYTE kRsCallOrig[4] = {0xc1, 0x34, 0xfd, 0xff};   // rel32 of `call 0x6f5160` at 0x721c9a
struct RsCheck { DWORD at; const char *hex; };
const RsCheck kRsChecks[] = {
    {0x00721c8d, "f70574dafa0000000200 7509 56 e8c134fdff 83c404"},                 // no-damage skip, push esi, call
    {0x006f5160, "83ec14 803d63dffa0000"},                                          // ProcessHealth entry
    {0x006f5196, "d9ee 8b0d58dbfa00 d89128060000 56 57 dfe0 f6c401 0f859a000000"},  // 0 < LP -> alive path
    {0x006f5220, "51 6a04 57 e827e5ebff"},                                          // INSTANCE_Post(Lara, 4, flag)
    {0x006e7990, "51 a16492c500 8b80a4ef0300 8b1550eee700"},                        // MaxHealth (core g_healthOk)
    {0x005b3750, "56 8b742408 8d8610010000 85c0 7422 57 8bbe20010000"},             // INSTANCE_Post (core g_postOk)
    {0x0075aa69, "810d74dafa0008040100"},                                           // DeathState::Entry death bit
};
const DWORD kRsScriptSites[] = {0x0079412b, 0x00794284};   // return addresses of the script natives' 0x6f5030 calls

typedef void(__cdecl *RsHealthFn)(DWORD inst);
typedef float(__cdecl *RsMaxHealthFn)();
typedef void(__cdecl *RsPostFn)(DWORD inst, int message, int data);

// ---- options ([Respawn] in TruMenu.ini; re-read by ReadOptions) ----
volatile LONG g_rsOn = 0;                      // Enabled, default 0
LONG g_rsBlinkMs = 1500;                       // BlinkMs 0 .. 5000
LONG g_rsBlinkMode = 1;                        // 1 = Lara hide / unhide (message 7), 2 = toast only, 0 = nothing
LONG g_rsHealthPct = 100;                      // HealthPercent 10 .. 100 of MaxHealth
LONG g_rsMaxPerMin = 3;                        // MaxPerMinute 1 .. 10; more = the game's death runs
LONG g_rsScriptDamage = 0;                     // ScriptDamage: 1 = also after damage from a script native
char g_rsSkipUnits[256] = "dlc2_treasure_room_cine";   // SkipUnits: comma list of main units without respawn

// ---- state (game thread only, except the value lines) ----
int g_rsChecked = 0;                           // 0 not yet, 1 ok, -1 failed
bool g_rsPatched = false;
char g_rsWhy[120] = "not checked yet";
bool g_rsDeadSeen = false;                     // LP <= 0 seen since the last LP > 0 (one refusal line per death)
bool g_rsPending = false;                      // the gate gave LP back; teleport in the next tick
RsSpot g_rsSpot = {};
float g_rsFrom[3] = {};
char g_rsCause[80] = "";
DWORD g_rsLastSpotTick = 0, g_rsLastTick = 0, g_rsFollowAt = 0;
DWORD g_rsTimes[10] = {};
int g_rsTimesAt = 0;
DWORD g_rsBlinkEnd = 0, g_rsBlinkPlayer = 0;
int g_rsBlinkFrame = 0;
bool g_rsHidden = false;
LONG g_rsCount = 0, g_rsRefused = 0;
char g_rsLast[200] = "-";

LONG Clamp(LONG v, LONG lo, LONG hi) { return v < lo ? lo : v > hi ? hi : v; }

float ReadFloat(DWORD at, bool *ok) {
    float v = 0.0f;
    *ok = ReadFloats(at, &v, 1);
    return v;
}
void WriteFloat(DWORD at, float v) { WriteBytes(at, &v, sizeof(v)); }

bool RsChecksOk() {
    if (g_rsChecked) return g_rsChecked > 0;
    for (const RsCheck &k : kRsChecks) {
        if (HexBytesAt(k.at, k.hex)) continue;
        g_rsChecked = -1;
        _snprintf_s(g_rsWhy, sizeof(g_rsWhy), _TRUNCATE, "bytes at 0x%08lx differ - module off", k.at);
        Log(0, "[Respawn] %s", g_rsWhy);
        return false;
    }
    g_rsChecked = 1;
    _snprintf_s(g_rsWhy, sizeof(g_rsWhy), _TRUNCATE, "ok (%u byte checks)",
                static_cast<unsigned>(sizeof(kRsChecks) / sizeof(kRsChecks[0])));
    return true;
}

bool UnitSkipped(const char *unit) {
    char list[256];
    strncpy_s(list, sizeof(list), g_rsSkipUnits, _TRUNCATE);
    char *ctx = nullptr;
    for (char *tok = strtok_s(list, ", ", &ctx); tok; tok = strtok_s(nullptr, ", ", &ctx))
        if (!_stricmp(tok, unit)) return true;
    return false;
}

bool ScriptDamageNow() {
    DWORD ret = 0;
    int kind = 0;
    if (!DeathLastHit(2000, &ret, &kind)) return false;
    for (DWORD s : kRsScriptSites) if (s == ret) return true;
    return false;
}

int RespawnsLastMinute() {
    const DWORD now = GetTickCount();
    int n = 0;
    for (DWORD t : g_rsTimes) if (t && now - t < 60000) ++n;
    return n;
}

// why no respawn now ("" = allowed); fills the spot when allowed. Order = cheapest first.
const char *RsMayRespawn(const float *pos, const char *unit, RsSpot *spot) {
    if (!g_experimental) return "[Cheat] Experimental=0";
    DWORD v = 0;
    if (ReadDword(kMainState, &v) && v != 1) return "main state not 1 (play game)";
    if (ReadDword(kStreamFlags, &v) && (v & kRsPauseBit)) return "world paused";
    if (ReadDword(kStreamFlags, &v) && (v & kRsReloadBit)) return "death restart already requested";
    if (ReadDword(kRsModeWord, &v) && (v & kRsDeathBit)) return "DeathState already entered";
    if (CinematicNow()) return "cinematic";
    if (PlayerControlOff()) return "player control off";
    if (FlightOn()) return "flight on";
    if (UnitSkipped(unit)) return "unit in [Respawn] SkipUnits";
    if (!g_rsScriptDamage && ScriptDamageNow()) return "damage from a script native ([Respawn] ScriptDamage=0)";
    if (RespawnsLastMinute() >= g_rsMaxPerMin) return "too many respawns in 60 s ([Respawn] MaxPerMinute)";
    const bool repeat = g_rsLastTick && GetTickCount() - g_rsLastTick < 20000;   // repeat: one spot further back
    if (!SafeSpotPick(unit, pos, 3000, 150.0f, repeat ? g_rsLastSpotTick : 0, spot))
        return "no safe spot >= 3 s old and >= 150 units away in this unit";
    return "";
}

void RsRefuse(const char *why, const float *pos, const char *unit) {
    if (g_rsDeadSeen) return;                  // one line per death
    g_rsDeadSeen = true;
    InterlockedIncrement(&g_rsRefused);
    _snprintf_s(g_rsLast, sizeof(g_rsLast), _TRUNCATE, "no respawn: %s", why);
    Log(1, "[Respawn] Lara died at %.0f %.0f %.0f (%s) - no respawn: %s; the game's death runs", pos[0], pos[1], pos[2],
        unit, why);
}

void RsCauseText(char *o, size_t n) {
    DWORD ret = 0;
    int kind = 0;
    if (DeathLastHit(1000, &ret, &kind)) { _snprintf_s(o, n, _TRUNCATE, "hit kind %d via 0x%08lx", kind, ret); return; }
    _snprintf_s(o, n, _TRUNCATE, "no 0x6f5030 hit in the last second (landing height branch / message 0xd / 0x703008)");
}

// LP back now (still inside the player process, right before ProcessHealth), the hit timer covers the blink
void RsTakeOver(DWORD t, const float *pos, const RsSpot &spot) {
    float max = reinterpret_cast<RsMaxHealthFn>(kRsMaxHealth)();
    if (!(max > 0.0f)) max = 1.0f;
    const float lp = max * static_cast<float>(g_rsHealthPct) / 100.0f;
    WriteFloat(t + 0x628, lp);
    const float frames = static_cast<float>(g_rsBlinkMs) * 30.0f / 1000.0f + 15.0f;   // T+0x638 counts frames
    WriteFloat(t + 0x638, frames);
    g_rsSpot = spot;
    memcpy(g_rsFrom, pos, sizeof(g_rsFrom));
    RsCauseText(g_rsCause, sizeof(g_rsCause));
    g_rsPending = true;
    Log(1, "[Respawn] Lara died at %.0f %.0f %.0f (%s; %s) - LP 0 -> %.1f of %.1f, hit timer %.0f frames; safe ground "
           "%.0f %.0f %.0f yaw %.3f (%lu s old) in the next tick", pos[0], pos[1], pos[2], spot.unit, g_rsCause, lp, max,
        frames, spot.p[0], spot.p[1], spot.p[2], spot.yaw, (GetTickCount() - spot.tick) / 1000);
}

void RsBeforeHealth() {
    if (!g_rsOn || g_rsPending || g_rsChecked <= 0) return;
    DWORD t = 0, player = 0;
    bool ok = false;
    if (!ReadDword(kRsTracker, &t) || !t) return;
    const float hp = ReadFloat(t + 0x628, &ok);
    if (!ok) return;
    if (hp > 0.0f) { g_rsDeadSeen = false; return; }
    float pos[3] = {};
    char unit[40];
    CurrentUnit(unit, sizeof(unit));
    if (ReadDword(kPlayerPtr, &player) && player) ReadFloats(player + 0x20, pos, 3);
    RsSpot spot = {};
    const char *why = RsMayRespawn(pos, unit, &spot);
    if (why[0]) { RsRefuse(why, pos, unit); return; }
    RsTakeOver(t, pos, spot);
}

// the gate in place of `call 0x6f5160` at 0x721c9a (cdecl, one argument = the player instance, caller cleans)
void __cdecl RsProcessHealthGate(DWORD inst) {
    __try {
        RsBeforeHealth();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
    }
    reinterpret_cast<RsHealthFn>(kRsProcessHealth)(inst);
}

void RsPatch(bool on) {
    if (on == g_rsPatched) return;
    if (on) {
        const LONG rel = static_cast<LONG>(reinterpret_cast<DWORD>(&RsProcessHealthGate) - (kRsCallSite + 5));
        if (!WriteBytes(kRsCallSite + 1, &rel, 4)) { Log(0, "[Respawn] call 0x721c9a NOT redirected (write failed)"); return; }
    } else if (!WriteBytes(kRsCallSite + 1, kRsCallOrig, 4)) {
        Log(0, "[Respawn] call 0x721c9a NOT put back (write failed)");
        return;
    }
    g_rsPatched = on;
    Log(1, "[Respawn] call 0x721c9a %s", on ? "-> gate (ProcessHealth after the respawn test)" : "back to ProcessHealth");
}

void RsPost(DWORD player, int message, int data) {
    __try {
        reinterpret_cast<RsPostFn>(kRsInstPost)(player, message, data);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
    }
}

void RsBlinkStop(const char *why) {
    if (g_rsHidden && g_rsBlinkPlayer) RsPost(g_rsBlinkPlayer, 7, 0);   // message 7, data 0 = unhide (TRLAU)
    g_rsHidden = false;
    g_rsBlinkEnd = 0;
    Log(1, "[Respawn] blink end (%s)", why);
}

void RsBlinkTick() {
    if (!g_rsBlinkEnd) return;
    DWORD player = 0;
    ReadDword(kPlayerPtr, &player);
    if (player != g_rsBlinkPlayer) { g_rsHidden = false; RsBlinkStop("player instance changed - nothing posted"); return; }
    if (static_cast<LONG>(GetTickCount() - g_rsBlinkEnd) >= 0) { RsBlinkStop("time up"); return; }
    if (++g_rsBlinkFrame % 4) return;           // toggle every 4 game frames
    g_rsHidden = !g_rsHidden;
    RsPost(player, 7, g_rsHidden ? 1 : 0);     // 🔶 data 1 = hide (only "0 = unhide" is from TRLAU)
}

void RsBlinkStart(DWORD player) {
    if (!g_rsBlinkMs || !g_rsBlinkMode) return;
    if (g_rsBlinkMode == 2) {
        char o[96];
        ToastEnqueue("Respawn", "Respawn", "Back on safe ground", "", o, sizeof(o));
        return;
    }
    g_rsBlinkPlayer = player;
    g_rsBlinkFrame = 0;
    g_rsHidden = false;
    g_rsBlinkEnd = GetTickCount() + static_cast<DWORD>(g_rsBlinkMs);
    if (!g_rsBlinkEnd) g_rsBlinkEnd = 1;
}

void RsRemember(const RsSpot &s) {
    g_rsTimes[g_rsTimesAt] = GetTickCount();
    g_rsTimesAt = (g_rsTimesAt + 1) % static_cast<int>(_countof(g_rsTimes));
    g_rsLastTick = GetTickCount();
    g_rsLastSpotTick = s.tick;
    InterlockedIncrement(&g_rsCount);
}

void RsTeleport() {
    g_rsPending = false;
    DWORD player = 0;
    if (!ReadDword(kPlayerPtr, &player) || !player) { Log(1, "[Respawn] no player any more - no teleport"); return; }
    if (!RespawnPlace(player, g_rsSpot.p, g_rsSpot.yaw, "respawn")) {
        Log(0, "[Respawn] teleport to %.0f %.0f %.0f FAILED - Lara stays alive where she died", g_rsSpot.p[0],
            g_rsSpot.p[1], g_rsSpot.p[2]);
        return;
    }
    RsRemember(g_rsSpot);
    RsBlinkStart(player);
    g_rsFollowAt = GetTickCount() + 1000;
    _snprintf_s(g_rsLast, sizeof(g_rsLast), _TRUNCATE, "respawn %ld: %.0f %.0f %.0f -> %.0f %.0f %.0f (%s)", g_rsCount,
                g_rsFrom[0], g_rsFrom[1], g_rsFrom[2], g_rsSpot.p[0], g_rsSpot.p[1], g_rsSpot.p[2], g_rsCause);
    Log(1, "[Respawn] %s; blink %ld ms mode %ld; %d respawn(s) in 60 s", g_rsLast, g_rsBlinkMs, g_rsBlinkMode,
        RespawnsLastMinute());
}

void RsFollowLine() {                          // proof line 1 s later: where she is, LP, whether DeathState came anyway
    if (!g_rsFollowAt || static_cast<LONG>(GetTickCount() - g_rsFollowAt) < 0) return;
    g_rsFollowAt = 0;
    DWORD player = 0, t = 0, mode = 0, flags = 0;
    float pos[3] = {}, hp = 0.0f;
    if (ReadDword(kPlayerPtr, &player) && player) ReadFloats(player + 0x20, pos, 3);
    if (ReadDword(kRsTracker, &t) && t) ReadFloats(t + 0x628, &hp, 1);
    ReadDword(kRsModeWord, &mode);
    ReadDword(kStreamFlags, &flags);
    const float dx = pos[0] - g_rsSpot.p[0], dy = pos[1] - g_rsSpot.p[1], dz = pos[2] - g_rsSpot.p[2];
    Log(1, "[Respawn] 1 s later: Lara %.0f %.0f %.0f = %.0f units from the spot (dz %+.0f), LP %.1f, DeathState bit %d, "
           "restart bit %d", pos[0], pos[1], pos[2], sqrtf(dx * dx + dy * dy + dz * dz), dz, hp,
        (mode & kRsDeathBit) ? 1 : 0, (flags & kRsReloadBit) ? 1 : 0);
}

// ---- module callbacks ----
void RespawnReadOptions(const char *ini) {
    InterlockedExchange(&g_rsOn, OptInt(ini, "Respawn", "Enabled") != 0 ? 1 : 0);
    g_rsBlinkMs = Clamp(OptInt(ini, "Respawn", "BlinkMs"), 0, 5000);
    g_rsBlinkMode = Clamp(OptInt(ini, "Respawn", "BlinkMode"), 0, 2);
    g_rsHealthPct = Clamp(OptInt(ini, "Respawn", "HealthPercent"), 10, 100);
    g_rsMaxPerMin = Clamp(OptInt(ini, "Respawn", "MaxPerMinute"), 1, 10);
    g_rsScriptDamage = OptInt(ini, "Respawn", "ScriptDamage") != 0 ? 1 : 0;
    GetPrivateProfileStringA("Respawn", "SkipUnits", "dlc2_treasure_room_cine", g_rsSkipUnits, sizeof(g_rsSkipUnits), ini);
}

void RespawnTick() {                           // game thread, once per game frame (PadHook)
    if (!RsChecksOk()) return;
    RsPatch(g_rsOn != 0);                      // redirect only while on; between frames = the player process is idle
    if (g_rsPending) RsTeleport();
    RsBlinkTick();
    RsFollowLine();
}

void RespawnShutdown() {
    if (g_rsBlinkEnd) RsBlinkStop("unload");
    RsPatch(false);
}

bool RespawnItemWhy(const char *id, char *why, size_t n) {
    if (g_rsChecked >= 0 || !_stricmp(id, "respawn.state")) return false;
    _snprintf_s(why, n, _TRUNCATE, "%s", g_rsWhy);
    return true;
}

void RespawnState(char *o, size_t n) {
    Out(o, n, "Respawn: %s; switch %ld, call %s; %ld respawn(s), %ld refused; last: %s", g_rsWhy, g_rsOn,
        g_rsPatched ? "redirected" : "original", g_rsCount, g_rsRefused, g_rsLast);
}

// ---- items ----
void ValRsOn(char *o, size_t n) { Out(o, n, "%ld", g_rsOn); }
bool RunRsOn(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_rsOn != 0);
    InterlockedExchange(&g_rsOn, on ? 1 : 0);
    IniKeepInt("Respawn", "Enabled", on ? 1 : 0);
    Log(1, "[Respawn] respawn.enabled %d", on ? 1 : 0);
    Out(o, n, "respawn.enabled %d - %s", on ? 1 : 0, on ? "a death with LP <= 0 puts Lara back on safe ground" :
        "the game's death and checkpoint reload");
    return true;
}
void ValRsBlink(char *o, size_t n) { Out(o, n, "%ld ms, mode %ld", g_rsBlinkMs, g_rsBlinkMode); }
bool RunRsBlink(const char *arg, char *o, size_t n) {
    if (!arg || !arg[0]) { ValRsBlink(o, n); return true; }
    g_rsBlinkMs = Clamp(atol(arg), 0, 5000);
    IniKeepInt("Respawn", "BlinkMs", g_rsBlinkMs);
    Out(o, n, "respawn.blink %ld ms", g_rsBlinkMs);
    return true;
}
void ValRsState(char *o, size_t n) { RespawnState(o, n); }
// test without dying: the same spot rules, teleport + blink, LP unchanged (game thread)
bool RunRsTest(const char *, char *o, size_t n) {
    if (!RsChecksOk()) { Out(o, n, "%s", g_rsWhy); return false; }
    DWORD player = 0;
    if (!ReadDword(kPlayerPtr, &player) || !player) { Out(o, n, "needs a level"); return false; }
    float pos[3] = {};
    char unit[40];
    CurrentUnit(unit, sizeof(unit));
    ReadFloats(player + 0x20, pos, 3);
    RsSpot spot = {};
    const char *why = RsMayRespawn(pos, unit, &spot);
    if (why[0]) { Out(o, n, "no respawn now: %s", why); return false; }
    g_rsSpot = spot;
    memcpy(g_rsFrom, pos, sizeof(g_rsFrom));
    strncpy_s(g_rsCause, sizeof(g_rsCause), "respawn.test (no death)", _TRUNCATE);
    RsTeleport();
    Out(o, n, "%s", g_rsLast);
    return true;
}

}  // namespace

// ---- MOD1: the tables ----
const OptDef kRespawnOpts[] = {   TRUMENU_MODULE_TABLE(Respawn, OPTS)
    {"Respawn", "Enabled", "0", "RS1 (respawn.enabled): 1 = when Lara's health reaches 0 she is put back on the newest "
                                "safe-ground spot of her unit with health,\nblinks briefly, no death and no checkpoint "
                                "reload; deaths without health 0 (scripts, kill volumes) still kill; 0 = off"},
    {"Respawn", "BlinkMs", "1500", "RS1 (respawn.blink): blink time after a respawn in ms (0 .. 5000); hits are dropped "
                                   "meanwhile (hit timer)"},
    {"Respawn", "BlinkMode", "1", "RS1: 1 = Lara hidden / shown every 4 frames (message 7), 2 = a toast only, 0 = nothing"},
    {"Respawn", "HealthPercent", "100", "RS1: health after a respawn in percent of the maximum (10 .. 100)"},
    {"Respawn", "MaxPerMinute", "3", "RS1: respawns per 60 s (1 .. 10); one more death in that time = the game's death"},
    {"Respawn", "ScriptDamage", "0", "RS1: 1 = respawn also when the last hit came from a script native (0x79412b / "
                                     "0x794284); 0 = such deaths run as in the game"},
    {"Respawn", "SkipUnits", "dlc2_treasure_room_cine", "RS1: main units without respawn (comma list; end scenes, boss "
                                                        "fights)"},
};
const Item kRespawnItems[] = {   TRUMENU_MODULE_TABLE(Respawn, ITEMS)
    {"respawn.enabled", "bool", "RS1 [Respawn] Enabled: 1 = health 0 -> back on safe ground + blink instead of the death "
                                "(call 0x721c9a -> gate before ProcessHealth)", false, ValRsOn, RunRsOn},
    {"respawn.blink", "int", "RS1 [Respawn] BlinkMs <0 .. 5000>: blink time after a respawn", false, ValRsBlink, RunRsBlink},
    {"respawn.state", "info", "RS1: byte checks, switch, call redirected, respawns / refusals, the last line", false,
     ValRsState, nullptr},
    {"respawn.test", "action", "RS1: the respawn without dying - newest safe spot (same rules), teleport + blink, health "
                               "unchanged", true, ValRsState, RunRsTest},
};
const QbRow kRespawnRows[] = {   TRUMENU_MODULE_TABLE(Respawn, ROWS)
    {"Respawn statt Tod", "Respawn instead of death", "respawn.enabled", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Respawn: Blinkdauer (ms)", "Respawn: blink time (ms)", "respawn.blink", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     kQfLine},
    {"Respawn jetzt testen (ohne Tod)", "Test the respawn now (no death)", "respawn.test", "", kQbAction, -1, kQcNone, 0,
     kQbCheat, 0},
    {"Respawn: Stand", "Respawn: state", "respawn.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kRespawnHelp[] = {   TRUMENU_MODULE_TABLE(Respawn, HELP)
    {"respawn.enabled", "", "Gesundheit 0 -> zur\303\274ck auf sicheren Boden, kurz blinken; Skript-Tode bleiben|"
                            "Health 0 -> back on safe ground, brief blink; script deaths stay"},
    {"respawn.blink", "", "Blinkdauer in ms eintippen (0 = aus)|Type the blink time in ms (0 = off)"},
    {"respawn.test", "", "Wie nach einem Tod, ohne zu sterben|As after a death, without dying"},
    {"respawn.state", "", "Pr\303\274fungen, Anzahl, letzter Respawn oder Grund|Checks, count, last respawn or reason"},
};
const TmSub kRespawnSubs[] = {
    {"Gate", "Tod abfangen: Aufruf 0x721c9a vor ProcessHealth", "Catch the death: call 0x721c9a before ProcessHealth"},
    {"Blink", "Blinken / Toast nach dem Respawn", "Blink / toast after the respawn"},
};
const TmModule kRespawnModule = {
    "Respawn", "Respawn statt Tod", "Respawn instead of death",
    kRespawnSubs, static_cast<int>(_countof(kRespawnSubs)),
    kRespawnOpts, static_cast<int>(_countof(kRespawnOpts)),
    kRespawnItems, static_cast<int>(_countof(kRespawnItems)),
    kRespawnRows, static_cast<int>(_countof(kRespawnRows)),
    kRespawnHelp, static_cast<int>(_countof(kRespawnHelp)),
    RespawnReadOptions, nullptr, RespawnTick, RespawnShutdown, nullptr, RespawnItemWhy, RespawnState,
};
TmRegistrar g_respawnRegistrar(kRespawnModule);

}  // namespace trumenu
