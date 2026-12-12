// TruMenu module "Story" - story points to jump to: triggers (with an entry), stream portals (through them), the story
// chain per DLC (TRV1, TruMenu 0.23.35); interface: TruMenu_Module.h, README "Modules" and "0.23.35". Workspace
// docs\Befund-TRV1-0912.md. Sub-modules:
//   Triggers - trigger.list [n] [all]: every listed trigger plane / volume of the loaded units (the debug view's lists,
//              core TmTriggers = DvTrigRead: world centre, local axes, half extents - the same as dbg.triggers draws)
//              with intro id, kind (layer + object name + the story role of the known ones), world centre, size,
//              distance to Lara, Lara in; the n nearest in the answer, all in TruMenu.log ([Story] lines).
//              trigger.go <id>: Lara (flight on) just OUTSIDE the volume on the side she comes from, then a short step
//              in over [Story] StepFrames frames, so the engine sees old position out / new position in (0x5cd1b0
//              returns 2 = enter; a teleport into the middle gives no enter - owner live 2026-12-10 00:02, trigger 10026
//              with Lara already inside). Watches [Story] WatchMs for a cinematic and for objective / visit script lines
//              (those need log.script 1), then flight back off when it was off; one [Story] line with the result.
//   Portals  - portal.list: the stream portals of every loaded unit (owner -> target, world centre of the quad).
//              portal.go <unit>: flight on, Lara [Story] PortalDepth units before the portal of her unit towards
//              <unit>, then through it in 8 frames, and she waits behind it until her own unit is <unit> (watchdog
//              30 s); flight off again when it was off (unit.go only puts her INTO the portal - live 2026-12-09
//              22:47: the unit change came only when walking through). 0.23.36 (TRV1b): the walk by position writes
//              gave no change (live 2026-12-10 01:59) - no change 1 s after it and Lara behind the quad: the game's
//              own switch 0x5b3a20 through the core's unit.enter, as SIGNAL_HandleStreamLevel 0x5d2aa0 does on a hit
//              ([Story] PortalSwitch). trigger.go takes the story point's copy of an id (trigger.list id <id>).
//              0.23.37 (TRV1c): unit.enter switched the unit but brought no "prep visit 2" (live 2026-12-10 02:42) -
//              portal.go / trigger.go walk Lara through with the left stick (module Pad, aimed by the camera every
//              frame, flight off; [Story] Walk*), the 0.23.36 way stays as the fallback ("the walk with the left stick").
//   Chain    - story.list [1|2], story.go <dlc> <n>, story.step, story.next, story.stop, story.state: the story points
//              per DLC in play order (kStPoints: checkpoint / trigger / portal, from ENGINE "DLC 1 level chain (PK.1)",
//              "DLC 2 level chain (PK1-8)" and the live finds of 2026-12-09 / 10). story.next runs checkpoint ->
//              checkpoint -> up to and including the next trigger or portal; every point: save.backup story_d<dlc>_<n>
//              ([Story] Backup), Lara's unit first (when she is elsewhere and nothing loads by itself: through the
//              portal of her unit towards it, else unit.go), then
//              player.goto / trigger.go / portal.go; it waits only for loading (unit streamed, no level change
//              pending), watchdog 60 s per point; progress per step in TruMenu.log.
//              0.23.44 (TRV1d, workspace docs\Befund-TRV1d-1012.md): D2 19 is trigger 10026 (its script 21420 calls
//              cinematic 9611, live 2026-12-10; 11448 is a giant volume with an empty script), the new D2 30 trigger
//              10516 gives counter 6 (ceremony visit 2 needs it). [Story] Fast 1 (story.fast): the owner's rule "CP CP
//              CP, then the loading area or the nearest trigger; within an area straight to its last point; Yggdrasil
//              straight to the end" - a checkpoint followed by another checkpoint of the same unit is skipped, so is
//              the Yggdrasil front (D2 1 - 17); story.to <dlc> <n> runs the kept points up to n across triggers and
//              portals. Waits only for loading: module Loading's load state (core g_loadState), cinematics, then
//              [Story] SettleMs; a death reload during a point stops the chain. DLC 2 ring without [Mem] BigOutside:
//              a [Story] memory line before every ring portal, a warning below [Story] MemWarnMB.
//              0.23.45 (TRV1e, workspace docs\Befund-TRV1e-1012.md): story gates ([Story] Gates, story.gates) - the
//              sticky values the scripts test, read only: a trigger point whose effect is already in the save is skipped
//              (scene 9611 played: its PlayCinematic refuses; trigger 10516 entered: OnFirstIn only), a portal into the
//              ceremony room whose "prep visit" cannot come (dispatcher 11913 wants machine power on for visit 2 - the
//              third weight switch 11687 - and visits 1) gets a WARNING line (Gates 2: the chain stops there).
// Nothing is written into the game data; the only writes are Lara's position (core TmLaraSet = player.goto's write)
// and the items it calls (cheat.flight, player.goto, unit.go, save.backup; 0.23.37: module Pad's held left stick, only
// while a walk runs). Module off / reads failed: the rows are
// grey with the reason, the commands answer with it, no log line per frame.
#include "TruMenu_Module.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <stdarg.h>

