// DRAFT (night package KLK-A, 2026-12-07) - module "Rewards" for TruMenu (plan 5.1b A3). NOT BUILT, NOT IN
// src\asi\TruMenu\. Written against TruMenu 0.23.1 (MOD1 module format, TruMenu_Module.h). Nothing here is decided: the
// defaults are proposals, the owner picks the variants (workspace finding Befund-KLK-0612.md, section 1).
//
// What it adds to the 0.22.98 reward.reset <index> (core, TruMenu.cpp 59136 - 59402):
//   reward.reset main|dlc1|dlc2|all [noreload]  every set reward of a game part: the per-index reset of the core
//                                               (bit, counter chain, relic float, record count, dead bit, saved blocks;
//                                               "noreload"), then reward.recount fix, then ONE cp.reload
//   reward.recount [fix] [live|snapshot] [records] [health]
//                                               the counters rebuilt from the reward bits; without "fix" only a
//                                               comparison (log + answer), nothing written
//   reward.counts [main|dlc1|dlc2]              info: per counter row bits set / counter / total of the table
//
// Proven before this draft (static, tru.exe; ENGINE "Reward pickup counters and their reset (GS6)", "Reward counters
// and Xbox reward awards (ERF-A)"):
//   * 0x5db6a0(index) tests the reward bit first (0x5db6ca test, jne 0x5db87a) - the game never counts twice; the double
//     count of 2026-12-06 (entry 25: 18 -> 19) came from a reset that cleared the bit but kept the counter
//   * table R = [0xe7f338]: [R+0] entry count (installed DTP 36: 256), entry [R+4] + 8 i = {u16 chapter c, u32 record k},
//     record [R+0x14] + 16 k = {kind, count}; kind 1 treasure, 2 relic, 0 other
//   * per pickup, for c and its sums (c 1..7 -> 0 -> 15, c 8..13 -> 14 -> 15, c 0 / 14 -> 15, 15 ends; tables 0x5db880 /
//     0x5db88c): +0x3ee90 + (kind*16 + c)*4 += 1 and +0x3ef50 + c*4 += 1; record count +4 += 1; relic: float +0x3ef90 +=
//     [R+0x6c] (50.0 in the installed DTP 36)
// Open (marked where used): whether the load path 0x5d5f80 rebuilds the record counts (then "records" is not needed),
// whether +0x3ef90 starts at 0 and has no other writer (then "health" may write), the totals table 0xe7b9b8 (layout not
// proven - this draft only READS it into one log line, never writes it), base-game intro ids (not in kRewardSpots).
//
// Achievements: reset and recount never call 0x5db6a0 and never award - the Xbox award checks (ERF-A draft, hook at
// 0x5db783) run only inside a real pickup. A lowered counter can make a LATER pickup hit an equality threshold again
// (e.g. treasures (1,0) == 10); the ERF-A award path must stay "once per profile" for that. A recount also removes the
// opposite fault: with a double count, "== total" (achievements 10 / 48 / 50 / 53) would fire one treasure early.
//
// Needed from the core (not in TruMenu_Module.h today) - proposal:
//   bool RewardResetOne(int index, long intro, char *o, size_t n);   // RunRewardReset's body without the cp.reload
//                                                                    // (or: RunRewardReset(arg + " noreload") as today)
//   bool RewardCheckOk();                                            // RrCheck() - the 9 byte checks kRrChecks
//   long RewardSpotIntro(int index, const char **part);              // kRewardSpots lookup (0 = not in the list)
//   DWORD GameBlock(bool snapshot);                                  // [0xc59264] / [0xc59268] (kDvGameData / kSvGbSnap)
//   bool CpReloadNow(char *o, size_t n);                             // RunCpReload(nullptr, o, n)
//   bool g_experimental;                                             // reward.reset is experimental today
// Move list (NOT moved by this draft; working tree 2026-12-07 01:40): 59136 - 59402 "0.22.98 reward.reset" + 49145 /
// 50327 / 51737 / 54393 / 55671 (item, backup note, danger list, bar row, help) -> sub-module Reset. reward.goto (58809 -
// 58950) belongs to the module "Flight & movement" (owner 2026-12-06 19:25), kRewardSpots is shared by both.
#include "TruMenu_Module.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

