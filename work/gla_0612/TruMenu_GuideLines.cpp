// TruMenu module "GuideLines" - DRAFT (GL-A, night package 12, 2026-12-07). Not built, not in src/asi/TruMenu, nothing
// installed. Owner wish 2026-12-06 (workspace plan A21): "a line on the ground that shows the direction to the points
// one drives to, and a second line to where the motorbike stands; a few switches". Workspace finding
// docs\Befund-GL-0612.md (sources and open questions); interface TruMenu_Module.h (MOD1).
//
// Sub-modules:
//   Goal - a line on the ground from Lara towards the next goal of the base-game visit chain (Q113, 101 visits): Lara's
//          stream unit + the active checkpoint pick the visit, its exit is a stream portal of Lara's unit (portal +0 =
//          the unit on the other side, corners +0xb0..+0xe0, as the debug view's loading areas) or, for the last visit
//          of a level, the level-change cinematic intro. Optional: a point file next to tru.exe
//          (TruMenu.guidepoints.txt, game data, never in the repo) with points inside a unit before its exit.
//   Bike - a line on the ground from Lara to the loaded motorcycle (objects motorcycle 540 / revisit_motorcycle 658, the
//          P7 search of the core, B5Bike). Only l4 (Mexico) and l5 (Jan Mayen) units load a motorcycle (objlist.dat);
//          elsewhere the rows are greyed.
// Ground: the game's segment query 0x493330 (mask 0x2c19e7; the core's MdProbe, game thread only) straight down at
// every step along the flat line; a piece without a hit is drawn dashed at the last ground height.
// Drawn inside the debug view's frame (the core's DrawDebugView, world lines through DvLine: near-plane clipping, the
// [Debug] Depth path when it is on) - so the core needs the CORE-NEW block below. Logs: [Guide] lines.
//
// CORE-NEW (proposal, not in TruMenu_Module.h / TruMenu.cpp yet - decision for the owner, see the finding):
//   TmModule        + void (*drawWorld)(const TmDraw *d);  called by DrawDebugView after HtDraw (module on)
//                   + bool (*wantsDraw)();                 ORed into the DrawDebugView gate of the Present path
//   TmDraw          the frame of DrawDebugView (ImDrawList + DvCam), opaque to modules
//   TmWorldLine     = DvLine with g_dvDashed; onTop = past the depth buffer (ImGui) even when [Debug] Depth is on
//   TmWorldToScreen = DvToCam + DvCamToScreen; TmDrawList = the draw list
//   GroundProbe     = MdProbe (0x493330, game thread only; false when the 0.22.60 checks failed)
//   LaraUnitName    = PosLaraUnit; ActiveCheckpointId = the debug view's read of [[0xc59264]+0x90 / +0x114]
//   PortalOfUnit    = PosPortalTo limited to one unit, the portal nearest to a point, with its normal (+0xf0)
//   InstanceByIntro = the first instance with +0x58 == intro (instance list [0xd98d54], +8 next)
//   BikeNearest     = B5Bike (P7, section "P7 vehicles"); ReadFloats exists in the core, only the header line is new
// Line budget: 2 lines (goal, bike) x at most 128 points + chevrons; probes: about 30 per line and build, 4 builds / s.
#include "TruMenu_Module.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace trumenu {

// ---- CORE-NEW declarations (see the head) ----
struct TmDraw;
bool TmWorldLine(const TmDraw *d, const float *a, const float *b, ImU32 colour, float thick, bool dashed, bool onTop);
bool TmWorldToScreen(const TmDraw *d, const float *p, ImVec2 *out);
ImDrawList *TmDrawList(const TmDraw *d);
bool GroundProbe(const float *from, const float *to, float *hit, DWORD ignore);
bool LaraPosition(float *p);
void LaraUnitName(char *o, size_t n);
DWORD ActiveCheckpointId();
bool PortalOfUnit(const char *unit, const char *target, const float *near_, float *centre, float *normal);
DWORD InstanceByIntro(DWORD intro);
DWORD BikeNearest(float *dist, float *pos);
bool ReadFloats(DWORD address, float *out, int count);