namespace trumenu {
namespace {

const float kStLift = 200.0f;                // the engine's trigger test point: player +0x20 + (0, 0, 200) ([0x853f08])
const int kStTrigMax = 1024, kStPortalMax = 256;
TmTrig g_stTrig[kStTrigMax];                 // game thread only (every item of this module runs there)
TmPortal g_stPortal[kStPortalMax];
LONG g_stGap = 150, g_stStepFrames = 3, g_stWatchMs = 6000, g_stBackup = 1, g_stDepth = 300;   // [Story]
LONG g_stSwitch = 1;                         // [Story] PortalSwitch (0.23.36): after the walk the game's own switch
LONG g_stWalk = 1, g_stWalkStart = 200, g_stWalkMs = 8000, g_stWalkPct = 100;   // [Story] Walk* (0.23.37, TRV1c)
volatile LONG g_stFast = 1;                  // [Story] Fast (0.23.44, TRV1d): skip what the owner's rule skips
LONG g_stSettleMs = 300, g_stMemWarnMb = 20; // [Story] SettleMs, MemWarnMB (0.23.44)
volatile LONG g_stGates = 1;                 // [Story] Gates (0.23.45, TRV1e): 0 off, 1 skip / warn, 2 also stop

// ---- story roles of known triggers (sources: ENGINE "DLC 1 level chain (PK.1)", "DLC 2 level chain (PK1-8)", live) ----
struct StRole { LONG intro; const char *role; };
const StRole kStRoles[] = {
    {10046, "counter 2 (OBJECTIVES broadcast, live 13.11.)"},
    {10428, "counter 3 (live 13.11.)"},
    {10039, "counter 4 (data)"},
    {10026, "scene 9611 020_ghoul -> dlc2_ceremony_room (script 21420 calls 24301; trigger.go live 10.12.)"},
    {11448, "giant volume before Lara, empty script (120 B) - not the scene trigger (0.23.44)"},
    {10516, "counter 6 (script 26026 'count of 6'; ceremony visit 2 needs it; owner 09.12. 22:54:25)"},
    {10426, "counter 31 -> cine 11869 / end chain (data, unproven)"},
    {9607, "bats pass 2 -> prep pillory visit 2 (script text)"},
    {10665, "birth visit 2 (script text)"},
    {10014, "dungeon second visit (script text)"},
    {10979, "forcing dlc_dungeon checkpoint again (script text)"},
    {10679, "end scene 9459, credits DLC 1 (live 13.11.)"},
};
const char *StRoleOf(LONG intro) {
    for (const StRole &r : kStRoles)
        if (r.intro == intro) return r.role;
    return nullptr;
}
// the kind column: checkpoint / death / ... from the layer, else "other" - the script behind a plain volume is not read
const char *StKindText(const TmTrig &t) {
    const char *k = TmTrigKindName(t.kind);
    if (!strcmp(k, "volume") || !strcmp(k, "plane")) return "other (script not read)";
    return k;
}

// ---- geometry (the engine's math, as the core's DvInside) ----
float StDot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void StLocal(const TmTrig &t, const float *p, float *l) {
    const float d[3] = {p[0] - t.pos[0], p[1] - t.pos[1], p[2] - t.pos[2]};
    for (int i = 0; i < 3; ++i) l[i] = StDot(d, t.rows[i]);
}
// 1 inside a box / sphere, 2 within 50 units of a plane quad, 0 outside
int StInside(const TmTrig &t, const float *p) {
    float l[3];
    StLocal(t, p, l);
    if (t.plane) return fabsf(l[0]) <= t.ext[0] && fabsf(l[2]) <= t.ext[2] && fabsf(l[1]) <= 50.0f ? 2 : 0;
    if (t.shape == 1) return fabsf(l[0]) <= t.ext[0] && fabsf(l[1]) <= t.ext[1] && fabsf(l[2]) <= t.ext[2] ? 1 : 0;
    if (t.shape == 2) {
        const float d[3] = {p[0] - t.pos[0], p[1] - t.pos[1], p[2] - t.pos[2]};
        return StDot(d, d) < t.radius * t.radius ? 1 : 0;
    }
    return 0;
}
float StHalfZ(const TmTrig &t) {             // world half height of a box / sphere
    if (t.shape == 2) return fabsf(t.radius);
    return fabsf(t.rows[0][2]) * t.ext[0] + fabsf(t.rows[1][2]) * t.ext[1] + fabsf(t.rows[2][2]) * t.ext[2];
}
float StDist(const float *a, const float *b) {
    const float d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    return sqrtf(StDot(d, d));
}
void StAppend(char *o, size_t n, size_t *used, _Printf_format_string_ const char *fmt, ...) {
    if (*used + 1 >= n) return;
    va_list a;
    va_start(a, fmt);
    const int w = _vsnprintf_s(o + *used, n - *used, _TRUNCATE, fmt, a);
    va_end(a);
    *used = w < 0 ? n - 1 : *used + static_cast<size_t>(w);
}

// ---- script lines (objective counter / visit), only while log.script is on; the core's other reader is chained ----
void (*g_stPrevLine)(const char *line) = nullptr;
char g_stLastLine[160] = "";
volatile LONG g_stLineSeq = 0;
void StoryScriptLine(const char *line) {
    if (line && (strstr(line, "OBJECTIVES") || strstr(line, "visit") || strstr(line, "objective"))) {
        strncpy_s(g_stLastLine, sizeof(g_stLastLine), line, _TRUNCATE);
        InterlockedIncrement(&g_stLineSeq);
        Log(1, "[Story] script: %.150s", line);
    }
    if (g_stPrevLine) g_stPrevLine(line);
}

// ---- the jobs (game thread, one at a time): trigger.go / portal.go ----
enum StJob { kStNone = 0, kStTrigger, kStPortal };
struct StRun {
    int job, phase, step;
    LONG frames, lineSeq;
    DWORD start, phaseAt, cineAt;
    bool flightWas, flightSet, cineSeen, inSeen, done, ok, switchTried;
    float from[3], to[3];
    float pc[3], pn[3], side, segMax;        // portal.go: quad centre, unit normal, Lara's start side; engine segment
    TmTrig trig;
    char target[48], unitAt[48], result[240], switchWhy[160];
    // 0.23.37 (TRV1c): the stick walk (phases 10 put, 11 settle, 12 stick); walked = it reached the target side
    bool walk, walked, steerOn, walkFlightOff, mirror;
    int bigErr, steps;
    LONG polls;
    DWORD stepAt, stuckAt;
    float walkFrom[3], walkTo[3], stepFrom[3], stuckFrom[3], corr, stepWant, walkMoved;
    char walkWhy[160];
};
StRun g_run = {};

bool StFlight(bool on) {
    char o[200];
    const bool ok = ItemRunNow("cheat.flight", on ? "1" : "0 ifon", o, sizeof(o));
    Log(1, "[Story] cheat.flight %s -> %s%.150s", on ? "1" : "0 ifon", ok ? "" : "FAILED: ", o);
    return ok;
}
// 0.23.37 (TRV1c): the walk's stick off (module Pad also lets it go 400 ms after the last call)
void StSteerOff() {
    if (!g_run.steerOn) return;
    g_run.steerOn = false;
    char why[160];
    LONG polls = 0;
    if (g_padSteer) g_padSteer(0, 0, &polls, why, sizeof(why));
    if (polls > g_run.polls) g_run.polls = polls;
}
// the walk turned flight off: back on (the 0.23.36 way and the job's end see the owner's flight again)
void StWalkFlightBack() {
    if (!g_run.walkFlightOff) return;
    g_run.walkFlightOff = false;
    StFlight(true);
}
void StJobEnd(bool ok, _Printf_format_string_ const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    _vsnprintf_s(g_run.result, sizeof(g_run.result), _TRUNCATE, fmt, a);
    va_end(a);
    StSteerOff();                            // 0.23.37 (TRV1c)
    StWalkFlightBack();
    if (g_run.flightSet && !g_run.flightWas) StFlight(false);
    g_run.flightSet = false;
    g_run.ok = ok;
    g_run.done = true;
    g_run.job = kStNone;
    Log(1, "[Story] %s %s: %s", ok ? "done" : "FAILED", g_run.target, g_run.result);
}
bool StJobBusy() { return g_run.job != kStNone; }
bool StJobStart(int job, const char *target, char *o, size_t n) {
    if (StJobBusy()) { Out(o, n, "busy: %s runs (story.stop ends it)", g_run.target); return false; }
    if (!InLevel()) { Out(o, n, "needs a level"); return false; }
    memset(&g_run, 0, sizeof(g_run));
    g_run.job = job;
    g_run.start = g_run.phaseAt = GetTickCount();
    g_run.lineSeq = g_stLineSeq;
    strncpy_s(g_run.target, sizeof(g_run.target), target, _TRUNCATE);
    TmLaraUnit(g_run.unitAt, sizeof(g_run.unitAt));
    return true;
}
bool StFlightUp() {
    g_run.flightWas = TmFlightOn();
    if (g_run.flightWas) return true;
    if (!StFlight(true)) return false;
    g_run.flightSet = true;
    return true;
}
void StLerp(const float *a, const float *b, float t, float *o) {
    for (int k = 0; k < 3; ++k) o[k] = a[k] + (b[k] - a[k]) * t;
}

// trigger.go: the inside point (test point) and the outside point on Lara's side
void StTrigPoints(const TmTrig &t, const float *laraTp, float *tpIn, float *tpOut) {
    memcpy(tpIn, t.pos, sizeof(float) * 3);
    if (!t.plane) {                          // her own height when it lies inside the volume's height
        const float hz = StHalfZ(t), margin = hz > 60.0f ? 30.0f : hz * 0.5f;
        float z = laraTp[2];
        if (z < t.pos[2] - hz + margin) z = t.pos[2] - hz + margin;
        if (z > t.pos[2] + hz - margin) z = t.pos[2] + hz - margin;
        tpIn[2] = z;
        if (!StInside(t, tpIn)) tpIn[2] = t.pos[2];
    }
    if (t.plane) {                           // a plane: through it along its normal (local axis 1)
        float l[3];
        StLocal(t, laraTp, l);
        const float side = l[1] >= 0.0f ? 1.0f : -1.0f, gap = static_cast<float>(g_stGap);
        for (int k = 0; k < 3; ++k) {
            tpOut[k] = t.pos[k] + t.rows[1][k] * side * gap;
            tpIn[k] = t.pos[k] - t.rows[1][k] * side * gap;
        }
        return;
    }
    float d[3] = {laraTp[0] - tpIn[0], laraTp[1] - tpIn[1], 0.0f};
    float len = sqrtf(d[0] * d[0] + d[1] * d[1]);
    if (len < 1.0f) { d[0] = t.rows[0][0]; d[1] = t.rows[0][1]; len = sqrtf(d[0] * d[0] + d[1] * d[1]); }
    if (len < 0.001f) { d[0] = 1.0f; d[1] = 0.0f; len = 1.0f; }
    d[0] /= len;
    d[1] /= len;
    float s = 0.0f;                          // distance from tpIn along d to the volume's surface
    if (t.shape == 2) {
        s = fabsf(t.radius);
    } else {
        float l0[3];
        StLocal(t, tpIn, l0);
        s = 1.0e9f;
        for (int i = 0; i < 3; ++i) {
            const float dd = StDot(d, t.rows[i]);
            if (fabsf(dd) < 1.0e-4f) continue;
            const float edge = dd > 0.0f ? t.ext[i] : -t.ext[i], si = (edge - l0[i]) / dd;
            if (si > 0.0f && si < s) s = si;
        }
        if (s > 1.0e8f) s = 0.0f;
    }
    s += static_cast<float>(g_stGap);
    for (int k = 0; k < 3; ++k) tpOut[k] = tpIn[k] + d[k] * s;
}
// 0.23.36 (TRV1b): the engine's own movement of the last frame at this frame tick, |+0x20 - +0xc0|, before TruMenu
// writes. 0x5b6dc0 (0x5dfdbe) copies +0x20 to +0xc0 at the start of every frame, the signal sweep 0x5d2e50 (0x5dfef0)
// and the trigger test 0x5cd520 (0x47b00d) test +0xc0 -> +0x20 later in the frame. Near 0 = the engine itself did not
// move Lara (flight, no stick); it does not tell where in the frame the write lands (Befund-TRV1b-1012.md). The largest
// value of a walk goes into one [Story] line.
void StSegNote() {
    float pos[3], old[3];
    if (!TmLaraPos(pos) || !TmLaraOld(old)) return;
    const float d = StDist(pos, old);
    if (d > g_run.segMax) g_run.segMax = d;
}

// ---- 0.23.37 (TRV1c): the walk with the left stick ----
// TRV1b (Befund-TRV1b-1012.md): a position write is no movement for the engine - 0x5b6dc0 (0x5dfdbe) copies +0x20 to
// +0xc0 at the start of the frame, the signal sweep 0x5d2e50 (0x5dfef0) and the trigger test 0x5cd520 (0x47b00d) test
// +0xc0 -> +0x20 later in it; unit.enter (0x5b3a20) switched the unit live 2026-12-10 02:42 but brought no "prep visit
// 2", while the owner walking / flying through himself (2026-12-09 23:07, 2026-12-10 00:12) brought the scene. So the
// engine has to move her itself: [Story] Walk 1 puts Lara [Story] WalkStart units before the portal / just outside the
// trigger with flight OFF (back on at the end when it was on), lets her settle 600 ms, then holds the left stick (module
// Pad, core g_padSteer) towards the target point - every frame aimed from Lara -> target in the camera's frame (core
// TmCamAxes: forward / right of the matrix 0xe804a0; stick 0 = forward, clockwise), every 250 ms one [Story] walk line
// and a correction from the heading she really moved (half the error; two steps over 120 degrees = mirrored mapping).
// End: portal - Lara 60 u behind the quad (then the 0.23.36 wait: the unit change, else unit.enter after 1 s), the unit
// change itself ends the job at once; trigger - the test point inside the volume, at the target or a cinematic (then the
// 0.23.36 watch). Fallback to the 0.23.36 way (position walk / step, unit.enter): [Story] Walk 0, module Pad off, no pad
// polled, camera not readable, a way that is not horizontal, the game polled no stick in 1 s, stuck (under 10 u in
// 1.5 s) or [Story] WalkMs without arriving.
const DWORD kStSettleMs = 600, kStWalkStepMs = 250, kStNoPollMs = 1000, kStStuckMs = 1500;
const float kStWalkPast = 60.0f, kStWalkNear = 40.0f;
float StWrap180(float d) {
    d = fmodf(d + 180.0f, 360.0f);
    if (d < 0.0f) d += 360.0f;
    return d - 180.0f;
}
// a ground-plane vector as a stick angle in the camera's frame: 0 = the camera's forward, 90 = its right
float StCamDeg(const float *v, const float *f, const float *r) {
    return atan2f(v[0] * r[0] + v[1] * r[1], v[0] * f[0] + v[1] * f[1]) * 57.29578f;
}
float StFlatDist(const float *a, const float *b) {
    const float dx = a[0] - b[0], dy = a[1] - b[1];
    return sqrtf(dx * dx + dy * dy);
}
const char *StJobWord() { return g_run.job == kStPortal ? "portal.go" : "trigger.go"; }
// arm: nullptr = the walk runs (phase 10), else the reason for the 0.23.36 way
const char *StWalkArm(const float *from, const float *to) {
    if (!g_stWalk) return "[Story] Walk 0";
    if (!g_padSteer) return "module Pad off (no stick)";
    float f[3], r[3];
    if (!TmCamAxes(f, r)) return "camera matrix 0xe804a0 not readable (projection checks)";
    if (StFlatDist(from, to) < 30.0f) return "the way is not horizontal";
    memcpy(g_run.walkFrom, from, sizeof(g_run.walkFrom));
    memcpy(g_run.walkTo, to, sizeof(g_run.walkTo));
    g_run.walk = true;
    g_run.phase = 10;
    return nullptr;
}
// back to the 0.23.36 way from phase 0 (its from / to are set by the arm)
void StWalkFallback(const char *why) {
    StSteerOff();
    StWalkFlightBack();
    g_run.walk = false;
    strncpy_s(g_run.walkWhy, sizeof(g_run.walkWhy), why, _TRUNCATE);
    Log(1, "[Story] %s %s: the stick walk gives up (%s; %d step(s), stick polls %ld) - the 0.23.36 way: %s", StJobWord(),
        g_run.target, why, g_run.steps, g_run.polls, g_run.job == kStPortal ? "position walk through the portal, then "
        "unit.enter ([Story] PortalSwitch)" : "position step into the trigger");
    g_run.phase = 0;
    g_run.step = 0;
    g_run.phaseAt = GetTickCount();
}
float StPortalBehind();
// the walk reached its end: stick off, the 0.23.36 phase 3 (portal: wait / unit.enter; trigger: watch)
void StWalkDone(const DWORD now, const float *lara, const char *how) {
    StSteerOff();
    g_run.walk = false;
    g_run.walked = true;
    g_run.phase = 3;
    g_run.phaseAt = now;
    Log(1, "[Story] %s %s: walked with the stick - %s (%.1f s, Lara %.0f %.0f %.0f, %d step(s), stick polls %ld, correction "
        "%.0f\xc2\xb0%s)%s", StJobWord(), g_run.target, how, (now - g_run.start) / 1000.0, lara[0], lara[1], lara[2],
        g_run.steps, g_run.polls, g_run.corr, g_run.mirror ? ", mirrored" : "",
        g_run.job == kStPortal ? "; waits for the unit change" : "; watches for the cinematic");
}
bool StWalkArrived(const DWORD now, const float *lara) {
    if (g_run.job == kStPortal) {
        const float behind = StPortalBehind();
        if (behind < kStWalkPast) return false;
        char how[80];
        Out(how, sizeof(how), "%.0f u behind the portal", behind);
        StWalkDone(now, lara, how);
        return true;
    }
    const float tp[3] = {lara[0], lara[1], lara[2] + kStLift};
    const bool in = !g_run.trig.plane && StInside(g_run.trig, tp) == 1;
    const bool atTarget = StFlatDist(lara, g_run.walkTo) < kStWalkNear, cine = CinematicNow();
    if (!in && !atTarget && !cine) return false;
    StWalkDone(now, lara, cine ? "a cinematic started" : in ? "the test point is inside the trigger" : "at the target point");
    return true;
}
// every 250 ms: the heading she really moved against the one asked, half the error into the correction; one line
void StWalkStep(const DWORD now, const float *lara, const float *f, const float *r, float want, int stick) {
    if (now - g_run.stepAt < kStWalkStepMs) return;
    const float mv[2] = {lara[0] - g_run.stepFrom[0], lara[1] - g_run.stepFrom[1]};
    const float moved = sqrtf(mv[0] * mv[0] + mv[1] * mv[1]);
    float act = 0.0f, err = 0.0f;
    const bool measured = moved > 20.0f;
    if (measured) {
        act = StCamDeg(mv, f, r);
        err = StWrap180(act - g_run.stepWant);
        g_run.bigErr = fabsf(err) > 120.0f ? g_run.bigErr + 1 : 0;
        if (g_run.bigErr >= 2) {
            g_run.mirror = !g_run.mirror;
            g_run.corr = 0.0f;
            g_run.bigErr = 0;
            Log(1, "[Story] %s %s: walk heading off by %.0f\xc2\xb0 twice - stick mapping taken as %s", StJobWord(),
                g_run.target, err, g_run.mirror ? "mirrored" : "normal");
        } else {
            g_run.corr = StWrap180(g_run.corr + (g_run.mirror ? 0.5f : -0.5f) * err);
            if (g_run.corr > 90.0f) g_run.corr = 90.0f;
            if (g_run.corr < -90.0f) g_run.corr = -90.0f;
        }
    }
    ++g_run.steps;
    g_run.walkMoved += moved;
    const float camDeg = atan2f(f[0], f[1]) * 57.29578f;
    char tail[64] = "", head[64] = "not measured";
    if (g_run.job == kStPortal) Out(tail, sizeof(tail), ", %.0f u behind the portal", StPortalBehind());
    if (measured) Out(head, sizeof(head), "moved %.0f\xc2\xb0, error %.0f\xc2\xb0", act, err);
    Log(1, "[Story] %s %s: walk step %d at %lu ms: Lara %.0f %.0f %.0f, %.0f u to the target%s; moved %.0f u, heading "
        "asked %.0f\xc2\xb0 / %s (camera frame), camera bearing %.0f\xc2\xb0; stick %d\xc2\xb0 (correction %.0f\xc2\xb0%s), polls %ld",
        StJobWord(), g_run.target, g_run.steps, now - g_run.phaseAt, lara[0], lara[1], lara[2],
        StFlatDist(lara, g_run.walkTo), tail, moved, g_run.stepWant, head, camDeg, stick, g_run.corr,
        g_run.mirror ? ", mirrored" : "", g_run.polls);
    memcpy(g_run.stepFrom, lara, sizeof(g_run.stepFrom));
    g_run.stepAt = now;
    g_run.stepWant = want;
}
// phases 10 / 11 / 12 (game thread, once per frame)
void StWalkTick(const DWORD now) {
    float lara[3];
    if (!TmLaraPos(lara)) { StWalkFallback("no Lara position"); return; }
    if (g_run.phase == 10) {                 // flight off, Lara to the start
        if (TmFlightOn()) {
            if (!StFlight(false)) { StWalkFallback("cheat.flight 0 refused"); return; }
            g_run.walkFlightOff = true;
        }
        if (!TmLaraSet(g_run.walkFrom, g_run.job == kStPortal ? "portal.go walk" : "trigger.go walk")) {
            StWalkFallback("position write failed");
            return;
        }
        g_run.phase = 11;
        g_run.phaseAt = now;
        return;
    }
    if (g_run.phase == 11) {                 // she lands, no stick yet
        if (now - g_run.phaseAt < kStSettleMs) return;
        g_run.phase = 12;
        g_run.phaseAt = g_run.stepAt = g_run.stuckAt = now;
        memcpy(g_run.stepFrom, lara, sizeof(g_run.stepFrom));
        memcpy(g_run.stuckFrom, lara, sizeof(g_run.stuckFrom));
        Log(1, "[Story] %s %s: walk start - Lara %.0f %.0f %.0f (put at %.0f %.0f %.0f, flight %s), target %.0f %.0f %.0f "
            "(%.0f u), stick %ld %%, watchdog %ld ms", StJobWord(), g_run.target, lara[0], lara[1], lara[2],
            g_run.walkFrom[0], g_run.walkFrom[1], g_run.walkFrom[2], g_run.walkFlightOff ? "turned off" : "was off",
            g_run.walkTo[0], g_run.walkTo[1], g_run.walkTo[2], StFlatDist(lara, g_run.walkTo), g_stWalkPct, g_stWalkMs);
    }
    if (StWalkArrived(now, lara)) return;
    char why[200];
    if (now - g_run.phaseAt > static_cast<DWORD>(g_stWalkMs)) {
        Out(why, sizeof(why), "watchdog [Story] WalkMs %ld ms, %.0f u to the target", g_stWalkMs, StFlatDist(lara, g_run.walkTo));
        StWalkFallback(why);
        return;
    }
    if (now - g_run.stuckAt >= kStStuckMs) {
        const float d = StFlatDist(lara, g_run.stuckFrom);
        if (d < 10.0f) {
            Out(why, sizeof(why), "stuck: %.0f u in %lu ms at %.0f %.0f %.0f", d, now - g_run.stuckAt, lara[0], lara[1], lara[2]);
            StWalkFallback(why);
            return;
        }
        memcpy(g_run.stuckFrom, lara, sizeof(g_run.stuckFrom));
        g_run.stuckAt = now;
    }
    float f[3], r[3];
    if (!TmCamAxes(f, r)) { StWalkFallback("camera matrix 0xe804a0 not readable"); return; }
    if (!g_padSteer) { StWalkFallback("module Pad off (no stick)"); return; }
    const float d[2] = {g_run.walkTo[0] - lara[0], g_run.walkTo[1] - lara[1]};
    const float want = StCamDeg(d, f, r);
    if (g_run.steps == 0 && now == g_run.phaseAt) g_run.stepWant = want;
    const float stickF = (g_run.mirror ? -want : want) + g_run.corr;
    const int stick = static_cast<int>(floorf(stickF + 0.5f));
    LONG polls = 0;
    if (!g_padSteer(stick, static_cast<int>(g_stWalkPct), &polls, why, sizeof(why))) {
        StWalkFallback(why);
        return;
    }
    g_run.steerOn = true;
    if (polls > g_run.polls) g_run.polls = polls;
    if (!g_run.polls && now - g_run.phaseAt > kStNoPollMs) {
        StWalkFallback("the game polled no stick in 1 s (no pad connected?)");
        return;
    }
    StWalkStep(now, lara, f, r, want, stick);
}

void StTrigTick(const DWORD now) {
    if (g_run.walk) { StWalkTick(now); return; }   // 0.23.37 (TRV1c): the stick walk first
    float lara[3], tp[3];
    const bool have = TmLaraPos(lara);
    if (have) { memcpy(tp, lara, sizeof(tp)); tp[2] += kStLift; }
    if (g_run.phase == 0) {
        if (!have) { StJobEnd(false, "no Lara position"); return; }
        if (!StFlightUp()) { StJobEnd(false, "cheat.flight 1 refused (see TruMenu.log)"); return; }
        if (!TmLaraSet(g_run.from, "trigger.go")) { StJobEnd(false, "position write failed"); return; }
        g_run.phase = 1;
        g_run.step = 0;
        return;
    }
    if (g_run.phase == 1) {                  // hold outside 2 frames: the engine's old position is outside
        TmLaraSet(g_run.from, "trigger.go");
        if (++g_run.step < 2) return;
        g_run.phase = 2;
        g_run.step = 0;
        return;
    }
    if (g_run.phase == 2) {                  // the step in
        const int steps = g_stStepFrames < 1 ? 1 : static_cast<int>(g_stStepFrames);
        float p[3];
        if (g_run.step > 0) StSegNote();
        ++g_run.step;
        StLerp(g_run.from, g_run.to, static_cast<float>(g_run.step) / steps, p);
        TmLaraSet(p, "trigger.go");
        if (g_run.step < steps) return;
        g_run.phase = 3;
        g_run.phaseAt = now;
        Log(1, "[Story] trigger.go %ld: stepped in (%d frame(s) of %.0f u) to %.0f %.0f %.0f; the engine's own movement "
            "per frame (+0xc0 -> +0x20) at most %.0f u", g_run.trig.intro, steps, StDist(g_run.from, g_run.to) / steps, g_run.to[0],
            g_run.to[1], g_run.to[2], g_run.segMax);
        return;
    }
    // phase 3: watch for a cinematic / a script line; flight off at once when a cinematic starts
    if (have && StInside(g_run.trig, tp)) g_run.inSeen = true;
    if (!g_run.cineSeen && CinematicNow()) {
        g_run.cineSeen = true;
        g_run.cineAt = now;
        Log(1, "[Story] trigger.go %ld: cinematic started %lu ms after the step in", g_run.trig.intro, now - g_run.phaseAt);
        if (g_run.flightSet && !g_run.flightWas) { StFlight(false); g_run.flightSet = false; }
    }
    const bool lines = g_stLineSeq != g_run.lineSeq;
    // 0.23.44 (TRV1d): [Story] Fast - an objective / visit line 1 s after the step in ends the watch (no cinematic came)
    const bool lineDone = g_stFast && lines && !g_run.cineSeen && now - g_run.phaseAt > 1000;
    if (now - g_run.phaseAt < static_cast<DWORD>(g_stWatchMs) && !(g_run.cineSeen && now - g_run.cineAt > 500) && !lineDone)
        return;
    StJobEnd(true, "Lara in: %s; cinematic: %s; objective / visit script line: %s%s%s", g_run.inSeen ? "yes" : "NO",
             g_run.cineSeen ? "yes" : "no", lines ? "yes - " : (g_scriptLog ? "no" : "not seen (log.script is off)"),
             lines ? g_stLastLine : "", "");
}

// portal.go: the portal of Lara's unit (else of any loaded unit) towards target; normal of its quad
bool StPortalFind(const char *target, TmPortal *out, char *why, size_t wn) {
    const int k = TmPortals(g_stPortal, kStPortalMax, why, wn);
    if (k < 0) return false;
    char lara[48];
    TmLaraUnit(lara, sizeof(lara));
    int best = -1;
    for (int i = 0; i < k; ++i) {
        if (_stricmp(g_stPortal[i].target, target)) continue;
        if (best < 0 || !_stricmp(g_stPortal[i].owner, lara)) best = i;
    }
    if (best < 0) { Out(why, wn, "no loaded unit has a stream portal towards %s (Lara in %s)", target, lara[0] ? lara : "-"); return false; }
    *out = g_stPortal[best];
    return true;
}
void StPortalNormal(const TmPortal &p, float *nrm) {
    float a[3], b[3];
    for (int k = 0; k < 3; ++k) { a[k] = p.q[1][k] - p.q[0][k]; b[k] = p.q[3][k] - p.q[0][k]; }
    nrm[0] = a[1] * b[2] - a[2] * b[1];
    nrm[1] = a[2] * b[0] - a[0] * b[2];
    nrm[2] = a[0] * b[1] - a[1] * b[0];
    float len = sqrtf(StDot(nrm, nrm));
    if (len < 1.0e-3f) {
        for (int k = 0; k < 3; ++k) b[k] = p.q[2][k] - p.q[0][k];
        nrm[0] = a[1] * b[2] - a[2] * b[1];
        nrm[1] = a[2] * b[0] - a[0] * b[2];
        nrm[2] = a[0] * b[1] - a[1] * b[0];
        len = sqrtf(StDot(nrm, nrm));
    }
    if (len < 1.0e-3f) { nrm[0] = 1.0f; nrm[1] = nrm[2] = 0.0f; return; }
    for (int k = 0; k < 3; ++k) nrm[k] /= len;
}
// 0.23.36 (TRV1b): after the walk, Lara behind the portal (her signed distance to the quad plane, units on the target's
// side); the game's own switch is only asked for there
float StPortalBehind() {
    float lara[3];
    if (!TmLaraPos(lara)) return 0.0f;
    const float d[3] = {lara[0] - g_run.pc[0], lara[1] - g_run.pc[1], lara[2] - g_run.pc[2]};
    return -StDot(d, g_run.pn) * g_run.side;
}
// 0.23.36 (TRV1b) phase 3 / 4: no unit change after the walk (live 2026-12-10 01:59, twice 8 frames through the quad of
// dlc2_hall_machine_ceremony, "no unit change"): a position write is no movement for the engine - the unit change comes
// only from the signal sweep 0x5d2e50 +0xc0 -> +0x20 (0x5b6dc0 sets +0xc0 = +0x20 at every frame start) or from
// SIGNAL_HandleStreamLevel 0x5d2aa0's call INSTANCE_SetCurrentStreamUnitID 0x5b3a20(player, target) (0x5d2c31 / 0x5d2c0f).
// [Story] PortalSwitch 1: the core's unit.enter makes that same call (its B1 byte checks 0x5b3a20 / 0x5dfc88 / 0x5d3001
// and guards; it waits for +0xc0 = +0x20 itself), the game loop 0x5dfc88 then runs MoveInto as after a walk.
void StPortalSwitch(const DWORD now) {
    const float behind = StPortalBehind();
    char unit[48], o[200];
    TmLaraUnit(unit, sizeof(unit));
    if (!g_stSwitch) {
        if (now - g_run.phaseAt < 3000) return;
        StJobEnd(false, "no unit change 3 s after the walk (Lara in %s, %.0f u behind the portal); [Story] PortalSwitch 0 - "
                 "no game switch", unit[0] ? unit : "-", behind);
        return;
    }
    if (now - g_run.phaseAt < 1000) return;   // the walk's own change would have come by now
    if (behind < 30.0f) {
        StJobEnd(false, "no unit change after the walk and Lara is not behind the portal (%.0f u) - no game switch", behind);
        return;
    }
    g_run.switchTried = true;
    const bool ok = ItemRunNow("unit.enter", g_run.target, o, sizeof(o));
    strncpy_s(g_run.switchWhy, sizeof(g_run.switchWhy), o, _TRUNCATE);
    Log(1, "[Story] portal.go %s: no unit change %lu ms after the walk (Lara in %s, %.0f u behind the portal) - the game's "
        "own switch: unit.enter %s -> %s%.150s", g_run.target, now - g_run.phaseAt, unit[0] ? unit : "-", behind,
        g_run.target, ok ? "" : "REFUSED: ", o);
    if (!ok) {
        StJobEnd(false, "walked through, no unit change; unit.enter refused: %.150s", o);
        return;
    }
    g_run.phase = 4;
    g_run.phaseAt = now;
}
void StPortalTick(const DWORD now) {
    const int kSteps = 8;
    char unit[48];
    TmLaraUnit(unit, sizeof(unit));
    if (unit[0] && !_stricmp(unit, g_run.target)) {
        StJobEnd(true, "Lara's unit is %s now (%.1f s, %s)", unit, (now - g_run.start) / 1000.0,
                 g_run.switchTried ? "walk + the game's own switch unit.enter" : g_run.walk || g_run.walked ?
                 "by the stick walk" : "by the walk");
        return;
    }
    if (now - g_run.start > 30000) {
        StJobEnd(false, "watchdog 30 s: Lara's unit is still %s (phase %d)%s%.120s - walk through by hand or level.load",
                 unit[0] ? unit : "-", g_run.phase, g_run.switchWhy[0] ? "; unit.enter: " : "", g_run.switchWhy);
        return;
    }
    if (g_run.walk) { StWalkTick(now); return; }   // 0.23.37 (TRV1c): the stick walk first
    if (g_run.phase == 4) {                  // unit.enter called / waiting: the core's [Unit] lines tell the rest
        if (now - g_run.phaseAt < 7000) return;
        StJobEnd(false, "unit.enter answered (%.100s), but the main unit is still %s after 7 s (see the [Unit] lines)",
                 g_run.switchWhy, unit[0] ? unit : "-");
        return;
    }
    if (g_run.phase == 0) {
        if (!StFlightUp()) { StJobEnd(false, "cheat.flight 1 refused (see TruMenu.log)"); return; }
        g_run.phase = 1;
        g_run.step = 0;
    }
    if (g_run.phase == 1) {                  // before the portal, 2 frames
        TmLaraSet(g_run.from, "portal.go");
        if (++g_run.step < 2) return;
        g_run.phase = 2;
        g_run.step = 0;
        return;
    }
    if (g_run.phase == 2) {                  // through it
        float p[3];
        if (g_run.step > 0) StSegNote();
        ++g_run.step;
        StLerp(g_run.from, g_run.to, static_cast<float>(g_run.step) / kSteps, p);
        TmLaraSet(p, "portal.go");
        if (g_run.step < kSteps) return;
        g_run.phase = 3;
        g_run.phaseAt = now;
        Log(1, "[Story] portal.go %s: through the portal (%d frames of %.0f u), waits for the unit change; the engine's own "
            "movement per frame (+0xc0 -> +0x20) at most %.0f u", g_run.target, kSteps, StDist(g_run.from, g_run.to) / kSteps,
            g_run.segMax);
        return;
    }
    StPortalSwitch(now);                     // phase 3: behind the portal, the game's own switch after 1 s
}

// ---- the story points per DLC (play order) ----
// kind: 'c' checkpoint (player.goto), 't' trigger (trigger.go), 'p' portal (portal.go <to>). unit = where the point is
// (for 'p' the unit Lara leaves). Sources: ENGINE.md "DLC 1 level chain (PK.1)" (walked 4 runs, second visits from script
// texts 🔶), "DLC 2 level chain (PK1-8)" (walked front, Xbox run 2026-12-02 for the ring), live 2026-12-09 / 10
// (0.23.44: scene trigger 10026, counter-6 trigger 10516). Workspace docs\Befund-TRV1-0912.md and (0.23.44)
// docs\Befund-TRV1d-1012.md have the table with the source of every row.
struct StPoint { int dlc, nr; char kind; const char *unit; long id; const char *to, *note; };
const StPoint kStPoints[] = {
    {1, 1, 'c', "dlc_caverns", 9847, nullptr, "after the intro (warp)"},
    {1, 2, 'c', "dlc_caverns", 9849, nullptr, ""},
    {1, 3, 'p', "dlc_caverns", 0, "dlc_caverns_hall", ""},
    {1, 4, 'c', "dlc_caverns_hall", 9817, nullptr, ""},
    {1, 5, 'p', "dlc_caverns_hall", 0, "dlc_water_wheel", ""},
    {1, 6, 'c', "dlc_water_wheel", 9751, nullptr, "bats pass 1"},
    {1, 7, 'p', "dlc_water_wheel", 0, "dlc_watertunnel", ""},
    {1, 8, 'c', "dlc_watertunnel", 9433, nullptr, ""},
    {1, 9, 'p', "dlc_watertunnel", 0, "dlc_dungeon", ""},
    {1, 10, 'c', "dlc_dungeon", 9444, nullptr, ""},
    {1, 11, 'c', "dlc_dungeon", 10657, nullptr, ""},
    {1, 12, 'c', "dlc_dungeon", 9445, nullptr, ""},
    {1, 13, 'p', "dlc_dungeon", 0, "dlc_dungeonhalla", ""},
    {1, 14, 'c', "dlc_dungeonhalla", 9676, nullptr, ""},
    {1, 15, 'c', "dlc_dungeonhalla", 9677, nullptr, ""},
    {1, 16, 'c', "dlc_dungeonhalla", 9717, nullptr, ""},
    {1, 17, 'p', "dlc_dungeonhalla", 0, "dlc_pillory", ""},
    {1, 18, 'c', "dlc_pillory", 9710, nullptr, ""},
    {1, 19, 'c', "dlc_pillory", 9707, nullptr, ""},
    {1, 20, 'c', "dlc_pillory", 9718, nullptr, ""},
    {1, 21, 't', "dlc_water_wheel", 9607, nullptr, "bats pass 2 (order unproven)"},
    {1, 22, 't', "dlc_pillory", 10665, nullptr, "birth visit 2 (order unproven)"},
    {1, 23, 't', "dlc_dungeon", 10014, nullptr, "dungeon second visit (order unproven)"},
    {1, 24, 't', "dlc_dungeonhallb", 10979, nullptr, "dungeon checkpoint again (order unproven)"},
    {1, 25, 'p', "dlc_dungeon", 0, "dlc_treasureroom", "after the four goo pit gates"},
    {1, 26, 't', "dlc_treasureroom", 10679, nullptr, "end scene 9459, credits"},
    {2, 1, 'c', "dlc_level2_start", 9400, nullptr, "start"},
    {2, 2, 't', "dlc_level2_start", 10046, nullptr, "counter 2"},
    {2, 3, 'c', "dlc_level2_start", 11277, nullptr, ""},
    {2, 4, 'c', "dlc_level2_start", 9733, nullptr, ""},
    {2, 5, 'c', "dlc_level2_start", 11278, nullptr, ""},
    {2, 6, 'p', "dlc_level2_start", 0, "dlc_yggdrasil_hall01", ""},
    {2, 7, 'c', "dlc_yggdrasil_hall01", 10626, nullptr, ""},
    {2, 8, 'p', "dlc_yggdrasil_hall01", 0, "dlc_yggdrasil_hall02", ""},
    {2, 9, 'c', "dlc_yggdrasil_hall02", 11258, nullptr, ""},
    {2, 10, 't', "dlc_yggdrasil_hall02", 10428, nullptr, "counter 3"},
    {2, 11, 'c', "dlc_yggdrasil_hall02", 10644, nullptr, ""},
    {2, 12, 'c', "dlc_yggdrasil_hall02", 11259, nullptr, ""},
    {2, 13, 'p', "dlc_yggdrasil_hall02", 0, "dlc_yggdrasil_end", ""},
    {2, 14, 'c', "dlc_yggdrasil_end", 10036, nullptr, ""},
    {2, 15, 't', "dlc_yggdrasil_end", 10039, nullptr, "counter 4 (data)"},
    {2, 16, 'c', "dlc_yggdrasil_end", 9953, nullptr, ""},
    {2, 17, 'c', "dlc_yggdrasil_end", 9970, nullptr, ""},
    {2, 18, 'c', "dlc_yggdrasil_end", 9608, nullptr, ""},
    {2, 19, 't', "dlc_yggdrasil_end", 10026, nullptr, "scene 9611 -> ceremony room"},   // 0.23.44: was 11448
    {2, 20, 'c', "dlc2_ceremony_room", 11845, nullptr, "030_pod, counter 5"},
    {2, 21, 'c', "dlc2_ceremony_room", 11847, nullptr, ""},
    {2, 22, 'c', "dlc2_ceremony_room", 11851, nullptr, ""},
    {2, 23, 'c', "dlc2_ceremony_room", 11848, nullptr, ""},
    {2, 24, 'p', "dlc2_ceremony_room", 0, "dlc2_hall_ceremony_goo", "ring round 1"},
    {2, 25, 'c', "dlc2_hall_ceremony_goo", 11316, nullptr, ""},
    {2, 26, 'c', "dlc2_hall_ceremony_goo", 11317, nullptr, ""},
    {2, 27, 'c', "dlc2_hall_ceremony_goo", 11318, nullptr, ""},
    {2, 28, 'c', "dlc2_hall_ceremony_goo", 11319, nullptr, ""},
    {2, 29, 'c', "dlc2_hall_ceremony_goo", 11320, nullptr, "before counter 6"},
    {2, 30, 't', "dlc2_hall_ceremony_goo", 10516, nullptr, "counter 6 (first entry, before the machine ran)"},   // 0.23.44
    {2, 31, 'p', "dlc2_hall_ceremony_goo", 0, "dlc2_goo_room", ""},
    {2, 32, 'c', "dlc2_goo_room", 11457, nullptr, ""},
    {2, 33, 'c', "dlc2_goo_room", 11433, nullptr, ""},
    {2, 34, 'p', "dlc2_goo_room", 0, "dlc2_hall_goo_machine", ""},
    {2, 35, 'p', "dlc2_hall_goo_machine", 0, "dlc2_machine_room", ""},
    {2, 36, 'p', "dlc2_machine_room", 0, "dlc2_hall_machine_ceremony", ""},
    {2, 37, 'p', "dlc2_hall_machine_ceremony", 0, "dlc2_ceremony_room", "ceremony visit 2 (needs machine power on)"},
    {2, 38, 'c', "dlc2_ceremony_room", 11849, nullptr, "ceremony 2"},
    {2, 39, 'p', "dlc2_ceremony_room", 0, "dlc2_hall_ceremony_goo", "ring round 2"},
    {2, 40, 'p', "dlc2_hall_ceremony_goo", 0, "dlc2_goo_room", ""},
    {2, 41, 'p', "dlc2_goo_room", 0, "dlc2_hall_goo_machine", ""},
    {2, 42, 'p', "dlc2_hall_goo_machine", 0, "dlc2_machine_room", ""},
    {2, 43, 'c', "dlc2_machine_room", 11696, nullptr, "machine room 2"},
    {2, 44, 'c', "dlc2_machine_room", 11700, nullptr, ""},
    {2, 45, 'c', "dlc2_machine_room", 11675, nullptr, "punch 1"},
    {2, 46, 'c', "dlc2_machine_room", 11703, nullptr, ""},
    {2, 47, 'c', "dlc2_machine_room", 10222, nullptr, ""},
    {2, 48, 'c', "dlc2_machine_room", 11684, nullptr, "punch 2"},
    {2, 49, 'c', "dlc2_machine_room", 11697, nullptr, ""},
    {2, 50, 'c', "dlc2_machine_room", 11705, nullptr, "punch 3"},
    {2, 51, 'c', "dlc2_machine_room", 11669, nullptr, ""},
    {2, 52, 'p', "dlc2_machine_room", 0, "dlc2_hall_machine_ceremony", ""},
    {2, 53, 'p', "dlc2_hall_machine_ceremony", 0, "dlc2_ceremony_room", "ceremony 3"},
    {2, 54, 'c', "dlc2_ceremony_room", 11849, nullptr, ""},
    {2, 55, 'c', "dlc2_ceremony_room", 11853, nullptr, ""},
    {2, 56, 'c', "dlc2_ceremony_room", 11854, nullptr, ""},
    {2, 57, 't', "dlc2_ceremony_room", 10426, nullptr, "counter 31 (end chain unproven)"},
};
// 0.23.44 (TRV1d): [Story] Fast skips these ranges as a whole (owner 2026-12-10: "yggdrasil kann sofort zum ende. Einziges
// level mit nur einem besuch") - the next kept point is the CP before the scene trigger; unit.go loads its unit
struct StFastJump { int dlc, from, to; const char *why; };
const StFastJump kStFastJumps[] = {
    {2, 1, 17, "Yggdrasil straight to the end (one visit only)"},
};
const int kStPointN = static_cast<int>(_countof(kStPoints));
int StPointIndex(int dlc, int nr) {
    for (int i = 0; i < kStPointN; ++i)
        if (kStPoints[i].dlc == dlc && kStPoints[i].nr == nr) return i;
    return -1;
}
const char *StKindWord(char kind) { return kind == 'c' ? "CP" : kind == 't' ? "trigger" : "portal"; }
void StPointText(const StPoint &p, char *o, size_t n) {
    if (p.kind == 'p') Out(o, n, "D%d %d portal %s -> %s%s%s", p.dlc, p.nr, p.unit, p.to, p.note[0] ? " - " : "", p.note);
    else Out(o, n, "D%d %d %s %ld (%s)%s%s", p.dlc, p.nr, StKindWord(p.kind), p.id, p.unit, p.note[0] ? " - " : "", p.note);
}
int StLaraDlc() {
    char unit[48];
    TmLaraUnit(unit, sizeof(unit));
    const char *g = unit[0] ? UnitGroupOf(unit) : nullptr;
    if (!g) return 0;
    if (!strcmp(g, "DLC 1")) return 1;
    if (!strcmp(g, "DLC 2")) return 2;
    return 0;
}

// ---- 0.23.44 (TRV1d): [Story] Fast - the owner's rule (2026-12-10): "CP CP CP dann ladebereich oder trigger der am
// naechsten ist" and "solange kein bereichwechsel statt findet, kannst du zum jeweilig letzten im Bereich springen" ----
// does point idx run with [Story] Fast? why = the reason it is skipped
bool StKeepFast(int idx, const char **why) {
    *why = "";
    if (!g_stFast) return true;
    const StPoint &p = kStPoints[idx];
    for (const StFastJump &j : kStFastJumps) {
        if (p.dlc != j.dlc || p.nr < j.from || p.nr > j.to) continue;
        *why = j.why;
        return false;
    }
    if (p.kind != 'c' || idx + 1 >= kStPointN) return true;
    const StPoint &q = kStPoints[idx + 1];
    if (q.dlc != p.dlc || q.kind != 'c' || _stricmp(q.unit, p.unit)) return true;
    *why = "a later checkpoint of the same unit comes before the next trigger / portal";
    return false;
}
// the first point from idx on that runs (same DLC as idx; stop always runs; -1 = none left); one line per skipped point
int StFastFrom(int idx, int stop) {
    if (idx < 0 || idx >= kStPointN) return -1;
    const int dlc = kStPoints[idx].dlc;
    for (int i = idx; i < kStPointN && kStPoints[i].dlc == dlc; ++i) {
        const char *why = "";
        if (i == stop || StKeepFast(i, &why)) return i;
        char t[160];
        StPointText(kStPoints[i], t, sizeof(t));
        Log(1, "[Story] fast: skips %s (%s)", t, why);
    }
    return -1;
}

// 0.23.44 (TRV1d): wait only for loading - module Loading's load (core g_loadState) or a cinematic; without module
// Loading only the cinematic (the old frame waits stay)
bool StLoadBusy() {
    if (CinematicNow()) return true;
    if (!g_loadState) return false;
    LONG loads = 0;
    DWORD endAt = 0;
    return g_loadState(&loads, &endAt, nullptr, 0) != 0;
}
LONG StLoadNumber() {
    LONG loads = 0;
    DWORD endAt = 0;
    if (g_loadState) g_loadState(&loads, &endAt, nullptr, 0);
    return loads;
}

// the chain runner (game thread): one point at a time; story.next goes on until a trigger / portal point is done
struct StChain {
    bool active, untilEvent, unitTried;
    int idx, last, phase, lastDlc;
    LONG frames;
    DWORD start, phaseAt;
    char why[200];
    int target;                              // 0.23.44: story.to - on across triggers / portals up to this index (-1 none)
    LONG loadsAt;                            // 0.23.44: module Loading's load number when the point began
    DWORD runStart, busyAt;                  // 0.23.44: the run began; last frame a load / cinematic was seen (0 none)
};
StChain g_ch = {false, false, false, -1, -1, 0, 0, 0, 0, 0, "", -1, 0, 0, 0};

// 0.23.44: true = wait this frame (a load / cinematic, then [Story] SettleMs); the point's watchdog waits with it
bool StChainWaits(DWORD now) {
    if (StLoadBusy()) {
        g_ch.busyAt = now;
        g_ch.phaseAt = now;
        return true;
    }
    if (!g_ch.busyAt) return false;
    if (now - g_ch.busyAt < static_cast<DWORD>(g_stSettleMs)) return true;
    g_ch.busyAt = 0;
    return false;
}
// 0.23.44: module Loading saw a death reload since the point began (Lara died - the chain must not go on blind)
bool StDeathSince(char *o, size_t n) {
    if (!g_loadState) return false;
    LONG loads = 0;
    DWORD endAt = 0;
    char kind[40] = "";
    g_loadState(&loads, &endAt, kind, sizeof(kind));
    if (loads <= g_ch.loadsAt || strcmp(kind, "death reload")) return false;
    Out(o, n, "module Loading saw a death reload (load #%ld) during this point - Lara died?", loads);
    return true;
}
// 0.23.44 (TRV1d): the DLC 2 ring eats the game heap (workspace docs\Befund-MEM1b-1012.md: out of memory after about 15
// unit changes; 0.23.42 [Mem] BigOutside prevents it, live). The chain does not need it, but tells: with BigOutside off,
// one mem.heap before a portal point of a dlc2_ unit and a [Story] line; a WARNING below [Story] MemWarnMB. note = a short
// text for an answer ("" = nothing to say)
void StMemCheck(const StPoint &p, char *note, size_t nn) {
    if (note && nn) note[0] = 0;
    if (p.dlc != 2 || _strnicmp(p.unit, "dlc2_", 5)) return;
    char v[32] = "";
    if (ItemValueText("mem.bigoutside", v, sizeof(v)) && v[0] == '1') return;
    char o[600];
    if (!ItemRunNow("mem.heap", "", o, sizeof(o))) {
        Log(1, "[Story] memory: [Mem] BigOutside off, mem.heap not read (%.200s) - the DLC 2 ring can end in 'Out of "
            "memory'; menu mem.bigoutside 1 recommended", o);
        if (note && nn) Out(note, nn, " - NOTE: [Mem] BigOutside off, mem.bigoutside 1 recommended for the DLC 2 ring");
        return;
    }
    const char *lp = strstr(o, "largest possible block ");
    const double mb = lp ? atof(lp + 23) : -1.0;
    const bool low = mb >= 0.0 && mb < static_cast<double>(g_stMemWarnMb);
    Log(low ? 0 : 1, "[Story] %smemory before %s %s: largest possible heap block %.2f MB, [Mem] BigOutside off - the DLC 2 "
        "ring frees no heap (out of memory after about 15 unit changes, Befund-MEM1b); menu mem.bigoutside 1 recommended%s",
        low ? "WARNING: " : "", StKindWord(p.kind), p.kind == 'p' ? p.to : p.unit, mb,
        low ? " - below [Story] MemWarnMB, save and restart / level.load first" : "");
    if (note && nn)
        Out(note, nn, " - NOTE: [Mem] BigOutside off (largest heap block %.1f MB%s), mem.bigoutside 1 recommended", mb,
            low ? ", LOW" : "");
}

// ---- 0.23.45 (TRV1e, workspace docs\Befund-TRV1e-1012.md): story gates - the sticky values the scripts of a story point
// test, read only (the core's sticky.get path, no write). Read from the DRMs (tools/intro_script_read.py) and checked in
// the Autosave_DLC2 backups of 2026-12-06 .. 10 (tools/trusave_diff.py):
//   9611:5968   int  scene 9611 played - its PlayCinematic (class 3523 f0, vt 57) plays only while it is 0, else the
//                    line "Cine already played, but PlayCinematic function was called again" (live 2026-12-10 07:31:44)
//   10026:1724  bool trigger 10026 entered once (trigger base 3484 m0; 10026's script 21420 is OnIn: no gate itself)
//   10516:1724  bool trigger 10516 entered once - its script 26026 is OnFirstIn (vt 72): counter 6 only on the first entry,
//                    and only while 11425:18550 and 11425:19385 are both 0
//   11425:18550 bool machine power on - dispatcher 11425 (script 24811) f0 "Machine power turned on", called by the third
//                    weight switch 11687 (script 25416 f0, uber event; counter 13); f1 "turned off" (trigger 11695,
//                    counter 29) sets it 0 and 11425:19385 = 1
//   11913:19317 int  ceremony visits prepared - dispatcher 11913 (script 25757) state 0 on every load of the ceremony
//                    room: "prep visit 1" when power 0 and visits 0, "prep visit 2" when power 1 and visits 1, "prep visit 3"
//                    when power 0 and visits 2
//   10107:17520 int  the DLC objective count (10107 f8 with Symbol 17520, "Broadcasting new dlc obj count of N")
//   11868:5968  int  0.23.76 (BCS2a): scene 11868 played - the ceremony room's opening scene (030_pod); at 1 its script
//                    branches to WaitThenPlayOpeningCinematic, plays nothing and so never saves on checkpoint 11845 (live
//                    2026-12-11 22:16, workspace docs\Quick-Fix-Legende.md, local_results\natla_1112\q3_out.txt)
// Every row with key kStSceneKey is a scene: story.allow and the rows Story -> Gates come from these rows (no list).
struct StSticky { DWORD owner; WORD key; const char *name; };
const WORD kStSceneKey = 5968;               // the "cinematic played" Symbol of class 3523 (PlayCinematic f0)
const StSticky kStSticky[] = {
    {9611, 5968, "scene 9611 played"},
    {10026, 1724, "trigger 10026 entered"},
    {10516, 1724, "trigger 10516 entered"},
    {11425, 18550, "machine power on"},
    {11425, 19385, "machine power turned off"},
    {11913, 19317, "ceremony visits"},
    {10107, 17520, "objective count"},
    {11868, 5968, "scene 11868 played"},
};
enum { kSgScene, kSgTrig10026, kSgTrig10516, kSgPower, kSgPowerOff, kSgVisits, kSgCount, kSgScene11868, kSgN };
enum { kGateRun = 0, kGateDone = 1, kGateNoVisit = 2 };
// one sticky through the core's sticky.get ("sticky 0:9611 key 5968 = int 1 (index 26)"); false = no entry / no store
// (0.23.76: why = sticky.get's answer then, e.g. "... no entry ..." or "disabled: pre-check failed (...)")
bool StStickyRead(int which, LONG *v, char *why = nullptr, size_t wn = 0) {
    const StSticky &s = kStSticky[which];
    char arg[32], o[240];
    Out(arg, sizeof(arg), "%lu %u", s.owner, static_cast<unsigned>(s.key));
    if (!ItemRunNow("sticky.get", arg, o, sizeof(o))) {
        if (why && wn) Out(why, wn, "%s", o);
        return false;
    }
    const char *eq = strstr(o, " = ");
    const char *val = eq ? strchr(eq + 3, ' ') : nullptr;    // after the type word
    if (!val) return false;
    *v = atol(val + 1);
    return true;
}
// every gate sticky; have[k] false = not read (no entry yet: the script has not used it)
void StStickyAll(LONG *v, bool *have) {
    for (int k = 0; k < kSgN; ++k) {
        v[k] = 0;
        have[k] = StStickyRead(k, &v[k]);
    }
}
int StGateScene(const LONG *v, const bool *have, char *why, size_t wn) {
    if (!have[kSgScene] || !v[kSgScene]) return kGateRun;
    if (v[kSgScene] == 2) {                   // 0.23.69 (TMB2, BCS1b): class 3523 f0 sets 2 at the start, f10 Cine_End 1
        Out(why, wn, "scene 9611 is starting / playing now (sticky int 9611:5968 = 2: its PlayCinematic sets 2 when it starts "
            "the scene, its Cine_End event sets 1); a further PlayCinematic call refuses");
        return kGateDone;
    }
    Out(why, wn, "scene 9611 already played in this save (sticky int 9611:5968 = %ld) - its PlayCinematic refuses ('Cine "
        "already played'); the next point loads the ceremony room", v[kSgScene]);
    return kGateDone;
}
int StGateCounter6(const LONG *v, const bool *have, char *why, size_t wn) {
    if (have[kSgTrig10516] && v[kSgTrig10516]) {
        Out(why, wn, "trigger 10516 already entered in this save (bool 10516:1724 = 1; its script 26026 runs on the first "
            "entry only); objective count %ld", v[kSgCount]);
        return kGateDone;
    }
    if (!v[kSgPower] && !v[kSgPowerOff]) return kGateRun;
    Out(why, wn, "counter 6 is past: machine power %ld / turned off %ld (script 26026 broadcasts only before the machine ran); "
        "objective count %ld", v[kSgPower], v[kSgPowerOff], v[kSgCount]);
    return kGateDone;
}
// a portal into the ceremony room: does dispatcher 11913 prepare visit `visit` there?
int StGateVisit(int visit, const LONG *v, const bool *have, char *why, size_t wn) {
    const LONG wantPower = visit == 2 ? 1 : 0, wantVisits = visit - 1;
    if (!have[kSgVisits]) return kGateRun;   // not read: nothing to say (no power entry = 0, as the script reads it)
    if (v[kSgPower] == wantPower && v[kSgVisits] == wantVisits) return kGateRun;
    Out(why, wn, "'prep visit %d' cannot come: machine power %ld (needs %ld - %s), ceremony visits %ld (needs %ld) - "
        "dispatcher 11913 decides on the load of the ceremony room", visit, v[kSgPower], wantPower,
        wantPower ? "the third weight switch 11687 in dlc2_machine_room turns it on, counter 13" :
                    "trigger 11695 in dlc2_machine_room turns it off, counter 29", v[kSgVisits], wantVisits);
    return kGateNoVisit;
}
// the gate of one story point: kGateRun, kGateDone (its effect is already in this save) or kGateNoVisit
int StGateCheck(const StPoint &p, char *why, size_t wn) {
    why[0] = 0;
    if (p.dlc != 2) return kGateRun;
    const bool scene = p.kind == 't' && p.id == 10026, counter6 = p.kind == 't' && p.id == 10516;
    const bool visit2 = p.nr == 37, visit3 = p.nr == 53;
    if (!scene && !counter6 && !visit2 && !visit3) return kGateRun;
    LONG v[kSgN];
    bool have[kSgN];
    StStickyAll(v, have);
    if (scene) return StGateScene(v, have, why, wn);
    if (counter6) return StGateCounter6(v, have, why, wn);
    return StGateVisit(visit2 ? 2 : 3, v, have, why, wn);
}

void StChainStop(_Printf_format_string_ const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    _vsnprintf_s(g_ch.why, sizeof(g_ch.why), _TRUNCATE, fmt, a);
    va_end(a);
    g_ch.active = false;
    Log(1, "[Story] chain stopped: %s", g_ch.why);
}
bool StTriggerArm(long id, int copy, char *o, size_t n);
bool StPortalArm(const char *unit, char *o, size_t n);
void StChainBegin(int idx, bool untilEvent) {
    g_ch.active = true;
    g_ch.untilEvent = untilEvent;
    g_ch.idx = idx;
    g_ch.phase = 0;
    g_ch.unitTried = false;
    g_ch.start = g_ch.phaseAt = GetTickCount();
    g_ch.frames = 0;
    g_ch.why[0] = 0;
    g_ch.loadsAt = StLoadNumber();            // 0.23.44 (TRV1d): a load running now counts as one of this point
    if (g_ch.loadsAt > 0 && g_loadState && g_loadState(nullptr, nullptr, nullptr, 0)) --g_ch.loadsAt;
}
void StChainPointDone(const StPoint &p, const char *how) {
    char t[160];
    StPointText(p, t, sizeof(t));
    g_ch.last = g_ch.idx;
    g_ch.lastDlc = p.dlc;
    const DWORD now = GetTickCount();
    Log(1, "[Story] point done: %s - %s (%.1f s; run %.1f s)", t, how, (now - g_ch.start) / 1000.0,
        (now - g_ch.runStart) / 1000.0);
    const bool event = p.kind != 'c';
    if (g_ch.target >= 0 && g_ch.idx >= g_ch.target) {   // 0.23.44: story.to reached
        StChainStop("at %s - story.to reached (run %.1f s)", t, (now - g_ch.runStart) / 1000.0);
        return;
    }
    if (g_ch.target < 0 && (!g_ch.untilEvent || event)) {
        StChainStop("at %s", t);
        return;
    }
    const int next = StFastFrom(g_ch.idx + 1, g_ch.target);   // 0.23.44: [Story] Fast skips (else simply idx + 1)
    if (next < 0 || kStPoints[next].dlc != p.dlc) {
        StChainStop("at %s (no further point of DLC %d)", t, p.dlc);
        return;
    }
    StChainBegin(next, true);
}
// 0.23.45 (TRV1e): [Story] Gates before a trigger / portal point; true = handled (skipped or the chain stopped)
bool StGateApply(const StPoint &p, const char *t) {
    if (!g_stGates) return false;
    char why[400];
    const int gate = StGateCheck(p, why, sizeof(why));
    if (gate == kGateRun) return false;
    if (gate == kGateDone) {
        Log(1, "[Story] gate: %s - %s - skipped ([Story] Gates %ld)", t, why, static_cast<LONG>(g_stGates));
        StChainPointDone(p, "skipped: already done in this save ([Story] Gates)");
        return true;
    }
    Log(0, "[Story] gate WARNING: %s - %s", t, why);
    if (g_stGates < 2) return false;
    StChainStop("%s: [Story] Gates 2 - %.200s", t, why);
    return true;
}
// 0.23.45 (TRV1e): " - NOTE: ..." for an answer when the point's gate says skip / no visit ("" = nothing to say)
void StGateNote(const StPoint &p, char *note, size_t nn) {
    note[0] = 0;
    if (!g_stGates) return;
    char why[400];
    const int gate = StGateCheck(p, why, sizeof(why));
    if (gate == kGateRun) return;
    Out(note, nn, " - NOTE: D%d %d %s: %.180s", p.dlc, p.nr, gate == kGateDone ? "already done" : "gate", why);
}
// 0.23.45 (TRV1e): the gate note of the story point that owns trigger id (trigger.go <id> by hand)
void StGateTrigNote(long id, char *note, size_t nn) {
    note[0] = 0;
    for (int i = 0; i < kStPointN; ++i) {
        if (kStPoints[i].kind != 't' || kStPoints[i].id != id) continue;
        StGateNote(kStPoints[i], note, nn);
        return;
    }
}

// ---- 0.23.76 (BCS2a): story.allow - a played DLC 2 scene allowed again, the bar rows Story -> Gates ----
// Owner 2026-12-11 ~22:05: the quick fixes of the live page's Broadcast tab (workspace scripts\LivePage\quickfix.json,
// docs\Quick-Fix-Legende.md) also as TruMenu rows, so they work in the game without the live page. Fix scene-allow =
// sticky.set int <scene> 5968 0: the scene's PlayCinematic plays again only while its sticky is 0. story.allow writes
// exactly that through the core's sticky.set (the game's set + change notification), refuses while a scene plays and
// logs one [Story] line. Memory only: the next save keeps it, a death reload copies the saved value back.
// The rows' text and grey reason come from g_stAllow, kept on the game thread every 500 ms while the bar / menu / ring
// is open (gameTick and pollTick: the menu may pause the world); the render thread only reads those numbers.
static_assert(kSgN == static_cast<int>(sizeof(kStSticky) / sizeof(kStSticky[0])), "kStSticky and the kSg enum differ");
const DWORD kStAllowMs = 500;
// read 0 = not read yet; have 1 = read, 0 = no sticky entry, -1 = sticky.get refused (its byte checks failed)
struct StAllow { volatile LONG read, have, value; };
StAllow g_stAllow[kSgN];
volatile LONG g_stAllowLevel = 0, g_stAllowPart = 0, g_stAllowCine = 0;   // in a level, Lara in DLC 2, a scene plays
DWORD g_stAllowAt = 0;                       // game thread only
// the kStSticky row of scene `id` (key kStSceneKey), -1 = not a scene of the story gates
int StSceneIndex(long id) {
    for (int k = 0; k < kSgN; ++k)
        if (kStSticky[k].key == kStSceneKey && static_cast<long>(kStSticky[k].owner) == id) return k;
    return -1;
}
void StSceneList(char *o, size_t n) {
    size_t used = 0;
    o[0] = 0;
    for (int k = 0; k < kSgN; ++k) {
        if (kStSticky[k].key != kStSceneKey) continue;
        StAppend(o, n, &used, "%s%lu", used ? " " : "", kStSticky[k].owner);
    }
}
bool StLaraInDlc2() {
    char unit[48];
    CurrentUnit(unit, sizeof(unit));
    return unit[0] && AsPartOf(unit) == 2;
}
// game thread: the scene stickies now (force = at once, else every kStAllowMs while a bar / menu / ring is open)
void StAllowRefresh(DWORD now, bool force) {
    if (!force && !g_qbOpen && !g_menuOpen && !g_radOpen) return;
    if (!force && g_stAllowAt && now - g_stAllowAt < kStAllowMs) return;
    g_stAllowAt = now ? now : 1;
    const bool level = InLevel();
    InterlockedExchange(&g_stAllowLevel, level ? 1 : 0);
    InterlockedExchange(&g_stAllowPart, level && StLaraInDlc2() ? 1 : 0);
    InterlockedExchange(&g_stAllowCine, level && CinematicNow() ? 1 : 0);
    for (int k = 0; k < kSgN; ++k) {
        if (kStSticky[k].key != kStSceneKey) continue;
        LONG v = 0;
        char w[240] = "";
        const bool have = level && StStickyRead(k, &v, w, sizeof(w));
        InterlockedExchange(&g_stAllow[k].value, have ? v : 0);
        InterlockedExchange(&g_stAllow[k].have, have ? 1 : !level || strstr(w, "no entry") ? 0 : -1);
        InterlockedExchange(&g_stAllow[k].read, 1);
    }
}
// the reason a scene cannot be allowed now ("" = it can); from the kept numbers (any thread)
void StAllowWhy(int k, char *why, size_t wn) {
    const StAllow &a = g_stAllow[k];
    const unsigned long id = kStSticky[k].owner;
    why[0] = 0;
    if (!a.read) return;                     // not read yet: the runner decides
    if (!g_stAllowLevel) { Out(why, wn, "needs a level"); return; }
    if (!g_stAllowPart) { Out(why, wn, "scene %lu is DLC 2 - Lara is not in DLC 2 (not in the loaded part)", id); return; }
    if (a.have < 0) { Out(why, wn, "sticky.get refused (its byte checks failed - menu get sticky.get)"); return; }
    if (!a.have) {
        Out(why, wn, "sticky %lu:%u has no entry in this save (the scene's script has not used it yet)", id,
            static_cast<unsigned>(kStSceneKey));
        return;
    }
    if (g_stAllowCine) { Out(why, wn, "a scene plays now - after it"); return; }
    if (a.value == 2) { Out(why, wn, "scene %lu is starting / playing (sticky %lu:%u = 2)", id, id, static_cast<unsigned>(kStSceneKey)); return; }
    if (!a.value) Out(why, wn, "scene %lu is allowed already (sticky %lu:%u = 0)", id, id, static_cast<unsigned>(kStSceneKey));
}
// TmModule::rowView: "Allow scene <id> again (played <v>)" and the grey reason (render thread: kept numbers only)
bool StRowView(const char *id, const char *arg, bool de, char *label, size_t ln, char *why, size_t wn) {
    if (_stricmp(id, "story.allow")) return false;
    const int k = StSceneIndex(strtol(arg, nullptr, 10));
    if (k < 0) {
        Out(why, wn, "story.allow %s: not a scene of story.gates", arg);
        return true;
    }
    StAllowWhy(k, why, wn);
    const StAllow &a = g_stAllow[k];
    const unsigned long sid = kStSticky[k].owner;
    char v[40];
    if (!a.read || !g_stAllowLevel) Out(v, sizeof(v), "%s", de ? "nicht gelesen" : "not read");
    else if (!g_stAllowPart) Out(v, sizeof(v), "%s", de ? "nicht in DLC 2" : "not in DLC 2");
    else if (a.have < 0) Out(v, sizeof(v), "%s", de ? "sticky.get gesperrt" : "sticky.get off");
    else if (!a.have) Out(v, sizeof(v), "%s", de ? "kein Eintrag" : "no entry");
    else Out(v, sizeof(v), "%s %ld", de ? "gespielt" : "played", static_cast<LONG>(a.value));
    Out(label, ln, de ? "Szene %lu wieder erlauben (%s)" : "Allow scene %lu again (%s)", sid, v);
    return true;
}
void ValStAllow(char *o, size_t n) {
    char list[80];
    StSceneList(list, sizeof(list));
    Out(o, n, "story.allow <scene>: scenes of story.gates %s", list);
}
// story.allow <scene>: sticky.set int <scene> 5968 0 (game thread)
bool RunStAllow(const char *arg, char *o, size_t n) {
    char list[80];
    StSceneList(list, sizeof(list));
    const long id = arg && arg[0] ? strtol(arg, nullptr, 10) : 0;
    const int k = StSceneIndex(id);
    if (k < 0) { Out(o, n, "usage: story.allow <scene> - the scenes of story.gates: %s", list); return false; }
    if (!InLevel()) { Out(o, n, "needs a level"); return false; }
    if (!StLaraInDlc2()) { Out(o, n, "refused: scene %ld is DLC 2 - Lara is not in DLC 2 (not in the loaded part)", id); return false; }
    if (CinematicNow()) { Out(o, n, "refused: a scene plays now - story.allow %ld after it", id); return false; }
    LONG was = 0;
    char w[240] = "";
    if (!StStickyRead(k, &was, w, sizeof(w))) {
        if (!strstr(w, "no entry")) {
            Out(o, n, "refused: sticky.get %ld %u: %.180s", id, static_cast<unsigned>(kStSceneKey),
                w[0] ? w : "answer not readable");
            return false;
        }
        Out(o, n, "refused: sticky %ld:%u has no entry in this save (the scene's script has not used it yet)", id,
            static_cast<unsigned>(kStSceneKey));
        return false;
    }
    if (was == 2) { Out(o, n, "refused: scene %ld is starting / playing (sticky %ld:%u = 2)", id, id, static_cast<unsigned>(kStSceneKey)); return false; }
    StAllowRefresh(GetTickCount(), true);
    if (!was) { Out(o, n, "scene %ld is allowed already (sticky %ld:%u = 0) - nothing written", id, id, static_cast<unsigned>(kStSceneKey)); return true; }
    char set[48], so[240];
    Out(set, sizeof(set), "int %ld %u 0", id, static_cast<unsigned>(kStSceneKey));
    if (!ItemRunNow("sticky.set", set, so, sizeof(so))) { Out(o, n, "sticky.set %s refused: %.180s", set, so); return false; }
    Log(1, "[Story] scene %ld allowed again (was %ld) - memory only, a death reload brings the saved value back", id,
        static_cast<LONG>(was));
    StAllowRefresh(GetTickCount(), true);
    Out(o, n, "scene %ld allowed again (was %ld; %.120s) - memory only, a death reload brings the saved value back; walk "
        "into its trigger from outside", id, static_cast<LONG>(was), so);
    return true;
}

// ---- 0.23.67 (BCS1): a [Story] line when Lara enters a story trigger ----
// Owner 2026-12-11 ~22:00 after 21:52:58 (the Natla scene did not play; the game's log said only "Cine already played",
// without trigger or scene): when Lara's trigger test point (player +0x20 + 200 z, the engine's point) goes from outside
// to inside a trigger with a story role (kStRoles) or a story point (kStPoints 't'), one line with the trigger id, the
// story point, the role, the unit and the gate state (StGateCheck: the sticky values the scripts test, read only). The
// trigger list is read once a second (TmTriggers = the debug view's reader); the inside test runs every 100 ms on the
// copied geometry, no game read per test. A trigger that appears while Lara is already inside gives no line (no edge
// seen); a pass through a volume between two tests (< 100 ms) is not seen. [Story] EnterLog 0 = off.
// 0.23.69 (TMB2, BCS1b; LBC1 T5 2026-12-12 01:17:24.849): the line came 44 ms after StartCinematic and read 9611:5968 =
// 2 - the scene's PlayCinematic had already run in that frame (the engine tests the same point), so "already played"
// was wrong. Now the gate is read on every 100 ms test while Lara is outside (cached per watched trigger, cheap: only
// the gated story points read stickies) and the line reports that value from before the entry, plus the value now
// when it differs. Sticky 9611:5968 = 2 means "PlayCinematic started the scene" (class 3523 f0 sets 2, f10 Cine_End
// sets 1; workspace local_results\trv1e_1012\dis\dlc_yggdrasil_end_9611.txt 0x0294 / 0x0928).
const int kStWatchMax = 32, kStEnterMax = 200;
const DWORD kStWatchListMs = 1000, kStWatchTestMs = 100;
struct StWatch { TmTrig t; bool in, gateHave; DWORD gateAt; char gate[400]; };
StWatch g_stWatch[kStWatchMax];              // game thread only
int g_stWatchN = 0;
DWORD g_stWatchListAt = 0, g_stWatchTestAt = 0;
volatile LONG g_stEnterLog = 1;              // [Story] EnterLog
LONG g_stEnterLines = 0;
const StPoint *StTrigPoint(LONG intro) {
    for (int i = 0; i < kStPointN; ++i)
        if (kStPoints[i].kind == 't' && kStPoints[i].id == intro) return &kStPoints[i];
    return nullptr;
}
bool StWatched(LONG intro) { return StRoleOf(intro) || StTrigPoint(intro); }
void StWatchList(const float *tp) {
    char why[160];
    const int k = TmTriggers(g_stTrig, kStTrigMax, why, sizeof(why));
    static StWatch next[kStWatchMax];
    int nn = 0;
    for (int i = 0; i < k && nn < kStWatchMax; ++i) {
        const TmTrig &t = g_stTrig[i];
        if (!t.known || !StWatched(t.intro)) continue;
        StWatch &w = next[nn++];
        w.in = StInside(t, tp) != 0;          // new in the list with Lara inside: no edge seen, no line
        w.gateHave = false;
        for (int j = 0; j < g_stWatchN; ++j)
            if (g_stWatch[j].t.inst == t.inst && g_stWatch[j].t.intro == t.intro) w = g_stWatch[j];   // in + the gate cache
        w.t = t;
    }
    memcpy(g_stWatch, next, sizeof(StWatch) * static_cast<size_t>(nn));
    g_stWatchN = nn;
}
// the gate of a story point as text ("" = the point has no gate): "gate open (...)", "gate closed: <why>", "gate: <why>"
void StEnterGate(const StPoint *p, char *o, size_t n) {
    o[0] = 0;
    if (!p) return;
    char why[400];
    const int gate = StGateCheck(*p, why, sizeof(why));
    if (gate == kGateDone) Out(o, n, "gate closed: %.300s", why);
    else if (gate == kGateNoVisit) Out(o, n, "gate: %.300s", why);
    else if (p->dlc == 2 && (p->id == 10026 || p->id == 10516))
        Out(o, n, "gate open (the sticky values allow its script)");
}
// 0.23.69 (TMB2, BCS1b): every test while Lara is outside - the gate as it is before an entry
void StGateKeep(StWatch &w, DWORD now) {
    const StPoint *p = StTrigPoint(w.t.intro);
    if (!p) return;
    StEnterGate(p, w.gate, sizeof(w.gate));
    w.gateHave = true;
    w.gateAt = now;
}
// " - <gate before the entry> (n ms before); now: <gate now>" ("" = no gate)
void StEnterGateText(const StWatch &w, const StPoint *p, DWORD now, char *o, size_t n) {
    o[0] = 0;
    char live[400];
    StEnterGate(p, live, sizeof(live));
    if (!w.gateHave) {
        if (live[0]) Out(o, n, " - %s (read after the entry: no reading from before)", live);
        return;
    }
    if (!w.gate[0] && !live[0]) return;
    if (!strcmp(w.gate, live)) {
        Out(o, n, " - %s (before the entry, %lu ms earlier; the same now)", w.gate, now - w.gateAt);
        return;
    }
    Out(o, n, " - before the entry (%lu ms earlier): %.300s; now: %.300s", now - w.gateAt, w.gate[0] ? w.gate : "no gate",
        live[0] ? live : "no gate");
}
void StEnterLine(const StWatch &w, DWORD now) {
    if (++g_stEnterLines > kStEnterMax) {
        if (g_stEnterLines == kStEnterMax + 1) Log(1, "[Story] more trigger entries not logged (%d)", kStEnterMax);
        return;
    }
    const TmTrig &t = w.t;
    const StPoint *p = StTrigPoint(t.intro);
    char point[24] = "", unit[48] = "", gate[900];
    if (p) Out(point, sizeof(point), "D%d %d, ", p->dlc, p->nr);
    TmInstUnit(t.inst, unit, sizeof(unit));
    StEnterGateText(w, p, now, gate, sizeof(gate));
    const char *role = StRoleOf(t.intro);
    Log(1, "[Story] Lara %s trigger %ld (%s%s) in %s%s%s%s", t.plane ? "reached the plane of" : "entered", t.intro, point,
        role ? role : p ? p->note : "story trigger", unit[0] ? unit : "?",
        t.enabled ? "" : " - NOTE: the trigger is disabled (+0x24 bit 31)",
        t.player ? "" : " - NOTE: not tested against the player (+0x24 bit 30)", gate);
}
void StWatchTick(const DWORD now) {
    if (!g_stEnterLog || !InLevel()) { g_stWatchN = 0; return; }
    if (now - g_stWatchTestAt < kStWatchTestMs) return;
    g_stWatchTestAt = now;
    float lara[3];
    if (!TmLaraPos(lara)) return;
    const float tp[3] = {lara[0], lara[1], lara[2] + kStLift};
    if (!g_stWatchListAt || now - g_stWatchListAt >= kStWatchListMs) {
        g_stWatchListAt = now | 1;
        StWatchList(tp);
    }
    for (int i = 0; i < g_stWatchN; ++i) {
        StWatch &w = g_stWatch[i];
        const bool in = StInside(w.t, tp) != 0;
        if (in && !w.in) StEnterLine(w, now);   // the gate cached by the test before (Lara still outside)
        if (!in) StGateKeep(w, now);         // 0.23.69 (TMB2, BCS1b)
        w.in = in;
    }
}
void ValStEnterLog(char *o, size_t n) {
    Out(o, n, "%ld (%d story trigger(s) watched, %ld line(s))", static_cast<LONG>(g_stEnterLog), g_stWatchN, g_stEnterLines);
}
bool RunStEnterLog(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_stEnterLog != 0);
    InterlockedExchange(&g_stEnterLog, on ? 1 : 0);
    IniKeepInt("Story", "EnterLog", on ? 1 : 0);
    Log(1, "story.enterlog %d: [Story] EnterLog written", on ? 1 : 0);
    Out(o, n, "story.enterlog %d", on ? 1 : 0);
    return true;
}

void StChainTick(const DWORD now) {
    if (!g_ch.active) return;
    const StPoint &p = kStPoints[g_ch.idx];
    char t[160], o[240];
    StPointText(p, t, sizeof(t));
    ++g_ch.frames;
    if (now - g_ch.phaseAt > 60000) { StChainStop("watchdog 60 s at %s (phase %d)", t, g_ch.phase); return; }
    // 0.23.44 (TRV1d): only loading / a cinematic is waited for (a running job ticks on by itself); a death reload since
    // the point began stops the chain
    if (StChainWaits(now)) return;
    if (StDeathSince(o, sizeof(o))) { StChainStop("%s: %.200s", t, o); return; }
    if (g_ch.phase == 0) {                   // backup
        if (g_stBackup) {
            char label[32];
            Out(label, sizeof(label), "story_d%d_%d", p.dlc, p.nr);
            const bool ok = ItemRunNow("save.backup", label, o, sizeof(o));
            Log(1, "[Story] %s: save.backup %s -> %s%.160s", t, label, ok ? "" : "FAILED: ", o);
        }
        g_ch.phase = 1;
        g_ch.phaseAt = now;
        return;
    }
    if (g_ch.phase == 1) {                   // Lara's unit = the point's unit (wait for loading; unit.go once)
        char unit[48];
        TmLaraUnit(unit, sizeof(unit));
        if (unit[0] && !_stricmp(unit, p.unit)) {
            g_ch.phase = 2;
            g_ch.phaseAt = now;
            g_ch.frames = 0;
            return;
        }
        if (StJobBusy()) return;
        if (g_ch.unitTried && g_run.done && !g_run.ok) {
            StChainStop("%s: Lara in %s, not %s - %.150s", t, unit[0] ? unit : "-", p.unit, g_run.result);
            return;
        }
        // 0.23.44: with module Loading 1 s after the last load / cinematic (its own unit change would have come)
        const DWORD ownMs = g_loadState ? 1000 : 2500;
        if (!InLevel() || CinematicNow() || now - g_ch.phaseAt < ownMs || g_ch.unitTried) return;
        g_ch.unitTried = true;
        g_run.done = false;
        TmPortal portal;
        char why[160];
        if (StPortalFind(p.unit, &portal, why, sizeof(why)) && !_stricmp(portal.owner, unit)) {
            const bool armed = StPortalArm(p.unit, o, sizeof(o));   // through her own unit's portal (unit.go stops in it)
            Log(1, "[Story] %s: Lara in %s, not %s - portal.go %s -> %s%.160s", t, unit[0] ? unit : "-", p.unit, p.unit,
                armed ? "" : "FAILED: ", o);
            if (!armed) StChainStop("%s: portal.go %s failed: %.120s", t, p.unit, o);
            return;
        }
        const bool ok = ItemRunNow("unit.go", p.unit, o, sizeof(o));
        Log(1, "[Story] %s: Lara in %s, not %s - unit.go %s -> %s%.160s", t, unit[0] ? unit : "-", p.unit, p.unit,
            ok ? "" : "FAILED: ", o);
        if (!ok) StChainStop("%s: unit.go %s refused: %.120s", t, p.unit, o);
        return;
    }
    if (g_ch.phase == 2) {                   // the point itself
        if (g_ch.frames < 3) return;          // a few frames after the unit is there
        if (StJobBusy()) return;
        bool ok = false;
        if (p.kind == 'c') {
            char id[24];
            Out(id, sizeof(id), "%ld", p.id);
            ok = ItemRunNow("player.goto", id, o, sizeof(o));
            if (!ok && strstr(o, "refused")) {
                Log(1, "[Story] %s: player.goto %s refused (%.120s) - force", t, id, o);
                Out(id, sizeof(id), "%ld force", p.id);
                ok = ItemRunNow("player.goto", id, o, sizeof(o));
            }
            Log(1, "[Story] %s: player.goto -> %s%.160s", t, ok ? "" : "FAILED: ", o);
            if (!ok) { StChainStop("%s: player.goto failed: %.120s", t, o); return; }
            g_ch.phase = 3;
            g_ch.phaseAt = now;
            g_ch.frames = 0;
            return;
        }
        if (StGateApply(p, t)) return;            // 0.23.45 (TRV1e): skipped / stopped by a story gate
        if (p.kind == 'p') StMemCheck(p, nullptr, 0);   // 0.23.44 (TRV1d): DLC 2 ring without [Mem] BigOutside
        ok =p.kind == 't' ? StTriggerArm(p.id, 0, o, sizeof(o)) : StPortalArm(p.to, o, sizeof(o));
        Log(1, "[Story] %s: %s -> %s%.160s", t, p.kind == 't' ? "trigger.go" : "portal.go", ok ? "" : "FAILED: ", o);
        if (!ok) { StChainStop("%s: %.150s", t, o); return; }
        g_ch.phase = 4;
        g_ch.phaseAt = now;
        return;
    }
    if (g_ch.phase == 3) {                   // after a checkpoint: only until the unit streams (no fixed pause)
        if (g_ch.frames < (g_loadState ? 2 : 10) || !TmUnitLoaded(p.unit)) return;   // 0.23.44: 2 frames with Loading
        StChainPointDone(p, "player.goto");
        return;
    }
    // phase 4: the job runs (0.23.44: the point is done after the job and after the load / cinematic it caused)
    if (StJobBusy()) return;
    if (!g_run.ok) { StChainStop("%s: %.150s", t, g_run.result); return; }
    StChainPointDone(p, g_run.result);
}

// ---- 0.23.36 (TRV1b): the copies of one trigger id ----
// Several volumes can carry the same intro id (live 2026-12-10 01:53: trigger.go 11448 took the nearest copy, stepped in
// "Lara in: yes", no cinematic; 0.23.44 TRV1d: 11448's script is empty, the scene trigger is 10026). The
// story point's copy: only copies in the story point's unit (when any is there), of those the nearest to the checkpoint
// before the point in kStPoints (where the owner came from), else the nearest to Lara. trigger.go <id> <k> takes copy k.
const int kStCopyMax = 16;
struct StCopy { int idx; float dLara, dCp; bool sameUnit; char unit[48]; };
struct StCopySet {
    int n, pick;
    long cp;                                 // the story checkpoint before the point (0 = none)
    bool haveCp, anySame;
    float cpPos[3];
    const char *storyUnit;                   // the story point's unit (nullptr = the id is no story point)
    char cpUnit[48], how[120];
    StCopy c[kStCopyMax];
};
StCopySet g_stCopies;                        // game thread only
void StStoryCtx(long id, StCopySet *s) {
    s->storyUnit = nullptr;
    s->cp = 0;
    for (int i = 0; i < kStPointN; ++i) {
        if (kStPoints[i].kind != 't' || kStPoints[i].id != id) continue;
        s->storyUnit = kStPoints[i].unit;
        for (int j = i - 1; j >= 0 && kStPoints[j].dlc == kStPoints[i].dlc; --j) {
            if (kStPoints[j].kind != 'c') continue;
            s->cp = kStPoints[j].id;
            return;
        }
        return;
    }
}
int StCopyDistPick(const StCopySet &s) {
    int best = -1;
    for (int i = 0; i < s.n; ++i) {
        if (s.anySame && !s.c[i].sameUnit) continue;
        const float d = s.haveCp ? s.c[i].dCp : s.c[i].dLara, bd = best < 0 ? 0.0f : s.haveCp ? s.c[best].dCp : s.c[best].dLara;
        if (best < 0 || d < bd) best = i;
    }
    return best;
}
// k = the entries of g_stTrig; copy 1 .. n = that copy, 0 = the story point's copy
bool StCopiesFind(long id, int k, const float *tp, int copy, StCopySet *s) {
    memset(s, 0, sizeof(*s));
    s->pick = -1;
    StStoryCtx(id, s);
    s->haveCp = s->cp && TmIntroPos(s->cp, s->cpPos, s->cpUnit, sizeof(s->cpUnit));
    for (int i = 0; i < k && s->n < kStCopyMax; ++i) {
        if (g_stTrig[i].intro != id || !g_stTrig[i].known) continue;
        StCopy &c = s->c[s->n++];
        c.idx = i;
        c.dLara = StDist(tp, g_stTrig[i].pos);
        c.dCp = s->haveCp ? StDist(s->cpPos, g_stTrig[i].pos) : -1.0f;
        TmInstUnit(g_stTrig[i].inst, c.unit, sizeof(c.unit));
        c.sameUnit = s->storyUnit && c.unit[0] && !_stricmp(c.unit, s->storyUnit);
        if (c.sameUnit) s->anySame = true;
    }
    if (!s->n) return false;
    if (copy > 0) {
        s->pick = copy <= s->n ? copy - 1 : -1;
        Out(s->how, sizeof(s->how), "copy %d of %d asked", copy, s->n);
        return s->pick >= 0;
    }
    s->pick = StCopyDistPick(*s);
    Out(s->how, sizeof(s->how), "%s%s", s->anySame ? "in the story point's unit, " : "",
        s->haveCp ? "nearest to the story checkpoint" : s->cp ? "nearest to Lara (story checkpoint not loaded)" : "nearest to Lara");
    return s->pick >= 0;
}
void StCopyLog(long id, const StCopySet &s) {
    for (int i = 0; i < s.n; ++i) {
        const TmTrig &t = g_stTrig[s.c[i].idx];
        Log(1, "[Story]   %ld copy %d/%d in %s: %s %s en %d pl %d centre %.0f %.0f %.0f, %.0f u from Lara, %s %.0f u%s", id, i + 1,
            s.n, s.c[i].unit[0] ? s.c[i].unit : "?", t.name, t.plane ? "plane" : t.shape == 2 ? "sphere" : "box",
            t.enabled ? 1 : 0, t.player ? 1 : 0, t.pos[0], t.pos[1], t.pos[2], s.c[i].dLara,
            s.haveCp ? "from story CP" : "story CP", s.haveCp ? s.c[i].dCp : 0.0f, i == s.pick ? " <- trigger.go" : "");
    }
}

// ---- items ----
bool StTriggerArm(long id, int copy, char *o, size_t n) {
    char why[160];
    const int k = TmTriggers(g_stTrig, kStTrigMax, why, sizeof(why));
    if (k < 0) { Out(o, n, "%s", why); return false; }
    float lara[3], tp[3];
    if (!TmLaraPos(lara)) { Out(o, n, "no Lara position"); return false; }
    memcpy(tp, lara, sizeof(tp));
    tp[2] += kStLift;
    StCopySet &cs = g_stCopies;
    if (!StCopiesFind(id, k, tp, copy, &cs)) {
        if (!cs.n) Out(o, n, "trigger %ld is not in the trigger lists of the loaded units (%d listed)", id, k);
        else Out(o, n, "trigger %ld has %d cop%s (trigger.list id %ld), no copy %d", id, cs.n, cs.n == 1 ? "y" : "ies", id, copy);
        return false;
    }
    const int best = cs.c[cs.pick].idx;
    const float bestD = cs.c[cs.pick].dLara;
    char cpText[96] = "";
    if (cs.cp) Out(cpText, sizeof(cpText), "; story checkpoint %ld %s%s", cs.cp, cs.haveCp ? "in " : "not loaded",
                   cs.haveCp ? (cs.cpUnit[0] ? cs.cpUnit : "?") : "");
    Log(1, "[Story] trigger.go %ld: %d cop%s, takes copy %d in %s (%s)%s", id, cs.n, cs.n == 1 ? "y" : "ies", cs.pick + 1,
        cs.c[cs.pick].unit[0] ? cs.c[cs.pick].unit : "?", cs.how, cpText);
    if (cs.n > 1) StCopyLog(id, cs);
    char target[48];
    Out(target, sizeof(target), "trigger.go %ld", id);
    if (!StJobStart(kStTrigger, target, o, n)) return false;
    g_run.trig = g_stTrig[best];
    float tpIn[3], tpOut[3];
    StTrigPoints(g_run.trig, tp, tpIn, tpOut);
    for (int c = 0; c < 3; ++c) { g_run.from[c] = tpOut[c]; g_run.to[c] = tpIn[c]; }
    g_run.from[2] -= kStLift;
    g_run.to[2] -= kStLift;
    const char *noWalk = StWalkArm(g_run.from, g_run.to);   // 0.23.37 (TRV1c): from outside in with the stick
    Log(1, "[Story] trigger.go %ld: %s%s", id, noWalk ? "no stick walk: " : "stick walk (0.23.37) from the outside point",
        noWalk ? noWalk : "");
    const TmTrig &t = g_run.trig;
    const char *role = StRoleOf(id);
    Log(1, "[Story] trigger.go %ld: %s %s, %s, enabled %d, player %d, centre %.0f %.0f %.0f, %s %.0f %.0f %.0f; Lara %.0f "
        "%.0f %.0f (%.0fu); outside %.0f %.0f %.0f -> in %.0f %.0f %.0f (test point = Lara + 200 z)%s%s", id,
        TmTrigKindName(t.kind), t.name, t.plane ? "plane" : t.shape == 2 ? "sphere" : "box", t.enabled ? 1 : 0,
        t.player ? 1 : 0, t.pos[0], t.pos[1], t.pos[2], t.shape == 2 ? "radius" : "half", t.shape == 2 ? t.radius : t.ext[0],
        t.ext[1], t.ext[2], lara[0], lara[1], lara[2], bestD, g_run.from[0], g_run.from[1], g_run.from[2], g_run.to[0],
        g_run.to[1], g_run.to[2], role ? "; story: " : "", role ? role : "");
    char inText[48];
    if (noWalk) Out(inText, sizeof(inText), "in over %ld frame(s)", g_stStepFrames);
    else Out(inText, sizeof(inText), "in with the stick");
    Out(o, n, "trigger.go %ld (copy %d/%d in %s, %s): outside %.0f %.0f %.0f, then %s; result in "
        "TruMenu.log ([Story])%s%s", id, cs.pick + 1, cs.n, cs.c[cs.pick].unit[0] ? cs.c[cs.pick].unit : "?", cs.how,
        g_run.from[0], g_run.from[1], g_run.from[2], inText, t.enabled ? "" : " - NOTE: the trigger is disabled",
        t.player ? "" : " - NOTE: not tested against the player (+0x24 bit 30)");
    return true;
}
bool StPortalArm(const char *unit, char *o, size_t n) {
    char why[160];
    TmPortal p;
    if (!StPortalFind(unit, &p, why, sizeof(why))) { Out(o, n, "%s", why); return false; }
    float lara[3];
    if (!TmLaraPos(lara)) { Out(o, n, "no Lara position"); return false; }
    char target[48];
    strncpy_s(target, sizeof(target), unit, _TRUNCATE);
    if (!StJobStart(kStPortal, target, o, n)) return false;
    float nrm[3], d[3] = {lara[0] - p.centre[0], lara[1] - p.centre[1], lara[2] - p.centre[2]};
    StPortalNormal(p, nrm);
    const float side = StDot(d, nrm) >= 0.0f ? 1.0f : -1.0f, depth = static_cast<float>(g_stDepth);
    const float wd = static_cast<float>(g_stWalkStart);
    float wFrom[3], wTo[3];                  // 0.23.37 (TRV1c): the stick walk's start / target
    for (int k = 0; k < 3; ++k) {
        g_run.from[k] = p.centre[k] + nrm[k] * side * depth;
        g_run.to[k] = p.centre[k] - nrm[k] * side * depth;
        g_run.pc[k] = p.centre[k];
        g_run.pn[k] = nrm[k];
        wFrom[k] = p.centre[k] + nrm[k] * side * wd;
        wTo[k] = p.centre[k] - nrm[k] * side * wd;
    }
    g_run.side = side;
    const char *noWalk = fabsf(nrm[2]) > 0.7f ? "the portal quad lies flat" : StWalkArm(wFrom, wTo);
    Log(1, "[Story] portal.go %s: portal of %s, centre %.0f %.0f %.0f, normal %.2f %.2f %.2f; Lara %.0f %.0f %.0f in %s; "
        "from %.0f %.0f %.0f through to %.0f %.0f %.0f; %s%s", unit, p.owner, p.centre[0], p.centre[1], p.centre[2], nrm[0],
        nrm[1], nrm[2], lara[0], lara[1], lara[2], g_run.unitAt[0] ? g_run.unitAt : "-", g_run.from[0], g_run.from[1],
        g_run.from[2], g_run.to[0], g_run.to[1], g_run.to[2], noWalk ? "no stick walk: " : "stick walk (0.23.37)",
        noWalk ? noWalk : "");
    Out(o, n, "portal.go %s: %s the portal of %s; waits for the unit change%s (TruMenu.log [Story])", unit,
        noWalk ? "through" : "walks with the stick through", p.owner, g_stSwitch ? ", else the game's own switch (unit.enter)" : "");
    return true;
}

void ValStTrigList(char *o, size_t n) {
    char why[160];
    const int k = TmTriggers(g_stTrig, 0, why, sizeof(why));
    Out(o, n, "%s", k < 0 ? why : "trigger.list [n] [all]: the n nearest (default 8)");
}
// 0.23.36 (TRV1b): trigger.list id <intro id> - every copy of one id, which one trigger.go takes and why
bool StTrigListId(long id, char *o, size_t n) {
    char why[160];
    const int k = TmTriggers(g_stTrig, kStTrigMax, why, sizeof(why));
    if (k < 0) { Out(o, n, "%s", why); return false; }
    float lara[3], tp[3] = {0, 0, 0};
    if (TmLaraPos(lara)) { memcpy(tp, lara, sizeof(tp)); tp[2] += kStLift; }
    StCopySet &cs = g_stCopies;
    StCopiesFind(id, k, tp, 0, &cs);
    if (!cs.n) { Out(o, n, "trigger %ld is not in the trigger lists of the loaded units (%d listed)", id, k); return false; }
    Log(1, "[Story] trigger.list id %ld: %d cop%s; trigger.go takes copy %d (%s)", id, cs.n, cs.n == 1 ? "y" : "ies",
        cs.pick + 1, cs.how);
    StCopyLog(id, cs);
    size_t used = 0;
    o[0] = 0;
    StAppend(o, n, &used, "%ld: %d cop%s, trigger.go takes %d (%s):", id, cs.n, cs.n == 1 ? "y" : "ies", cs.pick + 1, cs.how);
    for (int i = 0; i < cs.n; ++i)
        StAppend(o, n, &used, " %d %s %.0fu%s;", i + 1, cs.c[i].unit[0] ? cs.c[i].unit : "?", cs.c[i].dLara,
                 g_stTrig[cs.c[i].idx].enabled ? "" : " off");
    return true;
}
bool RunStTrigList(const char *arg, char *o, size_t n) {
    int show = 8;
    bool all = false;
    if (arg && !_strnicmp(arg, "id ", 3)) {
        const long id = strtol(arg + 3, nullptr, 10);
        if (id <= 0) { Out(o, n, "usage: trigger.list id <intro id>"); return false; }
        return StTrigListId(id, o, n);
    }
    if (arg && arg[0]) {
        show = atoi(arg);
        all = strstr(arg, "all") != nullptr;
        if (show <= 0) show = all ? 64 : 8;
    }
    char why[160];
    const int k = TmTriggers(g_stTrig, kStTrigMax, why, sizeof(why));
    if (k < 0) { Out(o, n, "%s", why); return false; }
    float lara[3], tp[3] = {0, 0, 0};
    const bool have = TmLaraPos(lara);
    if (have) { memcpy(tp, lara, sizeof(tp)); tp[2] += kStLift; }
    char unit[48];
    TmLaraUnit(unit, sizeof(unit));
    // order by distance (selection of the nearest, k <= 1024)
    static int order[kStTrigMax];
    static float dist[kStTrigMax];
    for (int i = 0; i < k; ++i) { order[i] = i; dist[i] = have ? StDist(tp, g_stTrig[i].pos) : 0.0f; }
    for (int i = 0; i < k; ++i)
        for (int j = i + 1; j < k; ++j)
            if (dist[order[j]] < dist[order[i]]) { const int s = order[i]; order[i] = order[j]; order[j] = s; }
    Log(1, "[Story] trigger.list: %d trigger(s) listed, Lara in %s at %.0f %.0f %.0f", k, unit[0] ? unit : "-", lara[0],
        lara[1], lara[2]);
    size_t used = 0;
    o[0] = 0;
    StAppend(o, n, &used, "%d trigger(s), Lara in %s:", k, unit[0] ? unit : "-");
    for (int r = 0; r < k; ++r) {
        const TmTrig &t = g_stTrig[order[r]];
        const char *role = StRoleOf(t.intro);
        const int in = have && t.known ? StInside(t, tp) : 0;
        int copies = 0;                      // 0.23.36 (TRV1b): entries with the same id (trigger.list id <id>)
        for (int j = 0; j < k; ++j)
            if (g_stTrig[j].intro == t.intro) ++copies;
        char tu[48];
        TmInstUnit(t.inst, tu, sizeof(tu));
        Log(1, "[Story]   %ld %s %s %s en %d pl %d centre %.0f %.0f %.0f %s %.0f %.0f %.0f d %.0f in %d unit %s copies %d%s%s",
            t.intro, StKindText(t), t.name, t.plane ? "plane" : t.shape == 2 ? "sphere" : t.shape == 1 ? "box" : "?",
            t.enabled ? 1 : 0, t.player ? 1 : 0, t.pos[0], t.pos[1], t.pos[2], t.shape == 2 ? "r" : "half",
            t.shape == 2 ? t.radius : t.ext[0], t.ext[1], t.ext[2], dist[order[r]], in, tu[0] ? tu : "?", copies,
            role ? " story: " : "", role ? role : "");
        if (r < show)
            StAppend(o, n, &used, " %ld %s %.0fu%s%s%s;", t.intro, t.name, dist[order[r]], in ? " IN" : "",
                     role ? " (story)" : "", copies > 1 ? " (copies)" : "");
    }
    return true;
}
void ValStPortalList(char *o, size_t n) {
    char why[160];
    const int k = TmPortals(g_stPortal, 0, why, sizeof(why));
    Out(o, n, "%s", k < 0 ? why : "portal.list: the stream portals of the loaded units");
}
bool RunStPortalList(const char *arg, char *o, size_t n) {
    (void)arg;
    char why[160];
    const int k = TmPortals(g_stPortal, kStPortalMax, why, sizeof(why));
    if (k < 0) { Out(o, n, "%s", why); return false; }
    float lara[3] = {0, 0, 0};
    const bool have = TmLaraPos(lara);
    char unit[48];
    TmLaraUnit(unit, sizeof(unit));
    size_t used = 0;
    o[0] = 0;
    StAppend(o, n, &used, "%d portal(s), Lara in %s:", k, unit[0] ? unit : "-");
    for (int i = 0; i < k; ++i) {
        const TmPortal &p = g_stPortal[i];
        const float d = have ? StDist(lara, p.centre) : 0.0f;
        Log(1, "[Story]   portal %s -> %s centre %.0f %.0f %.0f d %.0f", p.owner, p.target, p.centre[0], p.centre[1],
            p.centre[2], d);
        if (!_stricmp(p.owner, unit)) StAppend(o, n, &used, " -> %s %.0fu;", p.target, d);
    }
    return true;
}
void ValStGo(char *o, size_t n) {
    Out(o, n, "%s", StJobBusy() ? g_run.target : g_run.result[0] ? g_run.result : "idle");
}
bool RunStTrigGo(const char *arg, char *o, size_t n) {
    char *end = nullptr;
    const long id = arg ? strtol(arg, &end, 10) : 0;
    if (id <= 0) { Out(o, n, "usage: trigger.go <intro id> [copy] (trigger.list, trigger.list id <intro id>)"); return false; }
    const long copy = end ? strtol(end, nullptr, 10) : 0;
    if (!StTriggerArm(id, copy > 0 && copy <= kStCopyMax ? static_cast<int>(copy) : 0, o, n)) return false;
    char note[240];
    StGateTrigNote(id, note, sizeof(note));   // 0.23.45 (TRV1e): e.g. scene 9611 already played - nothing will start
    if (!note[0]) return true;
    Log(1, "[Story] trigger.go %ld%s", id, note);
    const size_t used = strlen(o);
    if (used + 1 < n) Out(o + used, n - used, "%s", note);
    return true;
}
// 0.23.45 (TRV1e): story.gates - the story stickies of DLC 2 now and what they mean for D2 19 / 30 / 37 / 53 (read only)
void ValStGates(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_stGates)); }
bool RunStGates(const char *arg, char *o, size_t n) {
    if (arg && arg[0]) {                     // story.gates 0|1|2 sets [Story] Gates
        const long want = strtol(arg, nullptr, 10);
        if (want < 0 || want > 2) { Out(o, n, "usage: story.gates [0|1|2] (0 off, 1 skip / warn, 2 also stop)"); return false; }
        InterlockedExchange(&g_stGates, want);
        IniKeepInt("Story", "Gates", want);
    }
    LONG v[kSgN];
    bool have[kSgN];
    StStickyAll(v, have);
    size_t used = 0;
    o[0] = 0;
    StAppend(o, n, &used, "[Story] Gates %ld; ", static_cast<LONG>(g_stGates));
    for (int k = 0; k < kSgN; ++k) {
        char val[16];
        if (have[k]) Out(val, sizeof(val), "%ld", v[k]);
        else Out(val, sizeof(val), "-");
        StAppend(o, n, &used, "%s %s; ", kStSticky[k].name, val);
    }
    const int pts[4] = {19, 30, 37, 53};
    for (int nr : pts) {
        const int idx = StPointIndex(2, nr);
        if (idx < 0) continue;
        char why[400];
        const int gate = StGateCheck(kStPoints[idx], why, sizeof(why));
        const char *word = gate == kGateRun ? "runs" : gate == kGateDone ? "done" : "no visit";
        Log(1, "[Story] gates: D2 %d %s%s%s", nr, word, why[0] ? " - " : "", why);
        StAppend(o, n, &used, "D2 %d %s; ", nr, word);
    }
    Log(1, "[Story] gates: %s", o);
    return true;
}
bool RunStPortalGo(const char *arg, char *o, size_t n) {
    char unit[48];
    strncpy_s(unit, sizeof(unit), arg ? arg : "", _TRUNCATE);
    for (size_t len = strlen(unit); len && unit[len - 1] == ' ';) unit[--len] = 0;
    if (!unit[0]) { Out(o, n, "usage: portal.go <unit> (portal.list)"); return false; }
    return StPortalArm(unit, o, n);
}
void ValStList(char *o, size_t n) { Out(o, n, "story.list 1|2: %d points (DLC 1 + DLC 2)", kStPointN); }
bool RunStList(const char *arg, char *o, size_t n) {
    const int dlc = arg && arg[0] ? atoi(arg) : StLaraDlc();
    size_t used = 0;
    o[0] = 0;
    for (int i = 0; i < kStPointN; ++i) {
        if (dlc && kStPoints[i].dlc != dlc) continue;
        char t[160];
        StPointText(kStPoints[i], t, sizeof(t));
        Log(1, "[Story] %s%s", t, i == g_ch.last ? "  <- last" : "");
        StAppend(o, n, &used, "%s%s; ", t, i == g_ch.last ? " <-" : "");
    }
    return true;
}
// target = story.to's last index (-1 = none: story.next / .step / .go)
bool StChainStart(int idx, bool untilEvent, int target, char *o, size_t n) {
    if (g_ch.active) { Out(o, n, "busy: chain at point %d (story.stop)", kStPoints[g_ch.idx].nr); return false; }
    if (StJobBusy()) { Out(o, n, "busy: %s runs", g_run.target); return false; }
    if (!InLevel()) { Out(o, n, "needs a level"); return false; }
    StChainBegin(idx, untilEvent);
    g_ch.target = target;                     // 0.23.44 (TRV1d)
    g_ch.runStart = g_ch.start;
    g_ch.busyAt = 0;
    char t[160], tt[160] = "", note[160] = "";
    StPointText(kStPoints[idx], t, sizeof(t));
    if (target >= 0) StPointText(kStPoints[target], tt, sizeof(tt));
    StMemCheck(kStPoints[target >= 0 ? target : idx], note, sizeof(note));
    char gate[240] = "";
    StGateNote(kStPoints[target >= 0 ? target : idx], gate, sizeof(gate));   // 0.23.45 (TRV1e)
    const char *what = target >= 0 ? "story.to" : untilEvent ? "story.next" : "story";
    Log(1, "[Story] chain %s from %s%s%s; [Story] Fast %ld, waits for loading %s", target >= 0 ? "story.to (across "
        "triggers / portals)" : untilEvent ? "story.next (until the next trigger / portal)" : "one point", t,
        target >= 0 ? " to " : "", tt, static_cast<LONG>(g_stFast), g_loadState ? "by module Loading" :
        "by frames (no module Loading)");
    Out(o, n, "%s: %s%s%s - progress in TruMenu.log ([Story])%s%s", what, t, target >= 0 ? " -> " : "", tt, note, gate);
    return true;
}
bool RunStGo(const char *arg, char *o, size_t n) {
    int dlc = 0, nr = 0;
    if (!arg || sscanf_s(arg, "%d %d", &dlc, &nr) != 2) { Out(o, n, "usage: story.go <dlc 1|2> <point> (story.list)"); return false; }
    const int idx = StPointIndex(dlc, nr);
    if (idx < 0) { Out(o, n, "no story point D%d %d (story.list %d)", dlc, nr, dlc); return false; }
    return StChainStart(idx, false, -1, o, n);
}
// the next point without the fast skips: after the last one of the same DLC, else the first point in Lara's unit
int StNextRaw(char *o, size_t n) {
    const int dlc = StLaraDlc();
    if (!dlc) { Out(o, n, "Lara is not in a DLC unit (story points: DLC 1 / DLC 2)"); return -1; }
    if (g_ch.last >= 0 && kStPoints[g_ch.last].dlc == dlc) {
        const int next = g_ch.last + 1;
        if (next < kStPointN && kStPoints[next].dlc == dlc) return next;
        Out(o, n, "the last story point of DLC %d is done", dlc);
        return -1;
    }
    char unit[48];
    TmLaraUnit(unit, sizeof(unit));
    for (int i = 0; i < kStPointN; ++i)
        if (kStPoints[i].dlc == dlc && !_stricmp(kStPoints[i].unit, unit)) return i;
    Out(o, n, "no story point in %s (story.go <dlc> <n>)", unit);
    return -1;
}
// 0.23.44 (TRV1d): the next point that runs ([Story] Fast skips; stop = an index that always runs)
int StNextIndex(int stop, char *o, size_t n) {
    const int raw = StNextRaw(o, n);
    if (raw < 0) return -1;
    const int idx = StFastFrom(raw, stop);
    if (idx < 0) Out(o, n, "no point of DLC %d left after the fast skips ([Story] Fast)", kStPoints[raw].dlc);
    return idx;
}
bool RunStNext(const char *arg, char *o, size_t n) {
    (void)arg;
    const int idx = StNextIndex(-1, o, n);
    return idx >= 0 && StChainStart(idx, true, -1, o, n);
}
bool RunStStep(const char *arg, char *o, size_t n) {
    (void)arg;
    const int idx = StNextIndex(-1, o, n);
    return idx >= 0 && StChainStart(idx, false, -1, o, n);
}
// 0.23.44 (TRV1d): story.to <dlc> <n> - from the next point on across triggers / portals until point n is done (the
// kept points of [Story] Fast; n itself always runs); e.g. story.to 2 37 = up to the portal into ceremony visit 2
bool RunStTo(const char *arg, char *o, size_t n) {
    int dlc = 0, nr = 0;
    if (!arg || sscanf_s(arg, "%d %d", &dlc, &nr) != 2) { Out(o, n, "usage: story.to <dlc 1|2> <point> (story.list)"); return false; }
    const int target = StPointIndex(dlc, nr);
    if (target < 0) { Out(o, n, "no story point D%d %d (story.list %d)", dlc, nr, dlc); return false; }
    const int idx = StNextIndex(target, o, n);
    if (idx < 0) return false;
    if (kStPoints[idx].dlc != dlc || idx > target) {
        char t[160];
        StPointText(kStPoints[idx], t, sizeof(t));
        Out(o, n, "the next point is %s - past D%d %d (story.go %d %d for that one point)", t, dlc, nr, dlc, nr);
        return false;
    }
    return StChainStart(idx, true, target, o, n);
}
void ValStFast(char *o, size_t n) { Out(o, n, "%d", g_stFast ? 1 : 0); }
bool RunStFast(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_stFast != 0);
    InterlockedExchange(&g_stFast, on ? 1 : 0);
    IniKeepInt("Story", "Fast", on ? 1 : 0);
    Out(o, n, "story.fast %d: %s", on ? 1 : 0, on ? "story.next / .step / .to skip a checkpoint followed by another one of "
        "the same unit and the Yggdrasil front (D2 1 - 17)" : "every story point runs (0.23.43 way)");
    return true;
}
bool RunStStop(const char *arg, char *o, size_t n) {
    (void)arg;
    const bool chain = g_ch.active, job = StJobBusy();
    if (chain) StChainStop("story.stop");
    if (job) StJobEnd(false, "story.stop");
    Out(o, n, "%s", chain || job ? "stopped" : "nothing runs");
    return true;
}
void ValStState(char *o, size_t n) {
    char t[160] = "-";
    if (g_ch.last >= 0) StPointText(kStPoints[g_ch.last], t, sizeof(t));
    char to[48] = "";
    if (g_ch.active && g_ch.target >= 0) Out(to, sizeof(to), " (story.to D%d %d)", kStPoints[g_ch.target].dlc,
                                             kStPoints[g_ch.target].nr);
    Out(o, n, "%s%s; last point %s; job %s%s%s; fast %ld", g_ch.active ? "chain runs" : g_ch.why[0] ? g_ch.why : "idle", to,
        t, StJobBusy() ? g_run.target : "idle", g_run.result[0] ? "; last result: " : "", g_run.result,
        static_cast<LONG>(g_stFast));
}

