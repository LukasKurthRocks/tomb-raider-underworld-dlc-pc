// TruMenu module "Costume" (0.23.53, CS2; from the static draft work/cs2a_0612/TruMenu_Costume.cpp). Module format:
// TruMenu_Module.h. Findings: ENGINE.md "Costume switch + in-place reload ends in 'Couldn't find a player object.'" and
// "Script references, object references and the costume fix", TRU-Knowledge "Outfit change without a reload".
//
// Sub-modules:
//   IntroReset - fix 4.1: the player placement 0x5d40c0 rewrites the chosen player intro of a unit to the costume of
//                that placement (+0x50 := [0xe7f1c8], +0x58 := -1, 0x5d41c7 .. 0x5d41d8). An in-place restore keeps the
//                unit loaded, so after a costume switch neither [0xe7f1c4] (36 'player') nor the new costume is found
//                -> the list loop without a break -> fatal box 0x855138 "Couldn't find a player object." (crashes
//                2026-12-06 16:52 / 18:10, dlc_dungeon). Fix: every loaded intro with id -1 whose object is in the
//                player list [[0xe7ee50]+4] (and not [0xe7f1c4]) gets +0x50 := [0xe7f1c4] back right before TruMenu's
//                restart request (RunCpReload: cp.reload, chapter.cp, the reload after a costume switch); the next
//                placement takes way 1 (36) and writes the current costume itself. A guard does the same once a
//                second for intros whose costume Lara no longer wears (a death after costume.live 1). The unit load
//                0x5c1820 and the unit dump 0x5c1900 skip [0xe7f1c4] and every player-list id alike, so the reset
//                changes no object reference (0x5c186c / 0x5c193b). Plus, after a costume switch only, one object
//                reference on the costume Lara wears ([Costume] HoldRef), so a restart that removes the old instance
//                (0x5bcb90 -> 0x54f130 -> 0x54ea50: refs 1 -> unload) cannot unload it before the birth.
//   Repair     - A17 way (a) behind costume.repair (session, start value 0 until test V2 passed): right after the live
//                switch 0x6f0a90 every script slot that still holds the old Lara script object gets the new one. NOT
//                with the game's 0x4a4640: for script objects vtable slot 0 is the scalar deleting destructor
//                (NsLaraBase 0x85ffe4: 0x7784c0) and slot 1 the GC mark 0x57b0a0, so 0x4a4640 would destroy the new
//                Lara's script object. Script references are plain pointers (VM op2f = u32 store, no reference count);
//                the GC marks members of base type 7 / 8 / 0xb through [obj+4] (0x57b17c .. 0x57b1a7). So the repair
//                is the same plain 32-bit store, compare-and-swap old -> new. Any slot it cannot reach (old instance
//                pointer, compound / array members) -> the old way: checkpoint reload, now with IntroReset.
// Not here (stays in TruMenu.cpp for now): costume.set / next / list / choose*, the live switch SwitchCostume, K1
// (checkpoint costume keep), B5 (switch + reload: B5AfterSwitch, B5CosTick, B5StaleScan), DoppelLive. Core hooks:
// TmModule::beforeRestart (RunCpReload) and TmModule::liveRepair (B5AfterSwitch). DLC 2 with the doppelganger playing:
// up to 0.23.61 left out; 0.23.62 (CST2, workspace docs\Befund-CST2-1112.md) resets there only intros with another
// costume than the worn one (mode 1, before a restart and in the guard), and a placed player body that is no
// player-list id (1031 dlc_doppel_costume_a) counts as a player intro (TmPlayerBody). TruDlc2Player
// CostumeResetIntoDlc2 handles DLC 2 entry.
#include "TruMenu_Module.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

