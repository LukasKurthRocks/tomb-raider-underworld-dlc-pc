// TruMenu_Continue_Default.cpp - DRAFT (CT1-A, 2026-12-06 night: not built, not part of Build-TruAsi.ps1 Sources).
// Sub-module "Default" of the proposed module "Continue" (CL1 cut: TruMenu_Continue.cpp + TruMenu_Continue_Colors.cpp,
// workspace docs/Befund-CL1-0612.md). Written against TruMenu 0.23.1 (MOD1, commit 3246901), section "0.22.90
// continue choice" (As3*) and "0.22.81 continue picks the file" (As2*). Integration points are marked "HOOK".
// Workspace finding: docs/Befund-CT1-0612.md.
//
// What it fixes (log TruMenu_ct_dlc2.log 2026-12-06 21:32 - 21:34, code TruMenu.cpp 0.23.1):
//   F1 The centre shows the game's "RESUME GAME" while no target is picked (g_as2Pick -1), but "Continue" then starts
//      As3DefaultPart() = the part whose autosave FILE was written last (As2NewestPart, ContinueLastPlayed 1). On
//      2026-12-06 21:32 that was DLC 1 (Autosave_DLC1 20:45:49 > Autosave_DLC2 20:44:39 > Autosave 18:20:26). The
//      label said "main game", the hidden start point was DLC 1, so RB stepped DLC 1 -> DLC 2: "SPIEL FORTSETZEN" -> RB
//      -> "DLC 2 FORTSETZEN" (log 650630, 651033, 651292). The afternoon (default = DLC 2) gave "SPIEL FORTSETZEN" -> RB
//      -> still "SPIEL FORTSETZEN" (target main, log 605867) -> RB -> DLC 1.
//   F2 "Last played" is the newest FILE, not the part played last: a run without a new autosave (21:33 DLC 2 from the
//      file, Lara never left checkpoint 9400) leaves DLC 1 as the default although the RAM snapshot is DLC 2
//      (log 651306: snapshot dlc_level2_start 9400). Continue without LB / RB would have read Autosave_DLC1 then
//      (As2StartRead: want = newest file 1, snapshot part 2 != 1 -> file) - static, not pressed live.
//   F3 No log line names the default part, its source or the file times - the night had to rebuild them from old
//      "[Saves] autosave write" lines.
//
// The fix (variants in the finding; this draft = recommendation A + P2-a + the log lines):
//   CtEffectiveDefault(): the part "Continue" starts without a pick, ONE rule for label, RB / LB start point and the
//   read: (1) [Saves] ContinueLastPlayedRam 1 and a level ran in this process: the RAM snapshot's part (no end record),
//   (2) else the newest usable file (as now), (3) else main. The label shows that part also without a pick
//   ([Saves] ContinueLabelDefault 1: "DLC n FORTSETZEN" for 1 / 2, the game's own text for main).

// ---------------------------------------------------------------------------------------------------------------------
// state
// ---------------------------------------------------------------------------------------------------------------------
volatile LONG g_ctLabelDefault = 1;              // [Saves] ContinueLabelDefault: the label also names the default part
volatile LONG g_ctLastPlayedRam = 1;             // [Saves] ContinueLastPlayedRam: a part played in this run goes first
volatile LONG g_ctPlayedPart = -1;               // the part of the last level that ran in this process (-1 = none yet)
char g_ctPlayedUnit[64] = "";                    // its unit (for the log)
enum { kCtSrcNone = 0, kCtSrcRam, kCtSrcFile, kCtSrcMain };
const char *const kCtSrcName[4] = {"-", "RAM snapshot (played in this run)", "newest autosave file", "main (no file)"};
struct CtDefault { int part, src; char unit[128]; DWORD cp; char files[240]; };