// ---- module glue ----
void StReadOptions(const char *ini) {
    g_stGap = OptInt(ini, "Story", "OutsideGap");
    g_stStepFrames = OptInt(ini, "Story", "StepFrames");
    g_stWatchMs = OptInt(ini, "Story", "WatchMs");
    g_stBackup = OptInt(ini, "Story", "Backup");
    g_stDepth = OptInt(ini, "Story", "PortalDepth");
    g_stSwitch = OptInt(ini, "Story", "PortalSwitch") ? 1 : 0;
    if (g_stGap < 20) g_stGap = 20;
    if (g_stGap > 2000) g_stGap = 2000;
    if (g_stStepFrames < 1) g_stStepFrames = 1;
    if (g_stStepFrames > 30) g_stStepFrames = 30;
    if (g_stWatchMs < 500) g_stWatchMs = 500;
    if (g_stWatchMs > 30000) g_stWatchMs = 30000;
    if (g_stDepth < 50) g_stDepth = 50;
    if (g_stDepth > 3000) g_stDepth = 3000;
    g_stWalk = OptInt(ini, "Story", "Walk") ? 1 : 0;           // 0.23.37 (TRV1c)
    g_stWalkStart = OptInt(ini, "Story", "WalkStart");
    g_stWalkMs = OptInt(ini, "Story", "WalkMs");
    g_stWalkPct = OptInt(ini, "Story", "WalkPct");
    if (g_stWalkStart < 80) g_stWalkStart = 80;
    if (g_stWalkStart > 1500) g_stWalkStart = 1500;
    if (g_stWalkMs < 1000) g_stWalkMs = 1000;
    if (g_stWalkMs > 15000) g_stWalkMs = 15000;
    if (g_stWalkPct < 20) g_stWalkPct = 20;
    if (g_stWalkPct > 100) g_stWalkPct = 100;
    InterlockedExchange(&g_stFast, OptInt(ini, "Story", "Fast") ? 1 : 0);   // 0.23.44 (TRV1d)
    g_stSettleMs = OptInt(ini, "Story", "SettleMs");
    g_stMemWarnMb = OptInt(ini, "Story", "MemWarnMB");
    if (g_stSettleMs < 0) g_stSettleMs = 0;
    if (g_stSettleMs > 5000) g_stSettleMs = 5000;
    if (g_stMemWarnMb < 0) g_stMemWarnMb = 0;
    if (g_stMemWarnMb > 200) g_stMemWarnMb = 200;
    LONG gates = OptInt(ini, "Story", "Gates");   // 0.23.45 (TRV1e)
    if (gates < 0) gates = 0;
    if (gates > 2) gates = 2;
    InterlockedExchange(&g_stGates, gates);
    InterlockedExchange(&g_stEnterLog, OptInt(ini, "Story", "EnterLog") ? 1 : 0);   // 0.23.67 (BCS1)
}
void StStart() {
    g_stPrevLine = g_scriptLine;             // module Pad's reader (if any) stays: chained
    g_scriptLine = StoryScriptLine;
    char why[160];
    const int t = TmTriggers(g_stTrig, 0, why, sizeof(why));
    const int p = TmPortals(g_stPortal, 0, why, sizeof(why));
    Log(1, "[Story] module Story: triggers %s, portals %s, %d story points, [Story] OutsideGap %ld, StepFrames %ld, WatchMs "
        "%ld, Backup %ld, PortalDepth %ld, PortalSwitch %ld; 0.23.37 stick walk: Walk %ld, WalkStart %ld, WalkMs %ld, WalkPct "
        "%ld (stick %s)", t < 0 ? "off" : "ok", p < 0 ? "off" : "ok", kStPointN, g_stGap, g_stStepFrames, g_stWatchMs,
        g_stBackup, g_stDepth, g_stSwitch, g_stWalk, g_stWalkStart, g_stWalkMs, g_stWalkPct,
        g_padSteer ? "module Pad" : "none - module Pad off, the 0.23.36 way");
    Log(1, "[Story] 0.23.44: D2 19 = trigger 10026, D2 30 = trigger 10516 (counter 6); [Story] Fast %ld, SettleMs %ld, "
        "MemWarnMB %ld; waits for loading %s", static_cast<LONG>(g_stFast), g_stSettleMs, g_stMemWarnMb,
        g_loadState ? "by module Loading" : "by frames (module Loading not started yet or off)");
    Log(1, "[Story] 0.23.45: [Story] Gates %ld (story gates D2 19 / 30 / 37 / 53 from the sticky values; story.gates)",
        static_cast<LONG>(g_stGates));
    Log(1, "[Story] 0.23.67: [Story] EnterLog %ld (a line when Lara enters a story trigger; story.enterlog)",
        static_cast<LONG>(g_stEnterLog));
    char scenes[80];
    StSceneList(scenes, sizeof(scenes));
    Log(1, "[Story] 0.23.76: story.allow <scene> for the scenes of the story gates %s (bar Story -> Gates; quick fix "
        "scene-allow = sticky.set int <scene> 5968 0)", scenes);
}
void StoryTick() {
    const DWORD now = GetTickCount();
    StWatchTick(now);                        // 0.23.67 (BCS1): [Story] Lara entered trigger ...
    StAllowRefresh(now, false);              // 0.23.76 (BCS2a): the rows Story -> Gates (only while a bar is open)
    StChainTick(now);
    if (g_run.job == kStTrigger) StTrigTick(now);
    else if (g_run.job == kStPortal) StPortalTick(now);
}
// 0.23.76 (BCS2a): TmModule::pollTick - the world is paused (the bar / menu may pause it): the rows Story -> Gates
void StoryPoll() {
    if (!g_qbOpen && !g_menuOpen && !g_radOpen) return;
    StAllowRefresh(GetTickCount(), false);
}
void StShutdown() {
    if (g_scriptLine == StoryScriptLine) g_scriptLine = g_stPrevLine;
}
bool StItemWhy(const char *id, char *why, size_t n) {
    char w[160];
    if (!_strnicmp(id, "trigger.", 8)) {
        if (TmTriggers(g_stTrig, 0, w, sizeof(w)) >= 0) return false;
        Out(why, n, "%s", w);
        return true;
    }
    if (!_strnicmp(id, "portal.", 7)) {
        if (TmPortals(g_stPortal, 0, w, sizeof(w)) >= 0) return false;
        Out(why, n, "%s", w);
        return true;
    }
    return false;
}
void StModuleState(char *o, size_t n) {
    char w1[160], w2[160];
    const int t = TmTriggers(g_stTrig, 0, w1, sizeof(w1));
    const int p = TmPortals(g_stPortal, 0, w2, sizeof(w2));
    Out(o, n, "Triggers %s, Portals %s, Chain %d points (%s)", t < 0 ? w1 : "ok", p < 0 ? w2 : "ok", kStPointN,
        g_ch.active ? "runs" : "idle");
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kStoryOpts[] = {   TRUMENU_MODULE_TABLE(Story, OPTS)
    {"Story", "OutsideGap", "150", "0.23.35 (TRV1, trigger.go): units outside the trigger volume where Lara is put before "
                                   "the step in (20 .. 2000)"},
    {"Story", "StepFrames", "3", "0.23.35 (TRV1, trigger.go): frames for the step into the volume (1 .. 30)"},
    {"Story", "WatchMs", "6000", "0.23.35 (TRV1, trigger.go): ms after the step in to watch for a cinematic / an objective "
                                 "script line (500 .. 30000)"},
    {"Story", "Backup", "1", "0.23.35 (TRV1): 1 = save.backup story_d<dlc>_<n> before every story point (story.go / .next / "
                             ".step); 0 = none"},
    {"Story", "PortalDepth", "300", "0.23.35 (TRV1, portal.go): units before / behind the portal quad (50 .. 3000)"},
    {"Story", "PortalSwitch", "1", "0.23.36 (TRV1b, portal.go): 1 = no unit change 1 s after the walk -> the game's own "
                                   "switch (unit.enter, needs [Cheat] Experimental=1); 0 = the walk only"},
    {"Story", "Walk", "1", "0.23.37 (TRV1c, portal.go / trigger.go): 1 = Lara walks through with the left stick (module "
                           "Pad; flight off, aimed by the camera every frame); 0 = the 0.23.36 way (position writes, "
                           "unit.enter) - also the fallback without pad, stuck or after WalkMs"},
    {"Story", "WalkStart", "200", "0.23.37 (TRV1c): units before the portal quad where the stick walk starts (80 .. 1500)"},
    {"Story", "WalkMs", "8000", "0.23.37 (TRV1c): watchdog of the stick walk in ms (1000 .. 15000), then the 0.23.36 way"},
    {"Story", "WalkPct", "100", "0.23.37 (TRV1c): stick strength of the walk in % (20 .. 100)"},
    {"Story", "Fast", "1", "0.23.44 (TRV1d, story.fast): 1 = story.next / .step / .to skip a checkpoint followed by another "
                           "one of the same unit and the Yggdrasil front (D2 1 - 17); 0 = every point"},
    {"Story", "SettleMs", "300", "0.23.44 (TRV1d): ms after a load / cinematic before the next story point (0 .. 5000; "
                                 "the load itself from module Loading)"},
    {"Story", "MemWarnMB", "20", "0.23.44 (TRV1d): DLC 2 ring with [Mem] BigOutside off - a [Story] WARNING when the largest "
                                 "possible heap block is below this (0 .. 200 MB)"},
    {"Story", "Gates", "1", "0.23.45 (TRV1e, story.gates): story gates from the sticky values - 1 = skip a trigger point whose "
                            "effect is already in the save (scene 9611 played, trigger 10516 entered) and warn before a "
                            "portal into the ceremony room whose 'prep visit' cannot come; 2 = also stop there; 0 = off"},
    {"Story", "EnterLog", "1", "0.23.67 (BCS1, story.enterlog): 1 = a [Story] line when Lara enters a story trigger (trigger "
                               "id, story point, role, unit,\ngate state from the sticky values; list once a second, test "
                               "every 100 ms); 0 = no line"},
};
const Item kStoryItems[] = {   TRUMENU_MODULE_TABLE(Story, ITEMS)
    {"trigger.list", "action", "0.23.35 [n] [all]: the trigger planes / volumes of the loaded units, nearest first - intro "
                               "id, kind, world centre and size as the debug view draws them, distance, Lara in; n in the "
                               "answer (default 8), all in TruMenu.log ([Story]); 0.23.36: unit and copies per row, "
                               "'id <intro id>' = every copy of that id and the one trigger.go takes", true, ValStTrigList,
     RunStTrigList},
    {"trigger.go", "action", "0.23.35 <intro id> [copy]: Lara (flight) just outside the trigger on her side, then a short "
                             "step in ([Story] StepFrames) so the enter fires; watches [Story] WatchMs for a cinematic / "
                             "objective line; flight off again when it was off. 0.23.36: of several copies the story "
                             "point's (its unit, nearest to the checkpoint before it), else the nearest; [copy] = that one. "
                             "0.23.37: walks in with the left stick ([Story] Walk), the step as fallback",
     true, ValStGo, RunStTrigGo},
    {"portal.list", "action", "0.23.35: the stream portals of the loaded units (owner -> target, centre); Lara's unit's in "
                              "the answer, all in TruMenu.log", true, ValStPortalList, RunStPortalList},
    {"portal.go", "action", "0.23.35 <unit>: flight on, before the portal of Lara's unit towards <unit>, through it, waits "
                            "until her unit is <unit> (watchdog 30 s), flight off again when it was off. 0.23.36: no "
                            "change 1 s after the walk -> the game's own switch unit.enter ([Story] PortalSwitch). "
                            "0.23.37: walks through with the left stick ([Story] Walk), the old way as fallback", true,
     ValStGo, RunStPortalGo},
    {"story.list", "action", "0.23.35 [1|2]: the story points of a DLC in play order (checkpoint / trigger / portal)", false,
     ValStList, RunStList},
    {"story.go", "action", "0.23.35 <dlc> <n>: one story point - save.backup story_d<dlc>_<n>, Lara's unit (unit.go when "
                           "needed), then player.goto / trigger.go / portal.go", true, ValStState, RunStGo},
    {"story.next", "action", "0.23.35: from the next story point checkpoint -> checkpoint -> up to the next trigger / portal "
                             "(each with its backup); waits only for loading, watchdog 60 s per point", true, ValStState,
     RunStNext},
    {"story.step", "action", "0.23.35: exactly the next story point", true, ValStState, RunStStep},
    {"story.stop", "action", "0.23.35: ends the story chain / trigger.go / portal.go (flight off when it was off)", true,
     ValStState, RunStStop},
    {"story.state", "info", "0.23.35: chain / job state, last story point, last result", false, ValStState, nullptr},
    {"story.to", "action", "0.23.44 <dlc> <n>: from the next story point on across triggers / portals until point n is "
                           "done ([Story] Fast skips; waits only for loading); e.g. 2 37 = into ceremony visit 2", true,
     ValStState, RunStTo},
    {"story.fast", "bool", "0.23.44: [Story] Fast - skip a checkpoint followed by another one of the same unit and the "
                           "Yggdrasil front (owner's rule); 0 = every story point", false, ValStFast, RunStFast},
    {"story.gates", "action", "0.23.45 [0|1|2]: the DLC 2 story stickies now (scene 9611 played, triggers 10026 / 10516 "
                              "entered, machine power on / turned off, ceremony visits, objective count) and the gate of D2 "
                              "19 / 30 / 37 / 53 (read only); 0|1|2 sets [Story] Gates", true, ValStGates, RunStGates},
    {"story.enterlog", "bool", "0.23.67 (BCS1) 1|0: [Story] EnterLog - a [Story] line when Lara enters a story trigger "
                               "(id, story point, role, gate state)", false, ValStEnterLog, RunStEnterLog},
    {"story.allow", "action", "0.23.76 (BCS2a) <scene>: a DLC 2 scene of story.gates (sticky <scene>:5968 = played) "
                              "allowed again - sticky.set int <scene> 5968 0, the live page's quick fix scene-allow; "
                              "refused while a scene plays; memory only (a death reload brings the saved value back)",
     true, ValStAllow, RunStAllow, kTmSession},
};
const QbRow kStoryRows[] = {   TRUMENU_MODULE_TABLE(Story, ROWS)
    // 0.23.76 (BCS2a): one row per scene row of kStSticky (key 5968; tools/trumenu_quick_check.py case quickfix keeps
    // them equal); the text with the value now and the grey reason come from StRowView
    {"Story-Tore", "Gates", "-", "story_gates", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Szene 9611 wieder erlauben", "Allow scene 9611 again", "story.allow", "9611", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"Szene 11868 wieder erlauben", "Allow scene 11868 again", "story.allow", "11868", kQbAction, -1, kQcNone, 0, kQbCheat,
     0},
    {"Story-Kette", "Story chain", "-", "story_chain", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Weiter bis Trigger / \303\234bergang", "Next up to trigger / portal", "story.next", "", kQbAction, -1, kQcNone, 0,
     kQbCheat, 0},
    {"Ein Punkt weiter", "One point on", "story.step", "", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"Bis Zeremonie V2 (D2 37)", "Up to ceremony V2 (D2 37)", "story.to", "2 37", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"Schnell (nur letzter CP je Bereich)", "Fast (last CP per area only)", "story.fast", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Story-Stand (Sticky-Werte)", "Story state (sticky values)", "story.gates", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     0},
    {"Anhalten", "Stop", "story.stop", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Stand", "State", "story.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"Liste (Log)", "List (log)", "story.list", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Trigger", "Triggers", "-", "story_trig", kQbGroup, -1, kQcNone, 0, 0, kQfSub},
    {"Trigger in der N\303\244he (8)", "Triggers nearby (8)", "trigger.list", "8", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Trigger-Sprung ...", "Trigger jump ...", "trigger.go", "", kQbAction, -1, kQcNone, 0, kQbCheat, kQfLine},
    {"Trigger-Eintritt ins Log ([Story])", "Trigger entry to log ([Story])", "story.enterlog", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},                            // 0.23.67 (BCS1)
    {"\303\234berg\303\244nge", "Portals", "-", "story_portal", kQbGroup, -1, kQcNone, 0, 0, kQfSub},
    {"Portale (Liste)", "Portals (list)", "portal.list", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Durch Portal ...", "Through portal ...", "portal.go", "", kQbAction, -1, kQcNone, 0, kQbCheat, kQfLine},
    {"DLC 1", "DLC 1", "-", "story_d1", kQbGroup, -1, kQcNone, 0, 0, kQfSub},
    {"1 CP 9847 caverns (nach Intro)", "1 CP 9847 caverns (after intro)", "story.go", "1 1", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"2 CP 9849 caverns", "2 CP 9849 caverns", "story.go", "1 2", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"3 Portal -> caverns_hall", "3 portal -> caverns_hall", "story.go", "1 3", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"4 CP 9817 caverns_hall", "4 CP 9817 caverns_hall", "story.go", "1 4", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"5 Portal -> water_wheel", "5 portal -> water_wheel", "story.go", "1 5", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"6 CP 9751 water_wheel (Fledermaus 1)", "6 CP 9751 water_wheel (bats 1)", "story.go", "1 6", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"7 Portal -> watertunnel", "7 portal -> watertunnel", "story.go", "1 7", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"8 CP 9433 watertunnel", "8 CP 9433 watertunnel", "story.go", "1 8", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"9 Portal -> dungeon", "9 portal -> dungeon", "story.go", "1 9", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"10 CP 9444 dungeon", "10 CP 9444 dungeon", "story.go", "1 10", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"11 CP 10657 dungeon", "11 CP 10657 dungeon", "story.go", "1 11", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"12 CP 9445 dungeon", "12 CP 9445 dungeon", "story.go", "1 12", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"13 Portal -> dungeonhalla", "13 portal -> dungeonhalla", "story.go", "1 13", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"14 CP 9676 dungeonhalla", "14 CP 9676 dungeonhalla", "story.go", "1 14", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"15 CP 9677 dungeonhalla", "15 CP 9677 dungeonhalla", "story.go", "1 15", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"16 CP 9717 dungeonhalla", "16 CP 9717 dungeonhalla", "story.go", "1 16", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"17 Portal -> pillory", "17 portal -> pillory", "story.go", "1 17", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"18 CP 9710 pillory", "18 CP 9710 pillory", "story.go", "1 18", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"19 CP 9707 pillory", "19 CP 9707 pillory", "story.go", "1 19", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"20 CP 9718 pillory", "20 CP 9718 pillory", "story.go", "1 20", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"21 Trigger 9607 water_wheel (Fledermaus 2)", "21 trigger 9607 water_wheel (bats 2)", "story.go", "1 21", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"22 Trigger 10665 pillory (Besuch 2)", "22 trigger 10665 pillory (visit 2)", "story.go", "1 22", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"23 Trigger 10014 dungeon (Besuch 2)", "23 trigger 10014 dungeon (visit 2)", "story.go", "1 23", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"24 Trigger 10979 dungeonhallb", "24 trigger 10979 dungeonhallb", "story.go", "1 24", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"25 Portal -> treasureroom", "25 portal -> treasureroom", "story.go", "1 25", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"26 Trigger 10679 Endszene", "26 trigger 10679 end scene", "story.go", "1 26", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"DLC 2", "DLC 2", "-", "story_d2", kQbGroup, -1, kQcNone, 0, 0, kQfSub},
    {"1 CP 9400 level2_start", "1 CP 9400 level2_start", "story.go", "2 1", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"2 Trigger 10046 (Z\303\244hler 2)", "2 trigger 10046 (counter 2)", "story.go", "2 2", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"3 CP 11277 level2_start", "3 CP 11277 level2_start", "story.go", "2 3", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"4 CP 9733 level2_start", "4 CP 9733 level2_start", "story.go", "2 4", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"5 CP 11278 level2_start", "5 CP 11278 level2_start", "story.go", "2 5", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"6 Portal -> yggdrasil_hall01", "6 portal -> yggdrasil_hall01", "story.go", "2 6", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"7 CP 10626 hall01", "7 CP 10626 hall01", "story.go", "2 7", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"8 Portal -> yggdrasil_hall02", "8 portal -> yggdrasil_hall02", "story.go", "2 8", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"9 CP 11258 hall02", "9 CP 11258 hall02", "story.go", "2 9", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"10 Trigger 10428 (Z\303\244hler 3)", "10 trigger 10428 (counter 3)", "story.go", "2 10", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"11 CP 10644 hall02", "11 CP 10644 hall02", "story.go", "2 11", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"12 CP 11259 hall02", "12 CP 11259 hall02", "story.go", "2 12", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"13 Portal -> yggdrasil_end", "13 portal -> yggdrasil_end", "story.go", "2 13", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"14 CP 10036 end", "14 CP 10036 end", "story.go", "2 14", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"15 Trigger 10039 (Z\303\244hler 4)", "15 trigger 10039 (counter 4)", "story.go", "2 15", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"16 CP 9953 end", "16 CP 9953 end", "story.go", "2 16", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"17 CP 9970 end", "17 CP 9970 end", "story.go", "2 17", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"18 CP 9608 end", "18 CP 9608 end", "story.go", "2 18", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"19 Trigger 10026 Szene 9611", "19 trigger 10026 scene 9611", "story.go", "2 19", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"20 CP 11845 Zeremonie (030_pod)", "20 CP 11845 ceremony (030_pod)", "story.go", "2 20", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"21 CP 11847 Zeremonie", "21 CP 11847 ceremony", "story.go", "2 21", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"22 CP 11851 Zeremonie", "22 CP 11851 ceremony", "story.go", "2 22", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"23 CP 11848 Zeremonie", "23 CP 11848 ceremony", "story.go", "2 23", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"24 Portal -> hall_ceremony_goo (Runde 1)", "24 portal -> hall_ceremony_goo (round 1)", "story.go", "2 24", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"25 CP 11316 hall_ceremony_goo", "25 CP 11316 hall_ceremony_goo", "story.go", "2 25", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"26 CP 11317 hall_ceremony_goo", "26 CP 11317 hall_ceremony_goo", "story.go", "2 26", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"27 CP 11318 hall_ceremony_goo", "27 CP 11318 hall_ceremony_goo", "story.go", "2 27", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"28 CP 11319 hall_ceremony_goo", "28 CP 11319 hall_ceremony_goo", "story.go", "2 28", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"29 CP 11320 (vor Z\303\244hler 6)", "29 CP 11320 (before counter 6)", "story.go", "2 29", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"30 Trigger 10516 (Z\303\244hler 6)", "30 trigger 10516 (counter 6)", "story.go", "2 30", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"31 Portal -> goo_room", "31 portal -> goo_room", "story.go", "2 31", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"32 CP 11457 goo_room", "32 CP 11457 goo_room", "story.go", "2 32", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"33 CP 11433 goo_room", "33 CP 11433 goo_room", "story.go", "2 33", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"34 Portal -> hall_goo_machine", "34 portal -> hall_goo_machine", "story.go", "2 34", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"35 Portal -> machine_room", "35 portal -> machine_room", "story.go", "2 35", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"36 Portal -> hall_machine_ceremony", "36 portal -> hall_machine_ceremony", "story.go", "2 36", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"37 Portal -> Zeremonie (Besuch 2, V2)", "37 portal -> ceremony (visit 2, V2)", "story.go", "2 37", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"38 CP 11849 Zeremonie 2", "38 CP 11849 ceremony 2", "story.go", "2 38", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"39 Portal -> hall_ceremony_goo (Runde 2)", "39 portal -> hall_ceremony_goo (round 2)", "story.go", "2 39", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"40 Portal -> goo_room", "40 portal -> goo_room", "story.go", "2 40", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"41 Portal -> hall_goo_machine", "41 portal -> hall_goo_machine", "story.go", "2 41", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"42 Portal -> machine_room", "42 portal -> machine_room", "story.go", "2 42", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"43 CP 11696 machine_room 2", "43 CP 11696 machine_room 2", "story.go", "2 43", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"44 CP 11700 machine_room", "44 CP 11700 machine_room", "story.go", "2 44", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"45 CP 11675 (Schlag 1)", "45 CP 11675 (punch 1)", "story.go", "2 45", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"46 CP 11703 machine_room", "46 CP 11703 machine_room", "story.go", "2 46", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"47 CP 10222 machine_room", "47 CP 10222 machine_room", "story.go", "2 47", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"48 CP 11684 (Schlag 2)", "48 CP 11684 (punch 2)", "story.go", "2 48", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"49 CP 11697 machine_room", "49 CP 11697 machine_room", "story.go", "2 49", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"50 CP 11705 (Schlag 3)", "50 CP 11705 (punch 3)", "story.go", "2 50", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"51 CP 11669 machine_room", "51 CP 11669 machine_room", "story.go", "2 51", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"52 Portal -> hall_machine_ceremony", "52 portal -> hall_machine_ceremony", "story.go", "2 52", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"53 Portal -> Zeremonie (Besuch 3)", "53 portal -> ceremony (visit 3)", "story.go", "2 53", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"54 CP 11849 Zeremonie 3", "54 CP 11849 ceremony 3", "story.go", "2 54", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"55 CP 11853 Zeremonie 3", "55 CP 11853 ceremony 3", "story.go", "2 55", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"56 CP 11854 Zeremonie 3", "56 CP 11854 ceremony 3", "story.go", "2 56", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
    {"57 Trigger 10426 (Z\303\244hler 31)", "57 trigger 10426 (counter 31)", "story.go", "2 57", kQbAction, -1, kQcNone, 0, kQbCheat, 0},
};
const QbHelp kStoryHelp[] = {   TRUMENU_MODULE_TABLE(Story, HELP)
    // (help rows hold at most 60 characters per language)
    {"story.next", "", "CP, CP, ... bis Trigger / Portal, je Punkt Sicherung|CP, CP, ... up to trigger / portal, backup each"},
    {"story.step", "", "Genau ein Story-Punkt weiter (mit Sicherung)|Exactly one story point on (with backup)"},
    {"story.to", "*", "Kette \303\274ber Trigger / Portale bis Punkt n|Chain across triggers / portals up to point n"},
    {"story.fast", "", "Nur letzter CP je Bereich, Yggdrasil zum Ende|Only the last CP per area, Yggdrasil to the end"},
    {"story.gates", "", "Story-Werte im Spielstand, was D2 19/30/37/53 tun|Story values in the save, what D2 19/30/37/53 do"},
    {"story.go", "*", "Sicherung, dann Lara zu diesem Story-Punkt|Backup, then Lara to this story point"},
    {"trigger.list", "*", "N\303\244chste Trigger, alle im TruMenu.log|Nearest triggers, all in TruMenu.log"},
    {"trigger.go", "", "Befehlszeile: Trigger-Id; au\303\237en absetzen, hinein|Command line: trigger id; outside, then in"},
    {"story.enterlog", "", "Zeile, wenn Lara einen Story-Trigger betritt|A line when Lara enters a story trigger"},
    {"story.allow", "*", "Quick Fix: Szene wieder erlauben (nur Speicher)|Quick fix: allow the scene again (memory only)"},
    {"portal.list", "", "Portale der geladenen Bereiche (Log)|Portals of the loaded units (log)"},
    {"portal.go", "", "Befehlszeile: Ziel-Unit; durch bis zum Wechsel|Command line: target unit; through to the change"},
};
const TmSub kStorySubs[] = {
    {"Triggers", "Trigger je Bereich, Sprung mit Eintritt (trigger.list / .go)",
     "Triggers per unit, jump with entry (trigger.list / .go)"},
    {"Portals", "\303\234berg\303\244nge, durch bis zum Wechsel (portal.list / .go)",
     "Portals, through to the unit change (portal.list / .go)"},
    {"Chain", "Story-Kette je DLC (story.next / .step / .go)", "Story chain per DLC (story.next / .step / .go)"},
};
const TmModule kStoryModule = {
    "Story", "Story", "Story",
    kStorySubs, static_cast<int>(_countof(kStorySubs)),
    kStoryOpts, static_cast<int>(_countof(kStoryOpts)),
    kStoryItems, static_cast<int>(_countof(kStoryItems)),
    kStoryRows, static_cast<int>(_countof(kStoryRows)),
    kStoryHelp, static_cast<int>(_countof(kStoryHelp)),
    StReadOptions, StStart, StoryTick, StShutdown, nullptr, StItemWhy, StModuleState,
    nullptr, nullptr,                        // beforeRestart, liveRepair
    StoryPoll,                               // 0.23.76 (BCS2a): pollTick - the rows Story -> Gates in a paused world
    StRowView,                               // 0.23.76 (BCS2a): rowView - story.allow rows: value now, grey reason
};
TmRegistrar g_storyRegistrar(kStoryModule);

}  // namespace trumenu
