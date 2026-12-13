// TruMenu module "MachineRoom" - the DLC 2 machine room (dlc2_machine_room) without the game's camera rides, without a
// softlock after a death, with the interior stages at the column's height and a "Solve" take (MRB1, TruMenu 0.23.78;
// interface: TruMenu_Module.h, README "Modules" and "0.23.78"; workspace docs\Befund-MRA1-1212.md section 6,
// docs\Befund-COL1-1212.md section 4, docs\Befund-MRB1-1212.md). Sub-modules:
//   Rides  - mr.noride / [MachineRoom] NeverShowRides: a camera ride of the game (reveal_object 3586) is never shown.
//            3586 f7 switches the camera manager to mode 8 with gamebase f52 / f53(8); the module's hook at the two
//            natives (0x798060 / 0x798080, 6 bytes, trampoline) leaves exactly that call out when it comes from a
//            running 3586 instance (+41 = 1) without an own vt 61, and posts the ride's end (vt 60, one argument 0) on
//            the next game frame through the exe's own 0x575fb0 + 0x57b380: 3586 f5 -> state 2 -> f8 (its mode-1 call of
//            the same instance is left out too: there was no switch), then the subclass's end hook vt 64, control and
//            HUD back. The start hook vt 63 runs in f7 as in the game. No vt 64 after 2 s: vt 65 (StopRevealForced).
//            mr.norideall does the same in every unit (a checkpoint set right after such a ride is held OtherHoldS).
//   Hold   - mr.cphold / [MachineRoom] CheckpointHold (F2): while a puzzle step of the table kMrSteps is open (its ride
//            started hidden or skipped by cam.skiprides, the step's dispatcher still sends commands for doneS seconds and
//            the column has not reached its node), every checkpoint of the unit is held: the core's gate K asks
//            g_cpHoldAsk and leaves SAVE_SaveGame(0) out (the snapshot stays on the checkpoint before = the step again
//            after a death). After the step: INSTANCE_Post(checkpoint, 0x196, 1) once (= the column is up after a death).
//            A restore (frame counter [0xe7f0ac] falls) drops the open steps and the held checkpoint.
//   Stages - mr.colstages / [MachineRoom] ColumnStages: the interior stage (unit script 25393, stickyint +192, set by
//            its f7 = vt 28) follows the column at rest: initial 0, idle_one 1, idle_two 2, idle_three 3 (stage 4 and
//            other nodes are left alone). The unit script object = stream unit entry +0xc8 (unitref f3 0x7b33e0 ->
//            0x4ad310: [0x5c1b50(id)]+0xc8).
//   Solve  - mr.solve: the column 0 -> 1 -> 2 at its rest nodes (never entry 2 at idle_three: h4x), Lara carried on the
//            top plate every game frame (height from the column's live bone 1, [inst+0x90] + 0x40, translation z +0x38,
//            plus PlateOffset; flight on), landing, the solved parts (SolvePartsList, the dispatchers' entries), stage 3,
//            the checkpoint (SolveCheckpointId); own camera = module Camera's campath.spiral / campath.play (circle from
//            above or spiral up, shake fading out). mr.reset: the column down (entry 4 at idle_three), Lara into the
//            middle, stage 0 - the next take. mr.carryall carries Lara on every column ride of the game.
// 0.23.79 (MRB2, workspace docs\Befund-MRB2-1213.md; live 13.12. 00:49 / 00:54): the Solve camera never played in
// 0.23.78 - campath.play asked photo.on while the carry's flight was on and photo.on refused ("flight is on"), so every
// stage tried again (three [MachineRoom] camera lines) and the picture was the game's own camera ("from below", "through
// the floor"). Now: ONE path per Solve, started with the carry's flight on (campath.play ... flight = TmPhotoOnFlight), never below
// the start plate + CamFloor (campath.play ... floor), four kinds (mr.camkind): corkscrew (block B R2), circle above,
// tower (fixed above the end height, watches Lara), elevator (fixed height above the plate, circles with it); shaky =
// an extra switch for every kind (default off). Carry: one frame ahead (the bone's last step added - the 0.23.78 lag
// of up to 29 u was exactly one frame of the column's motion), landing exactly on plate + offset for LandHoldS, then
// flight off (no +2 hop), the z range of the fall watch in the line. mr.clean: view.clean while Solve runs.
// Writes: the 6 bytes of 0x798060 / 0x798080 (only while a part needs the hook, game thread), script calls (vt 60 / 65
// of a ride, vt 28 of the unit script), INSTANCE_Post 0x196, the column's / the parts' own command entries (X vf+4
// 0x4d77a0), Lara's position and flight through the core items. Robustness: module off = nothing; a failed byte check =
// the rows grey with the reason, one start line; every refusal and every step has a [MachineRoom] / [Camera] line.
#include "TruMenu_Module.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <float.h>
#include <math.h>

namespace trumenu {
namespace {

// ---- game facts (tru.exe PC, read with tools/pe_dis.py; ENGINE "How a camera ride ends", MRA1 / COL1) ----
struct MrCheck { DWORD at; const char *hex; };
const MrCheck kMrChecks[] = {
    {0x00798060, "8b44240c 8b08 8b542404 51 8b4a14 e82de7fdff c3"},       // gamebase f52: args[0] = mode -> 0x7767a0
    {0x00798080, "8b44240c 8b08 8b542404 51 8b4a14 e82de7fdff c3"},       // gamebase f53: args[0] = mode -> 0x7767c0
    {0x007767a0, "6a00 e8c90fe7ff 8b4c2408 8b10 8b5250"},                 // -> camera manager vf+0x50 (mode, 1)
    {0x007767c0, "6a00 e8a90fe7ff 8b4c2408 8b10 8b5254"},                 // -> camera manager vf+0x54 (mode, 1)
    {0x004d77a0, "53 55 8be9 8b4558 8b4850 8b44240c 33db 3bc3"},          // X vf+4: entry n of the command table
    {0x00847f74, "a0774d00"},                                             // X vtable +4 = 0x4d77a0
    {0x004d14a0, "8b81ec020000 85c0 740e 83c0fc 7409 8178541e1ba5fe"},    // X of an instance ([..+0x2ec] - 4, magic +0x54)
    {0x004d12d0, "8b442404 85c0 7c17 3b4170 7d12 8b496c 8d14c1 52 e8e7260e00"},   // links: count X+0x70, handles X+0x6c
    {0x005b39d0, "8b4c2404 85c9 740e 8b01 85c0 7408 8b5044 3b5104 7402 33c0 c3"},  // handle {inst, stamp [inst+0x44]}
    {0x004d7607, "8b8e80000000 85c9 7434 8b868c000000 a801"},             // uber +0x80 = the running transition
    {0x005be360, "8b510c85d27411 8b41200fbf4030c1e006 038290000000c3"},   // bone matrices [owner+0x90] + bone * 0x40
    {0x005b3750, "56 8b742408 8d8610010000 85c0 7422"},                   // INSTANCE_Post (cdecl inst, message, data)
    {0x007b33e0, "8b4c2404 e8279fcfff 85c0 8b4c2410 8901"},               // unitref f3 -> 0x4ad310
    {0x004ad310, "8b01 50 e838481100 83c404 85c0 7407 8b80c8000000 c3"},  // unit entry 0x5c1b50(id) +0xc8 = script object
    {0x005c1b50, "56 8b742408 33c0 33d2 b940abdb00"},                     // stream unit table 0xdbab40, 0xd8 per unit
};
const BYTE kMrModeOrig[6] = {0x8b, 0x44, 0x24, 0x0c, 0x8b, 0x08};      // mov eax,[esp+0xc]; mov ecx,[eax]
const DWORD kMrF52 = 0x00798060, kMrF53 = 0x00798080;
const DWORD kMrCmdExec = 0x004d77a0, kMrMultiVt = 0x00847f70, kMrMultiVtSub = 0x0085d55c;
const DWORD kMrUberMagic = 0xf0012345, kMrMultiMagic = 0xfea51b1e;
const DWORD kMrScriptTypeVt = 0x0084e4d4;     // runtime ScriptType
const DWORD kMrFind = 0x00575fb0, kMrCall = 0x0057b380, kMrPost = 0x005b3750;
const DWORD kMrUnits = 0x00dbab40, kMrUnitsEnd = 0x00dbc640, kMrUnitSize = 0xd8;
const DWORD kMrFrameCounter = 0x00e7f0ac;     // GameTracker +0x24: 0 after a load / the death reload (ENGINE Q73)
const DWORD kMrSnapPtr = 0x00c59268;          // snapshot game block: record +0x10 unit[128], +0x90 id
const DWORD kMrStickyImpl = 0x00a13f18;       // StickyManager impl: int store [+0]
const DWORD kMrRevealScript = 3586, kMrRunning = 0x29;   // reveal_object base, data byte +41 = running
const WORD kMrEndVt = 60, kMrKeyVt = 61, kMrStopVt = 65, kMrStageVt = 28;
const DWORD kMrUnitScript = 25393, kMrStageMember = 192;   // unit dlc2_machine_room: stickyint +192 = the stage
const LONG kMrColumn = 11688;                 // dlc2_uo_machine_column (object 971, three links)
const char kMrUnit[] = "dlc2_machine_room";
const char *const kMrNodes[4] = {"initial", "idle_one", "idle_two", "idle_three"};
// the puzzle steps whose dispatcher still sends commands after its ride started (MRA1 1.4 / 6.2)
struct MrStepDef { LONG ride, dispatcher; int node; float doneS; LONG cp; const char *what; };
const MrStepDef kMrSteps[] = {
    {10173, 10175, 1, 13.0f, 11697, "cobra 11676 solved"},
    {10178, 10181, 2, 21.5f, 10487, "weight switch 11685"},
    {10179, 10183, 3, 23.0f, 10204, "weight switch 11687"},
};
const int kMrStepN = static_cast<int>(_countof(kMrSteps));

// ---- settings: switches and numbers ([MachineRoom], one item each) ----
enum MrBoolId { kBNoRide, kBNoRideAll, kBWarpLog, kBCpHold, kBCpDrop, kBStages, kBPlace, kBSolveParts, kBSolveCp, kBCarry,
                kBCarryAll, kBCarryFlight, kBCarryStage, kBCarrySafe, kBCam, kBShake, kBShakeFade, kBCamBack, kBLog, kBGuard,
                kBPredict, kBClean, kBoolN };
struct MrBoolDef { const char *id, *key, *on, *off; };
const MrBoolDef kMrBools[kBoolN] = {
    {"mr.noride", "NeverShowRides", "the game's camera rides in the machine room are never shown (end hooks run)",
     "the rides play as usual (or as cam.skiprides says)"},
    {"mr.norideall", "NeverShowAll", "every camera ride of the game is never shown, in every unit", "only the machine room"},
    {"mr.warplog", "WarpLog", "a [Camera] warp line when Lara jumps after a hidden ride", "no warp lines"},
    {"mr.cphold", "CheckpointHold", "a checkpoint inside an open puzzle step is held and set again after the step",
     "checkpoints are saved at once"},
    {"mr.cpdrop", "CheckpointDrop", "a held checkpoint is dropped (a death redoes the step)", "a held checkpoint is set again"},
    {"mr.colstages", "ColumnStages", "the interior stage follows the column at rest", "the stage as the game sets it"},
    {"mr.placelara", "PlaceLara", "Solve puts Lara into the middle of the column first", "Solve starts where Lara stands"},
    {"mr.solveparts", "SolveParts", "Solve sets the puzzle parts to solved at the end", "Solve moves the column only"},
    {"mr.solvecp", "SolveCheckpoint", "Solve sets the checkpoint at the end", "Solve sets no checkpoint"},
    {"mr.carry", "ColumnCarry", "Lara rides on the top plate during Solve", "Lara is not carried"},
    {"mr.carryall", "ColumnCarryAll", "Lara rides on the top plate on every column ride", "only during Solve"},
    {"mr.carryflight", "ColumnCarryFlight", "flight during the ride", "position only (no flight)"},
    {"mr.carrystage", "ColumnCarryStage", "the interior stage is set before the landing", "no stage before the landing"},
    {"mr.carrysafe", "ColumnCarrySafe", "on an abort Lara goes onto the column's own floor", "on an abort Lara stays"},
    {"mr.cam", "SolveCam", "Solve plays the own camera (one path, mr.camkind)", "no own camera"},
    {"mr.shake", "Shake", "shaky: the camera shakes while the column moves (any camera kind)", "no shake"},
    {"mr.shakefade", "ShakeFade", "the shake fades out at the end", "full shake to the end"},
    {"mr.camback", "CamBackToGame", "back to the game camera after the path", "the camera stays (photo.off = back)"},
    {"mr.log", "Log", "[MachineRoom] lines", "only refusals and errors"},
    {"mr.guard", "GuardH4x", "after Solve the column's entry 2 is blocked while it is up (uber.hold 11688 block 2)",
     "no block (a later third switch would send entry 2 at idle_three = h4x)"},
    {"mr.carrypredict", "CarryPredict", "carry one frame ahead (the column's last step added)",
     "carry on the bone as read (one frame behind, up to ~29 u)"},
    {"mr.clean", "CleanCapture", "clean capture: view.clean while Solve runs (nothing of TruMenu in the picture), as before "
     "afterwards", "TruMenu's overlays stay as set"},
};
volatile LONG g_mrB[kBoolN];
bool g_mrGuardOn = false;                     // our uber.hold 11688 block 2 is in
enum MrNumId { kNCarryOff, kNCarryRadius, kNCarryLogMs, kNPlateOff, kNFloorOff, kNOtherHold, kNSolveCpId, kNCamR0, kNCamR1,
               kNCamH0, kNCamH1, kNCamTurns, kNCircleR, kNCircleH, kNCircleTurns, kNCamLookZ, kNCamSec, kNCamFov0, kNCamFov1,
               kNCamFrom, kNShakeAmp, kNShakeHz, kNShakeFadeS, kNCamBackMs,
               // 0.23.79 (MRB2)
               kNCamKind, kNCircleFrom, kNTowerR, kNTowerH, kNTowerTurns, kNTowerFrom, kNLiftR, kNLiftH, kNLiftTurns,
               kNLiftFrom, kNCamFloor, kNLandHold, kNumN };
// 0.23.79 (MRB2): the four camera kinds (mr.camkind; names from the owner 13.12. 00:5x)
enum MrCamKind { kCkCorkscrew = 0, kCkCircle, kCkTower, kCkLift, kCkN };
const char *const kMrKindEn[kCkN] = {"corkscrew", "circle above", "tower", "elevator"};
const char *const kMrKindDe[kCkN] = {"Korkenzieher", "Kreis oben", "Turm", "Fahrstuhl"};
struct MrNumDef { const char *id, *key; float min, max; const char *what; };
const MrNumDef kMrNums[kNumN] = {
    {"mr.carryoff", "ColumnCarryOffset", 0.0f, 500.0f, "carry: Lara's feet above the plate (units)"},
    {"mr.carryradius", "ColumnCarryRadius", 100.0f, 6000.0f, "carry: start radius around the axis (units)"},
    {"mr.carrylogms", "ColumnCarryLogMs", 0.0f, 10000.0f, "carry: a line every n ms (0 = start / end only)"},
    {"mr.plateoff", "PlateOffset", 1000.0f, 30000.0f, "top plate = column bone 1 + this (units)"},
    {"mr.flooroff", "FloorOffset", 1000.0f, 30000.0f, "column floor = column bone 1 + this (units)"},
    {"mr.otherhold", "OtherHoldS", 5.0f, 120.0f, "mr.norideall: a held checkpoint is set again after n s"},
    {"mr.solvecpid", "SolveCheckpointId", 1.0f, 99999.0f, "Solve: the checkpoint intro set at the end"},
    {"mr.camr0", "CamRadius0", 100.0f, 20000.0f, "spiral: radius at the start (units)"},
    {"mr.camr1", "CamRadius1", 100.0f, 20000.0f, "spiral: radius at the end (units)"},
    {"mr.camh0", "CamHeight0", -20000.0f, 20000.0f, "spiral: height above Lara at the start (units)"},
    {"mr.camh1", "CamHeight1", -20000.0f, 20000.0f, "spiral: height above Lara at the end (units)"},
    {"mr.camturns", "CamTurns", -20.0f, 20.0f, "spiral: turns (minus = the other way)"},
    {"mr.circler", "CircleRadius", 100.0f, 20000.0f, "circle: radius (units)"},
    {"mr.circleh", "CircleHeight", -20000.0f, 20000.0f, "circle: height above Lara (units)"},
    {"mr.circleturns", "CircleTurns", -20.0f, 20.0f, "circle: turns (minus = the other way)"},
    {"mr.camlookz", "CamLookZ", -5000.0f, 5000.0f, "camera: looks at Lara + this height (units)"},
    {"mr.camsec", "CamSeconds", 5.0f, 300.0f, "camera: path seconds for the whole ride (0 -> 3)"},
    {"mr.camfov0", "CamFov0", 0.0f, 150.0f, "camera: FOV at the start (degrees, 0 = the game's)"},
    {"mr.camfov1", "CamFov1", 0.0f, 150.0f, "camera: FOV at the end (degrees, 0 = the game's)"},
    {"mr.camfrom", "CamFromDeg", -1.0f, 360.0f, "camera: start bearing around the axis (-1 = the camera's now)"},
    {"mr.shakeamp", "ShakeAmp", 0.0f, 500.0f, "shake: strength (units, 20 = 1 deg)"},
    {"mr.shakehz", "ShakeHz", 0.1f, 30.0f, "shake: frequency (Hz)"},
    {"mr.shakefades", "ShakeFadeS", 0.0f, 60.0f, "shake: fades out over the last n s"},
    {"mr.cambackms", "CamBackMs", 0.0f, 30000.0f, "camera: back to the game camera n ms after the path"},
    {"mr.camkind", "CamKind", 0.0f, 3.0f, "camera: 0 corkscrew, 1 circle above, 2 tower, 3 elevator"},
    {"mr.circlefrom", "CircleFromDeg", -1.0f, 360.0f, "circle: start bearing (-1 = the camera's now)"},
    {"mr.towerr", "TowerRadius", 10.0f, 20000.0f, "tower: distance from the column's axis (units)"},
    {"mr.towerh", "TowerHeight", -5000.0f, 40000.0f, "tower: height above the start plate (units)"},
    {"mr.towerturns", "TowerTurns", -20.0f, 20.0f, "tower: turns (0 = fixed; else 0.1 .. 20)"},
    {"mr.towerfrom", "TowerFromDeg", -1.0f, 360.0f, "tower: bearing around the axis (-1 = the camera's now)"},
    {"mr.liftr", "LiftRadius", 10.0f, 20000.0f, "elevator: distance from the column's axis (units)"},
    {"mr.lifth", "LiftHeight", -5000.0f, 5000.0f, "elevator: height above Lara on the plate (units)"},
    {"mr.liftturns", "LiftTurns", -20.0f, 20.0f, "elevator: turns (0 = fixed; else 0.1 .. 20)"},
    {"mr.liftfrom", "LiftFromDeg", -1.0f, 360.0f, "elevator: start bearing (-1 = the camera's now)"},
    {"mr.camfloor", "CamFloor", -5000.0f, 5000.0f, "camera: never below the start plate + this (units)"},
    {"mr.landhold", "LandHoldS", 0.0f, 5.0f, "landing: Lara exactly on the plate for n s, then flight off"},
};
float g_mrN[kNumN];
char g_mrParts[400] = "";                     // [MachineRoom] SolvePartsList "intro:entry ..."

// ---- state (game thread unless said otherwise) ----
bool g_mrOk = false, g_mrFailed = false, g_mrStarted = false;
char g_mrWhy[120] = "not started";
double g_mrClock = 0.0;                       // seconds of running game frames (gameTick only: a pause does not count)
DWORD g_mrTickAt = 0;
volatile LONG g_mrReposting = 0;              // our own INSTANCE_Post 0x196: the hold lets it through
bool g_mrSkipOn = false;                      // module Camera's cam.skiprides (read once a second)
double g_mrSkipAt = -10.0;
DWORD g_mrFc = 0;
bool g_mrFcSeen = false;
LONG g_mrHolds = 0, g_mrSets = 0, g_mrHidden = 0, g_mrStageCalls = 0;
char g_mrLast[240] = "none yet";
bool g_mrRoom = false;                        // dlc2_machine_room is loaded (read once a second)
double g_mrRoomAt = -10.0;
char g_mrState[2][1200] = {"not read yet (module MachineRoom: no game frame yet)", ""};   // mr.state: two buffers, the
volatile LONG g_mrStateCur = 0;               // game thread writes the other one twice a second, the bar copies the current
double g_mrStateAt = -10.0;

void MrNote(int level, const char *text) {
    strncpy_s(g_mrLast, sizeof(g_mrLast), text, _TRUNCATE);
    if (level == 0 || g_mrB[kBLog]) Log(level, "[MachineRoom] %s", text);
}
DWORD MrD(DWORD a) {
    DWORD v = 0;
    return a && ReadDword(a, &v) ? v : 0;
}
bool MrF(DWORD a, float *v) {
    DWORD w = 0;
    if (!a || !ReadDword(a, &w)) return false;
    memcpy(v, &w, 4);
    return _finite(*v) != 0;
}
float MrDist2(const float *a, const float *b) { return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1])); }

