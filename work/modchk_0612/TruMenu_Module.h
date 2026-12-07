// TruMenu module interface (MOD1, TruMenu 0.23.1; README "Modules").
//
// MODCHK-A DRAFT (2026-12-07 night, not compiled, not in src/asi/TruMenu): the next version of this header with every
// core declaration and every new TmModule field the night drafts ask for (CT1-A, HN2-A, PD1-A, GS8-A, UX1-A, RING-A,
// CS2-A, GEAR-A, WV-A, ERF-A, KLK-A, GL-A; work/<id>_0612/). Backward compatible: the 0.23.1 part is unchanged, new
// declarations are added below it, the new TmModule fields stand at the END (an initialiser that stops after "state",
// like TruMenu_Golden.cpp 0.23.1, leaves them nullptr). Nothing here is decided - the owner picks per field / block;
// a block that is not picked is deleted before the build. Workspace finding: docs\Befund-MODCHK-0612.md.
//
// TruMenu = the core TruMenu.cpp (menu frame, quick bar, command line, INI, log, game thread, module registry) plus
// one TruMenu_<Topic>.cpp per module. Build-TruAsi.ps1 compiles every src\asi\TruMenu\TruMenu_*.cpp into the same
// TruMenu.asi. A module:
//   1. includes this header and puts its code into namespace trumenu (its own helpers into an unnamed namespace inside),
//   2. lists its INI keys, command items, quick-bar rows and help rows in four tables, each opened by a line with
//      TRUMENU_MODULE_TABLE(<Name>, OPTS | ITEMS | ROWS | HELP) (tools/trumenu_sources.py splices them for the checkers),
//   3. fills one TmModule and registers it with a TmRegistrar object (static, before DllMain).
// The core puts the module's tables where its marker rows TRUMENU_MODULE_OPTS / _ITEMS / _ROWS / _HELP("<Name>") stand
// (kOpts, kItems, a bar page, kQbHelp), calls readOptions / start / gameTick / shutdown / weaponNote in the order of
// kTmKnown (TruMenu.cpp), and greys or hides the rows of a module that is off: not built in, [Modules] <Name>=0, or a
// sub-module whose itemWhy names a reason (e.g. failed byte checks). Commands of such a module answer
// "module <Name> off: <reason>"; menu.modules lists every module with its state.
// Everything a module may use from the core is declared below - nothing else of TruMenu.cpp is visible to it.
//
// MODCHK-A rules for the drafts (finding section 5):
//   - every src\asi\TruMenu\TruMenu_*.cpp is compiled by Build-TruAsi.ps1: a core patch draft (KLK-A
//     TruMenu_Performance.cpp, TruMenu_CoreCmdLine.cpp) or a fragment without namespace / include / TmModule (CT1-A,
//     PD1-A, RING-A) must never be copied there under that name - it goes into TruMenu.cpp or into a real module file.
//   - a name the core defines and this header declares must not be defined again in a module's unnamed namespace
//     (the call becomes ambiguous, C2872).
//   - TmModule is a positional aggregate (MSVC default C++14, no designated initialisers): a module that uses a new
//     field writes nullptr for every new field in front of it (see the field list below).
#pragma once
#include <windows.h>
#include "imgui.h"

