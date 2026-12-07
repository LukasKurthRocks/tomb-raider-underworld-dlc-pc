// DRAFT (night package ERF-A, 2026-12-07) - module "Achievements" for TruMenu (plan 5.1b B / C / D). NOT BUILT, NOT IN
// src\asi\TruMenu\. Written against TruMenu 0.23.1 (MOD1 module format, TruMenu_Module.h). Nothing here is decided: the
// defaults below are proposals, the owner picks the variants (workspace finding Befund-ERF-0612.md).
//
// Sub-modules
//   Triggers - who awards an achievement on the PC:
//              (a) script natives f0 - f15 (already TruMenu stubs since 0.22.34, section "0.22.34 achievements" of the
//                  core) - reached only when corebase f16 isPlatformXenon() answers 1 for the 22 achievement scripts:
//                  [Achievements] XenonFilter 0 off / 1 observe (log the callers, answer 0 = PC) / 2 on (1 for the 22);
//              (b) the five TU natives f16 - f20 of the DLC scripts (ids 47, 54 - 57) are dropped by the pipeline
//                  (tools/script_missing_native_fix.py): no code path left for TruMenu - see "DLC" below, nothing here;
//              (c) the four exe paths the PC kept without their award block: chapter end 0x5561e0, reward pickup
//                  0x5db6a0, enemy hit 0x63aaa0, chimney jump 0x75e350 ([Achievements] ExeTriggers).
//   Toast    - the 0.22.80 toast (core section "0.22.80 toast", ~1 700 lines) - stays in the core for now; this module
//              owns its bar rows (new grouping, plan D) and asks the core for a toast per unlock.
//   Images   - the Xbox achievement pictures from the spa.bin of the owner's own DLC package, read at run time
//              ([Achievements] SpaFile); never copied into the repository or into a TruMenu file.
//
// Proven before this draft (workspace Befund-ERF-0612.md, all static on tru.exe / the TU memory image):
//   * native call form: op66 "on self" -> 0x57deb8 -> CallFunction 0x57ad10 -> [entry+0x14](self, argc, args, out),
//     cdecl; a bool result goes to *(BYTE *)out (0x79eb10: call 0x60d630; mov ecx,[esp+0x10]; mov [ecx],al)
//   * corebase binder 0x7b3920: slot 15 push 0x79eb10 at 0x7b3a00, slot 16 (isPlatformXenon) push 0x79eb10 at 0x7b3a0e
//   * 0x5db6a0 tests the reward bit first (0x5db6ca test / jne 0x5db87a) and counts only a new bit; the TU 0x8229fc08
//     does the same (0x8229fc5c / bne) - the game never counts twice by itself
//   * counter rows: chapter c -> +0x3ee90 + (kind*16 + c)*4; then the parent row: chapters 1 - 7 -> 0 (base game sum),
//     8 - 13 -> 14 (DLC sum), 0 and 14 -> 15 (everything); +0x3ef50 + c*4 the same per row for every kind
//   * Xbox thresholds are EQUAL tests (== 10, not >= 10); DLC: relic ch 8 == all -> 49; + treasures ch 8 == all -> 48;
//     relic ch 9 == all -> 51; treasures ch 9 == all -> 50, + relic -> 53
// Open (marked "(unproven)" / "(open)" where used): the script id of `self` for level scripts (HnScreenClass form, proven for UI screen
// objects only), whether one of the PC callers 7 / 8 / 42 / 77 runs with a `self` of one of the 22 ids, the totals
// table 0xe7b9b8 layout, the enemy-hit attacker fields, the chimney thresholds +0x844 / +0x845.
//
// Needed from the core (not in TruMenu_Module.h today) - proposal, the owner decides:
//   bool ToastEnqueuePicture(const char *header, const char *title, const char *text, const char *score,
//                            const char *picture, bool real, char *o, size_t n);
//        picture "spa:<id>" = ask this module (AchPictureRgba below), "" = [Toast] Image / trophy as today;
//        real = an unlock (toast.sound.solo is NOT applied: owner 2026-12-06 14:00 "nicht alles muten")
//   unsigned char *PngFromMemory(const unsigned char *bytes, size_t size, int *w, int *h, char *what, size_t n);
//        the stb_image part of PngLoadFile (core ~30190) without the file read
//   void AchCoreUnlocked(int native);   // the 0.22.34 stubs report f<k> here (or the whole section moves in, see list)
//
// Move list (from TruMenu.cpp 0.23.1, NOT moved by this draft; line numbers of the working tree 2026-12-07 01:20):
//   45659 - 45869  "0.22.34 achievements": kAchDefs, kAchChecks, AchLoad / AchAppend / AchCall / AchStub / AchStart,
//                  ValAchStatus / ValAchList, PageAchievements -> this module (sub-module Triggers); AchStart moves to
//                  start() only if start() still runs before the generalbank binds script 66 (today: DllMain) (open)
//   1179 - 1183    kOpts [Achievements] Enabled -> kAchOpts
//   48231 - 48234  items ach.list / ach.status -> kAchItems
//   78965          ReadOptions g_achEnabled -> AchReadOptions
//   77961          big window page "Achievements / Erfolge" -> stays in the core (page frame), calls the module's page
//   54077 - 54146  bar group "Erfolgs-Box (Toast)" of kQbLara (page Character) -> kAchRows (regrouped, plan D);
//                  the marker TRUMENU_MODULE_ROWS("Achievements") takes its place
//   54091 - 54094  the three loaded-sound rows -> page Game settings, group Sound, new sub-group "Geladene Toene" (plan C,
//                  a core table, not this module); a reference row stays in kAchRows
//   54095 - 54097  TruTrace rows (trace.enabled / trace.now) -> page Debug / display, group "Ton-Liste (Diagnose)" (core)
//   55539 - 55541  kQbHelp toast rows -> kAchHelp
//   45872 - 47547  "0.22.80 toast" (queue, drawing, picture, sound, page) -> later, sub-module Toast; then the two new
//                  core functions above become module-internal
#include "TruMenu_Module.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