// ---- uber / multibody reads (the TruLink 0.5 decoders, TruLinkObj.h; checked rows above) ----
DWORD MrSlotU(DWORD inst) {
    if (inst < 0x10000) return 0;
    const DWORD p = MrD(inst + 0x2d0), a = p ? MrD(p) : 0;
    return a ? MrD(a + 0x2ec) : 0;
}
DWORD MrUber(DWORD inst) {
    const DWORD u = MrSlotU(inst);
    return u >= 0x10 && MrD(u - 0x10 + 0x70) == kMrUberMagic ? u - 0x10 : 0;
}
bool MrIsMulti(DWORD x) {
    const DWORD vt = MrD(x);
    return x && MrD(x + 0x54) == kMrMultiMagic && (vt == kMrMultiVt || vt == kMrMultiVtSub);
}
DWORD MrMultiOf(DWORD inst) {
    const DWORD u = MrSlotU(inst);
    if (u >= 4 && MrIsMulti(u - 4)) return u - 4;
    const DWORD b = MrUber(inst), bx = b ? MrD(b + 0x7c) : 0;
    return MrIsMulti(bx) ? bx : 0;
}
DWORD MrLinkInst(DWORD x, int i) {
    const DWORD count = MrD(x + 0x70);
    if (i < 0 || count > 64 || static_cast<DWORD>(i) >= count) return 0;
    const DWORD h = MrD(x + 0x6c) + 8u * static_cast<DWORD>(i), inst = MrD(h);
    return inst && MrD(inst + 0x44) == MrD(h + 4) ? inst : 0;
}
void MrNodeName(DWORD b, LONG k, char *o, size_t n) {
    const DWORD desc = MrD(b + 0x78), count = desc ? MrD(desc + 4) : 0, nodes = desc ? MrD(desc + 8) : 0;
    if (!nodes || k < 0 || count > 64 || static_cast<DWORD>(k) >= count ||
        !ReadString(MrD(nodes + 28u * static_cast<DWORD>(k) + 8), o, n))
        Out(o, n, "%s", k < 0 ? "-" : "?");
}
int MrCmdCount(DWORD x) {
    const DWORD inst = MrD(x + 0x58), od = inst ? MrD(inst + 0x50) : 0, c = od ? MrD(od + 0x10) : 0;
    return c <= 64 ? static_cast<int>(c) : 0;
}
typedef void(__thiscall *MrCmdFn)(void *x, int n);
bool MrCmdExec(DWORD x, int n) {
    if (!MrIsMulti(x) || MrD(MrD(x) + 4) != kMrCmdExec || n < 0 || n >= MrCmdCount(x)) return false;
    __try {
        reinterpret_cast<MrCmdFn>(kMrCmdExec)(reinterpret_cast<void *>(x), n);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        return false;
    }
    return true;
}

// ---- the column: three links, their nodes, bone 1 of link 0 ----
struct MrCol {
    bool ok, rest, same, boneOk;
    int links, stage;                         // stage: 0 .. 3 = initial .. idle_three on every link at rest, else -1
    DWORD x, inst[3];
    char node[3][24];
    float axis[3], bone, boneAll[3];
};
DWORD g_mrColInst = 0, g_mrColX = 0;
double g_mrColFind = -10.0;
bool MrBone1(DWORD inst, float *z) {           // bone 1 translation z: [inst+0x90] + 0x40, +0x38 (COL1 4.1)
    const DWORD mats = MrD(inst + 0x90);
    float p[3];
    if (mats < 0x10000 || !MrF(mats + 0x70, &p[0]) || !MrF(mats + 0x74, &p[1]) || !MrF(mats + 0x78, &p[2])) return false;
    float o[3];
    if (!MrF(inst + 0x20, &o[0]) || !MrF(inst + 0x24, &o[1]) || !MrF(inst + 0x28, &o[2])) return false;
    if (fabsf(p[0] - o[0]) > 20000.0f || fabsf(p[1] - o[1]) > 20000.0f || fabsf(p[2] - o[2]) > 60000.0f) return false;
    *z = p[2];
    return true;
}
bool MrColRead(MrCol *c) {
    memset(c, 0, sizeof(*c));
    c->stage = -1;
    if (!(g_mrColX && MrIsMulti(g_mrColX) && MrD(g_mrColInst + 0x58) == static_cast<DWORD>(kMrColumn) &&
          MrMultiOf(g_mrColInst) == g_mrColX)) {
        g_mrColX = 0;
        if (g_mrClock - g_mrColFind < 1.0 && g_mrColFind >= 0.0) return false;   // the list walk once a second at most
        g_mrColFind = g_mrClock;
        g_mrColInst = TmIntroInst(kMrColumn);
        g_mrColX = g_mrColInst ? MrMultiOf(g_mrColInst) : 0;
        if (!g_mrColX) return false;
    }
    c->x = g_mrColX;
    const DWORD count = MrD(c->x + 0x70);
    c->links = count < 3 ? static_cast<int>(count) : 3;
    if (c->links < 1) return false;
    c->rest = c->same = true;
    for (int i = 0; i < c->links; ++i) {
        c->inst[i] = MrLinkInst(c->x, i);
        const DWORD b = c->inst[i] ? MrUber(c->inst[i]) : 0;
        if (!b) return false;
        MrNodeName(b, static_cast<LONG>(MrD(b + 0x84)), c->node[i], sizeof(c->node[i]));
        if (MrD(b + 0x80)) c->rest = false;
        if (i && strcmp(c->node[i], c->node[0])) c->same = false;
        if (!MrBone1(c->inst[i], &c->boneAll[i])) c->boneAll[i] = 0.0f;
    }
    c->ok = true;
    for (int s = 0; s < 4 && c->rest && c->same; ++s)
        if (!strcmp(c->node[0], kMrNodes[s])) c->stage = s;
    c->boneOk = MrBone1(c->inst[0], &c->bone);
    c->axis[2] = 0.0f;
    MrF(c->inst[0] + 0x20, &c->axis[0]);
    MrF(c->inst[0] + 0x24, &c->axis[1]);
    MrF(c->inst[0] + 0x28, &c->axis[2]);
    return true;
}
float MrPlate(const MrCol &c) { return c.bone + g_mrN[kNPlateOff]; }
void MrNodesText(const MrCol &c, char *o, size_t n) {
    if (!c.ok) { Out(o, n, "column not readable"); return; }
    Out(o, n, "%s/%s/%s%s", c.node[0], c.links > 1 ? c.node[1] : "-", c.links > 2 ? c.node[2] : "-", c.rest ? "" : " (moving)");
}
bool MrColCmd(int entry, const char *why) {
    MrCol c;
    char nodes[96];
    MrColRead(&c);
    MrNodesText(c, nodes, sizeof(nodes));
    const bool ok = c.ok && MrCmdExec(c.x, entry);
    char line[240];
    Out(line, sizeof(line), "column entry %d %s (%s) - nodes before %s", entry, ok ? "sent" : "NOT sent (X / command table)",
        why, nodes);
    MrNote(ok ? 1 : 0, line);
    return ok;
}

// ---- Lara ----
bool MrLaraAlive() {
    const DWORD ps = PlayerState();
    float health = 0.0f;
    return ps && MrF(ps + 0x628, &health) && health > 0.0f;
}
bool MrLaraInRoom() {
    char unit[48];
    TmLaraUnit(unit, sizeof(unit));
    return !_stricmp(unit, kMrUnit);
}
bool MrFlight(bool on, char *res, size_t n) { return ItemRunNow("cheat.flight", on ? "1" : "0 ifon", res, n); }