namespace {

const float kUnitsPerMetre = 290.0f;         // the core's scale (0.22.55, about 290 game units per metre, not exact)
const DWORD kNoCp = 0xffffffffu;

// ---- the visit chain (generated: work/gla_0612/gl_chain_rows.py from work/q113_chain_1211/q113_chain_table.md) ----
// portal = the Q113 portal index (information only - the module finds the portal by its target name), -1 = level change
// (cine = the cinematic intro that changes the level; 0 = game end); cps = the checkpoints of this visit
struct GlVisit { short visit; const char *area, *unit, *exit; signed char portal; DWORD cine; const char *cps; };
const GlVisit kGlChain[] = {
    {1, "Prolog", "l3_main_bedroom", "l3_bedroom_hall", 0, 0, "4453"},
    {2, "Prolog", "l3_bedroom_hall", "l3_main_hall", 1, 0, "4342 4343 4344"},
    {3, "Prolog", "l3_main_hall", "l1_seatop", -1, 4106, "4082 4084"},
    {4, "l1", "l1_seatop", "l1_seafloor", 1, 0, "1000"},
    {5, "l1", "l1_seafloor", "l1_norse_hallway_a", 0, 0, "234"},
    {6, "l1", "l1_norse_hallway_a", "l1_kraken_entrance", 0, 0, "779 780"},
    {7, "l1", "l1_kraken_entrance", "l1_krakenstairs_a", 0, 0, ""},
    {8, "l1", "l1_krakenstairs_a", "l1_krakenstairs_b", 1, 0, "633 634"},
    {9, "l1", "l1_krakenstairs_b", "l1_kraken_room", 0, 0, "593 594"},
    {10, "l1", "l1_kraken_room", "l1_baldrsstairs_a", 0, 0, "75 76 56 58 77 78 74 73 46"},
    {11, "l1", "l1_baldrsstairs_a", "l1_baldrsstairs_b", 0, 0, "270 271"},
    {12, "l1", "l1_baldrsstairs_b", "l1_baldrs_tomb", 1, 0, "239 240"},
    {13, "l1", "l1_baldrs_tomb", "l1_baldrs_sideroom", 0, 0, "140 72 141"},
    {14, "l1", "l1_baldrs_sideroom", "l1_baldrs_hall", 1, 0, "91 92"},
    {15, "l1", "l1_baldrs_hall", "l1_kraken_room", 1, 0, "5 6"},
    {16, "l1", "l1_kraken_room", "l1_krakenstairs_b", 2, 0, ""},
    {17, "l1", "l1_krakenstairs_b", "l1_krakenstairs_a", 1, 0, ""},
    {18, "l1", "l1_krakenstairs_a", "l1_kraken_entrance", 0, 0, ""},
    {19, "l1", "l1_kraken_entrance", "l1_norse_hallway_a", 1, 0, ""},
    {20, "l1", "l1_norse_hallway_a", "l1_seafloor", 1, 0, ""},
    {21, "l1", "l1_seafloor", "l1_seatop", 1, 0, ""},
    {22, "l1", "l1_seatop", "l1_cineseatop", 0, 0, ""},
    {23, "l1", "l1_cineseatop", "l1_ship_exterior", 1, 0, ""},
    {24, "l1", "l1_ship_exterior", "l1_ship_upper_hallway_a", 1, 0, "1554 1555 1556 1557 1558 1560 1559 1561 1562"},
    {25, "l1", "l1_ship_upper_hallway_a", "l1_ship_upper_hallway_b", 0, 0, "1524 1525"},
    {26, "l1", "l1_ship_upper_hallway_b", "l1_ship_upper_hallway", 0, 0, "1488 1489"},
    {27, "l1", "l1_ship_upper_hallway", "l1_ship_engine_hall", 1, 0, "1447 1448"},
    {28, "l1", "l1_ship_engine_hall", "l1_ship_natla_room", 1, 0, "1412 1411"},
    {29, "l1", "l1_ship_natla_room", "l1_ship_lower_hallway", 0, 0, "1292 1354"},
    {30, "l1", "l1_ship_lower_hallway", "l1_ship_sinking_hall", 1, 0, "1295 1294"},
    {31, "l1", "l1_ship_sinking_hall", "l1_cine_ship_sinking", 1, 0, "1054 1055"},
    {32, "l1", "l1_cine_ship_sinking", "l2_cliffclimb", -1, 1005, ""},
    {33, "l2", "l2_cliffclimb", "l2_cliffhall", 0, 0, "3835 3832 3834"},
    {34, "l2", "l2_cliffhall", "l2_cliffhall_b", 0, 0, "3755 3754 3756"},
    {35, "l2", "l2_cliffhall_b", "l2_junglehub", 2, 0, "3680 3679 3681"},
    {36, "l2", "l2_junglehub", "l2_hubhall", 1, 0, "3219 3214 3218 3215 3217 3216 3220"},
    {37, "l2", "l2_hubhall", "l2_puzzleroom", 2, 0, "3098 3096 3097 3099 3100"},
    {38, "l2", "l2_puzzleroom", "l2_norsehall", 2, 0, "2817 2818 2824 2821 2827 2826"},
    {39, "l2", "l2_norsehall", "l2_norsehub", 0, 0, "2454 2453 2451 2452 2455"},
    {40, "l2", "l2_norsehub", "l2_towerconnector", 1, 0, "2085 2089 2091 2087 2088 2083 2082 2081 2080 2084 2090 2086 2092"},
    {41, "l2", "l2_towerconnector", "l2_towerroom", 1, 0, "2002 2001 2003"},
    {42, "l2", "l2_towerroom", "l2_upperhallway", 1, 0, "1892 1901 1903 1890 1902 1891 1904"},
    {43, "l2", "l2_upperhallway", "l2_puzzleroom", 0, 0, "1866 1865 1867"},
    {44, "l2", "l2_puzzleroom", "l2_shrineroom", 1, 0, "2820 2825 2819 2064 2068 2822 2067 2074 2823"},
    {45, "l2", "l2_shrineroom", "l2_maproom", 0, 0, "2769"},
    {46, "l2", "l2_maproom", "l2_flushtunnel", 0, 0, "2592 2590 2591 2589 2593"},
    {47, "l2", "l2_flushtunnel", "l2_cliffclimb", 1, 0, "2505 2506"},
    {48, "l2", "l2_cliffclimb", "l3_caverns_start", -1, 2565, "3833 3831 2569"},
    {49, "l3", "l3_caverns_start", "l3_chapel", 0, 0, "4302 4303"},
    {50, "l3", "l3_chapel", "l3_stairhall", 1, 0, "4735 4737 4738 4736 4739"},
    {51, "l3", "l3_stairhall", "l3_secretchamber", 0, 0, "4698 4699"},
    {52, "l3", "l3_secretchamber", "l3_chamberrockhall", 0, 0, "4621 4622 4598"},
    {53, "l3", "l3_chamberrockhall", "l3_main_bedroom", 0, 0, "4599 4600"},
    {54, "l3", "l3_main_bedroom", "l3_bedroom_hall", 0, 0, "4454 4455"},
    {55, "l3", "l3_bedroom_hall", "l3_main_hall", 1, 0, ""},
    {56, "l3", "l3_main_hall", "l3_mansion_exterior_afterburn", 1, 0, "4085 4083"},
    {57, "l3", "l3_mansion_exterior_afterburn", "l4_trailstart", -1, 4070, ""},
    {58, "l4", "l4_trailstart", "l4_trailtube", 0, 0, "5486 6622 6620 5485 6621 6619"},
    {59, "l4", "l4_trailtube", "l4_ballcourt", 0, 0, "6562 6563 6561"},
    {60, "l4", "l4_ballcourt", "l4_templepath", 1, 0, "6120 6124 6121 5478 6125 6126"},
    {61, "l4", "l4_templepath", "l4_temple", 1, 0, "5326 5327"},
    {62, "l4", "l4_temple", "l4_templepath", 0, 0, "4974 4973 4971 4976 4975 4972"},
    {63, "l4", "l4_templepath", "l4_ballcourt", 0, 0, ""},
    {64, "l4", "l4_ballcourt", "l4_staircase_upper", 0, 0, "6123 6127 6128 6129 6130 5479 6122"},
    {65, "l4", "l4_staircase_upper", "l4_staircase_xibalba", 1, 0, "6059 6057 6058"},
    {66, "l4", "l4_staircase_xibalba", "l4_traprooms", 0, 0, "6023 6021 6020 6022"},
    {67, "l4", "l4_traprooms", "l4_staircase_mictlan", 0, 0, "5704 5785 5786 5736 5733 5722 5790 5788 5791 5789 5784 5787 5735 5734 5792"},
    {68, "l4", "l4_staircase_mictlan", "l4_ragnarok_room", 0, 0, "5737 5738"},
    {69, "l4", "l4_ragnarok_room", "l4_pool", 1, 0, "5668 5669"},
    {70, "l4", "l4_pool", "l4_ragnarok_room", 0, 0, "5502 5508 5498 5499 5505 5497 5503 5507 5506 5504 5501 5500"},
    {71, "l4", "l4_ragnarok_room", "l4_staircase_mictlan", 0, 0, ""},
    {72, "l4", "l4_staircase_mictlan", "l4_traprooms", 1, 0, ""},
    {73, "l4", "l4_traprooms", "l4_staircase_xibalba", 1, 0, ""},
    {74, "l4", "l4_staircase_xibalba", "l4_staircase_upper", 1, 0, ""},
    {75, "l4", "l4_staircase_upper", "l4_ballcourt", 0, 0, ""},
    {76, "l4", "l4_ballcourt", "l5_startsnow", -1, 5483, ""},
    {77, "l5", "l5_startsnow", "l5_valgrind_tunnel", 0, 0, "7527"},
    {78, "l5", "l5_valgrind_tunnel", "l5_valgrind", 1, 0, "7369"},
    {79, "l5", "l5_valgrind", "l5_valaskjalf_entry", 0, 0, "7353 7436 7321 7435 7325 7437 7328 7329"},
    {80, "l5", "l5_valaskjalf_entry", "l5_valaskjalf_entryb", 1, 0, "7281 7282 7283"},
    {81, "l5", "l5_valaskjalf_entryb", "l5_valaskjalf", 0, 0, "7172 7173"},
    {82, "l5", "l5_valaskjalf", "l6_ship_exterior", -1, 6846, "7066 7068 7074 7078 7065 7075 7064 7073 7069 7077 7076 7070 7079 7067 7071 7072"},
    {83, "l6", "l6_ship_exterior", "l6_ship_upper_hallway_a", 0, 0, "7655 7666 7667 7669 7668 7670 7671 7672"},
    {84, "l6", "l6_ship_upper_hallway_a", "l6_ship_upper_hallway_b", 0, 0, "7636 7637"},
    {85, "l6", "l6_ship_upper_hallway_b", "l6_ship_upper_hallway", 0, 0, "7618 7619"},
    {86, "l6", "l6_ship_upper_hallway", "l6_ship_engine_hall", 1, 0, "7583 7584"},
    {87, "l6", "l6_ship_engine_hall", "l6_ship_natla_room", 1, 0, "7557 7556"},
    {88, "l6", "l6_ship_natla_room", "l7_thin_ice", -1, 1387, ""},
    {89, "l7", "l7_thin_ice", "l7_arctic_sea", 0, 0, "9069"},
    {90, "l7", "l7_arctic_sea", "l7_helheim_hall01", 0, 0, "9094 9109 9110 9124 9111 9223 9225 9221 9222 9112 9224"},
    {91, "l7", "l7_helheim_hall01", "l7_helheim_hall02", 0, 0, "9170"},
    {92, "l7", "l7_helheim_hall02", "l7_helheim01", 0, 0, ""},
    {93, "l7", "l7_helheim01", "l7_helheim02", 0, 0, "8939 8940"},
    {94, "l7", "l7_helheim02", "l7_helheim03", 1, 0, "8884"},
    {95, "l7", "l7_helheim03", "l7_yggdrasil", 1, 0, "8844"},
    {96, "l7", "l7_yggdrasil", "l7_yggdrasil_hall01", 0, 0, "8792"},
    {97, "l7", "l7_yggdrasil_hall01", "l7_yggdrasil_hall02", 1, 0, "8775"},
    {98, "l7", "l7_yggdrasil_hall02", "l7_yggdrasil_end", 1, 0, ""},
    {99, "l7", "l7_yggdrasil_end", "l7_monastery", 0, 0, "8176 8154 8242 8244 8155 8157 8243 8158 8245 8179 8248 8177 8178 8159 8156 8180"},
    {100, "l7", "l7_monastery", "l7_himalaya_end", 0, 0, ""},
    {101, "l7", "l7_himalaya_end", "", -1, 0, ""},
};
const int kGlChainN = static_cast<int>(_countof(kGlChain));

// ---- settings ([GuideLines], readOptions) ----
volatile LONG g_glGoal = 0, g_glBike = 0;    // Goal / Bike
volatile LONG g_glStyle = 2;                 // Style: 0 line, 1 dashes, 2 line + chevrons
volatile LONG g_glLenM = 60;                 // MaxLength (m, 10 .. 200)
volatile LONG g_glOnTop = 0;                 // OnTop: 1 = past the depth buffer (seen through walls)
volatile LONG g_glLabel = 1;                 // Label: distance text at the end
volatile LONG g_glPoints = 1;                // Points: TruMenu.guidepoints.txt before the exit
DWORD g_glGoalRgb = 0x3cffaa, g_glBikeRgb = 0xffa028;   // GoalColour / BikeColour RRGGBB
const float kGlStep = 600.0f;                // ground sample every ~2 m
const float kGlLift = 20.0f;                 // line height above the hit point
const float kGlProbeUp = 150.0f, kGlProbeDown = 1500.0f;
const float kGlBikeHide = 400.0f;            // as P7: within 400 units Lara is probably riding (f54 not located)
const DWORD kGlRateMs = 250;

// ---- the game thread's result, drawn by the render thread ----
const int kGlPts = 128;
struct GlLine { int n; float p[kGlPts][3]; bool gap[kGlPts]; float end[3]; bool clipped; float dist; char label[64]; };
struct GlShow { DWORD tick; bool goal, bike; GlLine g, b; };
GlShow g_glShow = {};
SRWLOCK g_glLock = SRWLOCK_INIT;
volatile LONG g_glBikeLevel = 0;             // Lara's unit loads a motorcycle object (l4_ / l5_)
volatile LONG g_glChainUnit = 0;             // Lara's unit has a chain row (base game)
char g_glState[200] = "off";                 // guide.state
char g_glNext[160] = "-";                    // guide.next
DWORD g_glAt = 0, g_glStatAt = 0;
int g_glLastVisit = -2;
DWORD g_glLastBike = 0;
LONG g_glHits = 0, g_glMiss = 0, g_glBuilds = 0;
int g_glSkip = 0;                            // guide.skip: points of the point file passed by hand (this unit)

// ---- point file: "<unit> <intro> [label]" per line, game data next to tru.exe (never in the repo) ----
struct GlPoint { char unit[40]; DWORD intro; char label[40]; bool done; };
const int kGlPointMax = 64;
GlPoint g_glPt[kGlPointMax];
int g_glPtN = 0;
const float kGlReach = 300.0f;               // a point counts as reached within ~1 m (session only)

void GlPointsLoad(const char *ini) {
    g_glPtN = 0;
    char path[MAX_PATH];
    strncpy_s(path, sizeof(path), ini, _TRUNCATE);
    char *slash = strrchr(path, '\\');
    if (!slash) return;
    strcpy_s(slash + 1, sizeof(path) - (slash + 1 - path), "TruMenu.guidepoints.txt");
    FILE *f = nullptr;
    if (fopen_s(&f, path, "r") || !f) return;
    char line[160];
    while (g_glPtN < kGlPointMax && fgets(line, sizeof(line), f)) {
        GlPoint p = {};
        if (line[0] == '#' || sscanf_s(line, "%39s %lu %39[^\r\n]", p.unit, 40, &p.intro, p.label, 40) < 2) continue;
        g_glPt[g_glPtN++] = p;
    }
    fclose(f);
    Log(1, "[Guide] point file: %d point(s) read", g_glPtN);
}

// ---- helpers ----
bool GlCpIn(const char *list, DWORD cp) {
    for (const char *s = list; *s;) {
        char *end = nullptr;
        const unsigned long v = strtoul(s, &end, 10);
        if (end == s) return false;
        if (v == cp) return true;
        s = end;
    }
    return false;
}
int GlVisitOfCp(DWORD cp) {
    if (cp == kNoCp) return -1;
    for (int i = 0; i < kGlChainN; ++i)
        if (GlCpIn(kGlChain[i].cps, cp)) return i;
    return -1;
}
// the visit Lara is on: from the active checkpoint's visit forward to the first visit of her unit (a return visit has
// no checkpoints of its own); none forward = she went back: the latest earlier visit of the unit
int GlVisitFor(const char *unit, DWORD cp) {
    const int from = GlVisitOfCp(cp);
    for (int i = from < 0 ? 0 : from; i < kGlChainN; ++i)
        if (!_stricmp(kGlChain[i].unit, unit)) return i;
    for (int i = from - 1; i >= 0; --i)
        if (!_stricmp(kGlChain[i].unit, unit)) return i;
    return -1;
}
bool GlInstancePos(DWORD intro, float *p) {
    const DWORD inst = intro ? InstanceByIntro(intro) : 0;
    return inst && ReadFloats(inst + 0x20, p, 3);
}
// a point of the point file in this unit, not done, not skipped; reached ones are marked done
bool GlPointGoal(const char *unit, const float *lara, float *p, char *label, size_t n) {
    int open = 0;
    for (int i = 0; i < g_glPtN; ++i) {
        GlPoint &q = g_glPt[i];
        if (q.done || _stricmp(q.unit, unit) || !GlInstancePos(q.intro, p)) continue;
        const float dx = p[0] - lara[0], dy = p[1] - lara[1], dz = p[2] - lara[2];
        if (dx * dx + dy * dy + dz * dz < kGlReach * kGlReach) {
            q.done = true;
            Log(1, "[Guide] point %lu (%s) reached", q.intro, q.label);
            continue;
        }
        if (open++ < g_glSkip) continue;
        Out(label, n, "%s", q.label[0] ? q.label : "point");
        return true;
    }
    return false;
}
// the goal: point file first, then the exit portal of the visit, then the level-change cinematic
bool GlFindGoal(const char *unit, const float *lara, float *goal, char *label, size_t n) {
    const DWORD cp = ActiveCheckpointId();
    const int v = GlVisitFor(unit, cp);
    InterlockedExchange(&g_glChainUnit, v >= 0 ? 1 : 0);
    if (v < 0) { Out(g_glNext, sizeof(g_glNext), "no chain row for unit %s (DLC / not base game)", unit); return false; }
    const GlVisit &r = kGlChain[v];
    if (v != g_glLastVisit) {
        g_glLastVisit = v;
        g_glSkip = 0;
        Log(1, "[Guide] goal: unit %s, active cp %ld -> visit %d (%s), exit %s", unit, static_cast<LONG>(cp), r.visit, r.area,
            r.exit[0] ? r.exit : "(game end)");
    }
    if (g_glPoints && GlPointGoal(unit, lara, goal, label, n)) {
        Out(g_glNext, sizeof(g_glNext), "visit %d: %s (point file), then %s", r.visit, label, r.exit);
        return true;
    }
    float normal[3];
    if (r.portal >= 0 && PortalOfUnit(unit, r.exit, lara, goal, normal)) {
        Out(label, n, "-> %s", r.exit);
        Out(g_glNext, sizeof(g_glNext), "visit %d: portal %s -> %s", r.visit, unit, r.exit);
        return true;
    }
    if (r.portal < 0 && GlInstancePos(r.cine, goal)) {
        Out(label, n, "-> %s (cinematic %lu)", r.exit, r.cine);
        Out(g_glNext, sizeof(g_glNext), "visit %d: level change at cinematic %lu -> %s", r.visit, r.cine, r.exit);
        return true;
    }
    Out(g_glNext, sizeof(g_glNext), "visit %d: exit %s not found (portal not in the unit / cinematic %lu not loaded)",
        r.visit, r.exit, r.cine);
    return false;
}

// ground height below (x, y) near zRef; false = no hit (the caller keeps the last height)
bool GlGround(float x, float y, float zRef, float *z, DWORD ignore) {
    const float a[3] = {x, y, zRef + kGlProbeUp}, b[3] = {x, y, zRef - kGlProbeDown};
    float hit[3];
    if (!GroundProbe(a, b, hit, ignore)) { ++g_glMiss; return false; }
    ++g_glHits;
    *z = hit[2];
    return true;
}
// the line from a to b on the ground, at most MaxLength; ignore = the bike while building the bike line
void GlBuild(GlLine *l, const float *a, const float *b, DWORD ignore) {
    memset(l, 0, sizeof(*l));
    const float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
    const float flat = sqrtf(dx * dx + dy * dy);
    l->dist = sqrtf(flat * flat + dz * dz);
    const float maxLen = static_cast<float>(g_glLenM) * kUnitsPerMetre;
    const float len = flat < maxLen ? flat : maxLen;
    l->clipped = flat > maxLen;
    int steps = static_cast<int>(len / kGlStep) + 1;
    if (steps > kGlPts - 1) steps = kGlPts - 1;
    float z = a[2];
    for (int k = 0; k <= steps; ++k) {
        const float t = flat > 1.0f ? (len * k / steps) / flat : 0.0f;
        const float x = a[0] + dx * t, y = a[1] + dy * t, ref = (a[2] + dz * t) > z ? (a[2] + dz * t) : z;
        const bool hit = GlGround(x, y, ref, &z, ignore);
        l->p[l->n][0] = x;
        l->p[l->n][1] = y;
        l->p[l->n][2] = z + kGlLift;
        l->gap[l->n] = !hit;
        ++l->n;
    }
    memcpy(l->end, l->clipped ? l->p[l->n - 1] : b, sizeof(l->end));
}
void GlBikeLine(GlShow *s, const char *unit, const float *lara) {
    InterlockedExchange(&g_glBikeLevel, (!_strnicmp(unit, "l4_", 3) || !_strnicmp(unit, "l5_", 3)) ? 1 : 0);
    if (!g_glBike || !g_glBikeLevel) return;
    float d = 0.0f, pos[3] = {0, 0, 0};
    const DWORD bike = BikeNearest(&d, pos);
    if (bike != g_glLastBike) {
        g_glLastBike = bike;
        if (bike) Log(1, "[Guide] bike: inst 0x%08lx at %.0f %.0f %.0f, %.1f m", bike, static_cast<double>(pos[0]),
                      static_cast<double>(pos[1]), static_cast<double>(pos[2]), static_cast<double>(d / kUnitsPerMetre));
        else Log(1, "[Guide] bike: none loaded (parked in an unloaded unit?)");
    }
    if (!bike || d < kGlBikeHide) return;
    GlBuild(&s->b, lara, pos, bike);
    Out(s->b.label, sizeof(s->b.label), "bike %.0f m", static_cast<double>(d / kUnitsPerMetre));
    s->bike = true;
}
void GlGoalLine(GlShow *s, const char *unit, const float *lara) {
    float goal[3];
    char label[64];
    if (!g_glGoal || !GlFindGoal(unit, lara, goal, label, sizeof(label))) return;
    GlBuild(&s->g, lara, goal, 0);
    Out(s->g.label, sizeof(s->g.label), "%s %.0f m", label, static_cast<double>(s->g.dist / kUnitsPerMetre));
    s->goal = true;
}
void GlPublish(const GlShow &s) {
    AcquireSRWLockExclusive(&g_glLock);
    g_glShow = s;
    ReleaseSRWLockExclusive(&g_glLock);
}
void GlStats(DWORD now, double ms) {
    if (now - g_glStatAt < 10000) return;
    g_glStatAt = now;
    Log(1, "[Guide] build: %ld builds, %ld probe hits, %ld misses in 10 s, last build %.2f ms", g_glBuilds, g_glHits, g_glMiss, ms);
    g_glBuilds = g_glHits = g_glMiss = 0;
}

// ---- game thread (gameTick) ----
void GuideTick() {
    const DWORD now = GetTickCount();
    if (now - g_glAt < kGlRateMs) return;
    g_glAt = now;
    static GlShow s;
    memset(&s, 0, sizeof(s));
    s.tick = now;
    char unit[48];
    float lara[3];
    if ((!g_glGoal && !g_glBike) || !InLevel() || !LaraPosition(lara)) { GlPublish(s); return; }
    LaraUnitName(unit, sizeof(unit));
    if (!unit[0]) { Out(g_glState, sizeof(g_glState), "waits: no stream unit for Lara"); GlPublish(s); return; }
    LARGE_INTEGER t0, t1, f;
    QueryPerformanceCounter(&t0);
    GlGoalLine(&s, unit, lara);
    GlBikeLine(&s, unit, lara);
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&f);
    ++g_glBuilds;
    GlPublish(s);
    Out(g_glState, sizeof(g_glState), "unit %s: goal %s, bike %s", unit, s.goal ? s.g.label : "-", s.bike ? s.b.label : "-");
    GlStats(now, static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(f.QuadPart));
}