namespace trumenu {
namespace {

// ---- the 41 Xbox achievements and who awards them (ids, gamerscore and image ids: the owner's spa.bin via
// work/erfa_0612/spa_list.py; names are read from that file at run time, the repository keeps only numbers) ----
enum AchSource { kSrcScript = 0, kSrcDlcScript, kSrcChapter, kSrcReward, kSrcEnemy, kSrcChimney };
struct AchRow { int id, score, source, detail; };   // detail: native index (script), chapter, threshold, ...
const AchRow kAchRows41[] = {
    {1, 25, kSrcScript, 0},     {40, 50, kSrcScript, 1},    {41, 75, kSrcScript, 2},    {42, 25, kSrcScript, 3},
    {43, 100, kSrcScript, 4},   {44, 50, kSrcScript, 5},    {45, 25, kSrcScript, 6},    {46, 100, kSrcScript, 7},
    {2, 100, kSrcScript, 8},    {23, 5, kSrcScript, 9},     {24, 5, kSrcScript, 10},    {25, 5, kSrcScript, 11},
    {27, 10, kSrcScript, 12},   {14, 10, kSrcScript, 13},   {17, 10, kSrcScript, 14},   {18, 10, kSrcScript, 15},
    {47, 50, kSrcDlcScript, 16}, {54, 50, kSrcDlcScript, 17}, {55, 10, kSrcDlcScript, 18}, {56, 10, kSrcDlcScript, 19},
    {57, 10, kSrcDlcScript, 20},
    {4, 30, kSrcReward, 10},    {5, 40, kSrcReward, 50},    {9, 50, kSrcReward, 100},   {10, 60, kSrcReward, -1},
    {11, 30, kSrcReward, 1},    {12, 50, kSrcReward, 3},    {13, 70, kSrcReward, 6},
    {48, 50, kSrcReward, 8},    {49, 25, kSrcReward, 8},    {50, 10, kSrcReward, 9},    {51, 10, kSrcReward, 9},
    {53, 25, kSrcReward, 9},
    {28, 5, kSrcEnemy, 1},      {29, 10, kSrcEnemy, 5},     {30, 10, kSrcEnemy, 2},     {31, 10, kSrcEnemy, 3},
    {37, 5, kSrcEnemy, 1},      {38, 10, kSrcEnemy, 10},
    {21, 5, kSrcChimney, 0x844}, {22, 10, kSrcChimney, 0x845},
};
const int kAchRowN = static_cast<int>(_countof(kAchRows41));
// the exe's own chapter table (Xbox TU 0x82052aa0): chapter 0 .. 7 -> 1, 40 .. 46 (doubles f0 - f7, harmless)
const int kChapterAch[8] = {1, 40, 41, 42, 43, 44, 45, 46};

// ---- options ----
volatile LONG g_xenonMode = 0;               // [Achievements] XenonFilter 0 off / 1 observe / 2 on
volatile LONG g_exeWant = 0;                 // [Achievements] ExeTriggers
volatile LONG g_achToast = 1;                // [Achievements] Toast
volatile LONG g_exactThresholds = 1;         // [Achievements] ExactThresholds (1 = the Xbox's == tests)
char g_spaFile[MAX_PATH * 2] = "";           // [Achievements] SpaFile

// ---- unlock bookkeeping (one line per unlock in TruMenu.achievements.txt, "x<id>" next to the 0.22.34 "f<k>" lines) ----
CRITICAL_SECTION g_awLock;
bool g_awLockInit = false;
bool g_awDone[64];                           // by Xbox id (ids 1 .. 57)
LONG g_awCount = 0;

void AwLock() {
    if (!g_awLockInit) { InitializeCriticalSection(&g_awLock); g_awLockInit = true; }
    EnterCriticalSection(&g_awLock);
}
void AwUnlock() { LeaveCriticalSection(&g_awLock); }

const AchRow *AchRowOf(int id) {
    for (int i = 0; i < kAchRowN; ++i) {
        if (kAchRows41[i].id == id) return &kAchRows41[i];
    }
    return nullptr;
}

// ---- Images: spa.bin (XDBF, big-endian) - header 0x18, entries 18 bytes {u16 ns, u64 id, u32 off, u32 len}, free
// table 8 bytes each, data after both tables; ns 1 XACH (records 0x24: u16 id, label, desc, unach, u32 image, u16 G),
// ns 2 = one PNG per image id (64 x 64 in both DLC packages), ns 3 XSTR per language (u16 id, u16 len, UTF-8) ----
unsigned char *g_spa = nullptr;
size_t g_spaSize = 0;
char g_spaWhy[200] = "not read";

DWORD Be32(const unsigned char *p) { return (DWORD(p[0]) << 24) | (DWORD(p[1]) << 16) | (DWORD(p[2]) << 8) | p[3]; }
WORD Be16(const unsigned char *p) { return static_cast<WORD>((p[0] << 8) | p[1]); }

bool SpaRead() {
    if (g_spa) return true;
    if (!g_spaFile[0]) { Out(g_spaWhy, sizeof(g_spaWhy), "[Achievements] SpaFile empty - built-in trophy"); return false; }
    FILE *f = nullptr;
    if (fopen_s(&f, g_spaFile, "rb") != 0 || !f) { Out(g_spaWhy, sizeof(g_spaWhy), "%s not found", g_spaFile); return false; }
    unsigned char *buf = static_cast<unsigned char *>(malloc(2u << 20));
    const size_t got = buf ? fread(buf, 1, 2u << 20, f) : 0;
    fclose(f);
    if (!buf || got < 0x18 || memcmp(buf, "XDBF", 4) != 0) {
        free(buf);
        Out(g_spaWhy, sizeof(g_spaWhy), "%s: no XDBF file (%lu bytes read)", g_spaFile, static_cast<DWORD>(got));
        return false;
    }
    g_spa = buf;
    g_spaSize = got;
    Out(g_spaWhy, sizeof(g_spaWhy), "%s: %lu bytes", g_spaFile, static_cast<DWORD>(got));
    return true;
}
// the data of entry (ns, id), nullptr = none
const unsigned char *SpaEntry(WORD ns, DWORD id, DWORD *len) {
    if (!SpaRead()) return nullptr;
    const DWORD tableLen = Be32(g_spa + 8), used = Be32(g_spa + 12), freeLen = Be32(g_spa + 16);
    const size_t base = 0x18 + static_cast<size_t>(tableLen) * 18 + static_cast<size_t>(freeLen) * 8;
    for (DWORD i = 0; i < used && 0x18 + (i + 1) * 18 <= g_spaSize; ++i) {
        const unsigned char *e = g_spa + 0x18 + i * 18;
        if (Be16(e) != ns || Be32(e + 2) != 0 || Be32(e + 6) != id) continue;
        const size_t off = base + Be32(e + 10);
        *len = Be32(e + 14);
        if (off + *len > g_spaSize) return nullptr;
        return g_spa + off;
    }
    return nullptr;
}
// the XACH record of an achievement id (0x24 bytes), nullptr = none
const unsigned char *SpaAch(int id) {
    DWORD len = 0;
    const unsigned char *x = SpaEntry(1, 0x58414348, &len);   // 'XACH'
    if (!x || len < 14) return nullptr;
    const WORD n = Be16(x + 12);
    for (WORD i = 0; i < n && 14u + (i + 1u) * 0x24u <= len; ++i) {
        const unsigned char *r = x + 14 + i * 0x24;
        if (Be16(r) == id) return r;
    }
    return nullptr;
}
// one string of the language table (1 = English, 3 = German - the XSTR ids of the owner's files: 1, 3, 4, 5, 6)
bool SpaString(int lang, WORD sid, char *o, size_t n) {
    DWORD len = 0;
    const unsigned char *t = SpaEntry(3, static_cast<DWORD>(lang), &len);
    if (!t || len < 14 || memcmp(t, "XSTR", 4) != 0) return false;
    const WORD count = Be16(t + 12);
    size_t p = 14;
    for (WORD i = 0; i < count && p + 4 <= len; ++i) {
        const WORD id = Be16(t + p), sl = Be16(t + p + 2);
        if (p + 4 + sl > len) return false;
        if (id == sid) { Out(o, n, "%.*s", static_cast<int>(sl), reinterpret_cast<const char *>(t + p + 4)); return true; }
        p += 4 + sl;
    }
    return false;
}
// name / description in the bar language (German table 3 when there, else English); fallback "Xbox achievement <id>"
void AchTexts(int id, char *title, size_t tn, char *text, size_t xn) {
    const unsigned char *r = SpaAch(id);
    const int lang = g_qbLang == 0 ? 3 : 1;
    if (!r || (!SpaString(lang, Be16(r + 2), title, tn) && !SpaString(1, Be16(r + 2), title, tn)))
        Out(title, tn, "Xbox achievement %d", id);
    if (!r || (!SpaString(lang, Be16(r + 4), text, xn) && !SpaString(1, Be16(r + 4), text, xn))) text[0] = 0;
}
// the picture of an achievement as RGBA (render thread, for the core's toast texture); nullptr = trophy
}  // namespace
unsigned char *PngFromMemory(const unsigned char *bytes, size_t size, int *w, int *h, char *what, size_t n);   // core, NEW
namespace {
unsigned char *AchPictureRgba(int id, int *w, int *h, char *what, size_t n) {
    const unsigned char *r = SpaAch(id);
    if (!r) { Out(what, n, "spa:%d - no record (%s)", id, g_spaWhy); return nullptr; }
    DWORD len = 0;
    const unsigned char *png = SpaEntry(2, Be32(r + 8), &len);
    if (!png || len < 8) { Out(what, n, "spa:%d - image %lu missing", id, Be32(r + 8)); return nullptr; }
    return PngFromMemory(png, len, w, h, what, n);
}

// ---- the one award path (any source) ----
}  // namespace
bool ToastEnqueuePicture(const char *header, const char *title, const char *text, const char *score, const char *picture,
                         bool real, char *o, size_t n);                                                       // core, NEW
namespace {
void AchAward(int id, const char *how) {
    if (id <= 0 || id >= 64) return;
    AwLock();
    const bool first = !g_awDone[id];
    g_awDone[id] = true;
    if (first) ++g_awCount;
    AwUnlock();
    if (!first) return;                      // the Xbox: "Achievement already aquired" (0x8248c370) - nothing
    const AchRow *row = AchRowOf(id);
    char title[96], text[200], score[16], picture[24], o[160];
    AchTexts(id, title, sizeof(title), text, sizeof(text));
    Out(score, sizeof(score), "%d", row ? row->score : 0);
    Out(picture, sizeof(picture), "spa:%d", id);
    Log(1, "[Achievements] %d unlocked by %s (%s G)", id, how, score);
    // TODO (build): append "x<id>" to TruMenu.achievements.txt like AchAppend (profile, date / time)
    if (g_achToast) ToastEnqueuePicture("", title, text, score, picture, true, o, sizeof(o));
}

// ---- Triggers (a): corebase f16 isPlatformXenon with a caller filter ----
// The 22 achievement scripts that ask f16 (workspace Befund-Gruppe-N-1211.md 2.2); never 7 / 8 / 42 / 77 (pause menu,
// main menu, DialogNoInput, the "saving" screen script of every unit)
const WORD kXenonScripts[] = {5, 4715, 4716, 6003, 7017, 7745, 7746, 9515, 11224, 11393, 11568, 13910, 13911, 13923,
                              15545, 16274, 17178, 17210, 17444, 17510, 17834, 18497};
const DWORD kXenonPush = 0x007b3a0f;         // imm32 of "push 0x79eb10" for slot 16 (0x7b3a0e: 68 10eb7900 6a10 ...)
const char *const kXenonChecks[][2] = {
    {"007b3a00", "6810eb7900 6a0f 8bcf e8e22edcff"},   // slot 15 (stays 0x79eb10)
    {"007b3a0e", "6810eb7900 6a10 8bcf e8d42edcff"},   // slot 16 isPlatformXenon
    {"0079eb10", "8b4c2404 e817ebe6ff 8b4c2410 8801 c3"},   // the PC native: *(BYTE *)out = 0x60d630() = 0
    {"0057ad72", "8b5714 55 50 53 51 ffd2"},           // CallFunction: [entry+0x14](self, argc, args, out)
};
bool g_xenonOk = false, g_xenonPatched = false;
volatile LONG g_xenonCalls = 0, g_xenonYes = 0;
WORD g_xenonSeen[64];                        // observe mode: callers logged once
int g_xenonSeenN = 0;

// the script id of a script object: [[[so+8]+8]+0x14] (HnScreenClass form; proven for NsUIScreen, unproven for level scripts)
WORD ScriptIdOfSelf(DWORD so) {
    DWORD type = 0, root = 0;
    WORD id = 0;
    if (!so || !ReadDword(so + 8, &type) || !type || !ReadDword(type + 8, &root) || !root || !ReadWord(root + 0x14, &id))
        return 0;
    return id;
}
bool XenonListed(WORD id) {
    for (WORD s : kXenonScripts) {
        if (s == id) return true;
    }
    return false;
}
void XenonObserve(DWORD self, WORD id, bool yes) {
    for (int i = 0; i < g_xenonSeenN; ++i) {
        if (g_xenonSeen[i] == id) return;
    }
    if (g_xenonSeenN < static_cast<int>(_countof(g_xenonSeen))) g_xenonSeen[g_xenonSeenN++] = id;
    Log(1, "[Achievements] isPlatformXenon from self 0x%08lx script %u (%s list) -> %d (XenonFilter %ld)", self, id,
        XenonListed(id) ? "in the" : "NOT in the", yes ? 1 : 0, static_cast<LONG>(g_xenonMode));
}
// game thread (script interpreter), cdecl like every native
void __cdecl XenonStub(DWORD self, int, DWORD *, BYTE *out) {
    InterlockedIncrement(&g_xenonCalls);
    const WORD id = ScriptIdOfSelf(self);
    const bool yes = g_xenonMode == 2 && XenonListed(id);
    if (yes) InterlockedIncrement(&g_xenonYes);
    if (g_xenonMode >= 1) XenonObserve(self, id, yes);
    if (out) *out = yes ? 1 : 0;
}
// before the generalbank binds corebase (as AchStart; the push is read when script 230 is bound)
void XenonStart() {
    g_xenonOk = true;
    for (const auto &c : kXenonChecks) {
        if (!HexBytesAt(strtoul(c[0], nullptr, 16), c[1])) { g_xenonOk = false; break; }
    }
    if (!g_xenonOk || g_xenonMode == 0) return;
    const DWORD stub = reinterpret_cast<DWORD>(&XenonStub);
    g_xenonPatched = WriteBytes(kXenonPush, &stub, 4);
    Log(g_xenonPatched ? 1 : 0, "[Achievements] corebase f16 isPlatformXenon -> TruMenu (%s): %s",
        g_xenonMode == 1 ? "observe, answers 0" : "1 for the 22 achievement scripts",
        g_xenonPatched ? "push written" : "push NOT written");
}

// ---- Triggers (c): the exe paths (hooks = call targets retargeted, bytes checked) ----
const DWORD kGameBlock = 0x00c59264;         // [0xc59264] running game block
const DWORD kRewardCall = 0x005db783, kRewardTarget = 0x006e7990;   // after "add [esi+4],1" (esi = reward record)
const DWORD kChapterCall = 0x0055627d, kChapterTarget = 0x005d51b0; // after the chapter flags +0x424 / +0x426
const DWORD kEnemyCall = 0x0063ab66, kEnemyTarget = 0x00637590;     // the damage call (esi = hit, ebx = enemy, unproven)
const DWORD kChimneyAdd = 0x0075e37f;        // "add dword [esi+0x4ec],1" (7 bytes) -> call + 2 nops
const char *const kExeChecks[][2] = {
    {"005db6ca", "85948190ed0300 0f85a3010000 09948190ed0300"},   // test bit / jne / or bit (bit before counting)
    {"005db77f", "83460401 e808c21000"},                          // add [esi+4],1; call 0x6e7990
    {"005561f0", "8d0480 c6048101"},                              // chapter flag +0x424 + c*20
    {"0055627d", "e82eef0700"},                                   // call 0x5d51b0
    {"0063ab4c", "807e6e00"},                                     // hit +0x6e (headshot) read here
    {"0063ab66", "e825caffff 8b4e30"},                            // call 0x637590; mov ecx,[esi+0x30]
    {"0075e37f", "8386ec04000001 5e 59 c3"},                      // chimney counter
};
bool g_exeOk = false, g_exeIn = false;

DWORD Counter(int kind, int chapter) {       // +0x3ee90 + (kind*16 + chapter)*4
    DWORD block = 0, value = 0;
    if (!ReadDword(kGameBlock, &block) || !block) return 0;
    return ReadDword(block + 0x3ee90 + static_cast<DWORD>(kind * 16 + chapter) * 4, &value) ? value : 0;
}
DWORD Total(int kind, int chapter) {         // unproven: 0xe7b9b8 (memset 0x100 in 0x5d5f80): same index form assumed - live first
    DWORD value = 0;
    return ReadDword(0x00e7b9b8 + static_cast<DWORD>(kind * 16 + chapter) * 4, &value) ? value : 0;
}
bool Hit(DWORD count, DWORD threshold) { return g_exactThresholds ? count == threshold : count >= threshold; }
bool AllOf(int kind, int chapter) {
    const DWORD total = Total(kind, chapter);
    return total > 0 && Hit(Counter(kind, chapter), total);
}
// after a NEW reward was counted (the game skips a known bit before this point) - the TU 0x8229fd38 .. 0x822a0020 order
void __cdecl RewardNote(DWORD record) {
    DWORD kind = 0;
    if (!ReadDword(record, &kind)) return;
    if (kind == 2) {
        const DWORD relics = Counter(2, 0);
        if (Hit(relics, 1)) AchAward(11, "reward pickup (relic 1)");
        if (Hit(relics, 3)) AchAward(12, "reward pickup (relic 3)");
        if (Hit(relics, 6)) AchAward(13, "reward pickup (relic 6)");
    } else if (kind == 1) {
        const DWORD treasures = Counter(1, 0);
        if (Hit(treasures, 10)) AchAward(4, "reward pickup (treasure 10)");
        if (Hit(treasures, 50)) AchAward(5, "reward pickup (treasure 50)");
        if (Hit(treasures, 100)) AchAward(9, "reward pickup (treasure 100)");
        if (AllOf(1, 0)) AchAward(10, "reward pickup (all treasures)");
    }
    if (AllOf(2, 8)) {
        AchAward(49, "reward pickup (DLC 1 relic)");
        if (AllOf(1, 8)) AchAward(48, "reward pickup (DLC 1 relic + all treasures)");
    }
    const bool relic9 = AllOf(2, 9);
    if (relic9) AchAward(51, "reward pickup (DLC 2 relic)");
    if (!AllOf(1, 9)) return;
    AchAward(50, "reward pickup (DLC 2 all treasures)");
    if (relic9) AchAward(53, "reward pickup (DLC 2 relic + all treasures)");
}
void __cdecl ChapterNote() {
    DWORD block = 0;
    WORD chapter = 0;
    if (!ReadDword(kGameBlock, &block) || !block || !ReadWord(block + 0x1f2, &chapter) || chapter > 7) return;
    AchAward(kChapterAch[chapter], "chapter end 0x5561e0");
}
DWORD g_enemyRet = 0, g_enemyObj = 0, g_enemyHit = 0;
float g_enemyLpBefore = 0.0f;
void __cdecl EnemyNote() {
    float after = 0.0f;
    if (!g_enemyObj || !ReadDword(g_enemyObj + 0x2c64, reinterpret_cast<DWORD *>(&after))) return;
    if (!(g_enemyLpBefore > 0.0f && after <= 0.0f)) return;   // not this hit's kill
    BYTE head = 0;
    DWORD projectile = 0;
    if (ReadByte(g_enemyHit + 0x6e, &head) && head && ReadDword(g_enemyHit + 0x34, &projectile) && !projectile) {
        static LONG headshots = 0;           // the Xbox keeps these counters in static memory (0x827799a4), not saved
        const LONG count = InterlockedIncrement(&headshots);
        if (count == 1) AchAward(37, "enemy hit (adrenaline headshot 1)");
        if (count == 10) AchAward(38, "enemy hit (adrenaline headshot 10)");
    }
    // (open) 28 / 29 (attacker == vehicle [[0xfadb58]+0xf00], unproven) and 30 / 31 (grenade: attacker vf+0x11c(0x3a) -> +0x28 == 2,
    // kills per grenade) - fields not checked on the PC yet; build after a live read of one kill of each kind
}
void __cdecl ChimneyNote(DWORD obj) {
    DWORD count = 0, data = 0;
    BYTE two = 0, four = 0;
    if (!ReadDword(obj + 0x4ec, &count) || !ReadDword(0x00fad764, &data) || !data) return;   // unproven: [0xfad764] player data
    if (ReadByte(data + 0x844, &two) && two && count >= two) AchAward(21, "chimney jump");
    if (ReadByte(data + 0x845, &four) && four && count >= four) AchAward(22, "chimney jump");
}
// the thunks: the original call still runs, registers as before (x86, MSVC naked)
__declspec(naked) void RewardThunk() {
    __asm {
        pushad
        push esi
        call RewardNote
        add esp, 4
        popad
        mov eax, kRewardTarget
        jmp eax                              // 0x6e7990 returns its float in st0 to 0x5db788 as before
    }
}
__declspec(naked) void ChapterThunk() {
    __asm {
        pushad
        call ChapterNote
        popad
        mov eax, kChapterTarget
        jmp eax
    }
}
__declspec(naked) void EnemyThunk() {
    __asm {
        mov g_enemyObj, ebx
        mov g_enemyHit, esi
        mov eax, dword ptr [ebx + 0x2c64]
        mov dword ptr g_enemyLpBefore, eax
        pop dword ptr g_enemyRet             // one game thread: a global return slot is enough
        mov eax, kEnemyTarget
        call eax                             // the original cdecl damage call, same 7 arguments
        push dword ptr g_enemyRet
        pushad
        call EnemyNote
        popad
        ret
    }
}
__declspec(naked) void ChimneyThunk() {
    __asm {
        add dword ptr [esi + 0x4ec], 1       // the replaced instruction
        pushad
        push esi
        call ChimneyNote
        add esp, 4
        popad
        ret
    }
}
bool RetargetCall(DWORD at, void (*to)()) {
    const DWORD rel = reinterpret_cast<DWORD>(to) - (at + 5);
    return WriteBytes(at + 1, &rel, 4);
}
void ExeStart() {
    g_exeOk = true;
    for (const auto &c : kExeChecks) {
        if (!HexBytesAt(strtoul(c[0], nullptr, 16), c[1])) { g_exeOk = false; break; }
    }
    if (!g_exeOk || !g_exeWant) return;
    BYTE chimney[7] = {0xe8, 0, 0, 0, 0, 0x90, 0x90};
    const DWORD rel = reinterpret_cast<DWORD>(&ChimneyThunk) - (kChimneyAdd + 5);
    memcpy(chimney + 1, &rel, 4);
    g_exeIn = RetargetCall(kRewardCall, RewardThunk) && RetargetCall(kChapterCall, ChapterThunk) &&
              RetargetCall(kEnemyCall, EnemyThunk) && WriteBytes(kChimneyAdd, chimney, sizeof(chimney));
    Log(g_exeIn ? 1 : 0, "[Achievements] exe triggers %s (reward 0x5db783, chapter 0x55627d, enemy 0x63ab66, chimney "
        "0x75e37f)", g_exeIn ? "in" : "NOT all written");
}

// ---- module callbacks ----
void AchReadOptions(const char *ini) {
    const int mode = OptInt(ini, "Achievements", "XenonFilter");
    InterlockedExchange(&g_xenonMode, mode < 0 ? 0 : (mode > 2 ? 2 : mode));
    InterlockedExchange(&g_exeWant, OptInt(ini, "Achievements", "ExeTriggers") != 0 ? 1 : 0);
    InterlockedExchange(&g_achToast, OptInt(ini, "Achievements", "Toast") != 0 ? 1 : 0);
    InterlockedExchange(&g_exactThresholds, OptInt(ini, "Achievements", "ExactThresholds") != 0 ? 1 : 0);
    GetPrivateProfileStringA("Achievements", "SpaFile", "", g_spaFile, sizeof(g_spaFile), ini);
}
void AchModuleStart() {
    XenonStart();                            // (open) must run before the generalbank binds corebase (today: AchStart in DllMain)
    ExeStart();
    SpaRead();
    Log(1, "[Achievements] module: XenonFilter %ld (%s), ExeTriggers %ld (%s), pictures: %s",
        static_cast<LONG>(g_xenonMode), g_xenonOk ? "bytes ok" : "bytes differ", static_cast<LONG>(g_exeWant),
        g_exeOk ? "bytes ok" : "bytes differ", g_spaWhy);
}
bool AchItemWhy(const char *id, char *why, size_t n) {
    if (!_stricmp(id, "ach.xenon") && !g_xenonOk) { Out(why, n, "Triggers: corebase binder bytes differ"); return true; }
    if (!_stricmp(id, "ach.exe") && !g_exeOk) { Out(why, n, "Triggers: exe hook bytes differ"); return true; }
    return false;
}
void AchModuleState(char *o, size_t n) {
    Out(o, n, "Triggers: XenonFilter %ld (calls %ld, answered 1: %ld), exe %s; Images: %s; unlocked this session %ld",
        static_cast<LONG>(g_xenonMode), static_cast<LONG>(g_xenonCalls), static_cast<LONG>(g_xenonYes),
        g_exeIn ? "in" : (g_exeWant ? "wanted, not in" : "off"), g_spaWhy, g_awCount);
}

// ---- items ----
void ValXenon(char *o, size_t n) {
    Out(o, n, "%ld (%s; calls %ld, answered 1: %ld)", static_cast<LONG>(g_xenonMode),
        g_xenonMode == 0 ? "off" : (g_xenonMode == 1 ? "observe" : "on"), static_cast<LONG>(g_xenonCalls),
        static_cast<LONG>(g_xenonYes));
}
bool RunXenon(const char *arg, char *o, size_t n) {
    const int mode = arg && arg[0] ? atoi(arg) : (static_cast<int>(g_xenonMode) + 1) % 3;
    IniKeepInt("Achievements", "XenonFilter", mode);
    Out(o, n, "[Achievements] XenonFilter=%d written - takes effect at the next game start (the push is read when "
        "corebase is bound)", mode);
    return true;
}
void ValExe(char *o, size_t n) { Out(o, n, "%s", g_exeIn ? "in" : (g_exeWant ? "wanted, not in" : "off")); }
bool RunExe(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_exeWant != 0);
    IniKeepInt("Achievements", "ExeTriggers", on ? 1 : 0);
    Out(o, n, "[Achievements] ExeTriggers=%d written - next game start", on ? 1 : 0);
    return true;
}
void ValToastOn(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_achToast)); }
bool RunToastOn(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_achToast != 0);
    InterlockedExchange(&g_achToast, on ? 1 : 0);
    IniKeepInt("Achievements", "Toast", on ? 1 : 0);
    Out(o, n, "achievement toast %s", on ? "on" : "off");
    return true;
}
void ValSpa(char *o, size_t n) { Out(o, n, "%s", g_spaWhy); }
bool RunAward(const char *arg, char *o, size_t n) {   // test: one unlock with picture and texts (no file line)
    const int id = arg ? atoi(arg) : 0;
    if (!AchRowOf(id)) { Out(o, n, "ach.award <id>: one of the 41 Xbox ids"); return false; }
    AwLock();
    g_awDone[id] = false;                    // a test may repeat
    AwUnlock();
    AchAward(id, "ach.award (test)");
    Out(o, n, "achievement %d queued", id);
    return true;
}

}  // namespace