namespace trumenu {

namespace {

struct ChCheck { DWORD at; const char *hex; };
typedef DWORD(__cdecl *RequestRefFn)(int id);       // 0x5c1760: find or request the tracker entry, +1 reference
typedef void(__cdecl *ReleaseRefFn)(DWORD entry);   // 0x54f020: handle [entry] 0x54ea50 = refs - 1 (at 1: unload)

// ---- addresses (tru.exe PC 1.1) ----
const DWORD kPlayerObjId = 0x00e7f1c4;        // the player object id of the units' player intros (36 'player')
const DWORD kCostumeCur = 0x00e7f1c8;         // the costume of the last placement / live switch
const DWORD kGlobalInfoPtr = 0x00e7ee50;      // [ ]+4 = player list {u16 count, .., +4 u16 *ids} (0x6f0ac7, 0x5c1915)
const DWORD kUnitFirst = 0x00dbab40, kUnitEnd = 0x00dbc640, kUnitStride = 0xd8;   // +4 byte state 2 = loaded, +8 Level
const DWORD kIntroSize = 0x90;                // Level +0x74 -> D: +0xc count, +0x10 intros (0x5c1918 .. 0x5c1925)
const DWORD kTrackers = 0x00db7400;           // 0xcc x 0x24: +0 handle (refs +0x18), +8 object, +0xc s16 id, +0xe status
const int kTrackerCount = 0xcc;
const DWORD kRequestRef = 0x005c1760, kReleaseRef = 0x0054f020;
const DWORD kHandleTablePtr = 0x00cc4f70;     // 8-B entries {flags: bit 0 used, 0x20000 thread; object}
const DWORD kHandleMgrPtr = 0x00cc4f80;       // count [[ ]+8], else 0x1c00 (0x576217)
const DWORD kScriptTypeVtable = 0x0084e4d4;   // runtime ScriptType (so +8)
const DWORD kLaraScriptVtable = 0x0085ffe4;   // NsLaraBase (RTTI); slot 0 0x7784c0 deleting dtor, slot 1 0x57b0a0 GC mark

// ---- byte checks (work/cs2a_0612/precheck_cs2a.txt, 18 / 18 ok against the exe) ----
const ChCheck kIntroChecks[] = {               // IntroReset (placement + the load / dump symmetry)
    {0x005d40f3, "8b35c4f1e700"},                                   // way 1: +0x50 == [0xe7f1c4]
    {0x005d4138, "3b35c8f1e700"},                                   // way 2: +0x50 == [0xe7f1c8]
    {0x005d41b7, "c744240438518500"},                               // way 3 end: fatal box 0x855138
    {0x005d41c7, "0fb705c8f1e700"},                                 // found: ax = [0xe7f1c8]
    {0x005d41d1, "6689443e50"},                                     //        +0x50 := costume
    {0x005d41d8, "c74658ffffffff"},                                 //        +0x58 := -1
    {0x005c1860, "0fb777de 6685f6 7639 0fb7de 3b1dc4f1e700"},       // unit load skips [0xe7f1c4] (then the player list)
    {0x005c1930, "0fb739 6685ff 7630 0fb7cf 3b0dc4f1e700"},         // unit dump skips [0xe7f1c4] (then the player list)
};
const ChCheck kRefChecks[] = {                 // the object reference on the worn costume
    {0x005c1760, "8b442404 6a01 50 e8e4fdffff"},                    // request with a reference = 0x5c1550(id, 1)
    {0x0054f020, "56 8b742408 8b0e 33c0 85c9 740b e81efaffff"},     // release one reference of a tracker entry
    {0x0054ea50, "56 8bf1 837e1801 7515"},                          // refs == 1 -> unload, then refs - 1
    {0x0054f010, "8b442404 8b00 85c0 7404 83401801"},               // add reference = handle +0x18
};
const ChCheck kRepairChecks[] = {              // way (a): pointer members, handle table, Lara's script vtable
    {0x0057b179, "83e00f 83f80b 740a 83f808 7405 83f807"},          // GC: base types 0xb / 8 / 7 are object pointers
    {0x0057b191, "8b4104 84c3 7575 8b15704fcc00 d1e8"},             // GC: handle index = [obj+4] >> 1
    {0x0057622b, "a3704fcc00"},                                     // the handle table [0xcc4f70]
    {0x00576217, "c74608001c0000"},                                 // its default size 0x1c00
    {0x0057aac7, "810cc100000200"},                                 // thread entries: flag 0x20000
    {0x0085ffe4, "c0847700 a0b05700"},                              // NsLaraBase slot 0 / 1
};
int g_introChecked = 0, g_refChecked = 0, g_repairChecked = 0;   // 0 not yet, 1 ok, -1 failed
int RunChecks(const ChCheck *rows, int count, const char *what) {
    int bad = 0;
    for (int i = 0; i < count; ++i) {
        if (HexBytesAt(rows[i].at, rows[i].hex)) continue;
        ++bad;
        Log(0, "[Costume] %s: 0x%08lx does not match (row %d) - off", what, rows[i].at, i);
    }
    Log(bad ? 0 : 1, "[Costume] %s: %d byte checks %s", what, count, bad ? "FAILED" : "ok");
    return bad ? -1 : 1;
}
bool IntroOk() {
    if (!g_introChecked) g_introChecked = RunChecks(kIntroChecks, static_cast<int>(_countof(kIntroChecks)), "intro reset (fix 4.1)");
    return g_introChecked > 0;
}
bool RefOk() {
    if (!g_refChecked) g_refChecked = RunChecks(kRefChecks, static_cast<int>(_countof(kRefChecks)), "costume reference");
    return g_refChecked > 0;
}
bool RepairOk() {
    if (!g_repairChecked) g_repairChecked = RunChecks(kRepairChecks, static_cast<int>(_countof(kRepairChecks)), "live repair");
    return g_repairChecked > 0;
}

// ---- state ----
volatile LONG g_introGuard = 1;               // [Costume] IntroGuard
volatile LONG g_holdRef = 1;                  // [Costume] HoldRef
volatile LONG g_repairOn = 0;                 // costume.repair (session only, start value 0 until V2)
struct CosFix {
    LONG resets, resetRuns, guardResets, refsTaken, refsReleased, repairs, repairSlots, repairFallbacks, switches;
    int heldId;                               // costume with our reference (0 = none)
    DWORD guardAt;
    char last[200];
};
CosFix g_cf = {};

DWORD Rd(DWORD a) {
    DWORD v = 0;
    return a && ReadDword(a, &v) ? v : 0;
}
bool InPlayerList(WORD id) {
    const DWORD gi = Rd(kGlobalInfoPtr);
    const DWORD list = gi ? Rd(gi + 4) : 0;
    WORD count = 0;
    if (!list || !ReadWord(list, &count) || count > 256) return false;
    const DWORD ids = Rd(list + 4);
    if (!ids) return false;
    for (WORD i = 0; i < count; ++i) {
        WORD v = 0;
        if (ReadWord(ids + 2u * i, &v) && v == id) return true;
    }
    return false;
}
// the intro array of a loaded stream unit (0 = none)
DWORD UnitIntros(DWORD entry, DWORD *count) {
    *count = 0;
    BYTE state = 0;
    if (!ReadByte(entry + 4, &state) || state != 2) return 0;
    const DWORD level = Rd(entry + 8);
    const DWORD d = level ? Rd(level + 0x74) : 0;
    const DWORD n = d ? Rd(d + 0xc) : 0;
    if (!d || !n || n > 8192) return 0;
    *count = n;
    return Rd(d + 0x10);
}
bool UnitName(DWORD entry, char *out, size_t n) {
    for (size_t i = 0; i + 1 < n; ++i) {
        BYTE c = 0;
        if (!ReadByte(entry + 0xc + static_cast<DWORD>(i), &c)) { out[i] = 0; return i > 0; }
        out[i] = static_cast<char>(c);
        if (!c) return i > 0;
    }
    out[n - 1] = 0;
    return true;
}

// ---- IntroReset (fix 4.1) ----
// one intro: true = it was rewritten by the placement and is reset now
bool IntroResetOne(DWORD entry, DWORD intro, DWORD index, DWORD player, DWORD cur, int mode, const char *why) {
    WORD obj = 0;
    DWORD id = 0;
    if (!ReadWord(intro + 0x50, &obj) || !ReadDword(intro + 0x58, &id)) return false;
    if (id != 0xffffffffUL || obj == player || !obj) return false;    // only intros the placement rewrote
    if (mode == 1 && obj == cur) return false;                        // the guard: still the worn costume
    // 0.23.62 (CST2): or another player body - 1031 dlc_doppel_costume_a is no player-list id, so after its placement
    // (DLC 2, R4 2026-12-10 23:36) the intro held 1031 and a way back to 857 would find neither 36 nor 857 (fatal box
    // 0x855138); the unit dump 0x5c1900 skips only [0xe7f1c4] and list ids, so 36 there is the symmetric state again
    if (!InPlayerList(obj) && !TmPlayerBody(obj)) return false;
    const WORD want = static_cast<WORD>(player);
    if (!WriteBytes(intro + 0x50, &want, sizeof(want))) {
        Log(0, "[Costume] player intro reset (%s): write at 0x%08lx FAILED", why, intro + 0x50);
        return false;
    }
    char unit[48] = "?";
    UnitName(entry, unit, sizeof(unit));
    Log(1, "[Costume] player intro reset (%s): %s index %lu object %u -> %lu (id -1, costume now %lu)", why, unit, index,
        static_cast<unsigned>(obj), player, cur);
    return true;
}
// mode 0 = before a restart (every rewritten intro), 1 = guard (only intros whose costume is not the current one)
int IntroReset(const char *why, int mode) {      // game thread
    if (!IntroOk()) return -1;
    const DWORD player = Rd(kPlayerObjId), cur = Rd(kCostumeCur);
    if (!player || player > 0xffff) {
        Log(0, "[Costume] player intro reset (%s): [0xe7f1c4] = %lu - nothing done", why, player);
        return -1;
    }
    int resets = 0;
    for (DWORD e = kUnitFirst; e < kUnitEnd; e += kUnitStride) {
        DWORD count = 0;
        const DWORD intros = UnitIntros(e, &count);
        if (!intros) continue;
        for (DWORD i = 0; i < count; ++i)
            if (IntroResetOne(e, intros + i * kIntroSize, i, player, cur, mode, why)) ++resets;
    }
    InterlockedIncrement(&g_cf.resetRuns);
    InterlockedExchangeAdd(&g_cf.resets, resets);
    if (mode == 1) InterlockedExchangeAdd(&g_cf.guardResets, resets);
    if (mode == 0 || resets) Log(1, "[Costume] player intro reset (%s): %d intro(s) back to %lu", why, resets, player);
    _snprintf_s(g_cf.last, sizeof(g_cf.last), _TRUNCATE, "intro reset (%s): %d", why, resets);
    return resets;
}

// ---- the reference on the worn costume ----
DWORD TrackerOf(int id, WORD *status, DWORD *refs) {
    *status = 0;
    *refs = 0;
    for (int i = 0; i < kTrackerCount; ++i) {
        const DWORD e = kTrackers + static_cast<DWORD>(i) * 0x24;
        WORD st = 0, sid = 0;
        if (!ReadWord(e + 0xe, &st) || !st || !ReadWord(e + 0xc, &sid) || static_cast<SHORT>(sid) != id) continue;
        *status = st;
        const DWORD handle = Rd(e);
        if (handle) *refs = Rd(handle + 0x18);
        return e;
    }
    return 0;
}
bool CallRequest(int id) {
    DWORD got = 0;
    bool fault = false;
    __try {
        got = reinterpret_cast<RequestRefFn>(kRequestRef)(id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        fault = true;
    }
    return !fault && got;
}
bool CallRelease(DWORD entry) {
    __try {
        reinterpret_cast<ReleaseRefFn>(kReleaseRef)(entry);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        return false;
    }
}
// the checkpoint costume (s16) +0x20c of the live / snapshot block ([0xc59264] / [0xc59268], as B5CosWrite)
bool IsCheckpointCostume(int id) {
    for (DWORD p = 0x00c59264; p <= 0x00c59268; p += 4) {
        const DWORD block = Rd(p);
        WORD w = 0;
        if (block && ReadWord(block + 0x20c, &w) && static_cast<SHORT>(w) == id) return true;
    }
    return false;
}
void ReleaseHeld(const char *why) {
    const int id = g_cf.heldId;
    if (!id) return;
    WORD st = 0;
    DWORD refs = 0;
    const DWORD e = TrackerOf(id, &st, &refs);
    g_cf.heldId = 0;
    // the last reference only for a costume nobody needs: not worn, not the checkpoint's (a restart births that one;
    // K1 holds its own reference on it) - then the release unloads it, as the game's switch 0x6f0b90 meant to
    const bool needed = id == static_cast<int>(Rd(kCostumeCur)) || IsCheckpointCostume(id);
    if (!e || st != 2 || (refs < 2 && needed)) {
        Log(1, "[Costume] reference on %d (%s): kept - tracker %s status %u refs %lu%s", id, why, e ? "found" : "gone",
            static_cast<unsigned>(st), refs, needed ? " (worn / checkpoint costume)" : "");
        return;
    }
    const bool ok = CallRelease(e);
    DWORD after = 0;
    TrackerOf(id, &st, &after);
    if (ok) InterlockedIncrement(&g_cf.refsReleased);
    Log(ok ? 1 : 0, "[Costume] reference on %d released (%s): refs %lu -> %lu%s", id, why, refs, after,
        ok ? "" : " - FAULT (caught)");
}
// one reference on the worn costume while it is not the units' player object - only after a costume switch of this
// session (CS2: the object a live switch requested has the switch's reference alone; a costume from a level load is
// held by the load); the previous one is released after
void HoldWorn(const char *why) {             // game thread
    if (!g_holdRef || !g_cf.switches || !RefOk()) return;
    const int cur = static_cast<int>(Rd(kCostumeCur));
    const int player = static_cast<int>(Rd(kPlayerObjId));
    if (cur <= 0 || cur == g_cf.heldId) return;
    const int previous = g_cf.heldId;
    if (cur == player) { ReleaseHeld(why); return; }
    WORD st = 0;
    DWORD refs = 0;
    TrackerOf(cur, &st, &refs);
    if (st != 2) {
        Log(0, "[Costume] reference on %d (%s): not loaded (status %u) - none taken", cur, why, static_cast<unsigned>(st));
        return;
    }
    const bool ok = CallRequest(cur);
    DWORD after = 0;
    TrackerOf(cur, &st, &after);
    Log(ok ? 1 : 0, "[Costume] reference on %d taken (%s): 0x5c1760 -> %s, refs %lu -> %lu", cur, why,
        ok ? "tracker entry" : "0 / FAULT", refs, after);
    if (!ok) return;
    InterlockedIncrement(&g_cf.refsTaken);
    if (previous) ReleaseHeld("costume changed");   // g_cf.heldId is still the previous one here
    g_cf.heldId = cur;
}

// ---- Repair (way a) ----
struct RepairCount { int objects, slots, rewritten, instHits, otherHits, threads, faults; };
bool SwapSlot(DWORD slot, DWORD oldSo, DWORD newSo) {
    __try {
        return static_cast<DWORD>(InterlockedCompareExchange(reinterpret_cast<volatile LONG *>(slot),
                                                             static_cast<LONG>(newSo), static_cast<LONG>(oldSo))) == oldSo;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        return false;
    }
}
// one member of a class root: count / rewrite a slot that holds the old Lara
void ScanMember(DWORD m, DWORD data, DWORD oldPlayer, DWORD oldSo, DWORD newSo, bool write, RepairCount *c) {
    const DWORD tag = Rd(m) & 0xf;
    WORD off = 0;
    if (!ReadWord(m + 0xc, &off)) return;
    const DWORD v = Rd(data + off);
    if (!v || (v != oldSo && v != oldPlayer)) return;
    ++c->slots;
    if (v == oldPlayer) { ++c->instHits; return; }                     // an instance pointer: not ours to change
    const bool pointer = tag == 0xb || tag == 8 || tag == 7;          // the GC's object pointer types (0x57b17c)
    if (!pointer) { ++c->otherHits; return; }
    if (!write) return;
    if (SwapSlot(data + off, oldSo, newSo)) ++c->rewritten;
    else ++c->faults;
}
// the members of one script object (whole class chain, one data block [so+0xc]); write = rewrite oldSo -> newSo
void ScanObject(DWORD so, DWORD oldPlayer, DWORD oldSo, DWORD newSo, bool write, RepairCount *c) {
    const DWORD data = Rd(so + 0xc);
    DWORD t = Rd(so + 8);
    if (!data || !t || Rd(t) != kScriptTypeVtable) return;
    ++c->objects;
    for (int depth = 0; t && depth < 16 && Rd(t) == kScriptTypeVtable; ++depth) {
        const DWORD root = Rd(t + 8);
        if (!root) return;
        const DWORD members = Rd(root + 0x2c);
        const DWORD count = members ? Rd(members - 4) : 0;
        for (DWORD k = 0; members && k < count && k < 256; ++k)
            ScanMember(members + 20 * k, data, oldPlayer, oldSo, newSo, write, c);
        t = Rd(root + 0x18);
    }
}
// every script object of the handle table (instance, level and global scripts); threads are only counted
void ScanAll(DWORD oldPlayer, DWORD oldSo, DWORD newSo, bool write, RepairCount *c) {
    memset(c, 0, sizeof(*c));
    const DWORD table = Rd(kHandleTablePtr);
    const DWORD mgr = Rd(kHandleMgrPtr);
    DWORD count = mgr ? Rd(mgr + 8) : 0;
    if (!count || count > 0x10000) count = 0x1c00;
    for (DWORD k = 0; table && k < count; ++k) {
        const DWORD flags = Rd(table + 8 * k), obj = Rd(table + 8 * k + 4);
        if (!(flags & 1) || !obj) continue;
        if (flags & 0x20000) { ++c->threads; continue; }   // locals of running script threads: not readable (V2)
        if (obj == oldSo || obj == newSo) continue;
        ScanObject(obj, oldPlayer, oldSo, newSo, write, c);
    }
}
bool RepairPossible(const char *what, DWORD oldSo, DWORD newPlayer, DWORD newSo) {
    if (!RepairOk() || !IntroOk()) {
        Log(0, "[Costume] %s: live repair off (byte checks) - the reload follows", what);
        return false;
    }
    if (oldSo && newSo && oldSo != newSo && newPlayer && Rd(newSo) == kLaraScriptVtable) return true;
    Log(0, "[Costume] %s: live repair not possible (old script object 0x%08lx, new 0x%08lx vtable 0x%08lx) - the reload "
        "follows", what, oldSo, newSo, newSo ? Rd(newSo) : 0);
    InterlockedIncrement(&g_cf.repairFallbacks);
    return false;
}
bool LiveRepair(const char *what, DWORD oldPlayer, DWORD oldSo, DWORD newPlayer, DWORD newSo, char *note, size_t nn) {
    if (!g_repairOn || CosDoppelFlag()) return false;   // the core calls it only for mayReload (no doppelganger costume)
    if (!RepairPossible(what, oldSo, newPlayer, newSo)) return false;
    const DWORD t0 = GetTickCount();
    RepairCount w, after;
    ScanAll(oldPlayer, oldSo, newSo, true, &w);
    ScanAll(oldPlayer, oldSo, newSo, false, &after);
    char list[400];
    const int inst = B5StaleScan(oldPlayer, oldSo, 0, list, sizeof(list));   // the 0.22.70 diagnosis as a second count
    const int left = after.slots + inst;
    InterlockedExchangeAdd(&g_cf.repairSlots, w.rewritten);
    Log(left ? 0 : 1, "[Costume] live repair (%s): %d slot(s) rewritten in %d script object(s) (%d found: %d instance pointer, "
        "%d other type, %d faults; %d script threads not examined), stale after %d (handle table %d, instance scan %d), "
        "%lu ms%s", what, w.rewritten, w.objects, w.slots, w.instHits, w.otherHits, w.faults, w.threads, left, after.slots,
        inst, GetTickCount() - t0, left ? " - the reload follows" : " - no reload");
    if (left) {
        InterlockedIncrement(&g_cf.repairFallbacks);
        if (note) Out(note, nn, "; live repair left %d stale slot(s) - reload", left);
        return false;
    }
    char why[160];
    const int cur = static_cast<int>(Rd(kCostumeCur));
    const bool kept = B5CosWrite(cur, why, sizeof(why));   // a death keeps the new costume (as the 0.22.70 reload)
    if (!kept) Log(0, "[Costume] live repair: +0x20c not written (%s) - a death brings the checkpoint costume back", why);
    IntroReset("after the live repair", 1);
    HoldWorn("after the live repair");
    InterlockedIncrement(&g_cf.repairs);
    _snprintf_s(g_cf.last, sizeof(g_cf.last), _TRUNCATE, "live repair: %d slot(s), no reload", w.rewritten);
    if (note) Out(note, nn, "; live repair: %d slot(s) rewritten, no reload", w.rewritten);
    return true;
}

// ---- hooks ----
void BeforeRestart(const char *what) {        // core: RunCpReload, just before 0x80000 (game thread)
    // 0.23.62 (CST2): the doppelganger plays - only intros with another costume than the worn one (mode 1: none in a
    // plain DLC 2 reload, as up to 0.23.61; after a switch back 1031 -> 857 the intro that holds 1031)
    if (CosDoppelFlag()) {
        const int r = IntroReset(what, 1);
        if (r <= 0) Log(1, "[Costume] %s: doppelganger plays - no intro with another costume, nothing reset", what);
        HoldWorn(what);
        return;
    }
    IntroReset(what, 0);
    HoldWorn(what);
}
void CostumeTick() {                           // once per game frame (module on)
    const DWORD now = GetTickCount();
    if (now - g_cf.guardAt < 1000) return;
    g_cf.guardAt = now;
    DWORD state = 0;
    // 0.23.62 (CST2): also while the doppelganger plays (mode 1 leaves the worn costume's intro alone)
    if (!ReadDword(kMainState, &state) || state != 1 || !Rd(kPlayerPtr)) return;
    if (g_introGuard) IntroReset("guard", 1);   // a death after a live switch takes the same placement path
    HoldWorn("guard");
}
void CostumeReadOptions(const char *ini) {
    InterlockedExchange(&g_introGuard, OptInt(ini, "Costume", "IntroGuard") ? 1 : 0);
    InterlockedExchange(&g_holdRef, OptInt(ini, "Costume", "HoldRef") ? 1 : 0);
}

// ---- items ----
void ValIntroReset(char *o, size_t n) {
    Out(o, n, "%ld intro(s) reset in %ld run(s) (guard %ld); checks %s", g_cf.resets, g_cf.resetRuns, g_cf.guardResets,
        g_introChecked > 0 ? "ok" : g_introChecked < 0 ? "FAILED" : "not run yet");
}
bool RunIntroReset(const char *, char *o, size_t n) {
    const int r = IntroReset("costume.introreset", 0);
    if (r < 0) { Out(o, n, "refused: byte checks failed or [0xe7f1c4] not readable (TruMenu.log [Costume])"); return false; }
    Out(o, n, "%d player intro(s) back to [0xe7f1c4]", r);
    return true;
}
void ValIntroGuard(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_introGuard)); }
bool RunIntroGuard(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_introGuard != 0);
    InterlockedExchange(&g_introGuard, on ? 1 : 0);
    IniKeepInt("Costume", "IntroGuard", on ? 1 : 0);
    Log(1, "costume.introguard %d: [Costume] IntroGuard=%d", on ? 1 : 0, on ? 1 : 0);
    Out(o, n, "costume.introguard %d", on ? 1 : 0);
    return true;
}
void ValRepair(char *o, size_t n) {
    Out(o, n, "%ld (session; %ld repair(s), %ld slot(s), %ld fallback(s) to the reload)", static_cast<LONG>(g_repairOn),
        g_cf.repairs, g_cf.repairSlots, g_cf.repairFallbacks);
}
bool RunRepair(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_repairOn != 0);
    InterlockedExchange(&g_repairOn, on ? 1 : 0);
    Log(1, "costume.repair %d: %s", on ? 1 : 0, on ? "a live switch re-points the stale script slots; reload only if some "
        "remain (experimental until test V2)" : "every live switch is followed by the checkpoint reload (with fix 4.1)");
    Out(o, n, "costume.repair %d", on ? 1 : 0);
    return true;
}
DWORD g_scanOldSo = 0, g_scanOldPlayer = 0;  // the last live switch (costume.stalescan)
void ValStaleScan(char *o, size_t n) {
    Out(o, n, "last switch: old Lara 0x%08lx, old script object 0x%08lx", g_scanOldPlayer, g_scanOldSo);
}
bool RunStaleScan(const char *, char *o, size_t n) {    // reads only
    if (!RepairOk()) { Out(o, n, "refused: live repair byte checks failed"); return false; }
    if (!g_scanOldSo) { Out(o, n, "no live switch in this session yet"); return false; }
    RepairCount c;
    ScanAll(g_scanOldPlayer, g_scanOldSo, 0, false, &c);
    Log(1, "[Costume] stale scan: %d slot(s) in %d script object(s) (%d instance pointer, %d other type; %d threads not "
        "examined)", c.slots, c.objects, c.instHits, c.otherHits, c.threads);
    Out(o, n, "%d stale slot(s) (%d instance pointer, %d other type)", c.slots, c.instHits, c.otherHits);
    return true;
}
// core B5AfterSwitch (every switch that may reload: not the doppelganger, not costume.live 1)
bool LiveRepairHook(const char *what, DWORD oldPlayer, DWORD oldSo, DWORD newPlayer, DWORD newSo, char *note, size_t nn) {
    g_scanOldPlayer = oldPlayer;
    g_scanOldSo = oldSo;
    InterlockedIncrement(&g_cf.switches);
    return LiveRepair(what, oldPlayer, oldSo, newPlayer, newSo, note, nn);
}
void ValFixState(char *o, size_t n) {
    Out(o, n, "held reference on %d; refs taken %ld / released %ld; switches %ld; last: %s", g_cf.heldId, g_cf.refsTaken,
        g_cf.refsReleased, g_cf.switches, g_cf.last[0] ? g_cf.last : "-");
}
bool CostumeItemWhy(const char *id, char *why, size_t n) {
    const bool repair = !_stricmp(id, "costume.repair") || !_stricmp(id, "costume.stalescan");
    if (repair && g_repairChecked < 0) { Out(why, n, "Repair: byte checks failed (TruMenu.log [Costume] live repair)"); return true; }
    if (!repair && g_introChecked < 0) { Out(why, n, "IntroReset: byte checks failed (TruMenu.log [Costume] intro reset)"); return true; }
    return false;
}
void CostumeModuleState(char *o, size_t n) {
    Out(o, n, "IntroReset %s (guard %ld, %ld reset), reference %s (held %d), Repair %s (%ld)",
        g_introChecked < 0 ? "FAILED" : "on", static_cast<LONG>(g_introGuard), g_cf.resets,
        g_refChecked < 0 ? "FAILED" : (g_holdRef ? "on" : "off"), g_cf.heldId,
        g_repairChecked < 0 ? "FAILED" : (g_repairOn ? "on" : "off"), g_cf.repairs);
}
void CostumeStart() {
    IntroOk();
    RefOk();
    RepairOk();
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kCostumeOpts[] = {   TRUMENU_MODULE_TABLE(Costume, OPTS)
    {"Costume", "IntroGuard", "1", "0.23.53 (CS2, costume.introguard, module Costume): 1 = once a second in a level every "
                                   "unit's player intro that the\nplacement rewrote to a costume Lara no longer wears goes "
                                   "back to [0xe7f1c4] (fix 4.1: no 'Couldn't find\na player object.' after a costume "
                                   "switch and a death); 0 = only right before TruMenu's own reloads"},
    {"Costume", "HoldRef", "1", "0.23.53 (CS2, module Costume): 1 = after a costume switch TruMenu holds one object "
                                "reference on the costume Lara wears\n(0x5c1760) while it is not the units' player object, "
                                "so a restart cannot unload it before the birth;\nthe previous one is released (never the "
                                "last reference of a worn / checkpoint costume); 0 = none"},
};
const Item kCostumeItems[] = {   TRUMENU_MODULE_TABLE(Costume, ITEMS)
    {"costume.introreset", "action", "0.23.53 CS2 fix 4.1: every loaded player intro that the placement rewrote (id -1, a "
                                     "player-list object) back to [0xe7f1c4] now (also runs before cp.reload / chapter.cp "
                                     "/ the costume reload)", true, ValIntroReset, RunIntroReset},
    {"costume.introguard", "bool", "0.23.53 CS2 [Costume] IntroGuard: 1 = the intro reset once a second for intros whose "
                                   "costume is not the worn one (a death after a live switch)", false, ValIntroGuard,
     RunIntroGuard},
    {"costume.repair", "bool", "0.23.53 CS2 (session, start value 0 until test V2): 1 = a live switch re-points every "
                               "script slot with the old Lara script object to the new one (plain store as VM op2f); the "
                               "reload only if a slot remains", false, ValRepair, RunRepair, kTmSession},
    {"costume.stalescan", "action", "0.23.53 CS2: count the script slots (handle table, all script objects) that still hold "
                                    "the old Lara of the last live switch - reads only", true, ValStaleScan, RunStaleScan},
    {"costume.fixstate", "info", "0.23.53 CS2: the costume reference TruMenu holds, references taken / released, the last "
                                 "action", false, ValFixState, nullptr, kTmReading},
};
const QbRow kCostumeRows[] = {   TRUMENU_MODULE_TABLE(Costume, ROWS)
    // page Character -> group Costume (below "Live costume only (no reload, exp.)")
    {"Kost\303\274m: Spieler-Intro zur\303\274cksetzen", "Costume: reset the player intro", "costume.introreset", "",
     kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Kost\303\274m: Intro-Wache", "Costume: intro guard", "costume.introguard", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Kost\303\274m live reparieren (ohne Neuladen, exp.)", "Live costume repair (no reload, exp.)", "costume.repair", "",
     kQbBool, -1, kQcNone, 0, kQbCheat, 0},
    {"Kost\303\274m: veraltete Verweise z\303\244hlen", "Costume: count stale references", "costume.stalescan", "",
     kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Kost\303\274m-Fix: Stand", "Costume fix: state", "costume.fixstate", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kCostumeHelp[] = {   TRUMENU_MODULE_TABLE(Costume, HELP)
    {"costume.introreset", "", "Spieler-Intro der Units zur\303\274ck auf 36 (Neuladen-Fix)|Player intro of the units "
                               "back to 36 (reload fix)"},
    {"costume.introguard", "", "Jede Sekunde: Intro mit altem Kost\303\274m zur\303\274ck|Once a second: intro with an "
                               "old costume back"},
    {"costume.repair", "", "Wechsel ohne Neuladen: Skripte auf neue Lara (exp.)|Switch without reload: scripts to the "
                           "new Lara (exp.)"},
    {"costume.stalescan", "", "Z\303\244hlt Skript-Verweise auf die alte Lara (nur lesen)|Counts script references to the "
                              "old Lara (reads only)"},
};
const TmSub kCostumeSubs[] = {
    {"IntroReset", "Neuladen-Fix 4.1: Spieler-Intro, Kost\303\274m-Referenz", "Reload fix 4.1: player intro, costume reference"},
    {"Repair", "Wechsel ohne Neuladen (Verweise umh\303\244ngen)", "Switch without reload (re-point references)"},
};
const TmModule kCostumeModule = {
    "Costume", "Kost\303\274me", "Costumes",
    kCostumeSubs, static_cast<int>(_countof(kCostumeSubs)),
    kCostumeOpts, static_cast<int>(_countof(kCostumeOpts)),
    kCostumeItems, static_cast<int>(_countof(kCostumeItems)),
    kCostumeRows, static_cast<int>(_countof(kCostumeRows)),
    kCostumeHelp, static_cast<int>(_countof(kCostumeHelp)),
    CostumeReadOptions, CostumeStart, CostumeTick, nullptr, nullptr, CostumeItemWhy, CostumeModuleState,
    BeforeRestart, LiveRepairHook,
};
TmRegistrar g_costumeRegistrar(kCostumeModule);

}  // namespace trumenu