// ---- render thread (drawWorld, inside DrawDebugView) ----
ImU32 GlColour(DWORD rgb, int alpha) {
    return IM_COL32((rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff, alpha);
}
void GlChevron(const TmDraw *d, const float *a, const float *b, ImU32 col) {
    const float dx = b[0] - a[0], dy = b[1] - a[1], l = sqrtf(dx * dx + dy * dy);
    if (l < 1.0f) return;
    const float ux = dx / l, uy = dy / l, s = 90.0f;
    const float tip[3] = {b[0], b[1], b[2]};
    const float left[3] = {b[0] - ux * s - uy * s, b[1] - uy * s + ux * s, b[2]};
    const float right[3] = {b[0] - ux * s + uy * s, b[1] - uy * s - ux * s, b[2]};
    TmWorldLine(d, left, tip, col, 3.0f, false, g_glOnTop != 0);
    TmWorldLine(d, right, tip, col, 3.0f, false, g_glOnTop != 0);
}
void GlEndMarker(const TmDraw *d, const GlLine &l, ImU32 col) {
    const float top[3] = {l.end[0], l.end[1], l.end[2] + 250.0f};
    TmWorldLine(d, l.end, top, col, 3.0f, false, g_glOnTop != 0);
    if (!g_glLabel) return;
    ImVec2 at;
    if (!TmWorldToScreen(d, top, &at)) return;
    TmDrawList(d)->AddText(ImVec2(at.x + 6.0f, at.y - 8.0f), col, l.label);
}
void GlDrawLine(const TmDraw *d, const GlLine &l, DWORD rgb) {
    if (l.n < 2) return;
    const ImU32 col = GlColour(rgb, 220), dim = GlColour(rgb, 110);
    for (int k = 1; k < l.n; ++k) {
        const bool gap = l.gap[k] || l.gap[k - 1];
        const bool dashed = gap || g_glStyle == 1;
        TmWorldLine(d, l.p[k - 1], l.p[k], gap ? dim : col, 3.0f, dashed, g_glOnTop != 0);
        if (g_glStyle == 2 && (k % 2) == 0) GlChevron(d, l.p[k - 1], l.p[k], col);
    }
    GlEndMarker(d, l, col);
}
void GuideDrawWorld(const TmDraw *d) {
    static GlShow s;
    AcquireSRWLockShared(&g_glLock);
    s = g_glShow;
    ReleaseSRWLockShared(&g_glLock);
    if (GetTickCount() - s.tick > 1000) return;
    if (s.goal) GlDrawLine(d, s.g, g_glGoalRgb);
    if (s.bike) GlDrawLine(d, s.b, g_glBikeRgb);
}
bool GuideWantsDraw() { return g_glGoal || g_glBike; }

// ---- items ----
void GlSwitch(volatile LONG *flag, const char *key, const char *id, const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, *flag != 0);
    InterlockedExchange(flag, on ? 1 : 0);
    IniKeepInt("GuideLines", key, on ? 1 : 0);
    Log(1, "[Guide] %s %d", id, on ? 1 : 0);
    Out(o, n, "%s %d", id, on ? 1 : 0);
}
void ValGlGoal(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_glGoal)); }
bool RunGlGoal(const char *arg, char *o, size_t n) { GlSwitch(&g_glGoal, "Goal", "guide.goal", arg, o, n); return true; }
void ValGlBike(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_glBike)); }
bool RunGlBike(const char *arg, char *o, size_t n) { GlSwitch(&g_glBike, "Bike", "guide.bike", arg, o, n); return true; }
void ValGlTop(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_glOnTop)); }
bool RunGlTop(const char *arg, char *o, size_t n) { GlSwitch(&g_glOnTop, "OnTop", "guide.ontop", arg, o, n); return true; }
void ValGlLabel(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_glLabel)); }
bool RunGlLabel(const char *arg, char *o, size_t n) { GlSwitch(&g_glLabel, "Label", "guide.label", arg, o, n); return true; }
// "+" = the next step, a number = that value
LONG GlCycle(const char *arg, LONG cur, const LONG *steps, int count) {
    if (arg && arg[0] && arg[0] != '+') return atol(arg);
    for (int i = 0; i < count; ++i)
        if (steps[i] > cur) return steps[i];
    return steps[0];
}
void ValGlStyle(char *o, size_t n) {
    static const char *const kNames[3] = {"line", "dashes", "line + chevrons"};
    const LONG s = g_glStyle;
    Out(o, n, "%ld (%s)", s, kNames[s < 0 || s > 2 ? 0 : s]);
}
bool RunGlStyle(const char *arg, char *o, size_t n) {
    static const LONG kSteps[3] = {0, 1, 2};
    LONG v = GlCycle(arg, g_glStyle, kSteps, 3);
    v = v < 0 || v > 2 ? 0 : v;
    InterlockedExchange(&g_glStyle, v);
    IniKeepInt("GuideLines", "Style", v);
    Out(o, n, "guide.style %ld", v);
    return true;
}
void ValGlLen(char *o, size_t n) { Out(o, n, "%ld m", static_cast<LONG>(g_glLenM)); }
bool RunGlLen(const char *arg, char *o, size_t n) {
    static const LONG kSteps[5] = {20, 40, 60, 100, 200};
    LONG v = GlCycle(arg, g_glLenM, kSteps, 5);
    v = v < 10 ? 10 : (v > 200 ? 200 : v);
    InterlockedExchange(&g_glLenM, v);
    IniKeepInt("GuideLines", "MaxLength", v);
    Out(o, n, "guide.length %ld m", v);
    return true;
}
struct GlPreset { const char *name; DWORD rgb; };
const GlPreset kGlPresets[] = {{"green", 0x3cffaa}, {"orange", 0xffa028}, {"cyan", 0x40e8ff}, {"yellow", 0xffe040},
                               {"magenta", 0xff50ff}, {"white", 0xffffff}};