// ---- script calls: 0x575fb0 (entry of vt at the object's level) + 0x57b380 (call, argc DataValues) ----
typedef DWORD(__thiscall *MrFindFn)(void *so, DWORD level, DWORD vt);
typedef unsigned char(__thiscall *MrCallFn)(void *so, DWORD entry, DWORD argc, DWORD argv, DWORD result);
typedef void(__cdecl *MrPostFn)(DWORD inst, DWORD msg, DWORD data);
bool MrCallVt(DWORD so, WORD vt, DWORD argc, DWORD *argv, char *err, size_t n) {
    const DWORD data = MrD(so + 0xc);
    BYTE level = 0;
    DWORD cand[8], entry = 0;
    if (!PullOk()) { Out(err, n, "script call 0x575fb0 / 0x57b380 byte checks failed"); return false; }
    if (!data || !ReadByte(data, &level)) { Out(err, n, "no instance data"); return false; }
    const int cn = SpVtEntries(so, vt, cand, 8);
    __try {
        entry = reinterpret_cast<MrFindFn>(kMrFind)(reinterpret_cast<void *>(so), level, vt);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        Out(err, n, "exception in 0x575fb0 (vt %u)", vt);
        return false;
    }
    bool known = false;
    for (int i = 0; i < cn; ++i) known = known || cand[i] == entry;
    if (!known) { Out(err, n, "vt %u entry 0x%08lx is none of the chain's %d vt-%u functions", vt, entry, cn, vt); return false; }
    __try {
        reinterpret_cast<MrCallFn>(kMrCall)(reinterpret_cast<void *>(so), entry, argc, reinterpret_cast<DWORD>(argv), 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        Out(err, n, "exception in 0x57b380 (vt %u entry 0x%08lx)", vt, entry);
        return false;
    }
    return true;
}
bool MrChainHas(DWORD so, DWORD base) {      // the script class chain of so holds the runtime ScriptType base
    DWORD type = MrD(so + 8);
    for (int depth = 0; type && depth < 16; ++depth) {
        if (MrD(type) != kMrScriptTypeVt) return false;
        if (type == base) return true;
        const DWORD root = MrD(type + 8);
        if (!root) return false;
        type = MrD(root + 0x18);
    }
    return false;
}
int MrVtCount(DWORD so, WORD vt) {
    DWORD e[8];
    return SpVtEntries(so, vt, e, 8);
}

// ---- Stages: unit script 25393 (stream unit entry +0xc8), stickyint +192, f7 = vt 28 ----
DWORD MrUnitScript() {
    for (DWORD e = kMrUnits; e < kMrUnitsEnd; e += kMrUnitSize) {
        BYTE st = 0;
        char u[64];
        if (!ReadByte(e + 4, &st) || st != 2 || !ReadString(e + 0xc, u, sizeof(u)) || _stricmp(u, kMrUnit)) continue;
        const DWORD so = MrD(e + 0xc8), type = so ? MrD(so + 8) : 0;
        return type && MrD(type) == kMrScriptTypeVt && MrD(so + 0xc) ? so : 0;
    }
    return 0;
}
// the stickyint member {+0 owner, +4 key, +6 kind, +8 store, +0xc index} -> the int store's value (-1 = not readable)
LONG MrStageRead(DWORD so) {
    const DWORD m = so ? MrD(so + 0xc) + kMrStageMember : 0, impl = MrD(kMrStickyImpl), store = m ? MrD(m + 8) : 0;
    if (!m || !impl || !store || store != MrD(impl)) return -1;
    const DWORD idx = MrD(m + 0xc), base = MrD(store + 0x18), size = MrD(store + 0x1c);
    DWORD v = 0;
    if (!base || idx * 4 >= size || !ReadDword(base + idx * 4, &v)) return -1;
    return static_cast<LONG>(v);
}
bool MrStageSet(int k, const char *why) {
    const DWORD so = MrUnitScript();
    char err[160] = "", line[260];
    if (!so) {
        Out(line, sizeof(line), "stage %d NOT set (%s): unit script of %s not found (unit not loaded?)", k, why, kMrUnit);
        MrNote(0, line);
        return false;
    }
    const bool typed = MrD(so + 8) == S5ScriptObject(kMrUnitScript);
    const LONG before = MrStageRead(so);
    DWORD arg = static_cast<DWORD>(k);
    const bool ok = MrCallVt(so, kMrStageVt, 1, &arg, err, sizeof(err));
    const LONG after = MrStageRead(so);
    InterlockedIncrement(&g_mrStageCalls);
    Out(line, sizeof(line), "stage %d -> unit %lu f7 (vt %u) %s (%s): sticky +%lu %ld -> %ld%s", k, kMrUnitScript, kMrStageVt,
        ok ? "called" : err, why, kMrStageMember, before, after, typed ? "" : " (script type not the resident 25393 - unit copy)");
    MrNote(ok && after == k ? 1 : 0, line);
    return ok;
}

// ---- Hold: the step table, the held checkpoint ----
struct MrStepRun { bool open; double at; char how[32]; };
MrStepRun g_mrStep[kMrStepN];
struct MrHeld { bool on, generic; char unit[64]; DWORD cp; double at, release, lastTry; int step, tries; };
MrHeld g_mrHeld = {};
double g_mrGenericUntil = -1.0;
int MrStepOfRide(LONG intro) {
    for (int i = 0; i < kMrStepN; ++i)
        if (kMrSteps[i].ride == intro) return i;
    return -1;
}
int MrFirstOpen() {
    for (int i = 0; i < kMrStepN; ++i)
        if (g_mrStep[i].open) return i;
    return -1;
}
void MrStepOpen(int i, const char *how) {
    const MrStepDef &d = kMrSteps[i];
    g_mrStep[i].open = true;
    g_mrStep[i].at = g_mrClock;
    strncpy_s(g_mrStep[i].how, sizeof(g_mrStep[i].how), how, _TRUNCATE);
    MrCol c;
    char nodes[96], line[260];
    MrColRead(&c);
    MrNodesText(c, nodes, sizeof(nodes));
    Out(line, sizeof(line), "step %d open: ride %ld %s (%s), dispatcher %ld, column %s -> %s, done after %.1f s; checkpoints "
        "of %s held until then (CheckpointHold %ld)", i + 1, d.ride, how, d.what, d.dispatcher, nodes, kMrNodes[d.node],
        d.doneS, kMrUnit, g_mrB[kBCpHold]);
    MrNote(1, line);
}
// the core's gate K (inside the checkpoint handler, game thread): true = no snapshot now
bool MrHoldAsk(const char *unit, DWORD cp) {
    if (g_mrReposting || !g_mrOk || !g_mrB[kBCpHold]) return false;
    const int step = MrFirstOpen();
    const bool room = unit && !_stricmp(unit, kMrUnit), generic = g_mrClock < g_mrGenericUntil;
    if (!(step >= 0 && room) && !generic) return false;
    MrCol c;
    char nodes[96], line[300];
    MrColRead(&c);
    MrNodesText(c, nodes, sizeof(nodes));
    const bool again = g_mrHeld.on;
    g_mrHeld.on = true;
    g_mrHeld.generic = !(step >= 0 && room);
    strncpy_s(g_mrHeld.unit, sizeof(g_mrHeld.unit), unit ? unit : "", _TRUNCATE);
    g_mrHeld.cp = cp;
    g_mrHeld.at = g_mrClock;
    g_mrHeld.release = g_mrHeld.generic ? g_mrClock + g_mrN[kNOtherHold] : 0.0;
    g_mrHeld.lastTry = -10.0;
    g_mrHeld.step = step;
    g_mrHeld.tries = 0;
    InterlockedIncrement(&g_mrHolds);
    if (g_mrHeld.generic)
        Out(line, sizeof(line), "checkpoint %s %lu held (right after a hidden ride, mr.norideall): SAVE_SaveGame(0) left out, "
            "set again in %.0f s%s", unit, cp, g_mrN[kNOtherHold], again ? "; replaces the one held before" : "");
    else
        Out(line, sizeof(line), "checkpoint %lu held (step %d open: column %s, %.1f s): SAVE_SaveGame(0) left out - the snapshot "
            "stays on the checkpoint before (a death redoes the step)%s", cp, step + 1, nodes, g_mrClock - g_mrStep[step].at,
            again ? "; replaces the one held before" : "");
    MrNote(1, line);
    return true;
}
bool MrPostCp(DWORD inst, DWORD cp, const char *what) {
    bool fault = false;
    InterlockedExchange(&g_mrReposting, 1);
    __try {
        reinterpret_cast<MrPostFn>(kMrPost)(inst, 0x196, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        fault = true;
    }
    InterlockedExchange(&g_mrReposting, 0);
    const DWORD snap = MrD(kMrSnapPtr);
    char unit[64] = "", line[300];
    const DWORD id = snap ? MrD(snap + 0x90) : 0;
    if (snap) ReadString(snap + 0x10, unit, sizeof(unit));
    const bool took = !fault && id == cp;
    if (took) InterlockedIncrement(&g_mrSets);
    Out(line, sizeof(line), "checkpoint %lu %s: INSTANCE_Post(0x%08lx, 0x196, 1)%s - snapshot record now %s %lu (%s)", cp, what,
        inst, fault ? " FAULTED (caught)" : "", unit[0] ? unit : "-", id, took ? "taken" : "NOT taken");
    MrNote(took ? 1 : 0, line);
    return took;
}
void MrHeldClear() { g_mrHeld = {}; }
void MrHeldTick() {
    if (!g_mrHeld.on) return;
    if (!g_mrHeld.generic && MrFirstOpen() >= 0) return;
    if (g_mrHeld.generic && g_mrClock < g_mrHeld.release) return;
    char line[260], why[120] = "";
    if (g_mrB[kBCpDrop]) {
        Out(line, sizeof(line), "checkpoint %lu dropped (CheckpointDrop 1): not set again - the snapshot stays on the one "
            "before, a death redoes the step", g_mrHeld.cp);
        MrNote(1, line);
        MrHeldClear();
        return;
    }
    if (g_mrClock - g_mrHeld.lastTry < 1.0) return;
    g_mrHeld.lastTry = g_mrClock;
    DWORD inst = 0, state = 0;
    char unit[64] = "";
    if (!MrLaraAlive()) Out(why, sizeof(why), "Lara is not alive");
    else if (CinematicNow()) Out(why, sizeof(why), "a cinematic plays");
    else if (TmLevelChange(why, sizeof(why))) strncat_s(why, sizeof(why), " (level change)", _TRUNCATE);
    else if (!ReadDword(kMainState, &state) || state != 1) Out(why, sizeof(why), "main state %lu (not in play)", state);
    else if (!(inst = TmIntroInst(static_cast<LONG>(g_mrHeld.cp)))) Out(why, sizeof(why), "checkpoint instance not loaded");
    else {
        TmInstUnit(inst, unit, sizeof(unit));
        if (_stricmp(unit, g_mrHeld.unit)) Out(why, sizeof(why), "instance in unit %s, record unit %s", unit, g_mrHeld.unit);
    }
    if (why[0]) {
        ++g_mrHeld.tries;
        if (g_mrHeld.tries == 1 || g_mrHeld.tries % 10 == 0) {
            Out(line, sizeof(line), "checkpoint %lu waits to be set again (try %d): %s", g_mrHeld.cp, g_mrHeld.tries, why);
            MrNote(1, line);
        }
        if (g_mrHeld.tries >= 120) {
            Out(line, sizeof(line), "checkpoint %lu NOT set again after 120 tries (%s) - dropped", g_mrHeld.cp, why);
            MrNote(0, line);
            MrHeldClear();
        }
        return;
    }
    char what[64];
    if (g_mrHeld.generic) Out(what, sizeof(what), "set again after the hidden ride (%.0f s)", g_mrN[kNOtherHold]);
    else Out(what, sizeof(what), "set again after step %d", g_mrHeld.step + 1);
    MrPostCp(inst, g_mrHeld.cp, what);
    MrHeldClear();
}
void MrStepTick() {
    MrCol c;
    bool read = false;
    for (int i = 0; i < kMrStepN; ++i) {
        if (!g_mrStep[i].open) continue;
        if (!read) { MrColRead(&c); read = true; }
        const MrStepDef &d = kMrSteps[i];
        const double el = g_mrClock - g_mrStep[i].at;
        char nodes[96], line[260];
        MrNodesText(c, nodes, sizeof(nodes));
        if (el >= d.doneS && c.ok && c.stage == d.node) {
            g_mrStep[i].open = false;
            Out(line, sizeof(line), "step %d done after %.1f s: column %s, dispatcher %ld's commands over", i + 1, el, nodes,
                d.dispatcher);
            MrNote(1, line);
            continue;
        }
        if (el < 60.0) continue;
        g_mrStep[i].open = false;
        Out(line, sizeof(line), "step %d NOT done after 60 s (column %s, wanted %s)%s", i + 1, nodes, kMrNodes[d.node],
            g_mrHeld.on && !g_mrHeld.generic ? " - the held checkpoint is dropped (not set again)" : "");
        MrNote(0, line);
        if (g_mrHeld.on && !g_mrHeld.generic && MrFirstOpen() < 0) MrHeldClear();
    }
}

// ---- Rides: the hook at gamebase f52 / f53 ----
typedef DWORD(__cdecl *MrNativeFn)(DWORD self, DWORD argc, DWORD *args);
struct MrHook { DWORD at; MrNativeFn tramp; BYTE jmp[6]; bool on; };
MrHook g_mrHook[2] = {{kMrF52, nullptr, {0}, false}, {kMrF53, nullptr, {0}, false}};
bool g_mrHookTried = false, g_mrHookFailed = false;
char g_mrHookWhy[96] = "not placed (no part needs it)";
struct MrHid {
    int phase;                               // 0 none, 1 switch left out (vt 60 next frame), 2 vt 60 posted
    DWORD so, data;
    LONG intro;
    double at, postAt;
    bool back, forced;
    int zeroTicks;
    char unit[48];
};
MrHid g_mrHid = {};
struct MrWarp { LONG intro; double until; float last[3]; bool have; };
MrWarp g_mrWarp = {};
bool MrRideStart(int which, DWORD self) {
    const DWORD base = S5ScriptObject(kMrRevealScript), data = MrD(self + 0xc);
    BYTE run = 0;
    if (!base || !data || !ReadByte(data + kMrRunning, &run) || run != 1 || !MrChainHas(self, base)) {
        static DWORD lastSelf = 0;           // 0.23.84 (CTL2 point 8): one line per script object
        if (self != lastSelf) {
            lastSelf = self;
            Log(1, "[Camera] camera mode 8 (gamebase f%d) by script object 0x%08lx left alone: not a running reveal_object "
                   "(3586) ride (%s)", which ? 53 : 52, self, !base ? "3586 not resident" : !data ? "no data" : run != 1 ?
                   "+41 not 1" : "class chain without 3586");
        }
        return false;
    }
    const DWORD owner = MrD(self + 0x20);
    const LONG intro = owner && MrD(owner + 0x60) == self ? static_cast<LONG>(MrD(owner + 0x58)) : 0;
    char unit[48] = "", why[160] = "", line[300];
    if (owner) TmInstUnit(owner, unit, sizeof(unit));
    const bool room = !_stricmp(unit, kMrUnit);
    const int step = MrStepOfRide(intro);
    bool hide = g_mrB[kBNoRideAll] || (g_mrB[kBNoRide] && room);
    if (hide && MrVtCount(self, kMrKeyVt) > 1) Out(why, sizeof(why), "it answers spline key events itself (own vt 61)");
    else if (hide && g_mrHid.phase) Out(why, sizeof(why), "ride %ld is still ending", g_mrHid.intro);
    else if (hide && !PullOk()) Out(why, sizeof(why), "script call 0x575fb0 / 0x57b380 byte checks failed");
    if (why[0]) {
        hide = false;
        Out(line, sizeof(line), "ride %ld (unit %s) shown: %s", intro, unit[0] ? unit : "-", why);
        Log(1, "[Camera] %s", line);
    }
    const bool skipped = !hide && g_mrSkipOn && run == 1;
    if (step >= 0 && (hide || skipped)) MrStepOpen(step, hide ? "never shown" : "skipped by cam.skiprides");
    if (hide && step < 0 && !room) g_mrGenericUntil = g_mrClock + 2.0;
    // 0.23.84 (CTL2 point 8, live 2026-12-13 12:05:09 "start reveal" in dlc2_goo_room, a 17 s ride, no [Camera] line): a
    // ride this hook does not hide got no line before - one line now with the reason (cam.skiprides, module Camera, ends
    // it later from its game tick when SkipRides is on)
    if (!hide && !why[0]) {
        Out(line, sizeof(line), "ride %ld (unit %s) left alone: %s; cam.skiprides %d%s", intro, unit[0] ? unit : "-",
            !room ? "not dlc2_machine_room and mr.norideall 0" : "mr.noride 0", g_mrSkipOn ? 1 : 0,
            g_mrSkipOn ? " (module Camera skips it from its game tick)" : " - it plays in full (mr.norideall 1 or "
            "cam.skiprides 1 would end it)");
        Log(1, "[Camera] %s", line);
    }
    if (!hide) return false;
    g_mrHid = {};
    g_mrHid.phase = 1;
    g_mrHid.so = self;
    g_mrHid.data = data;
    g_mrHid.intro = intro;
    g_mrHid.at = g_mrClock;
    strncpy_s(g_mrHid.unit, sizeof(g_mrHid.unit), unit, _TRUNCATE);
    InterlockedIncrement(&g_mrHidden);
    Out(line, sizeof(line), "ride %ld (unit %s, end hook %s) never shown: camera switch (gamebase f%d mode 8) left out - vt %u "
        "to the ride on the next game frame", intro, unit[0] ? unit : "-", MrVtCount(self, 64) > 1 ? "vt64" : "none",
        which ? 53 : 52, kMrEndVt);
    if (g_mrB[kBLog]) Log(1, "[Camera] %s", line);
    return true;
}
bool MrRideBack(DWORD self) {
    if (!g_mrHid.phase || self != g_mrHid.so) return false;
    g_mrHid.back = true;                     // f8's switch back (mode 1) of the hidden ride: there was no switch
    return true;
}
DWORD MrModeCall(int which, DWORD self, DWORD argc, DWORD *args) {
    DWORD mode = 0;
    if (args && ReadDword(reinterpret_cast<DWORD>(args), &mode)) {
        if (mode == 8 && MrRideStart(which, self)) return 0;
        if (mode == 1 && MrRideBack(self)) return 0;
    }
    return g_mrHook[which].tramp(self, argc, args);
}
DWORD __cdecl MrF52Hook(DWORD self, DWORD argc, DWORD *args) { return MrModeCall(0, self, argc, args); }
DWORD __cdecl MrF53Hook(DWORD self, DWORD argc, DWORD *args) { return MrModeCall(1, self, argc, args); }
bool MrHookPlace(MrHook &h, DWORD fn) {
    BYTE now[6] = {};
    for (int i = 0; i < 6; ++i)
        if (!ReadByte(h.at + i, &now[i])) now[i] = 0;
    if (memcmp(now, kMrModeOrig, 6) != 0) {
        Out(g_mrHookWhy, sizeof(g_mrHookWhy), "0x%08lx already changed (%02x %02x %02x %02x %02x %02x)", h.at, now[0], now[1],
            now[2], now[3], now[4], now[5]);
        return false;
    }
    BYTE *t = static_cast<BYTE *>(VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!t) { Out(g_mrHookWhy, sizeof(g_mrHookWhy), "no trampoline memory"); return false; }
    memcpy(t, kMrModeOrig, 6);
    t[6] = 0xe9;
    const DWORD back = (h.at + 6) - (reinterpret_cast<DWORD>(t) + 11);
    memcpy(t + 7, &back, 4);
    FlushInstructionCache(GetCurrentProcess(), t, 16);
    h.tramp = reinterpret_cast<MrNativeFn>(t);
    h.jmp[0] = 0xe9;
    const DWORD rel = fn - (h.at + 5);
    memcpy(h.jmp + 1, &rel, 4);
    h.jmp[5] = 0x90;
    h.on = WriteBytes(h.at, h.jmp, 6);
    if (!h.on) Out(g_mrHookWhy, sizeof(g_mrHookWhy), "write at 0x%08lx failed", h.at);
    return h.on;
}
void MrHookRemove(MrHook &h) {
    if (!h.on) return;
    BYTE now[6] = {};
    for (int i = 0; i < 6; ++i)
        if (!ReadByte(h.at + i, &now[i])) now[i] = 0;
    if (memcmp(now, h.jmp, 6) == 0) WriteBytes(h.at, kMrModeOrig, 6);
    h.on = false;
}
bool MrHookWanted() { return g_mrB[kBNoRide] || g_mrB[kBNoRideAll] || (g_mrB[kBCpHold] && g_mrSkipOn); }
void MrHookTick() {                           // game thread: placed once a part needs it, stays (it passes the rest on)
    if (g_mrHookTried || !g_mrOk || !MrHookWanted()) return;
    g_mrHookTried = true;
    const bool ok = MrHookPlace(g_mrHook[0], reinterpret_cast<DWORD>(&MrF52Hook)) &&
                    MrHookPlace(g_mrHook[1], reinterpret_cast<DWORD>(&MrF53Hook));
    if (!ok) {
        MrHookRemove(g_mrHook[0]);
        g_mrHookFailed = true;
        Log(0, "[MachineRoom] hook at gamebase f52 / f53 NOT placed: %s - mr.noride / step opening off", g_mrHookWhy);
        return;
    }
    Out(g_mrHookWhy, sizeof(g_mrHookWhy), "placed (0x798060 / 0x798080 -> TruMenu, 6 bytes each)");
    Log(1, "[MachineRoom] hook at gamebase f52 / f53 %s: NeverShowRides %ld, NeverShowAll %ld, CheckpointHold %ld, "
        "cam.skiprides %d", g_mrHookWhy, g_mrB[kBNoRide], g_mrB[kBNoRideAll], g_mrB[kBCpHold], g_mrSkipOn ? 1 : 0);
}
bool MrHidSame() { return MrD(g_mrHid.so + 0xc) == g_mrHid.data && g_mrHid.data; }
void MrWarpStart(LONG intro) {
    if (!g_mrB[kBWarpLog]) return;
    g_mrWarp = {};
    g_mrWarp.intro = intro;
    g_mrWarp.until = g_mrClock + 30.0;
    g_mrWarp.have = TmLaraPos(g_mrWarp.last);
}
void MrWarpTick() {
    if (!g_mrWarp.intro) return;
    if (g_mrClock > g_mrWarp.until) { g_mrWarp = {}; return; }
    float p[3];
    if (!TmLaraPos(p)) return;
    if (g_mrWarp.have) {
        const float dx = p[0] - g_mrWarp.last[0], dy = p[1] - g_mrWarp.last[1], dz = p[2] - g_mrWarp.last[2];
        const float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > 300.0f)
            Log(1, "[Camera] warp after hidden ride %ld: Lara %.0f %.0f %.0f -> %.0f %.0f %.0f (%.0f u) at +%.1f s", g_mrWarp.intro,
                g_mrWarp.last[0], g_mrWarp.last[1], g_mrWarp.last[2], p[0], p[1], p[2], d, 30.0 - (g_mrWarp.until - g_mrClock));
    }
    memcpy(g_mrWarp.last, p, sizeof(p));
    g_mrWarp.have = true;
}
void MrHidTick() {
    if (!g_mrHid.phase) return;
    char err[160] = "", line[300];
    if (!MrHidSame()) {
        Out(line, sizeof(line), "ride %ld: its script object is gone before the end was confirmed", g_mrHid.intro);
        Log(0, "[Camera] %s", line);
        Out(line, sizeof(line), "hidden ride %ld ended without f8 (script object gone)", g_mrHid.intro);
        TmControlBack(line);                 // 0.23.83 (CTL1): f8 would have given control back
        g_mrHid = {};
        return;
    }
    if (g_mrHid.phase == 1) {
        DWORD handle = 0;
        g_mrHid.postAt = g_mrClock;
        g_mrHid.phase = 2;
        if (MrCallVt(g_mrHid.so, kMrEndVt, 1, &handle, err, sizeof(err))) return;
        Out(line, sizeof(line), "ride %ld: vt %u NOT posted (%s) - vt %u next", g_mrHid.intro, kMrEndVt, err, kMrStopVt);
        Log(0, "[Camera] %s", line);
        g_mrHid.postAt = g_mrClock - 2.0;
        return;
    }
    BYTE run = 1;
    ReadByte(g_mrHid.data + kMrRunning, &run);
    const double el = g_mrClock - g_mrHid.at;
    if (run == 0 && (g_mrHid.back || ++g_mrHid.zeroTicks >= 3)) {
        Out(line, sizeof(line), "ride %ld never shown: camera switch (mode 8) left out, vt %u posted after %.0f ms - end hook "
            "vt64 ran (+41 0, switch back %s)%s", g_mrHid.intro, kMrEndVt, 1000.0 * (g_mrHid.postAt - g_mrHid.at),
            g_mrHid.back ? "left out as well" : "not called (+46 set)", g_mrHid.forced ? " after vt 65" : "");
        if (g_mrB[kBLog]) Log(1, "[Camera] %s", line);
        MrWarpStart(g_mrHid.intro);
        g_mrHid = {};
        return;
    }
    if (run && el > 2.0 && !g_mrHid.forced) {
        g_mrHid.forced = true;
        const bool ok = MrCallVt(g_mrHid.so, kMrStopVt, 0, nullptr, err, sizeof(err));
        Out(line, sizeof(line), "ride %ld: +41 still 1 after %.1f s - vt %u (StopRevealForced) %s", g_mrHid.intro, el, kMrStopVt,
            ok ? "posted" : err);
        Log(0, "[Camera] %s", line);
        return;
    }
    if (el < 5.0) return;
    Out(line, sizeof(line), "ride %ld NOT confirmed after %.1f s: +41 %u, switch back %s - end path not seen", g_mrHid.intro, el,
        run, g_mrHid.back ? "seen" : "not seen");
    Log(0, "[Camera] %s", line);
    Out(line, sizeof(line), "hidden ride %ld: f8 not seen after vt 60 / vt 65 and 5 s", g_mrHid.intro);
    TmControlBack(line);                     // 0.23.83 (CTL1): the last resort - f8 would have given control back
    g_mrHid = {};
}

// ---- Stages: the rule (column at rest -> its stage) ----
double g_mrStageAt = -10.0;
int g_mrStageTries = 0, g_mrStageKey = -1;
bool MrBusy();
void MrStageTick() {
    if (!g_mrB[kBStages] || g_mrClock - g_mrStageAt < 0.25 || MrBusy()) return;
    g_mrStageAt = g_mrClock;
    if (!TmUnitLoaded(kMrUnit)) return;
    MrCol c;
    if (!MrColRead(&c) || c.stage < 0) return;
    const DWORD so = MrUnitScript();
    const LONG s = so ? MrStageRead(so) : -1;
    if (s < 0 || s > 3 || s == c.stage) {    // 4 = the second visit: left alone
        if (s == c.stage) g_mrStageTries = 0;
        return;
    }
    const int key = c.stage * 8 + static_cast<int>(s);
    if (key != g_mrStageKey) { g_mrStageKey = key; g_mrStageTries = 0; }
    if (g_mrStageTries >= 3) return;
    if (++g_mrStageTries > 1 && g_mrClock - g_mrStageAt < 1.0) return;
    char why[96];
    Out(why, sizeof(why), "column at %s, the stage was %ld", kMrNodes[c.stage], s);
    MrStageSet(c.stage, why);
    g_mrStageAt = g_mrClock + 0.75;          // the next look in 1 s
    if (g_mrStageTries == 3 && MrStageRead(so) != c.stage)
        MrNote(0, "stage rule: three calls did not take - left alone until the column or the stage changes");
}

// ---- carry (COL1 way 2): Lara on the top plate every game frame ----
struct MrCarry {
    bool on, byUs, rel, solve, landing;
    double at, lastLog, stillSince, landAt;
    float relDz, lastBone, landZ;
    char why[40];
    // 0.23.79 (MRB2): step = the bone's last move per game frame (the prediction), settle = exact on the plate before
    // the landing, the fall watch's z range (the "small hop" of 0.23.78)
    float step, maxStep, landMin, landMax;
    DWORD lastFc;
    double settleAt;
};
MrCarry g_mrCarry = {};
bool g_mrColMoving = false;
float MrCarryTarget(const MrCol &c) {
    return g_mrCarry.rel ? c.bone + g_mrCarry.relDz : MrPlate(c) + g_mrN[kNCarryOff];
}
bool MrCarryStart(const char *why, bool solve, char *o, size_t n) {
    MrCol c;
    float lara[3];
    if (!MrColRead(&c) || !c.boneOk) { Out(o, n, "carry refused: column bone not readable"); return false; }
    if (!TmLaraPos(lara)) { Out(o, n, "carry refused: Lara not readable"); return false; }
    g_mrCarry = {};
    const float plate = MrPlate(c), want = plate + g_mrN[kNCarryOff], d = lara[2] - want, r = MrDist2(lara, c.axis);
    const char *check = "not verified (Lara is not on the plate)";
    if (fabsf(d) <= 60.0f && r <= g_mrN[kNCarryRadius]) {
        check = "offset fits";
    } else if (fabsf(d) <= 400.0f && r <= g_mrN[kNCarryRadius]) {
        g_mrCarry.rel = true;
        g_mrCarry.relDz = lara[2] - c.bone;
        check = "PLATE OFFSET DOES NOT FIT - Lara-relative (bone + her height now)";
    }
    char res[200] = "already on";
    if (g_mrB[kBCarryFlight] && !TmFlightOn()) {
        g_mrCarry.byUs = MrFlight(true, res, sizeof(res));
        if (!g_mrCarry.byUs) Log(0, "[MachineRoom] carry: flight refused (%s) - position only", res);
    }
    g_mrCarry.on = true;
    g_mrCarry.solve = solve;
    g_mrCarry.at = g_mrCarry.lastLog = g_mrClock;
    g_mrCarry.lastBone = c.bone;
    g_mrCarry.stillSince = -1.0;
    g_mrCarry.settleAt = -1.0;
    ReadDword(kMrFrameCounter, &g_mrCarry.lastFc);
    strncpy_s(g_mrCarry.why, sizeof(g_mrCarry.why), why, _TRUNCATE);
    char line[400];
    Out(line, sizeof(line), "carry start (%s): link 0 intro %lu bone1 z %.1f (links %.1f / %.1f / %.1f), plate %.1f, target %.1f, "
        "Lara %.0f %.0f %.0f r %.0f d %+.1f: %s; flight %s", why, MrD(c.inst[0] + 0x58), c.bone, c.boneAll[0], c.boneAll[1],
        c.boneAll[2], plate, MrCarryTarget(c), lara[0], lara[1], lara[2], r, d, check,
        g_mrCarry.byUs ? "on (by the module)" : TmFlightOn() ? "on (before)" : "off");
    MrNote(1, line);
    Out(o, n, "carry on (%s): %s", why, check);
    return true;
}
void MrCarryEnd(const char *line, int level) {
    char res[200];
    if (g_mrCarry.byUs) MrFlight(false, res, sizeof(res));
    MrNote(level, line);
    g_mrCarry = {};
}
// abort: Lara onto the column's own floor while it moves (no fall damage from 9.9 m), else she stays at rest
void MrCarryAbort(const char *reason, bool write) {
    if (!g_mrCarry.on) return;
    MrCol c;
    char line[300];
    const bool read = MrColRead(&c) && c.boneOk;
    float p[3];
    if (write && read && !c.rest && g_mrB[kBCarrySafe] && TmLaraPos(p)) {
        p[2] = c.bone + g_mrN[kNFloorOff] + 5.0f;
        TmLaraSet(p, "mr.carry abort");
        Out(line, sizeof(line), "carry abort (%s): Lara -> column floor %.1f (bone1 %.1f + %.1f + 5), flight %s", reason, p[2],
            c.bone, g_mrN[kNFloorOff], g_mrCarry.byUs ? "off" : "as it was");
    } else {
        if (write && read && c.rest && c.stage >= 0 && g_mrB[kBCarryStage]) MrStageSet(c.stage, "carry abort at rest");
        Out(line, sizeof(line), "carry abort (%s): Lara stays (%s), flight %s", reason, !write ? "no writes" : !read ? "column not "
            "readable" : c.rest ? "the column rests" : "CarrySafe 0", g_mrCarry.byUs ? "off" : "as it was");
    }
    MrCarryEnd(line, 1);
}
bool MrSolveLanding();
void MrCarryLand(const MrCol &c, float *p) {
    char line[300];
    if (g_mrB[kBCarryStage] && c.stage >= 0) {
        const DWORD so = MrUnitScript();
        if (MrStageRead(so) != c.stage) MrStageSet(c.stage, "carry: before the landing");
    }
    // 0.23.79 (MRB2, live 13.12. "at the end a small hop"): exactly on plate + offset (0.23.78: + 2, the flight went off
    // 9 u above the plate); the settle phase held her there for LandHoldS before
    p[2] = MrCarryTarget(c);
    TmLaraSet(p, "mr.carry land");
    char res[200];
    if (g_mrCarry.byUs) MrFlight(false, res, sizeof(res));
    g_mrCarry.byUs = false;
    g_mrCarry.landing = true;
    g_mrCarry.landAt = g_mrClock;
    g_mrCarry.landZ = p[2];
    g_mrCarry.landMin = g_mrCarry.landMax = 0.0f;
    Out(line, sizeof(line), "carry land: column %s, stage %d, Lara %.1f (plate %.1f + %.1f), held %.2f s exactly there, flight "
        "off - 1 s fall watch", kMrNodes[c.stage], c.stage, p[2], MrPlate(c), g_mrN[kNCarryOff], g_mrCarry.settleAt >= 0.0 ?
        g_mrClock - g_mrCarry.settleAt : 0.0);
    MrNote(1, line);
}
// 0.23.79 (MRB2): the bone's step of the last game frame (frame counter [0xe7f0ac] moved); live 13.12. 00:49: the carry
// lag dz was the column's motion of one frame (16.1 s: ~760 u/s, dz -28.9) - Lara is written before the world update
// moves the column, so the frame shows her one step low. Prediction = the last step added (clamped +-100 u).
void MrCarryStep(const MrCol &c) {
    DWORD fc = 0;
    if (!ReadDword(kMrFrameCounter, &fc) || fc == g_mrCarry.lastFc) return;   // a second tick in the same frame
    const float s = c.bone - g_mrCarry.lastBone;
    g_mrCarry.step = s > 100.0f ? 100.0f : s < -100.0f ? -100.0f : s;
    if (fabsf(g_mrCarry.step) > fabsf(g_mrCarry.maxStep)) g_mrCarry.maxStep = g_mrCarry.step;
    if (fabsf(s) < 0.5f) {
        if (g_mrCarry.stillSince < 0.0) g_mrCarry.stillSince = g_mrClock;
    } else {
        g_mrCarry.stillSince = -1.0;
    }
    g_mrCarry.lastBone = c.bone;
    g_mrCarry.lastFc = fc;
}
void MrCarryTick() {
    if (!g_mrCarry.on) return;
    char line[300];
    if (!g_mrB[kBCarry] && !g_mrCarry.landing) { MrCarryAbort("ColumnCarry switched off", true); return; }
    if (!MrLaraAlive()) { MrCarryAbort("Lara died", false); return; }
    if (CinematicNow()) { MrCarryAbort("a cinematic plays", true); return; }
    if (!MrLaraInRoom()) { MrCarryAbort("Lara left the machine room", false); return; }
    MrCol c;
    float p[3];
    if (!MrColRead(&c) || !c.boneOk || !TmLaraPos(p)) { MrCarryAbort("column bone or Lara not readable", false); return; }
    if (g_mrCarry.landing) {
        const float rel = p[2] - g_mrCarry.landZ;   // 0.23.79: the z range of the fall watch (a hop shows as max > 0)
        if (rel < g_mrCarry.landMin) g_mrCarry.landMin = rel;
        if (rel > g_mrCarry.landMax) g_mrCarry.landMax = rel;
        if (p[2] < g_mrCarry.landZ - 100.0f) {
            const float floorZ = c.bone + g_mrN[kNFloorOff] + 5.0f;
            p[2] = g_mrB[kBCarrySafe] ? floorZ : MrCarryTarget(c);
            TmLaraSet(p, "mr.carry fall");
            Out(line, sizeof(line), "carry land: FALL %.0f u after %.2f s - Lara -> %s %.1f (the static disc of stage %d is not "
                "under her)", g_mrCarry.landZ - p[2], g_mrClock - g_mrCarry.landAt, g_mrB[kBCarrySafe] ? "column floor" : "plate",
                p[2], c.stage);
            MrCarryEnd(line, 0);
            return;
        }
        if (g_mrClock - g_mrCarry.landAt < 1.0) return;
        Out(line, sizeof(line), "carry land ok: Lara %.1f after 1 s (dz %+.1f; z range in the watch %+.1f .. %+.1f = %s), %.1f s "
            "carried, largest step %+.1f u / frame", p[2], p[2] - g_mrCarry.landZ, g_mrCarry.landMin, g_mrCarry.landMax,
            g_mrCarry.landMax > 3.0f ? "a HOP" : "no hop", g_mrCarry.landAt - g_mrCarry.at, g_mrCarry.maxStep);
        MrCarryEnd(line, 1);
        return;
    }
    MrCarryStep(c);
    const float plateTarget = MrCarryTarget(c), r = MrDist2(p, c.axis), R = g_mrN[kNCarryRadius];
    const float ahead = g_mrB[kBPredict] && g_mrCarry.settleAt < 0.0 ? g_mrCarry.step : 0.0f;
    const float target = plateTarget + ahead;
    if (r > R && r > 1.0f) {                  // x / y free inside the radius
        p[0] = c.axis[0] + (p[0] - c.axis[0]) * R / r;
        p[1] = c.axis[1] + (p[1] - c.axis[1]) * R / r;
    }
    const float dz = p[2] - plateTarget;      // where she was in the frame before against the plate now
    p[2] = target;
    TmLaraSet(p, "mr.carry");
    const double ms = g_mrN[kNCarryLogMs];
    if (ms > 0.0 && 1000.0 * (g_mrClock - g_mrCarry.lastLog) >= ms) {
        g_mrCarry.lastLog = g_mrClock;
        char nodes[96];
        MrNodesText(c, nodes, sizeof(nodes));
        Out(line, sizeof(line), "carry %.1f s: bone1 %.1f plate %.1f Lara %.1f (dz %+.1f, step %+.1f, ahead %+.1f) floor %.1f r %.0f "
            "node %s", g_mrClock - g_mrCarry.at, c.bone, MrPlate(c), target, dz, g_mrCarry.step, ahead, c.bone +
            g_mrN[kNFloorOff], r, nodes);
        MrNote(1, line);
    }
    const bool still = g_mrCarry.stillSince >= 0.0 && g_mrClock - g_mrCarry.stillSince >= 0.3;
    const bool end = g_mrCarry.solve ? MrSolveLanding() : (c.rest && c.stage > 0 && g_mrClock - g_mrCarry.at > 1.0);
    if (!(end && still && c.stage >= 0)) { g_mrCarry.settleAt = -1.0; return; }
    if (g_mrCarry.settleAt < 0.0) {           // 0.23.79: exactly on the plate (no prediction) for LandHoldS, then land
        g_mrCarry.settleAt = g_mrClock;
        Out(line, sizeof(line), "carry settle: column %s at rest, Lara exactly on plate + %.1f (%.1f) for %.2f s, then flight off",
            kMrNodes[c.stage], g_mrN[kNCarryOff], plateTarget, g_mrN[kNLandHold]);
        MrNote(1, line);
        return;
    }
    if (g_mrClock - g_mrCarry.settleAt >= g_mrN[kNLandHold]) MrCarryLand(c, p);
}
void MrCarryAllTick() {                       // the game's column rides (mr.carryall)
    MrCol c;
    if (!MrColRead(&c)) return;
    const bool moving = !c.rest;
    const bool begins = moving && !g_mrColMoving;
    g_mrColMoving = moving;
    if (!begins || !g_mrB[kBCarryAll] || g_mrCarry.on || MrBusy() || !c.boneOk) return;
    float p[3];
    if (!TmLaraPos(p) || !MrLaraInRoom() || !MrLaraAlive()) return;
    const float want = MrPlate(c) + g_mrN[kNCarryOff];
    if (MrDist2(p, c.axis) > g_mrN[kNCarryRadius] || fabsf(p[2] - want) > 300.0f) return;
    if (!g_experimental) { MrNote(0, "carry (mr.carryall) refused: [Cheat] Experimental is 0"); return; }
    char o[200];
    MrCarryStart("column ride (mr.carryall)", false, o, sizeof(o));
}

// ---- Solve: chain, landing, parts, checkpoint, camera ----
enum MrSolvePhase { kSvIdle = 0, kSvSend, kSvWait, kSvMove, kSvLand, kSvParts, kSvCp, kSvCam };
struct MrSolve {
    int phase, from, sent, part, partStep, startStage, kind;
    double at, phaseAt, camEnd;
    bool cam, camTried;                       // 0.23.79: one try per Solve (0.23.78 tried again at every stage)
    float startPlate, camFloorZ;
};
MrSolve g_mrSolve = {};
bool g_mrCleanByUs = false;                   // 0.23.79 (MRB2): mr.clean switched view.clean on (and puts it back)
// 0.23.79 (MRB2, point 5): clean capture - the core's view.clean while Solve runs (TruMenu draws nothing in the picture;
// photo mode hides the game's HUD itself); back only when we switched it on
void MrClean(bool on, const char *why) {
    char v[16] = "", res[200], line[300];
    if (on) {
        if (!g_mrB[kBClean] || g_mrCleanByUs) return;
        if (ItemValueText("view.clean", v, sizeof(v)) && v[0] == '1') {
            MrNote(1, "clean capture: view.clean is on already - left as it is");
            return;
        }
        g_mrCleanByUs = ItemRunNow("view.clean", "1", res, sizeof(res));
        Out(line, sizeof(line), "clean capture on (%s): view.clean 1 -> %s", why, res);
        MrNote(g_mrCleanByUs ? 1 : 0, line);
        return;
    }
    if (!g_mrCleanByUs) return;
    g_mrCleanByUs = false;
    const bool ok = ItemRunNow("view.clean", "0", res, sizeof(res));
    Out(line, sizeof(line), "clean capture off (%s): view.clean 0 -> %s", why, res);
    MrNote(ok ? 1 : 0, line);
}
// the h4x guard: the core's uber.hold (command table record count 0 for entry 2 of the column's object, original back at off)
bool g_mrGuardUsed = false;
void MrGuard(bool on, const char *why) {
    if (on ? (g_mrGuardOn || !g_mrB[kBGuard]) : !g_mrGuardUsed) return;   // off: always once used (a reload forgets ours)
    char arg[48], res[300], line[420];
    Out(arg, sizeof(arg), on ? "%ld block 2" : "off %ld", kMrColumn);
    const bool ok = ItemRunNow("uber.hold", arg, res, sizeof(res));
    if (ok) g_mrGuardOn = on;
    if (ok && on) g_mrGuardUsed = true;
    Out(line, sizeof(line), "h4x guard %s (%s): uber.hold %s -> %s", on ? "on" : "off", why, arg, res);
    MrNote(ok ? 1 : 0, line);
}
struct MrReset { int phase; double at; float boneBefore; bool byUs; };
MrReset g_mrReset = {};
bool MrBusy() { return g_mrSolve.phase || g_mrReset.phase; }
bool MrSolveLanding() { return g_mrSolve.phase >= kSvLand; }
void MrSolveEnd(const char *line, int level) {
    MrNote(level, line);
    MrClean(false, "solve ended");
    g_mrSolve = {};
}
void MrSolveAbort(const char *why, bool write = true) {   // write = false: Lara died (nothing is written)
    char line[260];
    Out(line, sizeof(line), "solve stopped after %.1f s: %s", g_mrClock - g_mrSolve.at, why);
    if (g_mrCarry.on && g_mrCarry.solve) MrCarryAbort(why, write);
    MrSolveEnd(line, 0);
}
// 0.23.79 (MRB2): turns as campath.spiral takes them (0 = fixed, else at least 0.1)
float MrTurns(float t) {
    if (t == 0.0f || fabsf(t) >= 0.1f) return t;
    return t < 0.0f ? -0.1f : 0.1f;
}
// the spiral's numbers of a camera kind: target head ("lara" or "point x y z"), r0 r1 h0 h1 turns, start bearing
void MrCamShape(int kind, const MrCol &c, char *head, size_t hn, float *v, float *from) {
    Out(head, hn, "lara");
    switch (kind) {
    case kCkCircle:                           // above Lara at a fixed height, circling (owner 00:5x: "okay")
        v[0] = v[1] = g_mrN[kNCircleR];
        v[2] = v[3] = g_mrN[kNCircleH];
        v[4] = g_mrN[kNCircleTurns];
        *from = g_mrN[kNCircleFrom];
        return;
    case kCkTower: {                          // fixed above the end height (start plate + TowerHeight), watches Lara
        const float z = g_mrSolve.startPlate + g_mrN[kNTowerH];
        Out(head, hn, "point %.0f %.0f %.0f", c.axis[0], c.axis[1], z);
        v[0] = v[1] = g_mrN[kNTowerR];
        v[2] = v[3] = 0.0f;
        v[4] = g_mrN[kNTowerTurns];
        *from = g_mrN[kNTowerFrom];
        return;
    }
    case kCkLift:                             // the same height above the plate the whole ride, circling with it
        v[0] = v[1] = g_mrN[kNLiftR];
        v[2] = v[3] = g_mrN[kNLiftH];
        v[4] = g_mrN[kNLiftTurns];
        *from = g_mrN[kNLiftFrom];
        return;
    default:                                  // corkscrew = block B R2 (cam6_r2): from below up like a screw
        v[0] = g_mrN[kNCamR0];
        v[1] = g_mrN[kNCamR1];
        v[2] = g_mrN[kNCamH0];
        v[3] = g_mrN[kNCamH1];
        v[4] = g_mrN[kNCamTurns];
        *from = g_mrN[kNCamFrom];
    }
}
// module Camera's campath.spiral + campath.play ... flight floor <z>: ONE path for the whole Solve, started before the
// carry switches the flight on (and with "flight", so photo.on takes it either way); never tried twice
void MrCamStart(const MrCol &c) {
    if (!g_mrB[kBCam] || g_mrSolve.camTried) return;
    g_mrSolve.camTried = true;
    const int kind = static_cast<int>(g_mrN[kNCamKind]);
    g_mrSolve.kind = kind < 0 || kind >= kCkN ? 0 : kind;
    const int left = 3 - g_mrSolve.startStage;
    const float sec = g_mrN[kNCamSec] * static_cast<float>(left) / 3.0f;
    char head[80], args[320], part[80];
    float v[5], from = -1.0f;
    MrCamShape(g_mrSolve.kind, c, head, sizeof(head), v, &from);
    Out(args, sizeof(args), "%s %.0f %.0f %.0f %.0f %.2f %.1f", head, v[0], v[1], v[2], v[3], MrTurns(v[4]), sec);
    if (g_mrN[kNCamFov0] >= 5.0f && g_mrN[kNCamFov1] >= 5.0f) {
        Out(part, sizeof(part), " %.0f %.0f", g_mrN[kNCamFov0], g_mrN[kNCamFov1]);
        strncat_s(args, sizeof(args), part, _TRUNCATE);
    }
    Out(part, sizeof(part), " look %.0f around %ld%s", g_mrN[kNCamLookZ], kMrColumn, g_mrSolve.kind == kCkTower ?
        " watch lara" : "");
    strncat_s(args, sizeof(args), part, _TRUNCATE);
    if (g_mrB[kBShake] && g_mrN[kNShakeAmp] > 0.0f) {   // shaky: an extra on any kind
        Out(part, sizeof(part), " shake %.0f %.1f", g_mrN[kNShakeAmp], g_mrN[kNShakeHz]);
        strncat_s(args, sizeof(args), part, _TRUNCATE);
        if (g_mrB[kBShakeFade] && g_mrN[kNShakeFadeS] > 0.0f) {
            Out(part, sizeof(part), " fade %.1f", g_mrN[kNShakeFadeS]);
            strncat_s(args, sizeof(args), part, _TRUNCATE);
        }
    }
    if (from >= 0.0f) {
        Out(part, sizeof(part), " from %.0f", from);
        strncat_s(args, sizeof(args), part, _TRUNCATE);
    }
    char play[64], res[300], res2[300] = "-", line[900];
    Out(play, sizeof(play), "1 0 flight floor %.0f", g_mrSolve.camFloorZ);
    bool ok = ItemRunNow("campath.spiral", args, res, sizeof(res));
    if (ok) ok = ItemRunNow("campath.play", play, res2, sizeof(res2));
    g_mrSolve.cam = ok;
    if (ok) g_mrSolve.camEnd = g_mrClock + sec + 1.0 + g_mrN[kNCamBackMs] / 1000.0;
    Out(line, sizeof(line), "camera %s (%s)%s: campath.spiral %s -> %s; campath.play %s -> %s", kMrKindEn[g_mrSolve.kind],
        kMrKindDe[g_mrSolve.kind], g_mrB[kBShake] ? " + shaky" : "", args, res, play, res2);
    MrNote(ok ? 1 : 0, line);
    if (!ok) MrNote(0, "camera NOT started - Solve runs without the own camera (no second try)");
}
// SolvePartsList "intro:entry ...": the entries the dispatchers send on the way (MRA1 1.4, dlc_switches.csv)
bool MrPartAt(int index, LONG *intro, int *entry) {
    const char *p = g_mrParts;
    for (int i = 0; *p; ++i) {
        while (*p == ' ' || *p == ',') ++p;
        if (!*p) break;
        long a = 0;
        int b = -1, used = 0;
        if (sscanf_s(p, "%ld:%d%n", &a, &b, &used) != 2 || used <= 0) return false;
        if (i == index) { *intro = a; *entry = b; return true; }
        p += used;
    }
    return false;
}
void MrPartsTick() {
    LONG intro = 0;
    int entry = -1;
    char line[260];
    if (!g_mrB[kBSolveParts] || !MrPartAt(g_mrSolve.part, &intro, &entry)) {
        Out(line, sizeof(line), "solve: %d part command(s) done", g_mrSolve.part);
        if (g_mrB[kBSolveParts]) MrNote(1, line);
        g_mrSolve.phase = kSvCp;
        return;
    }
    const DWORD inst = TmIntroInst(intro), b = inst ? MrUber(inst) : 0, x = inst ? MrMultiOf(inst) : 0;
    char node[24] = "-";
    if (b) MrNodeName(b, static_cast<LONG>(MrD(b + 0x84)), node, sizeof(node));
    const bool moving = b && MrD(b + 0x80);
    if (!x) {
        Out(line, sizeof(line), "solve part %ld:%d skipped: no command table (instance %s)", intro, entry, inst ? "loaded" : "not "
            "loaded");
        MrNote(0, line);
    } else if (moving && g_mrClock - g_mrSolve.phaseAt < 15.0) {
        return;                              // the object still moves (e.g. a bridge extends before its next entry)
    } else {
        const bool ok = MrCmdExec(x, entry);
        Out(line, sizeof(line), "solve part %ld entry %d %s (node before %s%s)", intro, entry, ok ? "sent" : "NOT sent", node,
            moving ? ", still moving after 15 s" : "");
        MrNote(ok ? 1 : 0, line);
    }
    ++g_mrSolve.part;
    g_mrSolve.phaseAt = g_mrClock + 0.3;      // the next one looks 0.3 s later (a transition starts first)
}
void MrSolveTick() {
    if (!g_mrSolve.phase) return;
    char line[300], nodes[96];
    if (!MrLaraAlive()) { MrSolveAbort("Lara died", false); return; }
    MrCol c;
    const bool read = MrColRead(&c);
    MrNodesText(c, nodes, sizeof(nodes));
    const double inPhase = g_mrClock - g_mrSolve.phaseAt;
    switch (g_mrSolve.phase) {
    case kSvSend:
        if (!read || !c.rest || !c.same) {
            if (inPhase > 5.0) { Out(line, sizeof(line), "column not at rest on one node (%s)", nodes); MrSolveAbort(line); }
            return;
        }
        if (c.stage == 3) { g_mrSolve.phase = kSvLand; g_mrSolve.phaseAt = g_mrClock; return; }
        if (c.stage < 0) { Out(line, sizeof(line), "column at %s", nodes); MrSolveAbort(line); return; }
        // the column only takes 0 / 1 / 2 at initial / idle_one / idle_two; entry 2 at idle_three would be h4x
        if (c.stage > 2 || g_mrSolve.sent >= 3) { MrSolveAbort("chain guard (never entry 2 at idle_three)"); return; }
        g_mrSolve.from = c.stage;
        if (!MrColCmd(c.stage, "solve chain")) { MrSolveAbort("column command not sent"); return; }
        ++g_mrSolve.sent;
        g_mrSolve.phase = kSvWait;
        g_mrSolve.phaseAt = g_mrClock;
        return;
    case kSvWait:
        if (read && !c.rest) {                // 0.23.79: the camera started once with mr.solve (MrCamStart)
            g_mrSolve.phase = kSvMove;
            g_mrSolve.phaseAt = g_mrClock;
            return;
        }
        if (inPhase > 3.0) { Out(line, sizeof(line), "the column did not start in 3 s (%s)", nodes); MrSolveAbort(line); }
        return;
    case kSvMove:
        if (read && c.rest && c.same && c.stage == g_mrSolve.from + 1) {
            Out(line, sizeof(line), "column at %s after %.1f s (chain %.1f s)", kMrNodes[c.stage], inPhase, g_mrClock - g_mrSolve.at);
            MrNote(1, line);
            if (g_mrB[kBStages] && !(g_mrCarry.on && g_mrB[kBCarryStage] && c.stage == 3)) {
                const DWORD so = MrUnitScript();
                if (MrStageRead(so) != c.stage) MrStageSet(c.stage, "solve: the column arrived");
            }
            g_mrSolve.phase = c.stage == 3 ? kSvLand : kSvSend;
            g_mrSolve.phaseAt = g_mrClock;
            return;
        }
        if (inPhase > 20.0) { Out(line, sizeof(line), "no arrival in 20 s (%s)", nodes); MrSolveAbort(line); }
        return;
    case kSvLand:
        if (g_mrCarry.on && inPhase < 5.0) return;
        if (g_mrCarry.on) MrCarryAbort("solve: no landing in 5 s", true);
        g_mrSolve.phase = kSvParts;
        g_mrSolve.phaseAt = g_mrClock;
        return;
    case kSvParts:
        if (g_mrClock < g_mrSolve.phaseAt) return;
        MrPartsTick();
        return;
    case kSvCp: {
        MrGuard(true, "the column is up after Solve");
        if (g_mrB[kBSolveCp]) {
            const DWORD cp = static_cast<DWORD>(g_mrN[kNSolveCpId]), inst = TmIntroInst(static_cast<LONG>(cp));
            if (inst) MrPostCp(inst, cp, "set by Solve");
            else { Out(line, sizeof(line), "solve: checkpoint %lu not loaded - not set", cp); MrNote(0, line); }
        }
        g_mrSolve.phase = kSvCam;
        g_mrSolve.phaseAt = g_mrClock;
        return;
    }
    case kSvCam:
        if (g_mrSolve.cam && g_mrB[kBCamBack] && g_mrClock < g_mrSolve.camEnd) return;
        if (g_mrSolve.cam && g_mrB[kBCamBack]) {
            char res[200];
            ItemRunNow("photo.off", "", res, sizeof(res));
            Out(line, sizeof(line), "camera back to the game: photo.off -> %s", res);
            MrNote(1, line);
        }
        Out(line, sizeof(line), "solve done in %.1f s: column %s, %d command(s), parts %d, camera %s", g_mrClock - g_mrSolve.at,
            nodes, g_mrSolve.sent, g_mrSolve.part, g_mrSolve.cam ? "played" : "none");
        MrSolveEnd(line, 1);
        return;
    default:
        g_mrSolve = {};
    }
}
void MrResetTick() {
    if (!g_mrReset.phase) return;
    MrCol c;
    char line[260], res[200];
    float p[3];
    const bool read = MrColRead(&c);
    if (g_mrReset.phase == 1) {
        if (read && c.rest && c.stage == 0 && c.boneOk && c.bone < g_mrReset.boneBefore - 1000.0f && TmLaraPos(p)) {
            p[0] = c.axis[0];
            p[1] = c.axis[1];
            p[2] = MrPlate(c) + g_mrN[kNCarryOff];
            TmLaraSet(p, "mr.reset");
            if (g_mrB[kBStages]) MrStageSet(0, "reset for the next take");
            g_mrReset.phase = 2;
            g_mrReset.at = g_mrClock;
            Out(line, sizeof(line), "reset: column initial (bone1 %.1f -> %.1f), Lara -> the middle %.0f %.0f %.1f", g_mrReset.boneBefore,
                c.bone, p[0], p[1], p[2]);
            MrNote(1, line);
            return;
        }
        if (g_mrClock - g_mrReset.at < 5.0) return;
        if (g_mrReset.byUs) MrFlight(false, res, sizeof(res));
        g_mrReset = {};
        MrNote(0, "reset NOT done: the column did not reach initial in 5 s (flight off again)");
        return;
    }
    if (g_mrClock - g_mrReset.at < 0.5) return;
    if (g_mrReset.byUs) MrFlight(false, res, sizeof(res));
    g_mrReset = {};
    MrNote(1, "reset done: Lara stands in the middle, column initial - mr.solve for the next take");
}

// ---- restore / unit change: drop everything that belonged to the old state ----
void MrDropAll(const char *why) {
    const bool any = MrFirstOpen() >= 0 || g_mrHeld.on || g_mrHid.phase || g_mrCarry.on || MrBusy();
    char line[300], res[200];
    if (!any) return;
    Out(line, sizeof(line), "%s: open steps dropped%s%s%s%s", why, g_mrHeld.on ? ", held checkpoint dropped (the snapshot is the one "
        "before the step)" : "", g_mrCarry.on ? ", carry ended (no writes)" : "", g_mrSolve.phase ? ", solve stopped" : "",
        g_mrReset.phase ? ", reset stopped" : "");
    for (MrStepRun &s : g_mrStep) s = {};
    MrHeldClear();
    g_mrHid = {};
    if ((g_mrCarry.on && g_mrCarry.byUs) || (g_mrReset.phase && g_mrReset.byUs)) MrFlight(false, res, sizeof(res));
    g_mrCarry = {};
    g_mrSolve = {};
    g_mrReset = {};
    MrNote(1, line);
    MrClean(false, why);                      // 0.23.79: view.clean back when Solve had switched it on
}
void MrRestoreTick() {
    DWORD fc = 0;
    if (!ReadDword(kMrFrameCounter, &fc)) return;
    if (g_mrFcSeen && fc < g_mrFc) {
        char why[96];
        Out(why, sizeof(why), "restore / load (frame counter %lu -> %lu)", g_mrFc, fc);
        MrDropAll(why);
    }
    g_mrFc = fc;
    g_mrFcSeen = true;
}

// ---- module callbacks ----
void MrReadOptions(const char *ini) {
    for (int i = 0; i < kBoolN; ++i) InterlockedExchange(&g_mrB[i], OptInt(ini, "MachineRoom", kMrBools[i].key) ? 1 : 0);
    for (int i = 0; i < kNumN; ++i) {
        char v[32];
        OptString(ini, "MachineRoom", kMrNums[i].key, v, static_cast<DWORD>(sizeof(v)));
        const float f = static_cast<float>(atof(v));
        g_mrN[i] = f < kMrNums[i].min ? kMrNums[i].min : f > kMrNums[i].max ? kMrNums[i].max : f;
    }
    OptString(ini, "MachineRoom", "SolvePartsList", g_mrParts, static_cast<DWORD>(sizeof(g_mrParts)));
}
void MrStart() {
    g_mrStarted = true;
    for (const MrCheck &c : kMrChecks) {
        if (HexBytesAt(c.at, c.hex)) continue;
        Out(g_mrWhy, sizeof(g_mrWhy), "byte check 0x%08lx failed", c.at);
        g_mrFailed = true;
        Log(0, "0.23.79 module MachineRoom: %s - mr.* grey, nothing written", g_mrWhy);
        return;
    }
    g_mrOk = true;
    Out(g_mrWhy, sizeof(g_mrWhy), "%d byte checks ok", static_cast<int>(_countof(kMrChecks)));
    g_cpHoldAsk = MrHoldAsk;
    InterlockedExchange(&g_cpHoldWant, g_mrB[kBCpHold] ? 1 : 0);
    const int kind = static_cast<int>(g_mrN[kNCamKind]);
    Log(1, "0.23.79 module MachineRoom: %s; NeverShowRides %ld, NeverShowAll %ld, CheckpointHold %ld, CheckpointDrop %ld, "
        "ColumnStages %ld, ColumnCarry %ld (ahead %ld), SolveCam %ld (kind %d %s, shaky %ld, floor +%.0f), CleanCapture %ld, "
        "PlateOffset %.2f; script call checks %s; the hook at f52 / f53 is placed on the game thread when a part needs it",
        g_mrWhy, g_mrB[kBNoRide], g_mrB[kBNoRideAll], g_mrB[kBCpHold], g_mrB[kBCpDrop], g_mrB[kBStages], g_mrB[kBCarry],
        g_mrB[kBPredict], g_mrB[kBCam], kind, kMrKindEn[kind >= 0 && kind < kCkN ? kind : 0], g_mrB[kBShake],
        g_mrN[kNCamFloor], g_mrB[kBClean], g_mrN[kNPlateOff], PullOk() ? "ok" : "FAILED (rides stay shown, no stage calls)");
}
void MrStateText(char *o, size_t n);
void MrTick() {                               // game thread, once per game frame (the world runs)
    if (!g_mrOk) return;
    const DWORD now = GetTickCount();
    const DWORD dt = g_mrTickAt ? now - g_mrTickAt : 0;
    g_mrTickAt = now;
    g_mrClock += (dt > 100 ? 100 : dt) / 1000.0;
    InterlockedExchange(&g_cpHoldWant, g_mrB[kBCpHold] ? 1 : 0);
    if (g_mrClock - g_mrSkipAt >= 1.0) {
        char v[16] = "0";
        g_mrSkipAt = g_mrClock;
        g_mrSkipOn = ItemValueText("cam.skiprides", v, sizeof(v)) && v[0] == '1';
    }
    if (g_mrClock - g_mrRoomAt >= 1.0) {
        g_mrRoomAt = g_mrClock;
        g_mrRoom = TmUnitLoaded(kMrUnit);
    }
    MrRestoreTick();
    MrHookTick();
    MrHidTick();
    MrWarpTick();
    MrStepTick();
    MrHeldTick();
    if (g_mrRoom) {
        MrStageTick();
        MrSolveTick();
        MrResetTick();
        MrCarryTick();
        MrCarryAllTick();
    } else if (MrBusy() || g_mrCarry.on) {
        MrDropAll("dlc2_machine_room is not loaded any more");
    }
    if (g_mrClock - g_mrStateAt >= 0.5) {    // mr.state for the bar (render thread reads the buffer only)
        g_mrStateAt = g_mrClock;
        const LONG next = (g_mrStateCur + 1) & 1;
        if (g_mrRoom) MrStateText(g_mrState[next], sizeof(g_mrState[next]));
        else Out(g_mrState[next], sizeof(g_mrState[next]), "%s; %s not loaded; hook %s; holds %ld, set again %ld, hidden rides "
                 "%ld; last: %s", g_mrWhy, kMrUnit, g_mrHookWhy, g_mrHolds, g_mrSets, g_mrHidden, g_mrLast);
        InterlockedExchange(&g_mrStateCur, next);
    }
}
void MrShutdown() {                           // DLL unload: the hook's bytes back while they are ours, the hold out
    g_cpHoldAsk = nullptr;
    InterlockedExchange(&g_cpHoldWant, 0);
    MrHookRemove(g_mrHook[0]);
    MrHookRemove(g_mrHook[1]);
}
bool MrItemWhy(const char *id, char *why, size_t n) {
    if (g_mrFailed) { Out(why, n, "MachineRoom: %s", g_mrWhy); return true; }
    if (g_mrHookFailed && (!_stricmp(id, "mr.noride") || !_stricmp(id, "mr.norideall"))) {
        Out(why, n, "Rides: hook not placed (%s)", g_mrHookWhy);
        return true;
    }
    return false;
}
void MrStateText(char *o, size_t n) {
    MrCol c;
    char nodes[96], steps[160] = "", part[64];
    MrColRead(&c);
    MrNodesText(c, nodes, sizeof(nodes));
    for (int i = 0; i < kMrStepN; ++i) {
        if (!g_mrStep[i].open) continue;
        Out(part, sizeof(part), "%s%d (ride %ld, %.1f / %.1f s)", steps[0] ? ", " : "", i + 1, kMrSteps[i].ride,
            g_mrClock - g_mrStep[i].at, kMrSteps[i].doneS);
        strncat_s(steps, sizeof(steps), part, _TRUNCATE);
    }
    const DWORD so = MrUnitScript();
    float lara[3] = {0, 0, 0};
    const bool haveLara = TmLaraPos(lara);
    Out(o, n, "%s; hook %s; steps open: %s; held: %s %lu; column %s, bone1 %.1f plate %.1f (Lara %.1f, d %+.1f, r %.0f); stage "
        "+192 = %ld; carry %s; solve phase %d; reset phase %d; ride hidden %s; holds %ld, set again %ld, hidden %ld, stage "
        "calls %ld; last: %s", g_mrWhy, g_mrHookWhy, steps[0] ? steps : "none", g_mrHeld.on ? g_mrHeld.unit : "none",
        g_mrHeld.cp, nodes, c.boneOk ? c.bone : 0.0f, c.boneOk ? MrPlate(c) : 0.0f, haveLara ? lara[2] : 0.0f,
        c.boneOk && haveLara ? lara[2] - MrPlate(c) - g_mrN[kNCarryOff] : 0.0f, c.ok && haveLara ? MrDist2(lara, c.axis) : 0.0f,
        so ? MrStageRead(so) : -1L, g_mrCarry.on ? g_mrCarry.why : "off", g_mrSolve.phase, g_mrReset.phase,
        g_mrHid.phase ? "yes" : "no", g_mrHolds, g_mrSets, g_mrHidden, g_mrStageCalls, g_mrLast);
    const int kind = static_cast<int>(g_mrN[kNCamKind]);   // 0.23.79 (MRB2)
    char cam[200];
    Out(cam, sizeof(cam), "; camera %s%s (%s), clean capture %s (%s), carry step %+.1f", kMrKindEn[kind >= 0 && kind < kCkN ?
        kind : 0], g_mrB[kBShake] ? " + shaky" : "", !g_mrB[kBCam] ? "off" : g_mrSolve.phase ? (g_mrSolve.cam ? "playing" :
        "NOT playing") : "idle", g_mrB[kBClean] ? "on" : "off", g_mrCleanByUs ? "view.clean set by Solve" : "-",
        g_mrCarry.on ? g_mrCarry.step : 0.0f);
    strncat_s(o, n, cam, _TRUNCATE);
}

// ---- the items ----
template <int I> void ValB(char *o, size_t n) { Out(o, n, "%ld", g_mrB[I]); }
template <int I> bool RunB(const char *a, char *o, size_t n) {
    const bool on = BoolArg(a, g_mrB[I] != 0);
    InterlockedExchange(&g_mrB[I], on ? 1 : 0);
    IniKeepInt("MachineRoom", kMrBools[I].key, on ? 1 : 0);
    Out(o, n, "%s %d: %s", kMrBools[I].id, on ? 1 : 0, on ? kMrBools[I].on : kMrBools[I].off);
    return true;
}
template <int I> void ValN(char *o, size_t n) { Out(o, n, "%g", g_mrN[I]); }
template <int I> bool RunN(const char *a, char *o, size_t n) {
    const MrNumDef &d = kMrNums[I];
    char *end = nullptr;
    const double v = a ? strtod(a, &end) : 0.0;
    if (!a || !a[0] || end == a || v < d.min || v > d.max) {
        Out(o, n, "%s %g now; usage: %s <%g .. %g> - %s", d.id, g_mrN[I], d.id, d.min, d.max, d.what);
        return a == nullptr || !a[0];
    }
    g_mrN[I] = static_cast<float>(v);
    char text[32];
    Out(text, sizeof(text), "%g", v);
    IniKeep("MachineRoom", d.key, text);
    Out(o, n, "%s %g: %s", d.id, v, d.what);
    return true;
}
bool MrNeed(bool cheat, char *o, size_t n) {
    if (!g_mrOk) { Out(o, n, "refused: MachineRoom %s", g_mrWhy); return false; }
    if (cheat && !g_experimental) { Out(o, n, "refused: [Cheat] Experimental is 0 (Solve / Reset write Lara's position)"); return false; }
    if (!InLevel() || !MrLaraInRoom()) { Out(o, n, "refused: Lara is not in %s", kMrUnit); return false; }
    if (!MrLaraAlive()) { Out(o, n, "refused: Lara is not alive"); return false; }
    if (CinematicNow()) { Out(o, n, "refused: a cinematic plays"); return false; }
    if (MrBusy()) { Out(o, n, "refused: %s runs (mr.stop ends it)", g_mrSolve.phase ? "mr.solve" : "mr.reset"); return false; }
    return true;
}
bool RunSolve(const char *, char *o, size_t n) {
    if (!MrNeed(true, o, n)) return false;
    MrCol c;
    float lara[3];
    if (!MrColRead(&c) || !c.boneOk) { Out(o, n, "refused: column %ld (or its bone 1) not readable", kMrColumn); return false; }
    if (!c.rest || !c.same || c.stage < 0) { Out(o, n, "refused: column not at rest on initial / idle_one / idle_two (%s/%s/%s)",
                                               c.node[0], c.node[1], c.node[2]); return false; }
    if (c.stage == 3) { Out(o, n, "refused: the column is up (idle_three) - mr.reset first (Reset for next take)"); return false; }
    if (!TmLaraPos(lara)) { Out(o, n, "refused: Lara not readable"); return false; }
    const float r = MrDist2(lara, c.axis);
    if (r > g_mrN[kNCarryRadius] && !g_mrB[kBPlace]) {
        Out(o, n, "refused: Lara is %.0f u from the column's axis (> %.0f) - stand in the middle or switch on Put Lara in the "
            "middle (mr.placelara 1)", r, g_mrN[kNCarryRadius]);
        return false;
    }
    char res[300], part[200] = "carry off";
    if (!ItemRunNow("save.backup", "mr_solve", res, sizeof(res))) { Out(o, n, "refused: save.backup mr_solve: %s", res); return false; }
    MrGuard(false, "solve: the chain sends entry 2 at idle_two");
    MrNote(1, "solve: save.backup mr_solve done");
    g_mrSolve = {};
    g_mrSolve.startStage = c.stage;
    g_mrSolve.startPlate = MrPlate(c);
    g_mrSolve.camFloorZ = g_mrSolve.startPlate + g_mrN[kNCamFloor];
    MrClean(true, "mr.solve");               // 0.23.79 (MRB2): clean capture
    // the carry first: its plate check reads where Lara stands now (on the bottom disc = plate + 7 when she is in the middle)
    if (g_mrB[kBCarry]) MrCarryStart("solve", true, part, sizeof(part));
    if (g_mrB[kBPlace]) {
        const bool fly = !TmFlightOn() && MrFlight(true, res, sizeof(res));   // she must not fall while she is moved
        if (fly && g_mrCarry.on) g_mrCarry.byUs = true;
        lara[0] = c.axis[0];
        lara[1] = c.axis[1];
        lara[2] = MrPlate(c) + g_mrN[kNCarryOff];
        TmLaraSet(lara, "mr.solve place");
        if (fly && !g_mrCarry.on) MrFlight(false, res, sizeof(res));
        Out(res, sizeof(res), "Lara put into the middle: %.0f %.0f %.1f (was %.0f u off the axis)", lara[0], lara[1], lara[2], r);
        MrNote(1, res);
    }
    // 0.23.79 (MRB2): the camera after the flight is on - campath.play ... flight (TmPhotoOnFlight); 0.23.78 asked photo.on
    // with flight on and was refused ("flight is on"): the Solve camera never played. A camera switch the flight might
    // cause has happened before photo.on this way; a later one ends the path with a [CamPath] end line
    MrCamStart(c);
    g_mrSolve.phase = kSvSend;
    g_mrSolve.at = g_mrSolve.phaseAt = g_mrClock;
    char line[500], pool[48];
    TmPoolText(pool, sizeof(pool));
    Out(line, sizeof(line), "solve start: column %s -> idle_three (%d command(s)), %s, camera %s%s%s (floor %.0f = start plate "
        "%.1f + %.0f), clean capture %s, carry ahead %s, parts %s, checkpoint %s; %s", kMrNodes[c.stage], 3 - c.stage, part,
        !g_mrB[kBCam] ? "off" : kMrKindEn[g_mrSolve.kind], g_mrB[kBCam] && g_mrB[kBShake] ? " + shaky" : "",
        g_mrB[kBCam] && !g_mrSolve.cam ? " NOT playing" : "", g_mrSolve.camFloorZ, g_mrSolve.startPlate, g_mrN[kNCamFloor],
        g_mrCleanByUs ? "on" : "off", g_mrB[kBPredict] ? "on" : "off", g_mrB[kBSolveParts] ? "solved at the end" : "left",
        g_mrB[kBSolveCp] ? "set at the end" : "not set", pool);
    MrNote(1, line);
    Out(o, n, "%s", line);
    return true;
}
bool RunReset(const char *, char *o, size_t n) {
    if (!MrNeed(true, o, n)) return false;
    MrCol c;
    float p[3];
    char res[300];
    if (!MrColRead(&c) || !c.boneOk || !TmLaraPos(p)) { Out(o, n, "refused: column / bone / Lara not readable"); return false; }
    if (!c.rest || !c.same || (c.stage != 0 && c.stage != 3)) {
        Out(o, n, "refused: column at %s/%s/%s - only idle_three goes down (entry 4) and initial is down already", c.node[0],
            c.node[1], c.node[2]);
        return false;
    }
    if (g_mrCarry.on) MrCarryAbort("mr.reset", false);
    if (TmPhotoActive(nullptr, 0)) {
        ItemRunNow("campath.stop", "", res, sizeof(res));
        ItemRunNow("photo.off", "", res, sizeof(res));
    }
    g_mrReset = {};
    if (!TmFlightOn()) g_mrReset.byUs = MrFlight(true, res, sizeof(res));   // always: the top goes away under her
    if (c.stage == 3 && !TmFlightOn()) {
        Out(o, n, "refused: flight could not be switched on (%s) - Lara would fall when the column goes down", res);
        return false;
    }
    p[0] = c.axis[0];
    p[1] = c.axis[1];
    if (c.stage == 0) {
        p[2] = MrPlate(c) + g_mrN[kNCarryOff];
        TmLaraSet(p, "mr.reset");
        if (g_mrB[kBStages]) MrStageSet(0, "reset for the next take");
        g_mrReset.phase = 2;
        g_mrReset.at = g_mrClock;
        Out(o, n, "mr.reset: column already initial - Lara into the middle (%.0f %.0f %.1f)", p[0], p[1], p[2]);
        MrNote(1, o);
        return true;
    }
    TmLaraSet(p, "mr.reset hover");          // flight holds her while the top goes away
    g_mrReset.boneBefore = c.bone;
    MrGuard(false, "reset: the chain needs entry 2 at idle_two again");
    if (!MrColCmd(4, "reset for the next take (idle_three -> initial, a jump)")) {
        if (g_mrReset.byUs) MrFlight(false, res, sizeof(res));
        g_mrReset = {};
        Out(o, n, "refused: column entry 4 not sent");
        return false;
    }
    g_mrReset.phase = 1;
    g_mrReset.at = g_mrClock;
    Out(o, n, "mr.reset: column entry 4 sent (idle_three -> initial), Lara in flight over the axis - she lands on the bottom "
        "plate when the column is down");
    return true;
}
bool RunStop(const char *, char *o, size_t n) {
    char res[200];
    const bool any = g_mrSolve.phase || g_mrReset.phase || g_mrCarry.on;
    if (g_mrSolve.phase) MrSolveAbort("mr.stop");
    if (g_mrCarry.on) MrCarryAbort("mr.stop (safe drop)", true);
    if (g_mrReset.phase) {
        if (g_mrReset.byUs) MrFlight(false, res, sizeof(res));
        g_mrReset = {};
        MrNote(1, "reset stopped (mr.stop)");
    }
    if (any && TmPhotoActive(nullptr, 0)) ItemRunNow("campath.stop", "", res, sizeof(res));
    Out(o, n, "mr.stop: %s", any ? "solve / reset / carry ended (safe drop; campath.stop - photo.off = back)" : "nothing ran");
    return true;
}
void ValState(char *o, size_t n) { Out(o, n, "%s", g_mrState[g_mrStateCur & 1]); }   // any thread: the buffer only
void MrModuleState(char *o, size_t n) {
    Out(o, n, "%s; hook %s; holds %ld, set again %ld, hidden rides %ld, stage calls %ld", g_mrWhy, g_mrHookWhy, g_mrHolds, g_mrSets,
        g_mrHidden, g_mrStageCalls);
}
// 0.23.79 (MRB2): TmModule::rowView - the camera kind rows say which one is chosen (render thread: the number only)
bool MrRowView(const char *id, const char *arg, bool de, char *label, size_t ln, char *why, size_t wn) {
    if (_stricmp(id, "mr.camkind") || !arg || !arg[0]) return false;
    const int k = atoi(arg), now = static_cast<int>(g_mrN[kNCamKind]);
    if (k < 0 || k >= kCkN) return false;
    Out(label, ln, "%s: %s%s", de ? "Kamera" : "Camera", de ? kMrKindDe[k] : kMrKindEn[k], k == now ? (de ? " (gew\303\244hlt)" :
        " (chosen)") : "");
    if (wn) why[0] = 0;
    return true;
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kMachineRoomOpts[] = {   TRUMENU_MODULE_TABLE(MachineRoom, OPTS)
    {"MachineRoom", "NeverShowRides", "0", "0.23.78 (MRB1, mr.noride): 1 = a camera ride of the game in dlc2_machine_room is "
                                           "never shown: the camera switch of 3586 f7\n(gamebase f52 / f53 mode 8) is left out, "
                                           "TruMenu posts the ride's end (vt 60) - the end hook vt 64 runs as after the ride;\n"
                                           "0 = the rides play (or as [CamRides] SkipRides says)"},
    {"MachineRoom", "NeverShowAll", "0", "0.23.78 (MRB1, mr.norideall): 1 = the same in every unit (a checkpoint right after "
                                         "such a ride is held OtherHoldS seconds)"},
    {"MachineRoom", "WarpLog", "1", "0.23.78 (MRB1, mr.warplog): 1 = a [Camera] warp line when Lara jumps > 300 u within 30 s "
                                    "after a hidden ride"},
    {"MachineRoom", "CheckpointHold", "1", "0.23.78 (MRB1, mr.cphold): 1 = while a puzzle step is open (its ride hidden or "
                                           "skipped, its dispatcher still working), a checkpoint\nof the machine room is held "
                                           "(no snapshot) and set again after the step - a death redoes the step, later the "
                                           "column is up"},
    {"MachineRoom", "CheckpointDrop", "0", "0.23.78 (MRB1, mr.cpdrop): 1 = a held checkpoint is dropped, not set again"},
    {"MachineRoom", "ColumnStages", "1", "0.23.78 (MRB1, mr.colstages): 1 = the interior stage (unit 25393 f7, sticky +192) "
                                         "follows the column at rest (initial 0 .. idle_three 3)"},
    {"MachineRoom", "PlaceLara", "0", "0.23.78 (MRB1, mr.placelara): 1 = mr.solve puts Lara into the middle of the column "
                                      "first"},
    {"MachineRoom", "SolveParts", "1", "0.23.78 (MRB1, mr.solveparts): 1 = mr.solve sends SolvePartsList at the end (bridges, "
                                       "switches, cobra solved)"},
    {"MachineRoom", "SolveCheckpoint", "1", "0.23.78 (MRB1, mr.solvecp): 1 = mr.solve sets SolveCheckpointId at the end"},
    {"MachineRoom", "ColumnCarry", "1", "0.23.78 (MRB1, mr.carry): 1 = during mr.solve Lara rides on the top plate (height "
                                        "from the column's bone 1 every frame)"},
    {"MachineRoom", "ColumnCarryAll", "0", "0.23.78 (MRB1, mr.carryall): 1 = also on every column ride of the game (Lara in "
                                           "the middle on the plate)"},
    {"MachineRoom", "ColumnCarryFlight", "1", "0.23.78 (MRB1, mr.carryflight): 1 = flight during the carry; 0 = position "
                                              "only"},
    {"MachineRoom", "ColumnCarryStage", "1", "0.23.78 (MRB1, mr.carrystage): 1 = the interior stage is set before the "
                                             "landing (the static disc under the plate)"},
    {"MachineRoom", "ColumnCarrySafe", "1", "0.23.78 (MRB1, mr.carrysafe): 1 = on an abort while the column moves Lara goes "
                                            "onto the column's own floor"},
    {"MachineRoom", "SolveCam", "1", "0.23.78 (MRB1, mr.cam): 1 = mr.solve plays the own camera; 0.23.79: ONE path for the "
                                     "whole ride (CamKind), photo mode with the carry's flight on"},
    {"MachineRoom", "CamKind", "0", "0.23.79 (MRB2, mr.camkind): the Solve camera - 0 corkscrew (CamRadius / CamHeight / "
                                    "CamTurns / CamFromDeg), 1 circle above\n(Circle*), 2 tower (Tower*: fixed above the "
                                    "end height, watches Lara), 3 elevator (Lift*: fixed height above the plate, circles "
                                    "with it)"},
    {"MachineRoom", "Shake", "0", "0.23.78 (MRB1, mr.shake): 1 = the camera shakes (ShakeAmp / ShakeHz); 0.23.79: shaky = "
                                  "an extra for every camera kind, default off"},
    {"MachineRoom", "ShakeFade", "1", "0.23.78 (MRB1, mr.shakefade): 1 = the shake fades out over the last ShakeFadeS "
                                      "seconds"},
    {"MachineRoom", "CamBackToGame", "1", "0.23.78 (MRB1, mr.camback): 1 = photo.off CamBackMs after the path"},
    {"MachineRoom", "CleanCapture", "1", "0.23.79 (MRB2, mr.clean): 1 = view.clean while mr.solve runs (nothing of TruMenu "
                                         "in the picture; back as before at the end)"},
    {"MachineRoom", "CarryPredict", "1", "0.23.79 (MRB2, mr.carrypredict): 1 = the carry writes Lara one frame ahead (the "
                                         "column's last step added; 0.23.78 lagged up to 29 u)"},
    {"MachineRoom", "Log", "1", "0.23.78 (MRB1, mr.log): 1 = [MachineRoom] lines (refusals and errors always)"},
    {"MachineRoom", "GuardH4x", "1", "0.23.78 (MRB1, mr.guard): 1 = after mr.solve the column's entry 2 is blocked while it "
                                     "is up (uber.hold 11688 block 2;\noff again at mr.solve / mr.reset): a later third "
                                     "switch would send entry 2 at idle_three = h4x"},
    {"MachineRoom", "ColumnCarryOffset", "7", "0.23.78 (MRB1, mr.carryoff): Lara's height above the top plate (units; the "
                                              "game's static discs lie 7 above it)"},
    {"MachineRoom", "ColumnCarryRadius", "1500", "0.23.78 (MRB1, mr.carryradius): carry / solve radius around the axis "
                                                 "(units)"},
    {"MachineRoom", "ColumnCarryLogMs", "500", "0.23.78 (MRB1, mr.carrylogms): a carry line every n ms (0 = start / end "
                                               "only)"},
    {"MachineRoom", "PlateOffset", "11672.85", "0.23.78 (MRB1, mr.plateoff): top plate = bone 1 z + this (COL1; checked at "
                                               "the start, Lara-relative when it does not fit)"},
    {"MachineRoom", "FloorOffset", "8816.4", "0.23.78 (MRB1, mr.flooroff): the column's own floor = bone 1 z + this (COL1)"},
    {"MachineRoom", "OtherHoldS", "30", "0.23.78 (MRB1, mr.otherhold): mr.norideall - a held checkpoint is set again after "
                                        "n s"},
    {"MachineRoom", "SolveCheckpointId", "10204", "0.23.78 (MRB1, mr.solvecpid): the checkpoint mr.solve sets at the end"},
    {"MachineRoom", "CamRadius0", "2500", "0.23.78 (MRB1, mr.camr0): spiral radius at the start (units)"},
    {"MachineRoom", "CamRadius1", "1800", "0.23.78 (MRB1, mr.camr1): spiral radius at the end (units)"},
    {"MachineRoom", "CamHeight0", "-2500", "0.23.78 (MRB1, mr.camh0): spiral height above Lara at the start (units)"},
    {"MachineRoom", "CamHeight1", "600", "0.23.78 (MRB1, mr.camh1): spiral height above Lara at the end (units)"},
    {"MachineRoom", "CamTurns", "1.5", "0.23.78 (MRB1, mr.camturns): spiral turns (minus = the other way)"},
    {"MachineRoom", "CircleRadius", "3000", "0.23.78 (MRB1, mr.circler): circle radius (units)"},
    {"MachineRoom", "CircleHeight", "2200", "0.23.78 (MRB1, mr.circleh): circle height above Lara (units)"},
    {"MachineRoom", "CircleTurns", "0.5", "0.23.78 (MRB1, mr.circleturns): circle turns"},
    {"MachineRoom", "CamLookZ", "100", "0.23.78 (MRB1, mr.camlookz): the camera looks at Lara + this height"},
    {"MachineRoom", "CamSeconds", "34", "0.23.78 (MRB1, mr.camsec): camera path seconds for the ride initial -> idle_three "
                                        "(32 s + rests)"},
    {"MachineRoom", "CamFov0", "0", "0.23.78 (MRB1, mr.camfov0): FOV at the start in degrees (0 = the game's)"},
    {"MachineRoom", "CamFov1", "0", "0.23.78 (MRB1, mr.camfov1): FOV at the end in degrees (0 = the game's)"},
    {"MachineRoom", "CamFromDeg", "-1", "0.23.78 (MRB1, mr.camfrom): start bearing around the axis (0 = +y, 90 = +x; -1 = "
                                        "the camera's angle now)"},
    {"MachineRoom", "ShakeAmp", "20", "0.23.78 (MRB1, mr.shakeamp): shake strength (units, 20 = 1 deg)"},
    {"MachineRoom", "ShakeHz", "6", "0.23.78 (MRB1, mr.shakehz): shake frequency (Hz)"},
    {"MachineRoom", "ShakeFadeS", "3", "0.23.78 (MRB1, mr.shakefades): the shake fades out over the last n seconds"},
    {"MachineRoom", "CamBackMs", "1500", "0.23.78 (MRB1, mr.cambackms): photo.off n ms after the camera path"},
    {"MachineRoom", "CircleFromDeg", "-1", "0.23.79 (MRB2, mr.circlefrom): circle above - start bearing (-1 = the camera's "
                                           "angle now)"},
    {"MachineRoom", "TowerRadius", "2500", "0.23.79 (MRB2, mr.towerr): tower - distance from the column's axis (units)"},
    {"MachineRoom", "TowerHeight", "15500", "0.23.79 (MRB2, mr.towerh): tower - height above the start plate (units; the "
                                            "plate rises ~13900 to idle_three)"},
    {"MachineRoom", "TowerTurns", "0", "0.23.79 (MRB2, mr.towerturns): tower - turns (0 = fixed)"},
    {"MachineRoom", "TowerFromDeg", "-1", "0.23.79 (MRB2, mr.towerfrom): tower - bearing around the axis (-1 = the camera's "
                                          "angle now)"},
    {"MachineRoom", "LiftRadius", "2200", "0.23.79 (MRB2, mr.liftr): elevator - distance from the column's axis (units)"},
    {"MachineRoom", "LiftHeight", "300", "0.23.79 (MRB2, mr.lifth): elevator - height above Lara on the plate (units)"},
    {"MachineRoom", "LiftTurns", "1", "0.23.79 (MRB2, mr.liftturns): elevator - turns during the ride"},
    {"MachineRoom", "LiftFromDeg", "-1", "0.23.79 (MRB2, mr.liftfrom): elevator - start bearing (-1 = the camera's angle "
                                         "now)"},
    {"MachineRoom", "CamFloor", "150", "0.23.79 (MRB2, mr.camfloor): the camera never goes below the start plate + this "
                                      "(campath.play ... floor; a clamp gets a [CamPath] line)"},
    {"MachineRoom", "LandHoldS", "0.3", "0.23.79 (MRB2, mr.landhold): at the landing Lara stays exactly on plate + offset "
                                        "for n s, then flight off"},
    {"MachineRoom", "SolvePartsList", "11682:3 11683:0 11683:4 11676:4 11689:4 11686:0 11686:4 11685:3 11673:0 11673:4 11687:3",
     "0.23.78 (MRB1): mr.solve's part commands \"intro:entry\" in order (the dispatchers' entries: weight switches 3 =\n"
     "locked>disable, bridges 0 = extend / 4 = powered, cobra 11676 4 = link 1 disable); an entry waits while its object "
     "moves"},
};
const Item kMachineRoomItems[] = {   TRUMENU_MODULE_TABLE(MachineRoom, ITEMS)
    {"mr.noride", "bool", "0.23.78 0|1: the game's camera rides in the machine room are never shown (end hooks run; "
                          "[MachineRoom] NeverShowRides)", false, ValB<kBNoRide>, RunB<kBNoRide>, kTmSet},
    {"mr.norideall", "bool", "0.23.78 0|1: the same in every unit ([MachineRoom] NeverShowAll)", false, ValB<kBNoRideAll>,
     RunB<kBNoRideAll>, kTmSet},
    {"mr.warplog", "bool", "0.23.78 0|1: [Camera] warp line after a hidden ride ([MachineRoom] WarpLog)", false, ValB<kBWarpLog>,
     RunB<kBWarpLog>, kTmSet},
    {"mr.cphold", "bool", "0.23.78 0|1: hold a checkpoint while a puzzle step is open, set it again after ([MachineRoom] "
                          "CheckpointHold)", false, ValB<kBCpHold>, RunB<kBCpHold>, kTmSet},
    {"mr.cpdrop", "bool", "0.23.78 0|1: drop a held checkpoint ([MachineRoom] CheckpointDrop)", false, ValB<kBCpDrop>,
     RunB<kBCpDrop>, kTmSet},
    {"mr.colstages", "bool", "0.23.78 0|1: interior stage follows the column at rest ([MachineRoom] ColumnStages)", false,
     ValB<kBStages>, RunB<kBStages>, kTmSet},
    {"mr.solve", "action", "0.23.78: column 0 -> 1 -> 2 to the top, Lara carried, own camera, then solved parts + checkpoint "
                           "(save.backup mr_solve first)", true, ValState, RunSolve, kTmSession},
    {"mr.reset", "action", "0.23.78: reset for the next take - column down (entry 4 at idle_three), Lara into the middle, "
                           "stage 0", true, ValState, RunReset, kTmSession},
    {"mr.stop", "action", "0.23.78: end solve / reset / carry (safe drop)", true, ValState, RunStop, kTmSession},
    {"mr.state", "info", "0.23.78: steps, held checkpoint, column nodes, bone / plate / Lara, stage, carry, solve", false,
     ValState, nullptr, kTmReading},
    {"mr.placelara", "bool", "0.23.78 0|1: mr.solve puts Lara into the middle first ([MachineRoom] PlaceLara)", false,
     ValB<kBPlace>, RunB<kBPlace>, kTmSet},
    {"mr.solveparts", "bool", "0.23.78 0|1: mr.solve sets the puzzle parts solved ([MachineRoom] SolveParts)", false,
     ValB<kBSolveParts>, RunB<kBSolveParts>, kTmSet},
    {"mr.solvecp", "bool", "0.23.78 0|1: mr.solve sets the checkpoint ([MachineRoom] SolveCheckpoint)", false, ValB<kBSolveCp>,
     RunB<kBSolveCp>, kTmSet},
    {"mr.solvecpid", "action", "0.23.78 <intro>: the checkpoint mr.solve sets ([MachineRoom] SolveCheckpointId)", false,
     ValN<kNSolveCpId>, RunN<kNSolveCpId>, kTmSet},
    {"mr.carry", "bool", "0.23.78 0|1: Lara rides on the top plate during mr.solve ([MachineRoom] ColumnCarry)", false,
     ValB<kBCarry>, RunB<kBCarry>, kTmSet},
    {"mr.carryall", "bool", "0.23.78 0|1: also on every column ride of the game ([MachineRoom] ColumnCarryAll)", false,
     ValB<kBCarryAll>, RunB<kBCarryAll>, kTmSet},
    {"mr.carryflight", "bool", "0.23.78 0|1: flight during the carry ([MachineRoom] ColumnCarryFlight)", false,
     ValB<kBCarryFlight>, RunB<kBCarryFlight>, kTmSet},
    {"mr.carrystage", "bool", "0.23.78 0|1: stage before the landing ([MachineRoom] ColumnCarryStage)", false,
     ValB<kBCarryStage>, RunB<kBCarryStage>, kTmSet},
    {"mr.carrysafe", "bool", "0.23.78 0|1: abort -> the column's own floor ([MachineRoom] ColumnCarrySafe)", false,
     ValB<kBCarrySafe>, RunB<kBCarrySafe>, kTmSet},
    {"mr.carryoff", "action", "0.23.78<units>: Lara above the plate ([MachineRoom] ColumnCarryOffset)", false, ValN<kNCarryOff>,
     RunN<kNCarryOff>, kTmSet},
    {"mr.carryradius", "action", "0.23.78<units>: carry radius ([MachineRoom] ColumnCarryRadius)", false, ValN<kNCarryRadius>,
     RunN<kNCarryRadius>, kTmSet},
    {"mr.carrylogms", "action", "0.23.78<ms>: carry line every n ms ([MachineRoom] ColumnCarryLogMs)", false, ValN<kNCarryLogMs>,
     RunN<kNCarryLogMs>, kTmSet},
    {"mr.plateoff", "action", "0.23.78<units>: top plate = bone 1 + this ([MachineRoom] PlateOffset)", false, ValN<kNPlateOff>,
     RunN<kNPlateOff>, kTmSet},
    {"mr.flooroff", "action", "0.23.78<units>: column floor = bone 1 + this ([MachineRoom] FloorOffset)", false,
     ValN<kNFloorOff>, RunN<kNFloorOff>, kTmSet},
    {"mr.otherhold", "action", "0.23.78<s>: mr.norideall hold time ([MachineRoom] OtherHoldS)", false, ValN<kNOtherHold>,
     RunN<kNOtherHold>, kTmSet},
    {"mr.cam", "bool", "0.23.78 0|1: mr.solve plays the own camera ([MachineRoom] SolveCam)", false, ValB<kBCam>, RunB<kBCam>, kTmSet},
    {"mr.camkind", "action", "0.23.79 <0..3>: the Solve camera - 0 corkscrew, 1 circle above, 2 tower, 3 elevator "
                             "([MachineRoom] CamKind)", false, ValN<kNCamKind>, RunN<kNCamKind>, kTmSet},
    {"mr.shake", "bool", "0.23.78 0|1: camera shake; 0.23.79: shaky for every camera kind, default off ([MachineRoom] Shake)",
     false, ValB<kBShake>, RunB<kBShake>, kTmSet},
    {"mr.clean", "bool", "0.23.79 0|1: clean capture - view.clean while mr.solve runs ([MachineRoom] CleanCapture)", false,
     ValB<kBClean>, RunB<kBClean>, kTmSet},
    {"mr.carrypredict", "bool", "0.23.79 0|1: carry one frame ahead ([MachineRoom] CarryPredict)", false, ValB<kBPredict>,
     RunB<kBPredict>, kTmSet},
    {"mr.circlefrom", "action", "0.23.79<deg>: circle start bearing, -1 = now ([MachineRoom] CircleFromDeg)", false,
     ValN<kNCircleFrom>, RunN<kNCircleFrom>, kTmSet},
    {"mr.towerr", "action", "0.23.79<units>: tower distance from the axis ([MachineRoom] TowerRadius)", false, ValN<kNTowerR>,
     RunN<kNTowerR>, kTmSet},
    {"mr.towerh", "action", "0.23.79<units>: tower height above the start plate ([MachineRoom] TowerHeight)", false,
     ValN<kNTowerH>, RunN<kNTowerH>, kTmSet},
    {"mr.towerturns", "action", "0.23.79<turns>: tower turns, 0 = fixed ([MachineRoom] TowerTurns)", false, ValN<kNTowerTurns>,
     RunN<kNTowerTurns>, kTmSet},
    {"mr.towerfrom", "action", "0.23.79<deg>: tower bearing, -1 = now ([MachineRoom] TowerFromDeg)", false, ValN<kNTowerFrom>,
     RunN<kNTowerFrom>, kTmSet},
    {"mr.liftr", "action", "0.23.79<units>: elevator distance from the axis ([MachineRoom] LiftRadius)", false, ValN<kNLiftR>,
     RunN<kNLiftR>, kTmSet},
    {"mr.lifth", "action", "0.23.79<units>: elevator height above Lara ([MachineRoom] LiftHeight)", false, ValN<kNLiftH>,
     RunN<kNLiftH>, kTmSet},
    {"mr.liftturns", "action", "0.23.79<turns>: elevator turns ([MachineRoom] LiftTurns)", false, ValN<kNLiftTurns>,
     RunN<kNLiftTurns>, kTmSet},
    {"mr.liftfrom", "action", "0.23.79<deg>: elevator start bearing, -1 = now ([MachineRoom] LiftFromDeg)", false,
     ValN<kNLiftFrom>, RunN<kNLiftFrom>, kTmSet},
    {"mr.camfloor", "action", "0.23.79<units>: camera never below the start plate + this ([MachineRoom] CamFloor)", false,
     ValN<kNCamFloor>, RunN<kNCamFloor>, kTmSet},
    {"mr.landhold", "action", "0.23.79<s>: Lara exactly on the plate before flight off ([MachineRoom] LandHoldS)", false,
     ValN<kNLandHold>, RunN<kNLandHold>, kTmSet},
    {"mr.shakefade", "bool", "0.23.78 0|1: shake fades out at the end ([MachineRoom] ShakeFade)", false, ValB<kBShakeFade>,
     RunB<kBShakeFade>, kTmSet},
    {"mr.camback", "bool", "0.23.78 0|1: back to the game camera after the path ([MachineRoom] CamBackToGame)", false,
     ValB<kBCamBack>, RunB<kBCamBack>, kTmSet},
    {"mr.camr0", "action", "0.23.78<units>: spiral radius start ([MachineRoom] CamRadius0)", false, ValN<kNCamR0>, RunN<kNCamR0>, kTmSet},
    {"mr.camr1", "action", "0.23.78<units>: spiral radius end ([MachineRoom] CamRadius1)", false, ValN<kNCamR1>, RunN<kNCamR1>, kTmSet},
    {"mr.camh0", "action", "0.23.78<units>: spiral height start ([MachineRoom] CamHeight0)", false, ValN<kNCamH0>, RunN<kNCamH0>, kTmSet},
    {"mr.camh1", "action", "0.23.78<units>: spiral height end ([MachineRoom] CamHeight1)", false, ValN<kNCamH1>, RunN<kNCamH1>, kTmSet},
    {"mr.camturns", "action", "0.23.78<turns>: spiral turns ([MachineRoom] CamTurns)", false, ValN<kNCamTurns>,
     RunN<kNCamTurns>, kTmSet},
    {"mr.circler", "action", "0.23.78<units>: circle radius ([MachineRoom] CircleRadius)", false, ValN<kNCircleR>,
     RunN<kNCircleR>, kTmSet},
    {"mr.circleh", "action", "0.23.78<units>: circle height ([MachineRoom] CircleHeight)", false, ValN<kNCircleH>,
     RunN<kNCircleH>, kTmSet},
    {"mr.circleturns", "action", "0.23.78<turns>: circle turns ([MachineRoom] CircleTurns)", false, ValN<kNCircleTurns>,
     RunN<kNCircleTurns>, kTmSet},
    {"mr.camlookz", "action", "0.23.78<units>: look at Lara + this ([MachineRoom] CamLookZ)", false, ValN<kNCamLookZ>,
     RunN<kNCamLookZ>, kTmSet},
    {"mr.camsec", "action", "0.23.78<s>: camera path seconds ([MachineRoom] CamSeconds)", false, ValN<kNCamSec>, RunN<kNCamSec>, kTmSet},
    {"mr.camfov0", "action", "0.23.78<deg>: FOV start, 0 = the game's ([MachineRoom] CamFov0)", false, ValN<kNCamFov0>,
     RunN<kNCamFov0>, kTmSet},
    {"mr.camfov1", "action", "0.23.78<deg>: FOV end, 0 = the game's ([MachineRoom] CamFov1)", false, ValN<kNCamFov1>,
     RunN<kNCamFov1>, kTmSet},
    {"mr.camfrom", "action", "0.23.78<deg>: start bearing, -1 = the camera's now ([MachineRoom] CamFromDeg)", false,
     ValN<kNCamFrom>, RunN<kNCamFrom>, kTmSet},
    {"mr.shakeamp", "action", "0.23.78<units>: shake strength ([MachineRoom] ShakeAmp)", false, ValN<kNShakeAmp>,
     RunN<kNShakeAmp>, kTmSet},
    {"mr.shakehz", "action", "0.23.78<Hz>: shake frequency ([MachineRoom] ShakeHz)", false, ValN<kNShakeHz>, RunN<kNShakeHz>, kTmSet},
    {"mr.shakefades", "action", "0.23.78<s>: shake fade-out ([MachineRoom] ShakeFadeS)", false, ValN<kNShakeFadeS>,
     RunN<kNShakeFadeS>, kTmSet},
    {"mr.cambackms", "action", "0.23.78<ms>: photo.off after the path ([MachineRoom] CamBackMs)", false, ValN<kNCamBackMs>,
     RunN<kNCamBackMs>, kTmSet},
    {"mr.log", "bool", "0.23.78 0|1: [MachineRoom] lines ([MachineRoom] Log)", false, ValB<kBLog>, RunB<kBLog>, kTmSet},
    {"mr.guard", "bool", "0.23.78 0|1: after mr.solve block the column's entry 2 while it is up - h4x ([MachineRoom] "
                         "GuardH4x)", false, ValB<kBGuard>, RunB<kBGuard>, kTmSet},
};
const QbRow kMachineRoomRows[] = {   TRUMENU_MODULE_TABLE(MachineRoom, ROWS)
    {"Maschinenraum (DLC 2)", "Machine room (DLC 2)", "-", "mr_main", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Stand", "State", "mr.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"Kamerafahrten des Spiels nie zeigen", "Never show the game's camera rides", "mr.noride", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"... in allen Units (experimentell)", "... in every unit (experimental)", "mr.norideall", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"... dort Checkpoint halten ... (s)", "... hold a checkpoint there ... (s)", "mr.otherhold", "", kQbAction, -1, kQcNone, 0,
     kQbWhite, kQfLine},
    {"Sprung nach versteckter Fahrt protokollieren", "Log the warp after a hidden ride", "mr.warplog", "", kQbBool, -1, kQcNone,
     0, kQbWhite, 0},
    {"Checkpoint nach dem R\303\244tselschritt (halten, neu setzen)", "Checkpoint after the puzzle step (hold, set again)",
     "mr.cphold", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Nicht neu setzen (Schritt nach Tod wiederholen)", "Do not set it again (redo the step after a death)", "mr.cpdrop", "",
     kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Innenr\303\244ume passend zur S\303\244ule (Stufe je H\303\266he)", "Column interiors as in the game (stage per height)",
     "mr.colstages", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Protokoll ([MachineRoom])", "Log ([MachineRoom] lines)", "mr.log", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"L\303\266sen (Aufnahme)", "Solve (take)", "-", "mr_solve", kQbGroup, -1, kQcNone, 0, 0, kQfSub},
    {"L\303\266sen: S\303\244ule ganz hoch", "Solve: column all the way up", "mr.solve", "", kQbAction, -1, kQcNone, 0,
     kQbCheat, kQfConfirm},
    {"Zur\303\274cksetzen f\303\274r n\303\244chste Aufnahme", "Reset for next take", "mr.reset", "", kQbAction, -1, kQcNone, 0,
     kQbCheat, kQfConfirm},
    {"Anhalten (sicher absetzen)", "Stop (safe drop)", "mr.stop", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Lara in die Mitte setzen", "Put Lara in the middle", "mr.placelara", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Am Ende: R\303\244tselteile gel\303\266st", "At the end: puzzle parts solved", "mr.solveparts", "", kQbBool, -1, kQcNone,
     0, kQbWhite, 0},
    {"Am Ende: Checkpoint setzen", "At the end: set the checkpoint", "mr.solvecp", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Checkpoint-Intro ...", "Checkpoint intro ...", "mr.solvecpid", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Danach Befehl 2 der S\303\244ule sperren (h4x)", "Afterwards block the column's entry 2 (h4x)", "mr.guard", "", kQbBool,
     -1, kQcNone, 0, kQbWhite, 0},
    {"Mitfahren auf der Platte", "Carry on the plate", "-", "mr_carry", kQbGroup, -1, kQcNone, 0, 0, kQfSub},
    {"Lara f\303\244hrt auf der Platte mit (L\303\266sen)", "Column ride: carry Lara on the top plate", "mr.carry", "", kQbBool,
     -1, kQcNone, 0, kQbWhite, 0},
    {"... auch bei jeder Fahrt des Spiels", "Carry: also on every column ride (not only Solve)", "mr.carryall", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Fliegen w\303\244hrend der Fahrt", "Carry: flight during the ride (off = position only)", "mr.carryflight", "", kQbBool,
     -1, kQcNone, 0, kQbWhite, 0},
    {"Stufe vor der Landung setzen", "Carry: set the interior stage before landing", "mr.carrystage", "", kQbBool, -1, kQcNone,
     0, kQbWhite, 0},
    {"Abbruch: auf den S\303\244ulenboden", "Carry: on abort put Lara on the column's own floor", "mr.carrysafe", "", kQbBool,
     -1, kQcNone, 0, kQbWhite, 0},
    {"H\303\266he \303\274ber der Platte ... (Einheiten)", "Carry: height above the plate ... (units)", "mr.carryoff", "",
     kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Radius um die Achse ... (Einheiten)", "Carry: start radius around the axis ... (units)", "mr.carryradius", "", kQbAction,
     -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Protokoll alle ... ms", "Carry: log lines every ... (ms)", "mr.carrylogms", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     kQfLine},
    {"Platte = Knochen + ... (Einheiten)", "Top plate = bone + ... (units)", "mr.plateoff", "", kQbAction, -1, kQcNone, 0,
     kQbWhite, kQfLine},
    {"S\303\244ulenboden = Knochen + ... (Einheiten)", "Column floor = bone + ... (units)", "mr.flooroff", "", kQbAction, -1,
     kQcNone, 0, kQbWhite, kQfLine},
    {"Eine Bildfolge voraus (Nachlauf)", "Carry: one frame ahead (no lag)", "mr.carrypredict", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Landung: genau auf der Platte ... (s)", "Landing: exactly on the plate for ... (s)", "mr.landhold", "", kQbAction, -1,
     kQcNone, 0, kQbWhite, kQfLine},
    {"Kamera (L\303\266sen)", "Camera (Solve)", "-", "mr_cam", kQbGroup, -1, kQcNone, 0, 0, kQfSub},
    {"Eigene Kamera beim L\303\266sen", "Own camera on the column ride", "mr.cam", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    // 0.23.79 (MRB2): the four kinds as rows (rowView marks the chosen one)
    {"Kamera: Korkenzieher", "Camera: corkscrew", "mr.camkind", "0", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Kamera: Kreis oben", "Camera: circle above", "mr.camkind", "1", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Kamera: Turm", "Camera: tower", "mr.camkind", "2", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Kamera: Fahrstuhl", "Camera: elevator", "mr.camkind", "3", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Shaky (Wackeln, jede Kamera)", "Shaky (shake, any camera)", "mr.shake", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Saubere Aufnahme (nichts von TruMenu)", "Clean capture (nothing of TruMenu)", "mr.clean", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Kamera nie unter Startplatte + ...", "Camera never below the start plate + ... (units)", "mr.camfloor", "", kQbAction,
     -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Wackeln klingt am Ende aus", "Shake fades out at the end", "mr.shakefade", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Danach zur\303\274ck zur Spielkamera", "Back to the game camera afterwards", "mr.camback", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Schraube: Radius Start ...", "Spiral: radius start ... (units)", "mr.camr0", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     kQfLine},
    {"Schraube: Radius Ende ...", "Spiral: radius end ... (units)", "mr.camr1", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Schraube: H\303\266he Start ...", "Spiral: height start ... (units)", "mr.camh0", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     kQfLine},
    {"Schraube: H\303\266he Ende ...", "Spiral: height end ... (units)", "mr.camh1", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     kQfLine},
    {"Schraube: Runden ...", "Spiral: turns ...", "mr.camturns", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Kreis: Radius ...", "Circle: radius ... (units)", "mr.circler", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Kreis: H\303\266he ...", "Circle: height ... (units)", "mr.circleh", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Kreis: Runden ...", "Circle: turns ...", "mr.circleturns", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Kreis: Startwinkel ...", "Circle: start bearing ... (deg)", "mr.circlefrom", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     kQfLine},
    {"Turm: Abstand zur Achse ...", "Tower: distance from the axis ... (units)", "mr.towerr", "", kQbAction, -1, kQcNone, 0,
     kQbWhite, kQfLine},
    {"Turm: H\303\266he \303\274ber Startplatte ...", "Tower: height above the start plate ... (units)", "mr.towerh", "",
     kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Turm: Runden ... (0 = fest)", "Tower: turns ... (0 = fixed)", "mr.towerturns", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     kQfLine},
    {"Turm: Winkel ...", "Tower: bearing ... (deg)", "mr.towerfrom", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Fahrstuhl: Abstand zur Achse ...", "Elevator: distance from the axis ... (units)", "mr.liftr", "", kQbAction, -1,
     kQcNone, 0, kQbWhite, kQfLine},
    {"Fahrstuhl: H\303\266he \303\274ber Lara ...", "Elevator: height above Lara ... (units)", "mr.lifth", "", kQbAction, -1,
     kQcNone, 0, kQbWhite, kQfLine},
    {"Fahrstuhl: Runden ...", "Elevator: turns ...", "mr.liftturns", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Fahrstuhl: Startwinkel ...", "Elevator: start bearing ... (deg)", "mr.liftfrom", "", kQbAction, -1, kQcNone, 0,
     kQbWhite, kQfLine},
    {"Blickh\303\266he \303\274ber Lara ...", "Look height above Lara ... (units)", "mr.camlookz", "", kQbAction, -1, kQcNone,
     0, kQbWhite, kQfLine},
    {"Dauer der Kamerafahrt ... (s)", "Camera path length ... (s)", "mr.camsec", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     kQfLine},
    {"Startwinkel ... (Grad, -1 = jetzt)", "Start bearing ... (deg, -1 = now)", "mr.camfrom", "", kQbAction, -1, kQcNone, 0,
     kQbWhite, kQfLine},
    {"Blickwinkel Start ... (Grad)", "FOV start ... (deg)", "mr.camfov0", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Blickwinkel Ende ... (Grad)", "FOV end ... (deg)", "mr.camfov1", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Wackeln: St\303\244rke ...", "Shake strength ... (units)", "mr.shakeamp", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     kQfLine},
    {"Wackeln: Hz ...", "Shake: Hz ...", "mr.shakehz", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Wackeln: Ausklingen ... (s)", "Shake: fade-out ... (s)", "mr.shakefades", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     kQfLine},
    {"Zur\303\274ck nach ... ms", "Back after ... (ms)", "mr.cambackms", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
};
const QbHelp kMachineRoomHelp[] = {   TRUMENU_MODULE_TABLE(MachineRoom, HELP)
    // (help rows hold at most 60 characters per language)
    {"mr.state", "", "Schritte, Checkpoint, S\303\244ule, Stufe, Mitfahrt|Steps, checkpoint, column, stage, carry"},
    {"mr.noride", "", "Spielfahrten nie zeigen, Ende-Haken laufen|Never show the game's rides, end hooks run"},
    {"mr.norideall", "", "Dasselbe in allen Units (experimentell)|The same in every unit (experimental)"},
    {"mr.warplog", "", "Zeile, wenn Lara nach der Fahrt springt|Line when Lara jumps after a hidden ride"},
    {"mr.cphold", "", "Checkpoint im R\303\244tselschritt halten|Hold the checkpoint inside a puzzle step"},
    {"mr.cpdrop", "", "Gehaltenen Checkpoint verwerfen|Drop a held checkpoint"},
    {"mr.colstages", "", "Innenraum-Stufe folgt der S\303\244ule|Interior stage follows the column"},
    {"mr.log", "", "[MachineRoom]-Zeilen an / aus|[MachineRoom] lines on / off"},
    {"mr.solve", "", "S\303\244ule 0-1-2 hoch, Lara f\303\244hrt mit, Kamera|Column 0-1-2 up, Lara rides, own camera"},
    {"mr.reset", "", "S\303\244ule runter, Lara in die Mitte|Column down, Lara into the middle"},
    {"mr.stop", "", "L\303\266sen / Mitfahrt beenden (sicher)|End solve / carry (safe drop)"},
    {"mr.placelara", "", "L\303\266sen setzt Lara zuerst in die Mitte|Solve puts Lara into the middle first"},
    {"mr.solveparts", "", "Am Ende Br\303\274cken / Schalter gel\303\266st|At the end bridges / switches solved"},
    {"mr.solvecp", "", "Am Ende Checkpoint setzen|At the end set the checkpoint"},
    {"mr.solvecpid", "*", "Checkpoint-Intro f\303\274r das Ende|Checkpoint intro for the end"},
    {"mr.carry", "", "Lara f\303\244hrt auf der Platte mit|Lara rides on the top plate"},
    {"mr.carryall", "", "Mitfahren bei jeder Fahrt des Spiels|Carry on every column ride of the game"},
    {"mr.carryflight", "", "Fliegen w\303\244hrend der Fahrt|Flight during the ride"},
    {"mr.carrystage", "", "Stufe vor der Landung setzen|Set the stage before the landing"},
    {"mr.carrysafe", "", "Abbruch: auf den S\303\244ulenboden|Abort: onto the column's own floor"},
    {"mr.carryoff", "*", "H\303\266he \303\274ber der Platte (Einheiten)|Height above the plate (units)"},
    {"mr.carryradius", "*", "Radius um die Achse (Einheiten)|Radius around the axis (units)"},
    {"mr.carrylogms", "*", "Mitfahr-Zeile alle n ms|Carry line every n ms"},
    {"mr.plateoff", "*", "Platte = Knochen 1 + Wert|Top plate = bone 1 + value"},
    {"mr.flooroff", "*", "S\303\244ulenboden = Knochen 1 + Wert|Column floor = bone 1 + value"},
    {"mr.cam", "", "Eigene Kamera beim L\303\266sen|Own camera during Solve"},
    {"mr.camkind", "*", "Kamera f\303\274r L\303\266sen w\303\244hlen|Choose the Solve camera"},   // 0.23.79 (MRB2)
    {"mr.shake", "", "Shaky: Wackeln, jede Kamera|Shaky: shake, any camera"},
    {"mr.clean", "", "Beim L\303\266sen nichts von TruMenu im Bild|Nothing of TruMenu in the picture while Solve runs"},
    {"mr.carrypredict", "", "Lara eine Bildfolge voraus (kein Nachlauf)|Lara one frame ahead (no lag)"},
    {"mr.landhold", "*", "Landung: so lange genau auf der Platte|Landing: this long exactly on the plate"},
    {"mr.camfloor", "*", "Kamera nie unter Startplatte + Wert|Camera never below the start plate + value"},
    {"mr.circlefrom", "*", "Kreis: Startwinkel (-1 = jetzt)|Circle: start bearing (-1 = now)"},
    {"mr.towerr", "*", "Turm: Abstand zur Achse|Tower: distance from the axis"},
    {"mr.towerh", "*", "Turm: H\303\266he \303\274ber Startplatte|Tower: height above the start plate"},
    {"mr.towerturns", "*", "Turm: Runden (0 = fest)|Tower: turns (0 = fixed)"},
    {"mr.towerfrom", "*", "Turm: Winkel (-1 = jetzt)|Tower: bearing (-1 = now)"},
    {"mr.liftr", "*", "Fahrstuhl: Abstand zur Achse|Elevator: distance from the axis"},
    {"mr.lifth", "*", "Fahrstuhl: H\303\266he \303\274ber Lara|Elevator: height above Lara"},
    {"mr.liftturns", "*", "Fahrstuhl: Runden|Elevator: turns"},
    {"mr.liftfrom", "*", "Fahrstuhl: Startwinkel (-1 = jetzt)|Elevator: start bearing (-1 = now)"},
    {"mr.shakefade", "", "Wackeln klingt am Ende aus|Shake fades out at the end"},
    {"mr.camback", "", "Danach zur\303\274ck zur Spielkamera|Back to the game camera afterwards"},
    {"mr.camr0", "*", "Schraube: Radius am Start|Spiral: radius at the start"},
    {"mr.camr1", "*", "Schraube: Radius am Ende|Spiral: radius at the end"},
    {"mr.camh0", "*", "Schraube: H\303\266he am Start|Spiral: height at the start"},
    {"mr.camh1", "*", "Schraube: H\303\266he am Ende|Spiral: height at the end"},
    {"mr.camturns", "*", "Schraube: Runden|Spiral: turns"},
    {"mr.circler", "*", "Kreis: Radius|Circle: radius"},
    {"mr.circleh", "*", "Kreis: H\303\266he \303\274ber Lara|Circle: height above Lara"},
    {"mr.circleturns", "*", "Kreis: Runden|Circle: turns"},
    {"mr.camlookz", "*", "Blick auf Lara + H\303\266he|Look at Lara + height"},
    {"mr.camsec", "*", "Dauer der Kamerafahrt (s)|Camera path length (s)"},
    {"mr.camfrom", "*", "Startwinkel um die Achse (-1 = jetzt)|Start bearing (-1 = now)"},
    {"mr.camfov0", "*", "Blickwinkel am Start (0 = Spiel)|FOV at the start (0 = the game's)"},
    {"mr.camfov1", "*", "Blickwinkel am Ende (0 = Spiel)|FOV at the end (0 = the game's)"},
    {"mr.shakeamp", "*", "Wackel-St\303\244rke (20 = 1 Grad)|Shake strength (20 = 1 deg)"},
    {"mr.shakehz", "*", "Wackel-Frequenz (Hz)|Shake frequency (Hz)"},
    {"mr.shakefades", "*", "Ausklingen \303\274ber n Sekunden|Fade-out over n seconds"},
    {"mr.cambackms", "*", "Zur\303\274ck zur Spielkamera nach n ms|Back to the game camera after n ms"},
    {"mr.otherhold", "*", "Haltezeit au\303\237erhalb (s)|Hold time in other units (s)"},
    {"mr.guard", "", "Nach L\303\266sen Befehl 2 sperren (h4x)|After Solve block entry 2 (h4x)"},
};
const TmSub kMachineRoomSubs[] = {
    {"Rides", "Kamerafahrten des Spiels nie zeigen (Kamera-Wechsel aus, Ende vt 60)",
     "Never show the game's camera rides (switch left out, end vt 60)"},
    {"Hold", "Checkpoint im R\303\244tselschritt halten und danach setzen (F2)",
     "Hold a checkpoint inside a puzzle step, set it after (F2)"},
    {"Stages", "Innenraum-Stufe passend zur S\303\244ule (Unit 25393 f7)", "Interior stage at the column's height (unit 25393 f7)"},
    {"Solve", "L\303\266sen: Kette 0-1-2, Mitfahren, eine Kamerafahrt (4 Arten + Shaky), Zur\303\274cksetzen",
     "Solve: chain 0-1-2, carry, one camera path (4 kinds + shaky), reset"},
};
const TmModule kMachineRoomModule = {
    "MachineRoom", "Maschinenraum", "Machine room",
    kMachineRoomSubs, static_cast<int>(_countof(kMachineRoomSubs)),
    kMachineRoomOpts, static_cast<int>(_countof(kMachineRoomOpts)),
    kMachineRoomItems, static_cast<int>(_countof(kMachineRoomItems)),
    kMachineRoomRows, static_cast<int>(_countof(kMachineRoomRows)),
    kMachineRoomHelp, static_cast<int>(_countof(kMachineRoomHelp)),
    MrReadOptions, MrStart, MrTick, MrShutdown, nullptr, MrItemWhy, MrModuleState,
    nullptr, nullptr, nullptr,               // beforeRestart, liveRepair, pollTick
    MrRowView,                               // 0.23.79 (MRB2): the camera kind rows
};
TmRegistrar g_machineRoomRegistrar(kMachineRoomModule);

}  // namespace trumenu