namespace trumenu {

// ---- tables shared by the core and the modules (moved here from TruMenu.cpp) ----
// options (TruMenu.ini): every key with its default and comment ('\n' in a comment starts a new "; " line)
struct OptDef { const char *section, *key, *def, *comment; };
// command items: stable id, callable from the menu, the bar, the ring and TruLink ("menu <id> [arg]")
struct Item {
    const char *id, *type, *label;
    bool gameThread;                         // runner must run on the game thread (queued)
    void (*value)(char *, size_t);
    bool (*run)(const char *, char *, size_t);
};
// quick-bar rows (section "0.17 quick toggles" of TruMenu.cpp)
enum QbKind { kQbBool = 0, kQbValue, kQbAction, kQbInfo, kQbChoice, kQbLabel, kQbPlanned,
              kQbGroup,                    // 0.21.1: a collapsible group heading (arg = its key in [Quick] Closed)
              // 0.22.28 (Q90 test packages, section "0.22.28 test packages"; only on kQfTp rows so far):
              kQbCheck,                    // a TO TEST check (id "test.mark", arg = the check id): right = OK, left =
                                           // Fehler, X = skip, the same press again = open; created with test.add
              kQbSwitch,                   // a switch of TruMenu.switches.txt (id "sw.set", arg "<Plugin>:<Section>:<Key>"):
                                           // the page Fixes row itself (QbSwView / QbSwAct), no own state
              kQbNote,                     // a hint line (id "-", text = de / en), not selectable, runs nothing
              kQbSndMon };                 // 0.22.47: the sound monitor's live rows in its place (id snd.monitor, arg
                                           // "voices" / "history" / "rules"; section "0.22.47 bar")
enum QbFlag { kQfConfirm = 1, kQfBackup = 2,
              kQfLine = 4,                 // 0.21.11 (page Rettung): right / X puts "<id> <arg> " into the quick command
                                           // line (long menu: the command bar) - for items that need a typed argument
              kQfSub = 8,                  // 0.22.18: a kQbGroup inside the group before it (nesting level 1)
              kQfTp = 16,                  // 0.22.28: test-package content (Q90, docs\Testpakete-1111.md) - after the tests
                                           // each such row becomes a real row of its page or is deleted (owner 2026-11-11)
                                           // 0.22.44 (W2): the Q90 packages are archived (group Archiv / Alt)
              kQfTg = 32,                  // 0.22.44 (W2): content of a test guide package (docs\Testanleitung-1411.md,
                                           // packages A - F; block "TG 1411" of kQbTests) - rows of existing items only
              kQfLv2 = 64, kQfLv3 = 128,   // 0.22.53 W11: a kQbGroup / kQbLabel at nesting level 2 / 3 (the sound log trees)
              kQfTake = 256,               // 0.23.0 (GI1): a give-list weapon row - left = weapon.take <arg>
              kQfNoTake = 512 };           // 0.23.0 (GI1): a give-list gear row - left = why there is no take
enum QbCount { kQcNone = 0, kQcLayer, kQcTriggers, kQcTrgLabels, kQcLaraIn, kQcEncl, kQcLabels, kQcMarkup, kQcFlat, kQcOn,
               kQcCine, kQcAi,            // 0.19 kQcAi: enemies in the ai.dumb scope (last frame)
               kQcPhys,                   // 0.21.1: physics bodies used / capacity
               kQcDlcMark };              // 0.22.96: the live DLC marker beside its row (page Saves)
enum QbVal { kQvNone = 0, kQvDepth, kQvAlpha, kQvBright, kQvEncl, kQvSpeed, kQvPass, kQvLang, kQvTime, kQvMark, kQvWeapon,
             kQvAssist, kQvAiMode,       // 0.19 kQvAiMode: ai.mode purge / gate
             kQvSndPos, kQvSndLines, kQvSndSort,     // 0.20.1 sound list: corner, lines, order
             kQvShake, kQvRumble,                    // 0.21 camera shake / rumble 0 / 50 / 100 %
             kQvSpawnKind, kQvSpawnCount, kQvSpawnAt,     // 0.21.1 enemy spawn: kind (choice), count 1 .. 5, place
             kQvSndGroup,                                 // 0.21.8 sound group slider 0 .. 100 % (the row's item)
             kQvSubLang, kQvSubSize, kQvSubAlpha, kQvSubColour, kQvSubPos,   // 0.22.16 settings page: subtitles
             kQvVol, kQvMouse, kQvGfx3,                   // 0.22.16 volume 0 .. 128 / 8, mouse 1 .. 20, gfx 0 .. 2 (item)
             kQvStepRate,                                 // 0.22.18 cine.steprate 5 / 10 / 15
             kQvSubAlignV, kQvSubAlignH, kQvSubMargin,    // 0.22.18 subtitle alignment
             kQvVoiceLang,                                // 0.22.18 voice.lang
             kQvAtStyle,                                  // 0.22.40 menu.attracticon 0 .. 7 (Q126b); 0.22.41 0 .. 16
             kQvSoFade, kQvSoArea,                        // 0.22.51 sonar.fade (8 steps) / sonar.area (alle + the list)
             kQvSoTint,                                   // 0.22.52 sonar.tint aus / ein Farbton / je Bereich
             kQvHear,                                     // 0.22.53 W11 snd.hear <row arg> normal / stumm / solo
             kQvChapKeep,                                 // 0.22.56 chapter.keep: the chapter (choice row)
             kQvScrollStep,                               // 0.22.73 (M1a M2c) quick.step 1 .. 30 rows
             kQvToast,                                    // 0.22.80 (M-0312 ER0) toast.<key>: the key's own steps (QbRowArg)
             kQvGiveDelay,                                // 0.22.99 (GS7) golden.delay 0 / 250 / 500 / 1000 / 2000 / 3000 / 5000 ms
             kQvHintHide };                               // 0.23.0 (GI1) hints.autohide 0 / 3000 / 4000 / 6000 / 8000 / 10000 / 15000 ms
// colour 0 = the layer's; flags = QbFlag
struct QbRow { const char *de, *en, *id, *arg; int kind, layer, count, val; ImU32 colour; int flags; };
extern const ImU32 kQbWhite, kQbCheat;        // row colours (section "0.17 quick toggles")
// short help of a bar row: item + argument ("*" = any), "DE|EN"
struct QbHelp { const char *id, *arg, *text; };

// ---- the module interface ----
struct TmSub { const char *name, *de, *en; };   // a sub-module: name for menu.modules, title DE / EN
struct TmDraw;                                  // MODCHK-A (GL-A): the frame of DrawDebugView, opaque to modules
struct TmModule {
    const char *name;                         // [Modules] <name>, marker rows TRUMENU_MODULE_*("<name>")
    const char *de, *en;                      // title (menu.modules, the bar note of a module that is off)
    const TmSub *subs;
    int subN;
    const OptDef *opts;                       // INI keys (in place of TRUMENU_MODULE_OPTS("<name>") in kOpts)
    int optN;
    const Item *items;                        // command items (in place of TRUMENU_MODULE_ITEMS("<name>") in kItems)
    int itemN;
    const QbRow *rows;                        // bar rows (in place of TRUMENU_MODULE_ROWS("<name>") on a bar page)
    int rowN;
    const QbHelp *help;                       // bar help rows (searched after kQbHelp)
    int helpN;
    void (*readOptions)(const char *ini);     // every ReadOptions (start, settings.reset) - on or off
    void (*start)();                          // end of Start, after the core's byte checks (module on)
    void (*gameTick)();                       // game thread, once per game frame from PadHook (module on)
    void (*shutdown)();                       // DLL unload (module on); nullptr = nothing to put back
    void (*weaponNote)(const char *name, bool given);   // weapon.give / weapon.take (game thread, module on)
    bool (*itemWhy)(const char *id, char *why, size_t n);   // true + reason = the item's sub-module has no state now
    void (*state)(char *o, size_t n);         // one line of menu.modules (sub-modules and their state)
    // ---- MODCHK-A draft: optional fields, nullptr = not used (every one needs its core call site, finding 3.2) ----
    // position after "state": 1 beforeRestart, 2 liveRepair, 3 itemWhyArg, 4 rowState, 5 drawWorld, 6 wantsDraw,
    // 7 pictureRgba, 8 presentTick, 9 parent. Order = the proposed build order of their first user (finding 4).
    void (*beforeRestart)(const char *what);  // CS2-A: core RunCpReload right before [0xe7f0b8] |= 0x80000 (game thread;
                                              // covers cp.reload, chapter.cp, the B5 reload, KLK-A CpReloadNow)
    bool (*liveRepair)(const char *what, DWORD oldPlayer, DWORD oldSo, DWORD newPlayer, DWORD newSo, char *note,
                       size_t nn);            // CS2-A: core B5AfterSwitch before the reload is armed; true = no reload
    bool (*itemWhyArg)(const char *id, const char *arg, char *why, size_t n);   // GEAR-A: like itemWhy for one row
                                              // (id + arg, e.g. "gear.give g_grapple" greyed in DLC 2); asked first
    bool (*rowState)(const char *id, const char *arg, char *o, size_t n);       // WV-A: the value column of the
                                              // module's kQbInfo rows by (id, arg); false = the item's value() as now
    void (*drawWorld)(const TmDraw *d);       // GL-A: render thread, inside DrawDebugView after HtDraw (module on)
    bool (*wantsDraw)();                      // GL-A: render thread, ORed into the DrawDebugView gate of the Present path
    unsigned char *(*pictureRgba)(const char *key, int *w, int *h, char *what, size_t n);   // ERF-A: render thread, a
                                              // toast picture key the module owns ("spa:<id>"); RGBA from PngFromMemory,
                                              // freed by the core like a PngLoadFile picture; nullptr = not mine
    void (*presentTick)();                    // KLK-A variant B: render thread, once per Present (module on)
    const char *parent;                       // MODCHK-A variant B (finding 1.3): the module this file is a sub-module
                                              // of ("Golden" for GoldenStyle): listed under it, off when it is off
};
bool ModuleRegister(const TmModule *module);   // TruMenu.cpp; false = registry full (logged at the start)
struct TmRegistrar {
    explicit TmRegistrar(const TmModule &module) { ModuleRegister(&module); }
};
// marker rows in the core tables: the module's table takes their place (nothing when it is not built in / hidden)
#define TRUMENU_MODULE_OPTS(name) {"@module", name, "", ""}
#define TRUMENU_MODULE_ITEMS(name) {"@module", "module", name, false, nullptr, nullptr}
#define TRUMENU_MODULE_ROWS(name) {name, name, "@module", name, kQbNote, -1, kQcNone, 0, 0, 0}
#define TRUMENU_MODULE_HELP(name) {"@module", name, ""}
// the line in front of a module table (a comment for the compiler, the anchor for tools/trumenu_sources.py)
#define TRUMENU_MODULE_TABLE(name, kind)

// ---- what a module may use from the core ----
// log, answers, arguments, INI
void Log(int level, _Printf_format_string_ const char *fmt, ...);
void Out(char *out, size_t size, _Printf_format_string_ const char *fmt, ...);
bool BoolArg(const char *arg, bool current);  // "" toggles, "0" / "1" / on / true set
int OptInt(const char *ini, const char *section, const char *key);   // default from the tables (kOpts + modules)
void IniKeepInt(const char *section, const char *key, long value);   // writes one key of TruMenu.ini now
extern int g_qbLang;                          // bar language: 0 de, 1 en
// game memory (every read / write guarded; false = not readable / not written)
bool ReadDword(DWORD address, DWORD *out);
bool ReadWord(DWORD address, WORD *out);
bool ReadByte(DWORD address, BYTE *out);
bool WriteBytes(DWORD address, const void *data, size_t size);
bool HexBytesAt(DWORD address, const char *hex);   // byte check: hex pairs, spaces ignored
extern volatile LONG g_ownExceptions;         // exceptions caught in TruMenu's own game calls
extern const DWORD kPlayerPtr, kMainState, kStreamFlags;   // GameTracker player, main state (1 = in play), stream flags
// player, weapons, objects
bool InLevel();
DWORD PlayerState();
int ObjectId(const char *name);               // object list id of an object name, 0 = none
bool WeaponSlotsHave(const char *name);       // the weapon object in one of the 15 slots (either hand)
int InstanceCountOf(int objectId);            // instances of an object id in the instance list
extern const DWORD kGiveWeapon, kMaxAmmo;     // WM::GiveWeaponByName 0x7161f0, MaxAmmo 0x6eeae0
extern bool g_weaponOk, g_ammoOk, g_slotsOk, g_maxAmmoOk, g_p5Ok;   // the core's byte checks (Start)
bool CosDoppelFlag();                         // the doppelganger plays (DLC 2)
bool GoldenCostumeBusy(char *why, size_t n);  // a costume switch until the new Lara after its reload
extern volatile LONG g_dpad;                  // [DLC2] DPad (also: the golden shotgun for the doppelganger)
int RewardBit(int index);                     // the game's reward table bit (0 / 1, -1 = not readable)
bool ToastEnqueue(const char *header, const char *title, const char *text, const char *score, char *o, size_t n);
// scripts, UI screens, PDA
bool PullOk();                                // native-to-script call 0x575fb0 + 0x57b380 checked (puzzle.pull)
int SpVtEntries(DWORD so, WORD vt, DWORD *out, int max);   // the chain's functions of a script vt
DWORD S5ScriptObject(DWORD id);               // a resident script object by section id, 0 = not resident
bool S5PdaSafe(char *why, size_t n);          // the PDA cannot be open now (writes to its script are safe)
bool UiStackHas(DWORD screen);                // a ScriptUIScreen is on the UI stack [0xcdc9fc]
const DWORD kUsScript = 23339;                // the golden shotgun's unlock screen (also [Hints] UnlockScreen)
extern volatile LONG g_haMs, g_hnOn, g_hnUsWant;   // [Hints] AutoHideMs, the 0x78bb0a hook in, [Hints] UnlockScreen
                                              // (MODCHK-A: defined in the core today; HN2-A moves the definition into
                                              // TruMenu_Hints.cpp - the core's then go in the same step)

// ======================================================================================================================
// MODCHK-A additions (draft). "core n" = defined in TruMenu.cpp 0.23.1 at line n (only this line is new);
// "NEW" = the core needs a new (small) definition too. Each block names the draft that asks for it.
// ======================================================================================================================
// ---- shared helpers (several drafts) ----
bool ReadString(DWORD address, char *out, size_t size);   // core 3284; HN2-A, UX1-A
bool ReadFloats(DWORD address, float *out, int count);    // core 1610; WV-A, GL-A
DWORD HandleInstance(DWORD handle);           // core 6896: a weapon slot handle -> instance, 0 = none; GS8-A, WV-A
const char *ShotSource(const char *item);     // core 39380: "ring" / "TruLink" / the item name for "(src=...)"; PD1-A
extern int g_experimental;                    // core 1314 ([Menu] Experimental). KLK-A wrote "bool": the core's type is
                                              // int - a bool declaration would not compile (C2371)
extern const ImU32 kQbPlayer, kQbBlue, kQbGrey, kQbSound;   // core 53496 - 53503 row colours; HN2-A, PD1-A, ERF-A
// ---- Golden (GS8-A) ----
const char *SafePauseReason(bool timeScale);  // core 5068 (keeps "= true" in its definition; a default here as well
                                              // would be C2572 - modules pass the argument); "" = safe now
const char *SlBusyWhy(char *o, size_t n);     // core 17195: the save system is not idle ("" = idle)
int __cdecl B7SaveGate(int arg);              // core 71385: the checkpoint handler's SAVE_SaveGame(0) with the gates
extern volatile LONG g_b7Guard, g_b7NoSave;   // core 71311 / 71312: [Guard] on, "a guard intervened - no saves"
// ---- Golden style (UX1-A) - only for variant A / B of finding 1.3 (variant C = one file with Golden: not needed) ----
bool As3GameText(DWORD id, char *o, size_t n, DWORD *slot, DWORD *table);   // core 35711: a game text by id
// module to module (NOT declared here on purpose: a declaration would make one module's link depend on the other):
//   GsStyleOpen / GsStyleApply23339 / GsStyleBusy / GsStyleOwnsScreen (UX1-A) and GoldenScreenOn / GoldenSentenceOn
//   (Golden) - finding 2.1; variant C puts both into TruMenu_Golden.cpp, variant B passes them as function pointers.
// ---- Continue, sub-module Colors (RING-A) - until TruMenu_Continue.cpp exists ----
extern volatile LONG g_as3Esc;                // core 35685: [Saves] ContinueLabelEsc
extern bool g_as3Swapped;                     // core 35694: the label pointer is swapped now
extern int g_as3Shown;                        // core 35695: the part the label was last set for (-1 = none)
bool As3MenuNow();                            // core 35699: the top main menu ([0xe7ed60] = 10, [0xfae8da] = 3)
// (CT1-A needs 13 more As2 / As3 internals - it is core code until the Continue cut, finding 1.2, not declared here)
// ---- Costume (CS2-A) ----
int B5StaleScan(DWORD oldPlayer, DWORD oldSo, DWORD oldSo2, char *list, size_t ln);   // core 68449
bool B5CosWrite(int id, char *why, size_t wn);   // core 68503: +0x20c (s16) of the live and the snapshot block = id
// ---- DLC 2 doppelganger gear (GEAR-A) ----
extern bool g_gearOk;                         // core 6894: gear code verified (Start)
bool GearGiveChecked(const char *name, char *o, size_t n);   // NEW: RunGearGive (core 6983) without the
                                              // [Menu] Experimental gate (g_gearOk, main state 1, ObjectId, loadable)
bool CallGameVoid(DWORD fn);                  // NEW: __try call of a cdecl void(void) on the game thread
// ---- Weapon values (WV-A) ----
DWORD WeaponManager();                        // core 6908: [[0xfadb58]+0x500]
bool InstanceObjectName(DWORD inst, char *out, size_t size);   // core 6902
DWORD LoadedObject(int objectId);             // NEW one-liner = WvObject (core 7092); or WV-A calls WvObject directly
int WvIdOf(const char *name);                 // core 7301: cached ObjectId of the give lists
// ---- Rewards (KLK-A) ----
bool RewardResetOne(int index, long intro, char *o, size_t n);   // NEW: RunRewardReset's body without the cp.reload
bool RewardCheckOk();                         // NEW: RrCheck() - the 9 byte checks kRrChecks
long RewardSpotIntro(int index, const char **part);   // NEW: kRewardSpots lookup (0 = not in the list)
DWORD GameBlock(bool snapshot);               // NEW: [0xc59264] live / [0xc59268] snapshot game block
bool CpReloadNow(char *o, size_t n);          // NEW: RunCpReload(nullptr, o, n) (core 34384; fires beforeRestart)
// ---- Achievements (ERF-A) ----
unsigned char *PngFromMemory(const unsigned char *bytes, size_t size, int *w, int *h, char *what, size_t n);   // NEW:
                                              // the stb_image part of PngLoadFile without the file read
bool ToastEnqueuePicture(const char *header, const char *title, const char *text, const char *score, const char *picture,
                         bool real, char *o, size_t n);   // NEW: ToastEnqueue + picture key ("" = as now) + real unlock
                                              // (no toast.sound.solo); ToastEnqueue stays for the old callers
// ---- Guide lines (GL-A) - render thread unless marked ----
bool TmWorldLine(const TmDraw *d, const float *a, const float *b, ImU32 colour, float thick, bool dashed, bool onTop);
                                              // NEW: DvLine (core 11367) + dashed + onTop (past the depth buffer)
bool TmWorldToScreen(const TmDraw *d, const float *p, ImVec2 *out);   // NEW: DvToCam + DvCamToScreen
ImDrawList *TmDrawList(const TmDraw *d);      // NEW
bool GroundProbe(const float *from, const float *to, float *hit, DWORD ignore);   // NEW = MdProbe (core 65689),
                                              // game thread only; false when its byte checks failed
bool LaraPosition(float *p);                  // NEW: the player's +0x20 position (x, y, z)
void LaraUnitName(char *o, size_t n);         // NEW = PosLaraUnit (core 59784)
DWORD ActiveCheckpointId();                   // NEW: [[0xc59264]+0x90] / +0x114 as the debug view reads it
bool PortalOfUnit(const char *unit, const char *target, const float *near_, float *centre, float *normal);   // NEW:
                                              // PosPortalTo (core 59902) limited to one unit, nearest, with normal
DWORD InstanceByIntro(DWORD intro);           // NEW: first instance with +0x58 == intro ([0xd98d54], +8 next)
DWORD BikeNearest(float *dist, float *pos);   // NEW = B5Bike (core 69198)

}  // namespace trumenu