DWORD GlColourArg(const char *arg, DWORD cur) {
    const int count = static_cast<int>(_countof(kGlPresets));
    if (!arg || !arg[0] || arg[0] == '+') {
        for (int i = 0; i < count; ++i)
            if (kGlPresets[i].rgb == cur) return kGlPresets[(i + 1) % count].rgb;
        return kGlPresets[0].rgb;
    }
    for (const GlPreset &p : kGlPresets)
        if (!_stricmp(p.name, arg)) return p.rgb;
    return strtoul(arg, nullptr, 16) & 0xffffff;
}
void ValGlGoalCol(char *o, size_t n) { Out(o, n, "%06lX", g_glGoalRgb); }
bool RunGlGoalCol(const char *arg, char *o, size_t n) {
    g_glGoalRgb = GlColourArg(arg, g_glGoalRgb);
    Out(o, n, "guide.goalcolour %06lX (session; [GuideLines] GoalColour keeps it)", g_glGoalRgb);
    return true;
}
void ValGlBikeCol(char *o, size_t n) { Out(o, n, "%06lX", g_glBikeRgb); }
bool RunGlBikeCol(const char *arg, char *o, size_t n) {
    g_glBikeRgb = GlColourArg(arg, g_glBikeRgb);
    Out(o, n, "guide.bikecolour %06lX (session; [GuideLines] BikeColour keeps it)", g_glBikeRgb);
    return true;
}
void ValGlNext(char *o, size_t n) { Out(o, n, "%s", g_glNext); }
void ValGlState(char *o, size_t n) { Out(o, n, "%s", g_glState); }
void ValGlSkip(char *o, size_t n) { Out(o, n, "%d skipped", g_glSkip); }
bool RunGlSkip(const char *, char *o, size_t n) {   // game thread: the next point of the point file (this unit)
    ++g_glSkip;
    Log(1, "[Guide] skip: %d point(s) of this unit skipped by hand", g_glSkip);
    Out(o, n, "guide.skip: %d skipped (the exit comes after the last point)", g_glSkip);
    return true;
}