// ---------------------------------------------------------------------------------------------------------------------
// played part: game thread, once per game frame (TmModule::gameTick of module Continue)
// ---------------------------------------------------------------------------------------------------------------------
// HOOK gameTick: a level runs (main state 1, InLevel()) -> remember its part. Reads the checkpoint snapshot record
// [0xc59268] + 0x10 (the same record As2WhyLine prints as "snapshot"), so the part is the one Continue would restore.
void CtPlayedTick() {
    DWORD state = 0;
    if (!ReadDword(kMainState, &state) || state != 1 || !InLevel()) return;
    char unit[128];
    DWORD cp = 0;
    AsRecord(kAsSnapPtr, 0x10, unit, sizeof(unit), &cp);
    if (!unit[0]) return;
    const LONG part = AsPartOf(unit);
    if (part == g_ctPlayedPart && !_stricmp(unit, g_ctPlayedUnit)) return;
    const LONG was = InterlockedExchange(&g_ctPlayedPart, part);
    strncpy_s(g_ctPlayedUnit, sizeof(g_ctPlayedUnit), unit, _TRUNCATE);
    if (was == part) return;                      // same part, other unit: no line
    Log(1, "[Saves] continue default (D1): played part %s -> %s (snapshot %s %lu) - Continue without a pick starts %s "
           "while [Saves] ContinueLastPlayedRam %ld", was >= 0 && was <= 2 ? kAsPartTag[was] : "-", kAsPartTag[part],
        unit, cp, kAsPartTag[part], static_cast<LONG>(g_ctLastPlayedRam));
}

// ---------------------------------------------------------------------------------------------------------------------
// the one default rule
// ---------------------------------------------------------------------------------------------------------------------
// "main 2026-12-06 18:20:26, dlc1 20:45:49, dlc2 20:44:39" (local time of ftLastWriteTime, "-" = no file)
void CtFileTimes(const wchar_t *folder, char *o, size_t n) {
    size_t used = 0;
    o[0] = 0;
    for (int part = 0; part < 3; ++part) {
        wchar_t path[MAX_PATH];
        WIN32_FILE_ATTRIBUTE_DATA fa;
        FILETIME local;
        SYSTEMTIME t;
        As2Path(folder, part, path);
        if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fa) || !FileTimeToLocalFileTime(&fa.ftLastWriteTime, &local) ||
            !FileTimeToSystemTime(&local, &t)) {
            LabelAdd(o, n, &used, "%s%s -", used ? ", " : "", kAsPartTag[part]);
            continue;
        }
        LabelAdd(o, n, &used, "%s%s %04u-%02u-%02u %02u:%02u:%02u", used ? ", " : "", kAsPartTag[part], t.wYear, t.wMonth,
                 t.wDay, t.wHour, t.wMinute, t.wSecond);
    }
}
// the part Continue starts without a pick; replaces As3DefaultPart() and the "base" of As2StartRead
void CtEffectiveDefault(CtDefault *d) {
    wchar_t folder[MAX_PATH];
    char why[240];
    SaveInfo s;
    As2Folder(folder);
    CtFileTimes(folder, d->files, sizeof(d->files));
    AsRecord(kAsSnapPtr, 0x10, d->unit, sizeof(d->unit), &d->cp);
    d->part = 0;
    d->src = kCtSrcMain;
    if (As2StageMode() || !g_as2LastPlayed) return;   // stage tucf.b / ContinueLastPlayed 0: the main game, as now
    const LONG played = g_ctPlayedPart;
    if (g_ctLastPlayedRam && played >= 0 && d->unit[0] && AsPartOf(d->unit) == played &&
        !As2IsEndRecord(d->unit, d->cp)) {
        d->part = static_cast<int>(played);
        d->src = kCtSrcRam;
        return;
    }
    const int newest = As2NewestPart(folder);
    if (!As2FileUsable(folder, newest, &s, why, sizeof(why))) return;   // As2Pick falls back to main / dlc1 / dlc2
    d->part = newest;
    d->src = kCtSrcFile;
}
int CtDefaultPart() {
    CtDefault d;
    CtEffectiveDefault(&d);
    return d.part;
}