// ---- the tables ----
const OptDef kAchOpts[] = {   TRUMENU_MODULE_TABLE(Achievements, OPTS)
    {"Achievements", "XenonFilter", "0", "ERF-A draft (ach.xenon): corebase f16 isPlatformXenon() for the achievement "
                                         "scripts - 0 = the PC's 0 for everyone (as\nbefore), 1 = observe: TruMenu answers "
                                         "0 and logs every caller script once, 2 = 1 only for the 22 achievement\nscripts "
                                         "(never pause menu 7, main menu 8, dialog 42, saving screen 77). Next game start"},
    {"Achievements", "ExeTriggers", "0", "ERF-A draft (ach.exe): 1 = the four exe paths of the Xbox award again - chapter "
                                         "end, reward pickup (10 / 50 / 100 / all\ntreasures, relics 1 / 3 / 6, DLC "
                                         "collections), adrenaline headshots, chimney jumps; call targets retargeted,\nbytes "
                                         "checked. Next game start"},
    {"Achievements", "ExactThresholds", "1", "ERF-A draft: 1 = the Xbox's == tests (an award only at exactly 10 / 50 / "
                                             "100 ...); 0 = >= (also later, e.g. after a\nsave from before the module)"},
    {"Achievements", "Toast", "1", "ERF-A draft (ach.toast): 1 = every unlock shows the toast (picture from SpaFile, the "
                                   "sound mixes with the game - no solo)"},
    {"Achievements", "SpaFile", "", "ERF-A draft (ach.spa): the spa.bin of your own DLC 2 package (all 41 pictures; DLC 1 "
                                    "has 34) - a full path or a name next\nto tru.exe; read only, nothing copied. Empty = "
                                    "the built-in trophy and 'Xbox achievement <id>'"},
};
const Item kAchItems[] = {   TRUMENU_MODULE_TABLE(Achievements, ITEMS)
    {"ach.xenon", "value", "ERF-A [0|1|2]: [Achievements] XenonFilter (0 off, 1 observe, 2 on for the 22 scripts) - next "
                           "game start", false, ValXenon, RunXenon},
    {"ach.exe", "bool", "ERF-A [0|1]: [Achievements] ExeTriggers - the exe's award paths (next game start)", false, ValExe,
     RunExe},
    {"ach.toast", "bool", "ERF-A [0|1]: [Achievements] Toast - a toast per unlock", false, ValToastOn, RunToastOn},
    {"ach.spa", "info", "ERF-A: [Achievements] SpaFile - read state of the pictures / names", false, ValSpa, nullptr},
    {"ach.award", "action", "ERF-A <id>: test - one unlock of Xbox id <id> with picture, name and sound (no file line)",
     true, nullptr, RunAward},
};
// plan D variant A (the 7 groups of plan 5.1b D, "Aussehen" with three level-2 groups); every toast.* row exactly once
// (60 rows; toast.show needs text and stays a command). Group keys: the old "fig_toast" stays the main group ([Quick]
// Closed keeps its state); "ach_*" are new.
const QbRow kAchRowsBar[] = {   TRUMENU_MODULE_TABLE(Achievements, ROWS)
    {"Erfolge", "Achievements", "-", "fig_toast", kQbGroup, -1, kQcNone, 0, kQbWhite, 0},
    // 7 (plan) first here: the state of the achievements themselves
    {"Erfolge und Ausl\303\266ser", "Achievements and triggers", "-", "ach_list", kQbGroup, -1, kQcNone, 0, kQbWhite, kQfSub},
    {"Erfolge: Stand", "Achievements: state", "ach.status", "", kQbInfo, -1, kQcNone, 0, kQbGrey, 0},
    {"Erfolge: Liste", "Achievements: list", "ach.list", "", kQbInfo, -1, kQcNone, 0, kQbGrey, 0},
    {"isPlatformXenon f\303\274r Erfolgs-Skripte", "isPlatformXenon for achievement scripts", "ach.xenon", "", kQbValue,
     -1, kQcNone, 0, kQbWhite, 0},
    {"Exe-Ausl\303\266ser (Sch\303\244tze, Kapitel, ...)", "Exe triggers (treasures, chapters, ...)", "ach.exe", "",
     kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Box bei jedem Erfolg", "Toast on every unlock", "ach.toast", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Bilder (spa.bin)", "Pictures (spa.bin)", "ach.spa", "", kQbInfo, -1, kQcNone, 0, kQbGrey, 0},
    {"Erfolg testen ... (Id)", "Test an achievement ... (id)", "ach.award", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     kQfLine},
    // 1 Testen und Speichern
    {"Testen und Speichern", "Test and save", "-", "ach_test", kQbGroup, -1, kQcNone, 0, kQbWhite, kQfSub},
    {"Erfolgs-Box testen", "Test achievement toast", "toast.test", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Nur den Ton testen", "Test the sound only", "toast.sound.test", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Stehen lassen (bis Ausblenden)", "Hold (until hide)", "toast.hold", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Ausblenden", "Hide", "toast.hide", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Speichern (TruMenu.ini)", "Save (TruMenu.ini)", "toast.save", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Standardwerte", "Defaults", "toast.reset", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfConfirm},
    {"Alle Werte (Status)", "All values (status)", "toast.status", "", kQbInfo, -1, kQcNone, 0, kQbGrey, 0},
    // 2 Ton (+ the reference to the list, plan C: same rows, no second code)
    {"Ton", "Sound", "-", "ach_sound", kQbGroup, -1, kQcNone, 0, kQbSound, kQfSub},
    {"Ton", "Sound", "toast.sound", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Lautst\303\244rke", "Volume", "toast.volume", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Strom-Modus", "Stream mode", "toast.streammode", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Ton allein (Rest stumm, nur Tests)", "Sound solo (rest muted, tests only)", "toast.sound.solo", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Liste: Spiel-Einstellungen > Ton > Geladene T\303\266ne",
     "List: Game settings > Sound > Loaded sounds", "-", "", kQbNote, -1, kQcNone, 0, kQbGrey, 0},
    {"Geladene T\303\266ne lesen", "Read loaded sounds", "snd.loaded", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Geladene T\303\266ne (X = Toast-Ton)", "Loaded sounds (X = toast sound)", "snd.monitor", "loaded", kQbSndMon, -1,
     kQcNone, 0, kQbSound, 0},
    // 3 Lage und Groesse
    {"Lage und Gr\303\266\303\237e", "Place and size", "-", "ach_place", kQbGroup, -1, kQcNone, 0, kQbWhite, kQfSub},
    {"Ecke", "Corner", "toast.anchor", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Randabstand", "Margin", "toast.margin", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Versatz x y", "Offset x y", "toast.pos", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Gr\303\266\303\237e", "Scale", "toast.scale", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Breite", "Width", "toast.width", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Bildgr\303\266\303\237e", "Picture size", "toast.iconsize", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Schrift Kopfzeile", "Header font", "toast.headersize", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Schrift Titel", "Title font", "toast.titlesize", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Schrift Text", "Text font", "toast.textsize", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    // 4 Aussehen: Box / Bild / Text (level 2)
    {"Aussehen", "Look", "-", "ach_look", kQbGroup, -1, kQcNone, 0, kQbWhite, kQfSub},
    {"Box", "Box", "-", "ach_box", kQbGroup, -1, kQcNone, 0, kQbWhite, kQfLv2},
    {"Hintergrund", "Background", "toast.bg", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Verlauf", "Gradient", "toast.gradient", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Verlauf: zweite Farbe", "Gradient: second colour", "toast.bg2", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Eckenradius", "Corner radius", "toast.rounding", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Rand", "Border", "toast.border", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Rand: Farbe", "Border: colour", "toast.bordercol", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Rand: Breite", "Border: width", "toast.borderwidth", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Schatten", "Shadow", "toast.shadow", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Schatten: Farbe", "Shadow: colour", "toast.shadowcol", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Schatten: Versatz", "Shadow: offset", "toast.shadowoffset", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Schatten: Weichheit", "Shadow: softness", "toast.shadowsoft", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Akzentstreifen", "Accent stripe", "toast.accent", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Akzent: Farbe", "Accent: colour", "toast.accentcol", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Akzent: Breite", "Accent: width", "toast.accentwidth", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Bild", "Picture", "-", "ach_pic", kQbGroup, -1, kQcNone, 0, kQbWhite, kQfLv2},
    {"Bild (PNG)", "Picture (PNG)", "toast.image", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Bildrahmen", "Picture frame", "toast.iconframe", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Bildrahmen: Farbe", "Picture frame: colour", "toast.iconframecol", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Bildrahmen: Breite", "Picture frame: width", "toast.iconframewidth", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Bildform", "Picture shape", "toast.iconshape", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Plakette hinter dem Bild", "Plaque behind the picture", "toast.plaque", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Plakette: Farbe", "Plaque: colour", "toast.plaquecol", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Leuchten ums Bild", "Glow around the picture", "toast.iconglow", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Leuchten: Farbe", "Glow: colour", "toast.glowcol", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Text", "Text", "-", "ach_text", kQbGroup, -1, kQcNone, 0, kQbWhite, kQfLv2},
    {"Kopfzeile", "Header", "toast.header", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Kopfzeile: Farbe", "Header: colour", "toast.headercol", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Titel: Farbe", "Title: colour", "toast.titlecol", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Text: Farbe", "Text: colour", "toast.textcol", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Textschatten", "Text shadow", "toast.textshadow", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    // 5 Bewegung und Effekte
    {"Bewegung und Effekte", "Motion and effects", "-", "ach_fx", kQbGroup, -1, kQcNone, 0, kQbWhite, kQfSub},
    {"Einblenden: Art", "In / out: kind", "toast.anim", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Einblenden: Richtung", "In / out: direction", "toast.dir", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Einblenden (ms)", "In (ms)", "toast.inms", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Ausblenden (ms)", "Out (ms)", "toast.outms", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Dauer (s)", "Duration (s)", "toast.duration", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Glanz-Streifen", "Shine", "toast.shine", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Rand pulsiert", "Pulsing border", "toast.pulse", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Bild h\303\274pft", "Picture hops", "toast.bounce", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Restzeit-Balken", "Time-left bar", "toast.bar", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Restzeit-Balken: Farbe", "Time-left bar: colour", "toast.barcol", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    // 6 Gamerscore
    {"Gamerscore", "Gamerscore", "-", "ach_score", kQbGroup, -1, kQcNone, 0, kQbWhite, kQfSub},
    {"Gamerscore", "Gamerscore", "toast.score", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Gamerscore: Farbe", "Gamerscore: colour", "toast.scorecol", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
};
const QbHelp kAchHelp[] = {   TRUMENU_MODULE_TABLE(Achievements, HELP)
    {"toast.test", "", "Zeigt die Box mit Testtext und Ton|Shows the box with a test text and sound"},   // from kQbHelp
    {"toast.save", "", "Schreibt alle Werte nach TruMenu.ini [Toast]|Writes every value to TruMenu.ini [Toast]"},
    {"toast.sound", "", "stream:, dtp:, file: oder off; X = Standard|stream:, dtp:, file: or off; X = default"},
    {"toast.sound.solo", "", "Nur f\303\274r Tests: echte Erfolge mischen mit dem Spiel|Tests only: real unlocks mix with "
                             "the game"},
    {"ach.xenon", "", "0 aus, 1 beobachten (Log), 2 an - ab n\303\244chstem Start|0 off, 1 observe (log), 2 on - from the "
                      "next start"},
    {"ach.exe", "", "Sch\303\244tze, Relikte, Kapitelende, Kopfsch\303\274sse, Kaminspr\303\274nge - ab n\303\244chstem "
                    "Start|Treasures, relics, chapter end, headshots, chimney jumps - from the next start"},
    {"ach.award", "", "Id eingeben (1 .. 57): Box mit Bild, Name, Ton|Type an id (1 .. 57): toast with picture, name, sound"},
};
const TmSub kAchSubs[] = {
    {"Triggers", "Ausl\303\266ser: Skripte (isPlatformXenon), Exe-Wege", "Triggers: scripts (isPlatformXenon), exe paths"},
    {"Toast", "Erfolgs-Box (Zeilen; Code noch im Kern)", "Achievement toast (rows; code still in the core)"},
    {"Images", "Bilder aus spa.bin (eigenes DLC-Paket)", "Pictures from spa.bin (own DLC package)"},
};
const TmModule kAchModule = {
    "Achievements", "Erfolge", "Achievements",
    kAchSubs, static_cast<int>(_countof(kAchSubs)),
    kAchOpts, static_cast<int>(_countof(kAchOpts)),
    kAchItems, static_cast<int>(_countof(kAchItems)),
    kAchRowsBar, static_cast<int>(_countof(kAchRowsBar)),
    kAchHelp, static_cast<int>(_countof(kAchHelp)),
    AchReadOptions, AchModuleStart, nullptr, nullptr, nullptr, AchItemWhy, AchModuleState,
};
TmRegistrar g_achRegistrar(kAchModule);

}  // namespace trumenu

// ---- core changes this module needs (draft, not part of this file) ----
// kTmKnown: {"Achievements", "ach.", "TruMenu_Achievements.cpp"}; markers TRUMENU_MODULE_OPTS / _ITEMS / _HELP and
// TRUMENU_MODULE_ROWS("Achievements") on page Character where the group "Erfolgs-Box (Toast)" stands today.
// Toast: ToastMsg + `char picture[24]; bool real;`; ToastTexture() loads "spa:<id>" through AchPictureRgba (exported
// by this module through a new TmModule callback or a core hook) and keeps the texture per id; the sound start skips
// toast.sound.solo when `real`.
// Page Game settings, group Sound (kQbSettings, after "Ton einzeln (Hoertest)" 53585 - 53597, before "Ton-Monitor"):
//   {"Geladene T\303\266ne", "Loaded sounds", "-", "ton_geladen", kQbGroup, -1, kQcNone, 0, kQbSound, kQfSub},
//   {"Geladene T\303\266ne lesen", "Read loaded sounds", "snd.loaded", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
//   {"Listen-T\303\266ne stoppen", "Stop list sounds", "snd.stop", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
//   {"Geladene T\303\266ne", "Loaded sounds", "snd.monitor", "loaded", kQbSndMon, -1, kQcNone, 0, kQbSound, 0},
// Page Debug / display, group "Ton-Liste (Diagnose)" (54179 - 54190): the two TruTrace rows at its end.
// AchCall (0.22.34) calls AchAward(kAchDefs[k].id, "script native f<k>") after its file line.