// ---- module interface ----
DWORD GlRgbOpt(const char *ini, const char *key, const char *def) {
    char buf[16];
    GetPrivateProfileStringA("GuideLines", key, def, buf, sizeof(buf), ini);
    return strtoul(buf, nullptr, 16) & 0xffffff;
}
void GuideReadOptions(const char *ini) {
    InterlockedExchange(&g_glGoal, OptInt(ini, "GuideLines", "Goal") != 0 ? 1 : 0);
    InterlockedExchange(&g_glBike, OptInt(ini, "GuideLines", "Bike") != 0 ? 1 : 0);
    const int style = OptInt(ini, "GuideLines", "Style"), len = OptInt(ini, "GuideLines", "MaxLength");
    InterlockedExchange(&g_glStyle, style < 0 || style > 2 ? 2 : style);
    InterlockedExchange(&g_glLenM, len < 10 ? 10 : (len > 200 ? 200 : len));
    InterlockedExchange(&g_glOnTop, OptInt(ini, "GuideLines", "OnTop") != 0 ? 1 : 0);
    InterlockedExchange(&g_glLabel, OptInt(ini, "GuideLines", "Label") != 0 ? 1 : 0);
    InterlockedExchange(&g_glPoints, OptInt(ini, "GuideLines", "Points") != 0 ? 1 : 0);
    g_glGoalRgb = GlRgbOpt(ini, "GoalColour", "3CFFAA");
    g_glBikeRgb = GlRgbOpt(ini, "BikeColour", "FFA028");
    GlPointsLoad(ini);
}
bool GlIsBike(const char *id) { return !_stricmp(id, "guide.bike") || !_stricmp(id, "guide.bikecolour"); }
bool GuideItemWhy(const char *id, char *why, size_t n) {
    if (GlIsBike(id) && InLevel() && !g_glBikeLevel) {
        Out(why, n, "Bike: no motorcycle in this level (only l4 Mexico and l5 Jan Mayen load one)");
        return true;
    }
    if (!GlIsBike(id) && g_glGoal && InLevel() && !g_glChainUnit) {
        Out(why, n, "Goal: Lara's unit is not in the base-game visit chain (DLC 1 / DLC 2: no chain yet)");
        return true;
    }
    return false;
}
void GuideModuleState(char *o, size_t n) {
    Out(o, n, "Goal %ld, Bike %ld (level %s), style %ld, %ld m, points %d; %s", static_cast<LONG>(g_glGoal),
        static_cast<LONG>(g_glBike), g_glBikeLevel ? "has a bike" : "no bike", static_cast<LONG>(g_glStyle),
        static_cast<LONG>(g_glLenM), g_glPtN, g_glState);
}

}  // namespace