// ---------------------------------------------------------------------------------------------------------------------
// HOOKs in the 0.22.90 / 0.22.81 code (TruMenu_Continue.cpp after the CL1 cut)
// ---------------------------------------------------------------------------------------------------------------------
// HOOK As3DefaultPart(): `return CtDefaultPart();` - RB / LB then step from the part the label shows (F1).
// HOOK As2StartRead(): `const int base = g_as2LastPlayed ? CtDefaultPart() : 0;` - the read follows the same rule (F2).
//      The RAM branch below it stays: with src RAM the snapshot is the picked part -> "the game's way" as now.
// HOOK As3Tick(): the label part = the pick, else (ContinueLabelDefault 1) the default part:
//      const LONG pick = g_as2Pick;
//      const int shown = pick >= 0 && pick <= 2 ? static_cast<int>(pick) : g_ctLabelDefault ? CtLabelPart() : 0;
//      if (!g_as3On || (shown != 1 && shown != 2)) { As3LabelOff("no DLC target"); return; }
//      if (g_as3Shown == shown && (!g_as3Swapped || As3LabelOurs())) return;
//      As3LabelOn(shown);
//   CtLabelPart() caches the default for 1 s (CtEffectiveDefault reads three files' attributes and one record; the
//   poll runs every frame) and is cleared by As3EnterMenu / As3Step.
DWORD g_ctLabelAt = 0;
int g_ctLabelPart = 0;
int CtLabelPart() {
    const DWORD now = GetTickCount();
    if (g_ctLabelAt && now - g_ctLabelAt < 1000) return g_ctLabelPart;
    g_ctLabelAt = now | 1;
    g_ctLabelPart = CtDefaultPart();
    return g_ctLabelPart;
}
void CtLabelCacheClear() { g_ctLabelAt = 0; }

// HOOK As3EnterMenu(), after the L3 line: one D2 line - which part Continue starts now, why, and the file times
void CtMenuLine() {
    CtDefault d;
    CtLabelCacheClear();
    CtEffectiveDefault(&d);
    const LONG pick = g_as2Pick;
    Log(1, "[Saves] continue default (D2): without a pick Continue starts %s (%s); label %s; RB -> %s, LB -> %s (when there); "
           "snapshot %s %lu; played in this run %s; files %s; ContinueLastPlayed %ld, ContinueLastPlayedRam %ld, "
           "ContinueLabelDefault %ld; pick %s", kAsPartTag[d.part], kCtSrcName[d.src],
        d.part == 0 || !g_ctLabelDefault ? "the game's text" : d.part == 1 ? "DLC 1" : "DLC 2",
        kAsPartTag[(d.part + 1) % 3], kAsPartTag[(d.part + 2) % 3], d.unit[0] ? d.unit : "-", d.cp,
        g_ctPlayedPart >= 0 ? kAsPartTag[g_ctPlayedPart] : "-", d.files, static_cast<LONG>(g_as2LastPlayed),
        static_cast<LONG>(g_ctLastPlayedRam), static_cast<LONG>(g_ctLabelDefault),
        pick >= 0 && pick <= 2 ? kAsPartTag[pick] : "default");
}
// HOOK As3Step(dir, pad), before the loop: one D3 line - the start point and its source (the "was" of the existing
// "continue target=" line says only "default")
void CtStepLine(int dir, int cur, bool fromPick) {
    CtLabelCacheClear();
    Log(1, "[Saves] continue default (D3): %s from %s (%s)", dir > 0 ? "RB" : "LB", kAsPartTag[cur],
        fromPick ? "the pick" : "the default part, as the label shows it");
}
// HOOK AsContinue(), after the "continue pressed" line when pick is -1: D4 - the default at the press (F2 shows here)
void CtPressLine() {
    if (g_as2Pick >= 0) return;
    CtDefault d;
    CtEffectiveDefault(&d);
    Log(1, "[Saves] continue default (D4): no pick - the default part %s (%s; snapshot %s %lu; files %s)",
        kAsPartTag[d.part], kCtSrcName[d.src], d.unit[0] ? d.unit : "-", d.cp, d.files);
}