namespace trumenu {
// ---- proposed core exports (see the head) ----
bool RewardResetOne(int index, long intro, char *o, size_t n);
bool RewardCheckOk();
long RewardSpotIntro(int index, const char **part);
DWORD GameBlock(bool snapshot);
bool CpReloadNow(char *o, size_t n);

namespace {

const DWORD kTable = 0x00e7f338, kBits = 0x3ed90, kCounters = 0x3ee90, kRowSums = 0x3ef50, kRelicFloat = 0x3ef90;
const DWORD kTotals = 0x00e7b9b8;            // (unproven) layout - read for one log line only
const int kRows = 16, kKinds = 3, kMaxIndex = 4096;

volatile LONG g_rwRecountOnReset = 1;        // [Rewards] RecountOnReset (proposal 1)
volatile LONG g_rwRecords = 0;               // [Rewards] RecountRecords (proposal 0, open: 0x5d5f80)
volatile LONG g_rwHealth = 0;                // [Rewards] RecountHealth (proposal 0, open: other writers of +0x3ef90)

// the game's own chain of counter rows (mirror of 0x5db880 / 0x5db88c, same as the core's RrNextChapter)
int NextRow(int c) {
    if (c == 0 || c == 14) return 15;
    if (c >= 1 && c <= 7) return 0;
    if (c >= 8 && c <= 13) return 14;
    return -1;
}
// game part of a chapter row: the table decides, not kRewardSpots (indices 88 / 89 of dlc_level1_start are chapter 3)
bool InPart(int c, const char *part) {
    if (!_stricmp(part, "all")) return true;
    if (!_stricmp(part, "main")) return c >= 1 && c <= 7;
    if (!_stricmp(part, "dlc1")) return c == 8;
    if (!_stricmp(part, "dlc2")) return c == 9;
    return false;
}
bool KnownPart(const char *part) {
    return !_stricmp(part, "all") || !_stricmp(part, "main") || !_stricmp(part, "dlc1") || !_stricmp(part, "dlc2");
}

struct Entry { int chapter, kind; DWORD record; };
struct Table { DWORD base, count, entries, records; float relicAdd; };
bool ReadTable(Table *t) {
    DWORD addf = 0;
    if (!ReadDword(kTable, &t->base) || !t->base || !ReadDword(t->base, &t->count) || !t->count ||
        t->count > static_cast<DWORD>(kMaxIndex) || !ReadDword(t->base + 4, &t->entries) || !t->entries ||
        !ReadDword(t->base + 0x14, &t->records) || !t->records || !ReadDword(t->base + 0x6c, &addf))
        return false;
    memcpy(&t->relicAdd, &addf, sizeof(float));
    return true;
}
bool ReadEntry(const Table &t, int index, Entry *e) {
    WORD c = 0;
    DWORD k = 0, kind = 0;
    if (!ReadWord(t.entries + index * 8, &c) || !ReadDword(t.entries + index * 8 + 4, &k) || c > 15 ||
        k == 0xffffffffu || !ReadDword(t.records + k * 16, &kind) || kind > 2)
        return false;
    e->chapter = c;
    e->kind = static_cast<int>(kind);
    e->record = k;
    return true;
}
int BitOf(DWORD block, int index) {
    DWORD w = 0;
    if (!block || !ReadDword(block + kBits + (index >> 5) * 4, &w)) return -1;
    return static_cast<int>((w >> (index & 31)) & 1);
}

// the counters a block SHOULD hold: every set bit walked through the same chain as 0x5db6a0
struct Expect { DWORD cnt[kKinds][kRows], rowSum[kRows], total[kKinds][kRows]; int relics, unreadable; };
void Build(const Table &t, DWORD block, Expect *x) {
    memset(x, 0, sizeof(*x));
    for (int i = 0; i < static_cast<int>(t.count); ++i) {
        Entry e = {};
        if (!ReadEntry(t, i, &e)) { ++x->unreadable; continue; }
        const int bit = BitOf(block, i);
        for (int c = e.chapter; c >= 0; c = NextRow(c)) {
            ++x->total[e.kind][c];
            if (bit != 1) continue;
            ++x->cnt[e.kind][c];
            ++x->rowSum[c];
        }
        if (bit == 1 && e.kind == 2) ++x->relics;
    }
}

// compare (and with fix write) one block; returns the number of counters that differ
int CompareBlock(const Expect &x, DWORD block, bool fix, const char *name, char *note, size_t n) {
    size_t used = strlen(note);
    int diff = 0;
    for (int k = 0; k < kKinds; ++k) {
        for (int c = 0; c < kRows; ++c) {
            const DWORD at = block + kCounters + (k * 16 + c) * 4;
            DWORD is = 0;
            if (!ReadDword(at, &is) || is == x.cnt[k][c]) continue;
            ++diff;
            Log(1, "[Rewards] recount %s: entry %d (kind %d, row %d) is %lu, the bits say %lu (total %lu)%s", name,
                k * 16 + c, k, c, is, x.cnt[k][c], x.total[k][c], fix ? " - written" : "");
            if (fix) WriteBytes(at, &x.cnt[k][c], 4);
            const int w = _snprintf_s(note + used, n - used, _TRUNCATE, "%se%d %lu->%lu", used ? " " : "", k * 16 + c, is,
                                      x.cnt[k][c]);
            if (w > 0) used += static_cast<size_t>(w);
        }
    }
    for (int c = 0; c < kRows; ++c) {
        const DWORD at = block + kRowSums + c * 4;
        DWORD is = 0;
        if (!ReadDword(at, &is) || is == x.rowSum[c]) continue;
        ++diff;
        Log(1, "[Rewards] recount %s: row sum %d is %lu, the bits say %lu%s", name, c, is, x.rowSum[c],
            fix ? " - written" : "");
        if (fix) WriteBytes(at, &x.rowSum[c], 4);
    }
    return diff;
}
// relic float: only compared unless [Rewards] RecountHealth / "health" (open: start value, other writers)
void CompareHealth(const Table &t, const Expect &x, DWORD block, bool write, const char *name) {
    DWORD raw = 0;
    if (!ReadDword(block + kRelicFloat, &raw)) return;
    float is = 0.0f;
    memcpy(&is, &raw, sizeof(float));
    const float want = static_cast<float>(x.relics) * t.relicAdd;
    if (is == want) return;
    Log(1, "[Rewards] recount %s: relic float +0x3ef90 is %.2f, %d relic bit(s) x %.2f = %.2f%s", name,
        static_cast<double>(is), x.relics, static_cast<double>(t.relicAdd), static_cast<double>(want),
        write ? " - written" : " - not written (health off)");
    if (write) WriteBytes(block + kRelicFloat, &want, 4);
}
// record counts (loaded table, shared by both blocks): from the live bits only
void CompareRecords(const Table &t, DWORD live, bool write) {
    DWORD want[64] = {};
    for (int i = 0; i < static_cast<int>(t.count); ++i) {
        Entry e = {};
        if (ReadEntry(t, i, &e) && e.record < 64 && BitOf(live, i) == 1) ++want[e.record];
    }
    for (DWORD k = 0; k < 64; ++k) {
        DWORD is = 0, kind = 0;
        if (!ReadDword(t.records + k * 16, &kind) || kind > 2 || !ReadDword(t.records + k * 16 + 4, &is)) break;
        if (is == want[k]) continue;
        Log(1, "[Rewards] recount: record %lu (kind %lu) count is %lu, the live bits say %lu%s", k, kind, is, want[k],
            write ? " - written" : " - not written (records off)");
        if (write) WriteBytes(t.records + k * 16 + 4, &want[k], 4);
    }
}
void TotalsLine() {                          // read only - the layout of 0xe7b9b8 is not proven
    DWORD w[8] = {};
    for (int i = 0; i < 8; ++i) ReadDword(kTotals + 4 * i, &w[i]);
    Log(2, "[Rewards] totals 0x%08lx (unproven layout, read only): %lu %lu %lu %lu %lu %lu %lu %lu", kTotals, w[0], w[1],
        w[2], w[3], w[4], w[5], w[6], w[7]);
}

struct RecountArgs { bool fix, live, snapshot, records, health; };
bool ParseRecount(const char *arg, RecountArgs *a) {
    *a = {false, true, true, g_rwRecords != 0, g_rwHealth != 0};
    char w[5][16] = {};
    const int k = arg ? sscanf_s(arg, "%15s %15s %15s %15s %15s", w[0], 16u, w[1], 16u, w[2], 16u, w[3], 16u, w[4], 16u) : 0;
    for (int i = 0; i < k; ++i) {
        if (!_stricmp(w[i], "fix")) a->fix = true;
        else if (!_stricmp(w[i], "live")) a->snapshot = false;
        else if (!_stricmp(w[i], "snapshot")) a->live = false;
        else if (!_stricmp(w[i], "records")) a->records = true;
        else if (!_stricmp(w[i], "health")) a->health = true;
        else return false;
    }
    return true;
}
bool Ready(char *o, size_t n) {
    DWORD state = 0;
    ReadDword(kMainState, &state);
    if (!RewardCheckOk()) { Out(o, n, "the byte checks of the pickup 0x5db6a0 failed (TruMenu.log '0.22.98 reward.reset')"); return false; }
    if (!InLevel() || state != 1) { Out(o, n, "in a level only (main state %lu, needs 1)", state); return false; }
    return true;
}
bool RunRecount(const char *arg, char *o, size_t n) {
    RecountArgs a = {};
    if (!ParseRecount(arg, &a)) { Out(o, n, "usage: reward.recount [fix] [live|snapshot] [records] [health]"); return false; }
    if (!Ready(o, n)) return false;
    Table t = {};
    if (!ReadTable(&t)) { Out(o, n, "reward table [0xe7f338] not readable - nothing done"); return false; }
    char liveNote[160] = "", snapNote[160] = "";
    int liveDiff = 0, snapDiff = 0;
    Expect x = {};
    const DWORD live = GameBlock(false), snap = GameBlock(true);
    if (a.live && live) {
        Build(t, live, &x);
        liveDiff = CompareBlock(x, live, a.fix, "live", liveNote, sizeof(liveNote));
        CompareHealth(t, x, live, a.fix && a.health, "live");
    }
    if (a.snapshot && snap) {
        Build(t, snap, &x);
        snapDiff = CompareBlock(x, snap, a.fix, "snapshot", snapNote, sizeof(snapNote));
        CompareHealth(t, x, snap, a.fix && a.health, "snapshot");
    }
    if (a.live && live) CompareRecords(t, live, a.fix && a.records);
    TotalsLine();
    Log(1, "[Rewards] reward.recount%s: %lu entries, %d unreadable; live %d difference(s) [%s], snapshot %d [%s]",
        a.fix ? " fix" : " (check only)", t.count, x.unreadable, liveDiff, liveNote[0] ? liveNote : "-", snapDiff,
        snapNote[0] ? snapNote : "-");
    Out(o, n, "%s: live %d / snapshot %d counter(s) differ%s%s", a.fix ? "recount written" : "recount check", liveDiff,
        snapDiff, liveNote[0] ? " - live " : "", liveNote);
    return true;
}

// reward.reset <part> [noreload]: every index of the part whose bit is set in either block
bool RunResetPart(const char *part, bool reload, char *o, size_t n) {
    if (!Ready(o, n)) return false;
    Table t = {};
    if (!ReadTable(&t)) { Out(o, n, "reward table [0xe7f338] not readable - nothing done"); return false; }
    const DWORD live = GameBlock(false), snap = GameBlock(true);
    int done = 0, noIntro = 0, failed = 0;
    for (int i = 1; i < static_cast<int>(t.count) && i <= 255; ++i) {   // the core's reset takes 1 .. 255
        Entry e = {};
        if (!ReadEntry(t, i, &e) || !InPart(e.chapter, part)) continue;
        if (BitOf(live, i) != 1 && BitOf(snap, i) != 1) continue;
        const long intro = RewardSpotIntro(i, nullptr);   // 0 for the base game: bits + counters only, no dead bit
        char r[300];
        if (RewardResetOne(i, intro, r, sizeof(r))) ++done;
        else { ++failed; Log(0, "[Rewards] reward.reset %s: index %d refused: %s", part, i, r); }
        if (!intro) ++noIntro;
    }
    char rc[200] = "";
    if (g_rwRecountOnReset) RunRecount("fix", rc, sizeof(rc));   // whatever was counted twice before is gone now
    Log(1, "[Rewards] reward.reset %s: %d reset, %d refused, %d without intro id (no dead bit / blocks: the reward stays "
           "gone after the reload); recount: %s", part, done, failed, noIntro, rc[0] ? rc : "off");
    if (!reload || !done) {
        Out(o, n, "%s: %d reset (%d without intro), %d refused; %s", part, done, noIntro, failed,
            done ? "no reload (the next cp.reload brings them back)" : "nothing was set");
        return failed == 0;
    }
    char r2[300];
    const bool ok = CpReloadNow(r2, sizeof(r2));
    Out(o, n, "%s: %d reset (%d without intro), %d refused; cp.reload: %s", part, done, noIntro, failed, r2);
    return ok && failed == 0;
}
bool RunReset(const char *arg, char *o, size_t n) {   // the item reward.reset: a part word, else the core's index form
    char w0[16] = "", w1[16] = "";
    const int k = arg ? sscanf_s(arg, "%15s %15s", w0, 16u, w1, 16u) : 0;
    if (k >= 1 && KnownPart(w0)) return RunResetPart(w0, !(k == 2 && !_stricmp(w1, "noreload")), o, n);
    Out(o, n, "usage: reward.reset main|dlc1|dlc2|all [noreload] (one reward: the core's reward.reset <index>)");
    return false;
}
void ValCounts(char *o, size_t n) {          // bits / counter / total of the treasure and relic rows 0, 8, 9, 14, 15
    Table t = {};
    const DWORD live = GameBlock(false);
    if (!ReadTable(&t) || !live) { Out(o, n, "-"); return; }
    Expect x = {};
    Build(t, live, &x);
    const int rows[] = {0, 8, 9, 14, 15};
    size_t used = 0;
    o[0] = 0;
    for (int r : rows) {
        DWORD c1 = 0, c2 = 0;
        ReadDword(live + kCounters + (16 + r) * 4, &c1);
        ReadDword(live + kCounters + (32 + r) * 4, &c2);
        const int w = _snprintf_s(o + used, n - used, _TRUNCATE, "%srow %d: treasures %lu/%lu (bits %lu), relics %lu/%lu",
                                  used ? "; " : "", r, c1, x.total[1][r], x.cnt[1][r], c2, x.total[2][r]);
        if (w < 0) break;
        used += static_cast<size_t>(w);
    }
}

// ---- tables (module format) ----
TRUMENU_MODULE_TABLE(Rewards, OPTS)
const OptDef kRwOpts[] = {
    {"Rewards", "RecountOnReset", "1", "reward.reset <part> rebuilds the counters from the bits afterwards (1)"},
    {"Rewards", "RecountRecords", "0", "reward.recount also writes the record counts of the loaded table (open: does the\n"
                                       "load path rebuild them?)"},
    {"Rewards", "RecountHealth", "0", "reward.recount also writes the relic float +0x3ef90 (open: start value, other\n"
                                      "writers) - 0 = compare only"},
};
TRUMENU_MODULE_TABLE(Rewards, ITEMS)
const Item kRwItems[] = {
    {"reward.recount", "action", "KLK-A [fix] [live|snapshot] [records] [health]: the reward counters rebuilt from the "
                                 "reward bits (chain of 0x5db6a0); without fix only compared", true, nullptr, RunRecount},
    {"reward.resetpart", "action", "KLK-A main|dlc1|dlc2|all [noreload]: every set reward of a part reset (core reset "
                                   "per index), recount, one cp.reload", true, nullptr, RunReset},
    {"reward.counts", "info", "KLK-A: treasures / relics per row 0 / 8 / 9 / 14 / 15 - counter / total (bits)", true,
     ValCounts, nullptr},
};
TRUMENU_MODULE_TABLE(Rewards, ROWS)
const QbRow kRwRows[] = {
    {"Sch\303\244tze: Z\303\244hler pr\303\274fen", "Rewards: check the counters", "reward.recount", "", kQbAction, -1,
     kQcNone, 0, 0, 0},
    {"Sch\303\244tze: Z\303\244hler aus den Bits neu", "Rewards: counters from the bits", "reward.recount", "fix", kQbAction,
     -1, kQcNone, 0, 0, kQfConfirm},
    {"Alle Sch\303\244tze DLC 1 zur\303\274cksetzen", "Reset all DLC 1 rewards", "reward.resetpart", "dlc1", kQbAction, -1,
     kQcNone, 0, 0, kQfConfirm | kQfBackup},
    {"Alle Sch\303\244tze DLC 2 zur\303\274cksetzen", "Reset all DLC 2 rewards", "reward.resetpart", "dlc2", kQbAction, -1,
     kQcNone, 0, 0, kQfConfirm | kQfBackup},
    {"Alle Sch\303\244tze Hauptspiel zur\303\274cksetzen (nur Bits)", "Reset all base-game rewards (bits only)",
     "reward.resetpart", "main", kQbAction, -1, kQcNone, 0, 0, kQfConfirm | kQfBackup},
    {"Z\303\244hlerst\303\244nde", "Counters", "reward.counts", "", kQbInfo, -1, kQcNone, 0, 0, 0},
};
TRUMENU_MODULE_TABLE(Rewards, HELP)
const QbHelp kRwHelp[] = {
    {"reward.recount", "", "Vergleicht die Z\303\244hler mit den Bits, schreibt nichts|Compares the counters with the bits, "
                           "writes nothing"},
    {"reward.recount", "fix", "Z\303\244hler = gesetzte Bits je Kapitel (l\303\266st keinen Erfolg aus)|Counters = set bits "
                              "per chapter (awards nothing)"},
    {"reward.resetpart", "*", "Bits, Z\303\244hler, Tot-Bits zur\303\274ck, dann Checkpoint neu laden|Bits, counters, dead "
                              "bits back, then reload the checkpoint"},
};

void RwReadOptions(const char *ini) {
    InterlockedExchange(&g_rwRecountOnReset, OptInt(ini, "Rewards", "RecountOnReset") ? 1 : 0);
    InterlockedExchange(&g_rwRecords, OptInt(ini, "Rewards", "RecountRecords") ? 1 : 0);
    InterlockedExchange(&g_rwHealth, OptInt(ini, "Rewards", "RecountHealth") ? 1 : 0);
}
bool RwItemWhy(const char *, char *why, size_t n) {   // greyed while the pickup's byte checks fail
    if (RewardCheckOk()) return false;
    Out(why, n, "byte checks of the pickup 0x5db6a0 failed");
    return true;
}
void RwState(char *o, size_t n) {
    Out(o, n, "Reset %s, Recount %s (RecountOnReset %ld, Records %ld, Health %ld)", RewardCheckOk() ? "ok" : "off",
        RewardCheckOk() ? "ok" : "off", static_cast<LONG>(g_rwRecountOnReset), static_cast<LONG>(g_rwRecords),
        static_cast<LONG>(g_rwHealth));
}
const TmSub kRwSubs[] = {{"Reset", "Zur\303\274cksetzen", "Reset"}, {"Recount", "Neu z\303\244hlen", "Recount"}};
const TmModule kRewards = {"Rewards", "Belohnungen", "Rewards", kRwSubs, 2, kRwOpts, 3, kRwItems, 3, kRwRows, 6, kRwHelp, 3,
                           RwReadOptions, nullptr, nullptr, nullptr, nullptr, RwItemWhy, RwState};
TmRegistrar g_rwReg(kRewards);

}  // namespace
}  // namespace trumenu

// Note on the item name: the draft uses reward.resetpart so that it does not collide with the core's reward.reset while
// both exist. Variant (owner decides): move the core reset into this module and let reward.reset take both forms
// (<index> or <part>), as RunReset above already parses.
//
// Log lines (all with the prefix [Rewards]):
//   recount <block>: entry <e> (kind k, row c) is <n>, the bits say <m> (total t)[ - written]
//   recount <block>: row sum <c> is <n>, the bits say <m>[ - written]
//   recount <block>: relic float +0x3ef90 is <f>, <r> relic bit(s) x 50.00 = <g> - written | - not written (health off)
//   recount: record <k> (kind k) count is <n>, the live bits say <m> - written | - not written (records off)
//   totals 0xe7b9b8 (unproven layout, read only): 8 words                      (level 2)
//   reward.recount[ fix| (check only)]: <entries> entries, <u> unreadable; live <d> difference(s) [...], snapshot ...
//   reward.reset <part>: <d> reset, <f> refused, <x> without intro id (...); recount: <answer>
//   reward.reset <part>: index <i> refused: <answer of the core>                (level 0)
// Every per-index reset keeps its own core line "reward.reset <i> (intro ...): reward bit live ... counters ...".