// ---- tables ----
const OptDef kGuideOpts[] = {   TRUMENU_MODULE_TABLE(GuideLines, OPTS)
    {"GuideLines", "Goal", "0", "GL (guide.goal): 1 = a line on the ground from Lara to the next goal of the base-game "
                                "visit chain (exit portal of\nher unit or the level-change cinematic); 0 = off"},
    {"GuideLines", "Bike", "0", "GL (guide.bike): 1 = a line on the ground from Lara to the loaded motorcycle (l4 Mexico, "
                                "l5 Jan Mayen); hidden\nwithin 400 units (riding); 0 = off"},
    {"GuideLines", "Style", "2", "GL (guide.style): 0 = line, 1 = dashes, 2 = line + chevrons (direction)"},
    {"GuideLines", "MaxLength", "60", "GL (guide.length): metres drawn from Lara (10 .. 200); the label shows the whole "
                                      "distance"},
    {"GuideLines", "OnTop", "0", "GL (guide.ontop): 1 = the lines are drawn past the depth buffer (seen through walls); "
                                 "0 = like the debug view\n([Debug] Depth)"},
    {"GuideLines", "Label", "1", "GL (guide.label): 1 = the goal / bike name and distance at the line's end"},
    {"GuideLines", "Points", "1", "GL: 1 = points of TruMenu.guidepoints.txt next to tru.exe ('<unit> <intro> [label]', "
                                  "game data) before the exit"},
    {"GuideLines", "GoalColour", "3CFFAA", "GL (guide.goalcolour): RRGGBB of the goal line"},
    {"GuideLines", "BikeColour", "FFA028", "GL (guide.bikecolour): RRGGBB of the bike line"},
};
const Item kGuideItems[] = {   TRUMENU_MODULE_TABLE(GuideLines, ITEMS)
    {"guide.goal", "bool", "GL [GuideLines] Goal: line on the ground to the next goal (visit chain)", false, ValGlGoal,
     RunGlGoal},
    {"guide.bike", "bool", "GL [GuideLines] Bike: line on the ground to the loaded motorcycle", false, ValGlBike, RunGlBike},
    {"guide.style", "int", "GL [GuideLines] Style 0 line / 1 dashes / 2 line + chevrons; + = next", false, ValGlStyle,
     RunGlStyle},
    {"guide.length", "int", "GL [GuideLines] MaxLength <10 .. 200> m; + = next of 20 / 40 / 60 / 100 / 200", false, ValGlLen,
     RunGlLen},
    {"guide.ontop", "bool", "GL [GuideLines] OnTop: 1 = seen through walls", false, ValGlTop, RunGlTop},
    {"guide.label", "bool", "GL [GuideLines] Label: name + distance at the end", false, ValGlLabel, RunGlLabel},
    {"guide.goalcolour", "text", "GL <green|orange|cyan|yellow|magenta|white|RRGGBB|+>: colour of the goal line", false,
     ValGlGoalCol, RunGlGoalCol},
    {"guide.bikecolour", "text", "GL <green|orange|cyan|yellow|magenta|white|RRGGBB|+>: colour of the bike line", false,
     ValGlBikeCol, RunGlBikeCol},
    {"guide.next", "info", "GL: the next goal (visit, exit portal / cinematic / point)", false, ValGlNext, nullptr},
    {"guide.state", "info", "GL: last build (unit, goal, bike)", false, ValGlState, nullptr},
    {"guide.skip", "action", "GL: skip the next point of the point file in this unit", true, ValGlSkip, RunGlSkip},
};
const QbRow kGuideRows[] = {   TRUMENU_MODULE_TABLE(GuideLines, ROWS)
    {"F\303\274hrungslinie zum Ziel", "Guide line to the goal", "guide.goal", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"F\303\274hrungslinie zum Motorrad", "Guide line to the bike", "guide.bike", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"N\303\244chstes Ziel", "Next goal", "guide.next", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"Linien: Stil wechseln", "Lines: next style", "guide.style", "+", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Linien: L\303\244nge wechseln", "Lines: next length", "guide.length", "+", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Linien durch W\303\244nde sichtbar", "Lines seen through walls", "guide.ontop", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Ziel-Linie: Farbe wechseln", "Goal line: next colour", "guide.goalcolour", "+", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Motorrad-Linie: Farbe wechseln", "Bike line: next colour", "guide.bikecolour", "+", kQbAction, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Punkt \303\274berspringen", "Skip point", "guide.skip", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kGuideHelp[] = {   TRUMENU_MODULE_TABLE(GuideLines, HELP)
    {"guide.goal", "", "Linie am Boden zum Ausgang des Raums / zur Level-Szene|Line on the ground to the room's exit / the "
                       "level cinematic"},
    {"guide.bike", "", "Linie am Boden zum Motorrad (Mexiko, Jan Mayen)|Line on the ground to the bike (Mexico, Jan Mayen)"},
    {"guide.ontop", "", "An = auch hinter W\303\244nden sichtbar|On = seen behind walls too"},
    {"guide.skip", "", "N\303\244chster Punkt der Punktdatei|Next point of the point file"},
};
const TmSub kGuideSubs[] = {
    {"Goal", "Ziel-Linie (Besuchskette, Ausgangs-Portal)", "Goal line (visit chain, exit portal)"},
    {"Bike", "Motorrad-Linie (l4 / l5)", "Bike line (l4 / l5)"},
};
// CORE-NEW: the last two members (drawWorld, wantsDraw) do not exist in TmModule yet
const TmModule kGuideModule = {
    "GuideLines", "F\303\274hrungslinien", "Guide lines",
    kGuideSubs, static_cast<int>(_countof(kGuideSubs)),
    kGuideOpts, static_cast<int>(_countof(kGuideOpts)),
    kGuideItems, static_cast<int>(_countof(kGuideItems)),
    kGuideRows, static_cast<int>(_countof(kGuideRows)),
    kGuideHelp, static_cast<int>(_countof(kGuideHelp)),
    GuideReadOptions, nullptr, GuideTick, nullptr, nullptr, GuideItemWhy, GuideModuleState,
    GuideDrawWorld, GuideWantsDraw,
};
TmRegistrar g_guideRegistrar(kGuideModule);

}  // namespace trumenu