// ---------------------------------------------------------------------------------------------------------------------
// module tables (format TruMenu_Module.h; the rows go to bar page Saves, group Autosaves, under "Continue: choose
// autosave"; greyed with the reason when module Continue or its byte checks are off)
// ---------------------------------------------------------------------------------------------------------------------
TRUMENU_MODULE_TABLE(Continue, OPTS)
const OptDef kCtOpts[] = {
    {"Saves", "ContinueLabelDefault", "1",
     "1 = the main menu centre names the part Continue starts also without LB / RB (DLC n FORTSETZEN);\n0 = the game's "
     "text until LB / RB picks a DLC (as 0.23.1)"},
    {"Saves", "ContinueLastPlayedRam", "1",
     "1 = Continue without a pick starts the part played last in this game run (its checkpoint snapshot);\n0 = the "
     "part whose autosave file was written last (as 0.23.1)"},
};
void CtValLabel(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_ctLabelDefault)); }
bool CtRunLabel(const char *arg, char *o, size_t n) {
    return AsSwitch(&g_ctLabelDefault, &g_as2NoRefuse, "ContinueLabelDefault", arg, o, n);
}
void CtValRam(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_ctLastPlayedRam)); }
bool CtRunRam(const char *arg, char *o, size_t n) {
    return AsSwitch(&g_ctLastPlayedRam, &g_as2NoRefuse, "ContinueLastPlayedRam", arg, o, n);
}
// save.contdefault: read only - the D2 content as an answer (also for TruLink "menu save.contdefault")
void CtValDefault(char *o, size_t n) {
    CtDefault d;
    CtEffectiveDefault(&d);
    Out(o, n, "%s (%s; snapshot %s %lu; played %s; files %s)", kAsPartTag[d.part], kCtSrcName[d.src],
        d.unit[0] ? d.unit : "-", d.cp, g_ctPlayedPart >= 0 ? kAsPartTag[g_ctPlayedPart] : "-", d.files);
}
TRUMENU_MODULE_TABLE(Continue, ITEMS)
const Item kCtItems[] = {
    {"save.contlabeldef", "bool", "Continue label also for the default part", true, CtValLabel, CtRunLabel},
    {"save.contlastram", "bool", "Continue default = part played last in this run", false, CtValRam, CtRunRam},
    {"save.contdefault", "info", "Continue default part and why", false, CtValDefault, nullptr},
};
TRUMENU_MODULE_TABLE(Continue, ROWS)
const QbRow kCtRows[] = {
    {"Fortsetzen: Ziel ohne Wahl anzeigen", "Continue: show the target without a pick", "save.contlabeldef", "", kQbBool,
     -1, kQcNone, 0, 0, 0},
    {"Fortsetzen: zuletzt gespielt (Lauf)", "Continue: last played (this run)", "save.contlastram", "", kQbBool, -1, kQcNone,
     0, 0, 0},
    {"Fortsetzen: Standard jetzt", "Continue: default now", "save.contdefault", "", kQbInfo, -1, kQcNone, 0, 0, 0},
};
TRUMENU_MODULE_TABLE(Continue, HELP)
const QbHelp kCtHelp[] = {
    {"save.contlabeldef", "*", "Die Mitte zeigt auch ohne LB / RB, welcher Teil startet (DLC n FORTSETZEN); RB geht von "
     "dort weiter|The centre names the part Continue starts also without LB / RB; RB steps on from there"},
    {"save.contlastram", "*", "Ohne Wahl startet der zuletzt in diesem Lauf gespielte Teil, sonst die neueste Datei|"
     "Without a pick Continue starts the part played last in this run, else the newest file"},
    {"save.contdefault", "*", "Welcher Teil ohne Wahl startet und warum (Quelle, Dateizeiten)|Which part Continue starts "
     "without a pick and why (source, file times)"},
};
// readOptions (HOOK the module's readOptions): IniInt "Saves" "ContinueLabelDefault" / "ContinueLastPlayedRam" into
// g_ctLabelDefault / g_ctLastPlayedRam, as the other [Saves] Continue keys.
