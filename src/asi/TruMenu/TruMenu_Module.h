// TruMenu module interface (MOD1, TruMenu 0.23.1; README "Modules").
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
#pragma once
#include <windows.h>
#include "imgui.h"

namespace trumenu {

// ---- tables shared by the core and the modules (moved here from TruMenu.cpp) ----
// 0.23.12 (TMS1, bar page TruMenu -> Remember switches): what a key / an item is for "Keep settings on close"
// ([Menu] KeepSettingsOnClose) and "Keep cheats on close" ([Menu] KeepCheatsOnClose). The class sits where the key /
// item is defined (OptDef::keep, Item::keep); a row without it is kTmSet - so a new module's keys and items are handled
// without any list in the core:
//   kTmSet     a setting: written at once with KeepSettingsOnClose=1, for the session only with 0
//   kTmCheat   a cheat: written ([CheatsKept] <item id> for items) and restored at the start only with KeepCheatsOnClose=1
//   kTmSession   only for the session, never written (diagnosis logs / traces)
//   kTmMenuState the menu's own state ([Quick] Closed / Recent / LastPage, [Favorites] Ids, the two Keep switches):
//                always written
//   kTmReading   no setting: a state / reading of the game (menu.open, player.control, ...) - never kept, never listed
//                as a setting
enum TmKeep { kTmSet = 0, kTmCheat, kTmSession, kTmMenuState, kTmReading };
// options (TruMenu.ini): every key with its default and comment ('\n' in a comment starts a new "; " line);
// keep = TmKeep (0.23.12; left out = kTmSet)
struct OptDef { const char *section, *key, *def, *comment; int keep; };
// command items: stable id, callable from the menu, the bar, the ring and TruLink ("menu <id> [arg]")
struct Item {
    const char *id, *type, *label;
    bool gameThread;                         // runner must run on the game thread (queued)
    void (*value)(char *, size_t);
    bool (*run)(const char *, char *, size_t);
    int keep;                                // 0.23.12 (TMS1): TmKeep (left out = kTmSet)
    const char *ini;                         // 0.23.12: "<Section>:<Key>" the item's value is written to after a run
                                             // (items whose runner does not write its start key itself); nullptr = none
    bool atStart;                            // 0.23.13 (ST2): the key of Item::ini has no start read of its own - the
                                             // core runs the item once with the key's value in the first level
                                             // (TmLinksTick; the runner's own checks decide). Left out = false
    const char *sets;                        // 0.23.15 (DS1): where the item stands on bar page TruMenu, ';' between
                                             // the words (nullptr = nowhere): "diag" = a diagnosis point of "Diagnostics
                                             // at start" ([Menu] DiagAtStart switches it on in the first level);
                                             // "<set>[-][:<on>[:<off>]]" = a member of the switch set <set> (test,
                                             // explore, climb, fight): '-' = in the set but unticked by default; on / off
                                             // = the arguments the set runs (left out: "1" / "0"; an empty off = nothing
                                             // to undo). A new module's item places itself here - no list in the core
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
             kQvHintHide,                                 // 0.23.0 (GI1) hints.autohide 0 / 3000 / 4000 / 6000 / 8000 / 10000 / 15000 ms
             kQvUnlockStyle,                              // 0.23.3 (UX2) golden.style 0 .. 3 (0.23.4 GR2: .pause gone)
             kQvPoolGuard,                                // 0.23.82 (CRS3) costume.poolguard 0 .. 2
             kQvCtlSeconds };                             // 0.23.83 (CTL1) control.seconds 3 .. 60 s
// colour 0 = the layer's; flags = QbFlag
struct QbRow { const char *de, *en, *id, *arg; int kind, layer, count, val; ImU32 colour; int flags; };
extern const ImU32 kQbWhite, kQbCheat;        // row colours (section "0.17 quick toggles")
// short help of a bar row: item + argument ("*" = any), "DE|EN"
struct QbHelp { const char *id, *arg, *text; };

// ---- the module interface ----
struct TmSub { const char *name, *de, *en; };   // a sub-module: name for menu.modules, title DE / EN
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
    // 0.23.53 (CS2): two optional fields at the end (left out = nullptr, older modules stay valid)
    void (*beforeRestart)(const char *what);  // core RunCpReload, right before [0xe7f0b8] |= 0x80000 (game thread; covers
                                              // cp.reload, chapter.cp and the reload after a costume switch)
    bool (*liveRepair)(const char *what, DWORD oldPlayer, DWORD oldSo, DWORD newPlayer, DWORD newSo, char *note,
                       size_t nn);            // core B5AfterSwitch, before the reload is armed (game thread); true = the
                                              // module repaired the switch, no reload
    // 0.23.69 (TMB2): optional, at the end (left out = nullptr)
    void (*pollTick)();                       // game thread, every PadHook poll whose game clock did not move - the world
                                              // is paused (pause menu, photo mode, time.pause: gameTick does not run) or a
                                              // further pad poll of the same frame; keep it to one flag while idle
    // 0.23.76 (BCS2a): optional, at the end (left out = nullptr)
    bool (*rowView)(const char *id, const char *arg, bool de, char *label, size_t ln, char *why, size_t wn);
                                              // a bar / ring / menu row of one of the module's items with its argument:
                                              // label = the row's text now ("" = the table's), why = the grey reason ("" =
                                              // usable); false = nothing to say. Render thread, every frame of an open
                                              // bar: no game calls - read what the module keeps on the game thread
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
// 0.23.13 (ST2): the bar rows of a TruMenu.ini key, found at run time from Item::ini, the items' texts ("[Section] Key")
// and the key's comment (an item id in it) over every page's rows - modules included, no list. page / src = the first
// row (page index in the bar, row index in its table); false = no row. how: "ini", "text" or "comment"
bool TmKeyRow(const char *section, const char *key, int *page, int *src, const char **itemId, const char **how);
int OptInt(const char *ini, const char *section, const char *key);   // default from the tables (kOpts + modules)
void IniKeepInt(const char *section, const char *key, long value);   // writes one key of TruMenu.ini now
                                              // (0.23.12: or for the session only - the key's OptDef::keep class)
void IniKeep(const char *section, const char *key, const char *value);   // 0.23.30 (GSU1): the same for a text value
void OptString(const char *ini, const char *section, const char *key, char *out, DWORD size);   // default from the tables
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
bool TmPlayerBody(int id);                    // 0.23.62 (CST2): the object's type record is a player record
// 0.23.53 (CS2): module Costume - the 0.22.70 (B5 P1) costume switch parts of the core it uses
int B5StaleScan(DWORD oldPlayer, DWORD oldSo, DWORD oldSo2, char *list, size_t ln);   // instance scripts holding the old Lara
bool B5CosWrite(int id, char *why, size_t wn);   // (s16) +0x20c of the live and the snapshot game block := id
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
// 0.23.7 (GR3): which script a ScriptUIScreen is - its ScriptType ([[screen+0x240]+8], checked; 0 = none) and the
// compare with the resident script of a section id. Never read the id at root +0x14: the ScriptType ctor overwrites it.
DWORD ScreenScriptType(DWORD screen);
bool ScreenIsScript(DWORD screen, DWORD id);
const DWORD kUsScript = 23339;                // the golden shotgun's unlock screen (also [Hints] UnlockScreen)
extern volatile LONG g_haMs, g_hnOn, g_hnUsWant;   // [Hints] AutoHideMs, the 0x78bb0a hook in, [Hints] UnlockScreen
// 0.23.2 (GR1): a module item that chains core items calls them, never copies them
bool ItemRunNow(const char *id, const char *arg, char *o, size_t n);   // game thread: the item's runner now (module check
                                                                       // included); false + o = unknown / refused / failed
extern int g_experimental;                    // [Cheat] Experimental (the game-thread cheats refuse without it)
bool CinematicNow();                          // an in-game cinematic plays (tru+0x53f00; false when its check failed)
void CurrentUnit(char *out, size_t size);     // the current unit name ("" = none)
const char *UnitGroupOf(const char *unit);    // its unit-list group ("DLC 1", "DLC 2", "Base game l7", ...), nullptr = none
int AsPartOf(const char *unit);               // 0.23.74 (PD5, module Pda): 0 main game, 1 DLC 1, 2 DLC 2 (group, else prefix)
// 0.23.3 (UX2): the unlock message styles (module Golden, sub-module UnlockStyle)
bool ReadString(DWORD address, char *out, size_t size);                  // a zero-ended string, guarded
bool As3GameText(DWORD id, char *o, size_t n, DWORD *slot, DWORD *table);   // a game text by id (as 0x49a7a0)
extern volatile LONG g_hnWant;                // [Hints] NoFreeze (the popup class does not stop the game)
bool HaOk();                                  // [Hints] AutoHideMs byte checks (popup tick 0x4ccf20)
unsigned __int64 HaNow();                     // the popup manager's clock (0x597f70)
void HaNodeSet(DWORD node, unsigned __int64 now, LONG ms);   // a popup node's time -1 -> shown + ms (the game closes it)
// 0.23.32 (MRG3 A12): a pausing screen is up that is neither a hint popup nor 23339 (the pause menu, the PDA) - the
// core's HN5 test for "flag +0x50 1 -> 0 is not an accept"
bool HaOtherPauses();
// 0.23.32 (MRG3 A12 C): pad A rising edges seen in PadHook while the pad is the game's - g_apEdges with no other
// pausing screen up, g_apPaused with one (the pause menu, the PDA: never an accept); counters only, read them as deltas
extern volatile LONG g_apEdges, g_apPaused;
extern volatile LONG g_apBoxNode;             // module Golden's box waiting for a pad A (HN5b AcceptNoJump arms for it)
// 0.23.28 (HN5): 1 = the bench hint "trumenu_hint" keeps -1 (no AutoHideMs) and goes on accept (hint.show ... 0)
extern volatile LONG g_haKeepBench;
// 0.23.28b (HN5): the ESC colour 0x47760e (text between two ESC) has one owner at a time; rgb 0x00RRGGBB,
// kEscColourGame gives it back. false = held by the other owner or the byte checks failed (err says which)
const LONG kEscOwnerContinue = 1, kEscOwnerBench = 2;
const DWORD kEscColourGame = 0x0063d1f7;
bool EscColourSet(LONG owner, DWORD rgb, const char *why, char *err, size_t n);
bool EscColourParse(const char *arg, DWORD *rgb);   // gold, blue, green, red, white, violet, orange or rrggbb
extern volatile LONG g_clOwner;
// 0.23.28b (HN5): a script bitmap member (instance data + member = handle, +4 = the UI bitmap), its texture id; a new
// id only when it is in the texture hash [0xc56fdc] (the game's lookup has no null test)
DWORD RgBitmap(DWORD inst, DWORD member);
bool TexLoaded(DWORD id, char *why, size_t n);
bool BitmapTexture(DWORD bmp, DWORD id, DWORD *old, char *err, size_t n);
// (GSU1b): size (scale property [B+0x28], setter 0x59c950) and colour (setter 0x5a1180) of a UI bitmap; game thread
bool BitmapScaleRead(DWORD bmp, float *xyz);
bool BitmapScaleSet(DWORD bmp, const float *xyz, char *err, size_t n);
bool BitmapColourRead(DWORD bmp, float *rgba);
bool BitmapColourSet(DWORD bmp, const float *rgba, char *err, size_t n);
// 0.23.34 (GSU1d): position property [W+0x24] of a UI widget (bitmap or text; vec3 vtable 0x851f10, back pointer
// checked; setter 0x59c950) and the widget of a uitext member; game thread
bool WidgetPosRead(DWORD w, float *xyz);
bool WidgetPosSet(DWORD w, const float *xyz, char *err, size_t n);
DWORD RgTextWidget(DWORD inst, DWORD member);
// the unlock message's screens decide themselves whether they stop the game: 1 = ours, runs; 0 = ours, stops (as the
// original); -1 = not ours (the core's [Hints] rules apply). screen = ScriptUIScreen (0 = unknown), scriptObj = its
// script object (popup node +0x18 / ScriptUIScreen +0x240), cls = its script id (0 = unknown). Set by module Golden.
extern int (*g_unlockOwner)(DWORD screen, DWORD scriptObj, DWORD cls);
// 0.23.4 (GR2): 1 = module Golden needs the 0x78bb0a hook (golden.hold 0: its unlock message runs) even with
// [Hints] NoFreeze / UnlockScreen off; the core's HnTick puts the hook in while any of the three is set
extern volatile LONG g_hnUnlockWant;
// 0.23.4 (GR2): the state text of a module's bar row - a bool row shows "on (<text>)", an info row "<label>: <text>";
// false = none. Set by module Golden (nullptr = no module).
extern bool (*g_qbRowNote)(const char *id, bool de, char *o, size_t n);
// 0.23.5 (PAD1): module Pad - a simulated press over TruLink on the same path as the owner's pad
struct PadState {                             // XINPUT_STATE without including xinput.h (moved here from TruMenu.cpp)
    DWORD dwPacketNumber;
    WORD wButtons;
    BYTE bLeftTrigger, bRightTrigger;
    SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY;
};
// PadHook calls it right after the real XInputGetState, before TruMenu's own pad code (menu combo, quick bar, the
// main-menu LB / RB step) and before the game reads the state: the module may add buttons / triggers and must then
// raise dwPacketNumber (the game's poll 0x484b70 drops a state whose packet number equals the last one, 0x484b99).
// result = the real call's return value, byGame = the game itself called PadHook (return address in tru.exe).
// Set by module Pad (nullptr = no module).
extern void (*g_padMix)(DWORD index, PadState *state, DWORD result, bool byGame);
extern volatile LONG g_menuOpen, g_qbOpen, g_radOpen;   // TruMenu's big menu / quick bar / ring is open (owns the pad)
extern volatile LONG g_dpFrame;               // Present counter (frame number, DpTick)
extern volatile LONG g_dpTick;                // 0.23.20 (TL1): GetTickCount of the last Present (0 = none yet)
extern volatile DWORD g_renderThread;         // 0.23.20 (TL1): thread id of the game's Present call (0 = not seen yet)
// 0.23.6 (PAD2): every script print line (game thread, the NsCoreBase print natives, only while log.script is on -
// g_scriptLog = 1), after the core's own readers. Set by module Pad (game.mainmenu's player-status screen).
extern void (*g_scriptLine)(const char *line);
extern volatile LONG g_scriptLog;
// 0.23.22 (FRM1): the game.status word and loading screen for a [Frame] slow frame line - render thread, cheap (no ring
// walk). Set by module Pad (sub-module Status); nullptr = no module, the line leaves the part out.
extern void (*g_frameStatus)(char *o, size_t n);
// 0.23.35 (TRV1): module Story - the debug view's trigger and portal reads, Lara's position / unit (read guarded;
// TmLaraSet = the core's teleport write, game thread)
struct TmTrig {                               // one entry of the plane / volume trigger lists (DvTrigRead)
    DWORD inst;                               // the trigger instance
    LONG intro;                               // its intro id (instance +0x58)
    int kind;                                 // debug view layer 0 .. 7 (TmTrigKindName)
    BYTE shape;                               // 1 box, 2 sphere, 0 plane / unknown
    bool plane, enabled, player, known;       // plane list, +0x24 bit 31, +0x24 bit 30, geometry read
    float pos[3], rows[3][3], ext[3], radius; // world centre, local axes (rows), half extents, sphere radius
    char name[48];                            // object name ("triggervolume", ...)
};
int TmTriggers(TmTrig *out, int max, char *why, size_t wn);   // -1 = not readable (why)
const char *TmTrigKindName(int kind);
struct TmPortal { char owner[48], target[48]; float q[4][3], centre[3]; };   // a loaded unit's stream portal
int TmPortals(TmPortal *out, int max, char *why, size_t wn);  // -1 = not readable (why)
bool TmLaraPos(float *p);                     // Lara's position (player +0x20)
bool TmLaraSet(const float *p, const char *why);   // Lara to p (SetPlayerPosition)
void TmLaraUnit(char *o, size_t n);           // Lara's own stream unit ("" = none)
bool TmFlightOn();                            // flight (cheatMode) is on
bool TmUnitLoaded(const char *unit);          // the stream unit table has it loaded (state 2)
// 0.23.83 (CTL1): a module's last resort when an end it waits for never came (MachineRoom: a hidden ride's f8) - Lara's
// control byte 0x008ab4e6 = 1 with one [Control] line; false = [Control] GiveBack 0, control already on or no byte check
bool TmControlBack(const char *why);
// 0.23.36 (TRV1b): trigger.go picks the copy of the story point, portal.go logs the engine's sweep pair
void TmInstUnit(DWORD inst, char *o, size_t n);   // an instance's own stream unit (+0xe0, state 2; "" = not found)
bool TmIntroPos(LONG intro, float *p, char *unit, size_t un);   // first instance with that intro: position + unit
bool TmLaraOld(float *p);                     // Lara's old position +0xc0 (segment start of the signal sweep 0x5d2e50)
// 0.23.37 (TRV1c): portal.go / trigger.go walk Lara with the left stick (a position write is no movement for the engine)
bool TmCamAxes(float *fwd, float *right);     // the camera's forward / right in the ground plane (x, y, unit length;
                                              // matrix 0xe804a0); false = projection checks failed / not readable
// the left stick held for module Story: deg 0 = the camera's forward, clockwise; pct 1 .. 100 holds / turns it, 0
// releases it; polls = the pad polls with it so far. Released by module Pad when no call came for 400 ms. false + why
// = refused (no pad polled, TruMenu open, loading). Set by module Pad (nullptr = no module).
extern bool (*g_padSteer)(int deg, int pct, LONG *polls, char *why, size_t n);
// 0.23.41 (LDB1): module Loading - the loading bar. g_loadWant: render thread, every Present before the core decides
// whether it draws (cheap; true = draw this frame); g_loadDraw: inside the ImGui frame, after the other overlays and
// before the menu. Set by module Loading (nullptr = no module).
extern bool (*g_loadWant)();
extern void (*g_loadDraw)();
// 0.23.43 (LDB1b): module Pad's loading screen, as the [Frame] slow frame line shows it - 1 shown (main state 2 or the
// script line "Muting audio during the loading screen"), 0 off (front end, "ABOUT TO FADE OUT LOADING SCREEN"), -1
// unknown (main state 2 -> 1 with log.script off). Any thread, cheap (one read, a lock). Set by module Pad (sub-module
// Status); nullptr = no module. Module Loading tells a load's start and end by it (the death reload keeps main state 1).
extern int (*g_loadScreen)();
// 0.23.44 (TRV1d): module Loading's load state for other modules (module Story waits only for loading): 1 = a load runs
// now, 0 = none. loads = the number of the last load begun (0 = none yet), endAt = GetTickCount of its end (0 = runs /
// none), kind = what the last ended load was ("level load", "death reload", "loading screen, main state 1"). Any thread
// (module Loading's lock inside). Set by module Loading; nullptr = no module (then module Story uses its old waits).
extern int (*g_loadState)(LONG *loads, DWORD *endAt, char *kind, size_t kn);
// 0.23.65 (GFX2): module Graphics' file redirect (data A/B). Module Loading's RequestRead pass-through (MultiFS slot +0)
// asks it before the game's RequestRead 0x473600: the name to pass on - the request's own name, or a name kept for the
// process (the alternate folder). fs = the MultiFS. Main thread. Set by module Graphics (nullptr = no module).
extern const char *(*g_fileRedirect)(void *fs, const char *name);
// 0.23.65 (GFX2): 1 = module Loading's RequestRead pass-through is in the MultiFS slot (set by module Loading)
extern volatile LONG g_fileReadHooked;
// 0.23.65 (GFX2): one DWORD of HKCU\...\Tomb Raider: Underworld\Graphics (the core's gfx.next reader); false = none
bool GnRead(const char *name, DWORD *v);
// 0.23.44 (TRV1d): an item's value text as the bar shows it ("1", "0", ...); false = unknown item (core)
bool ItemValueText(const char *id, char *o, size_t n);
// 0.23.46 (MEMO1): module Mem's window "Memory / graphics" (sub-module View). g_memViewWant: render thread, every Present
// before the core decides whether it draws (cheap; true = draw this frame); g_memViewDraw: inside the ImGui frame after
// the sound list, device = this Present's IDirect3DDevice9 (read only: GetAvailableTextureMem). Set by module Mem
// (nullptr = no module).
extern bool (*g_memViewWant)();
extern void (*g_memViewDraw)(void *device);
// 0.23.51 (CSK1): module Pad's hold-B circle in a cutscene (sub-module HoldSkip). g_cineHoldWant: render thread, every
// Present before the core decides whether it draws (cheap; true = draw this frame); g_cineHoldDraw: inside the ImGui
// frame after the hint countdown. Set by module Pad (nullptr = no module).
extern bool (*g_cineHoldWant)();
extern void (*g_cineHoldDraw)();
// 0.23.46 (MEMO1): the unit pair of unit.here (game thread): main = the main unit, here = the unit Lara stands in (portal
// planes and the instances' sides, as the position overlay's "(here: ...)"). A call keeps that 500 ms reading of B1Tick
// on for 2 s (it runs otherwise only with the position overlay or unit.follow). false = no reading yet (not in a level,
// B1 byte checks failed)
bool TmUnitHere(char *main, size_t mn, char *here, size_t hn);
// 0.23.47 (CAM2b): the camera as the position overlay's "Cam" line shows it (position, facing, pitch; FcCameraText) -
// read only, any thread; "camera not read" when the camera is not readable
void TmCamText(char *o, size_t n);
// 0.23.55 (RS3): module Restart - the end of the process as game.quit does it
void ExitFlush(const char *why);              // game.quit's flush: flow line, TO TEST rows, history, pending settings,
                                              // TruMenu.log to the disk (no waits for a lock a hung thread may hold)
const char *ExitBusyWhy(char *o, size_t n);   // why ending the process now could cut a save write or a level load
                                              // (game.quit over TruLink's guards); "" = it may end
// 0.23.59 (PERF1): module Perf - live performance numbers (perf.snap, perf.watch, [Perf] lines, overlay line, purge).
// The core counts, the module reads deltas. Render thread: g_pfPresents, the QPC ticks inside TruMenu's Render (+ the
// shot hooks) and inside the game's Present call (d3d9 / driver, a vsync wait included), the longest Present-to-Present
// gap; game thread: TruMenu's own PadHook work (the real XInputGetState call taken out). Device draws: while g_perfDraws
// is set the render mode puts its pass-through into the device slots 82 / 81 (DrawIndexedPrimitive / DrawPrimitive) in a
// loaded level (also without [Debug] Enabled) and counts calls / primitives. 32-bit counters wrap: take DWORD deltas.
struct TmPerfCounters {
    LONG presents, padCalls, draws, prims;
    LONG64 qpcRender, qpcPresent, qpcPad, maxGap, freq;   // QPC ticks; maxGap = longest gap since the last TmPerfRead
};
extern volatile LONG g_perfDraws;             // set by module Perf: count device draws now
void TmPerfRead(TmPerfCounters *out);         // any thread; maxGap starts again after the read
void TmPerfDrawState(char *o, size_t n);      // the render mode's slots and why draws are not counted ("" = counted)
bool TmPhysCounts(LONG *used, LONG *cap, LONG *chunkdolls);   // the core's PhRead (bodies, capacity, chunkdoll count)
bool TmObjectName(int id, char *o, size_t n); // an object id's name (the core's ObjectName)
// render thread, every Present before the core decides whether it draws: true = draw the overlay line this frame;
// g_perfDraw draws it inside the ImGui frame after the memory window. Set by module Perf (nullptr = no module).
extern bool (*g_perfPresent)(void *device);
extern void (*g_perfDraw)();
// module Mem's cheap heap header (no walk): MB in use, room at the top, reserve; any thread. Set by module Mem.
extern bool (*g_memHeapBrief)(double *usedMb, double *roomMb, double *reserveMb);
// 0.23.60 (PERF2): PadHook's parts - every call site of PadHook (each tick, each module's gameTick, the queued items) has
// a slot with its QPC ticks, marks and the access violations on the game thread inside it (counting handler on); totals
// so far, the module takes deltas. A slot keeps its index; name nullptr = being taken (skip it).
struct TmPadPart {
    const char *name, *kind;                  // kind "" or "module "; a tick's name is its call text ("ChTick()")
    LONG64 qpc;
    LONG calls, faults;
    DWORD lastCode, lastAddr;                 // the last fault in that part: code address, data address
};
extern volatile LONG g_perfParts;             // set by module Perf: time the parts now (one flag test per site when 0)
int TmPadParts(TmPadPart *out, int max);      // any thread; returns the slots filled (in slot order)
LONG TmPadPartsFull();                        // sites not counted because the table was full
void TmFaultCount(bool on);                   // the counting vectored handler on / off (module Perf start / shutdown)
bool TmFaultCounting();
LONG TmFaultsAll();                           // access violations of the process while the handler is on
// 0.23.61 (PERF3): the sound tick's counters since the previous call as one text (W6 pool walks, voices, list steps,
// group search, VirtualQuery calls / ms and what the 0.22.92 single range would ask, read-cache hits, refused links,
// new starts, SnBuild, wave map builds, owner walks, [Sound] ReadCache); render thread, once a second (module Perf)
void TmSndPerfText(char *o, size_t n);
// 0.23.67 (BCS1): the numbers of the last TmSndPerfText window (per second: SnTick calls, VirtualQuery calls and ms,
// refused links, voices per W6 walk) - module Perf's [PerfWarn]; render thread, after TmSndPerfText
struct TmSndPerf { LONG ticks, vq, refused; double vqMs, voicesPerWalk; };
void TmSndPerfLast(TmSndPerf *out);
// 0.23.68 (CAM5): module Camera sub-module Path - own camera paths on the photo mode's FreeCamera
bool TmPhotoOn(char *o, size_t n);            // photo.on's runner (game thread); false + o = refused
bool TmPhotoActive(char *last, size_t n);     // photo mode on; last = its last on / off line (may be nullptr)
bool TmCamRead(float *pos, float *facing, float *pitch);   // the current camera as FcCamera (overlay degrees)
bool TmFreeCamOk(char *why, size_t n);        // the 23 photo-mode byte checks and the 3 cam.set checks
bool TmUnitShift(const char *unit, float *shift);   // a loaded unit's current shift P (pos.save's frame)
void TmGameFile(const char *file, char *o, size_t n);   // a file next to tru.exe
DWORD TmIntroInst(LONG intro);                // the first instance with that intro id (0 = none); walks the list
bool TmLevelChange(char *why, size_t n);      // a level change is pending (LevelChangePending)
// 0.23.78 (MRB1): module MachineRoom's checkpoint hold. The core's gate K (AsCheckpointSkip: the checkpoint handler,
// right before its SAVE_SaveGame(0) at 0x6a1e12) asks g_cpHoldAsk(record unit, checkpoint id) first while g_cpHoldWant
// is 1: true = no snapshot now (the module posts the checkpoint again later, INSTANCE_Post 0x196). g_cpHoldWant also
// keeps the gate at 0x6a1e12 in (B7GuardTick). Game thread. Set by module MachineRoom (nullptr / 0 = no module).
extern bool (*g_cpHoldAsk)(const char *unit, DWORD cp);
extern volatile LONG g_cpHoldWant;
// 0.23.79 (MRB2): photo.on that accepts flight (a module that holds Lara itself: mr.solve's carry); the owner's photo.on
// keeps the refusal. "instances <n>/1024" of the pool (core section "0.23.79 instance pool guard"; CRS1)
bool TmPhotoOnFlight(char *o, size_t n);
void TmPoolText(char *o, size_t n);

}  // namespace trumenu
