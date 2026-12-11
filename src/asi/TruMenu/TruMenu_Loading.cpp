// TruMenu module "Loading" - a loading bar on the loading screen: the file being read, bytes, percent, time, an estimate
// of the rest, and one [Loading] line per load (LDB1, TruMenu 0.23.41); interface: TruMenu_Module.h, README "Modules" and
// "0.23.41". Read-only except three writes: the vtable slots +0 / +4 / +0x1c of the MultiFS (vtable 0x8440ec), each a
// pass-through that calls the game's function with the same arguments and returns its result; put back at the unload.
// Sub-module:
//   Bar - loading.bar / [Loading] Bar, loading.style / [Loading] Style (1 bar at the bottom, 2 small in the corner, 3 text
//         only), loading.files / [Loading] Files (the last files shown), loading.last, loading.state, loading.filelog.
// Facts (static, tru.exe 6905b046; workspace docs\Befund-LDB1-1012.md, ENGINE "Level load loop (Q102)"):
//   * every file request goes through the MultiFS [0x9ce278] (vtable 0x8440ec): slot +0 RequestRead 0x473600 (thiscall
//     (receiver, name, offset), ret 0xc) asks the first child that has the file (0x473560) for a request object, keeps it
//     in its sorted list (+0x580 count, +0x588 array of 8-byte rows) and calls the object's AddRef; slot +0x1c Update
//     0x473680 (thiscall, no argument) updates every child, then drops the list rows whose state (request vf+0x10) is 3
//     (done) or 4 (cancelled). Slot +4 OpenFile 0x4735c0 (thiscall (name), ret 4) = the synchronous open of the sound
//     streams (.mul, Init 0x58aa40) - not a request.
//   * the request object of the archives / loose files (vtable 0x84421c, made by MSFileSystem 0x474580 from its own pool
//     of 256 inline objects - never freed): +0x14 path, +0x124 state (0 new, 1 queued, 2 reading, 3 done, 4 cancelled),
//     +0x130 bytes handed to the receiver so far (0x4740c7), +0x13c size (vf+0xc; the archive sets the stored size).
//   * a level load runs synchronously on the main thread in six wait loops L0 - L5 of one shape (fs Update, Sleep(5), one
//     loading-screen frame 0x5dddf0 with Present). Their Update calls are told apart by the return address: L0 calls the
//     fs Update itself (return 0x5d28d7), L1 - L5 through 0x5c1da0 (return 0x5c1dbf, its caller's return two words
//     higher: 0x5ddffe / 0x5de150 / 0x5de1e5 / 0x5de435 / 0x5de6c6). L5 = the death reload (at least 3000 ms).
//   * 0.23.43 (LDB1b): the loops do not call the MultiFS. [0x9ce278] (GetFS 0x472b50) is the cdc::ResolveDecompressor
//     (vtable 0x84cd74, made at 0x472a90 from 0x5df3f7 around the MultiFS, inner fs at +8); its Update 0x552ed0 calls
//     the MultiFS Update at 0x552f37 (return 0x552f39) from a frame of 0x1e8 + esi + edi, so the loop's return address
//     is 0x1f4 bytes above ours. Only when the resolver's own request is cancelled (state 4) it jumps (0x552eff) and the
//     loop's return address is the first word. 0.23.41 looked at the first word only: no pass was ever seen (live
//     2026-12-10: 1 980 494 updates, 0 loads).
// A "load" (0.23.43) begins with main state 2, module Pad's loading screen (g_loadScreen: main state 2 or the script line
// "Muting audio during the loading screen" - the death reload keeps main state 1) or a wait-loop pass, and ends 750 ms
// after the last of them (the loading screen alone counts at most 15 s after main state 2 / a pass). The bar is drawn
// while the game loads (render thread, TruMenu's Present); without file requests it shows the time only.
#include "TruMenu_Module.h"
#include <intrin.h>
#include <ctype.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

namespace trumenu {
namespace {

const DWORD kLdSlotRead = 0x008440ec, kLdSlotOpen = 0x008440f0, kLdSlotUpdate = 0x00844108;   // MultiFS vtable 0x8440ec
const DWORD kLdRead = 0x00473600, kLdOpen = 0x004735c0, kLdUpdate = 0x00473680;
const DWORD kLdReqVt = 0x0084421c;            // the request object of MSFileSystem (archives and loose files)
const DWORD kLdRetL0 = 0x005d28d7, kLdRetPoll = 0x005c1dbf;
const DWORD kLdLoopRet[6] = {0x005d28d7, 0x005ddffe, 0x005de150, 0x005de1e5, 0x005de435, 0x005de6c6};   // L0 .. L5
struct LdCheck { DWORD at; const char *hex; };
const LdCheck kLdChecks[] = {
    {0x008440ec, "00364700 c0354700"},                                                 // slots +0 RequestRead, +4 OpenFile
    {0x00844108, "80364700"},                                                          // slot +0x1c Update
    {0x00473600, "83ec08 53 8b5c2414 56 57 53 8bf9 e84effffff"},                       // RequestRead: name = argument 2
    {0x00473677, "c20c00"},                                                            // ... ret 0xc: three arguments
    {0x004735c0, "56 8b742408 56 e895ffffff"},                                         // OpenFile: name = argument 1
    {0x004735d6, "c20400"},                                                            // ... ret 4
    {0x00473680, "51 53 56 57 8bf9 33f6 39b77c050000"},                                // Update: no argument
    {0x0047375a, "5d 5f 5e 5b 59 c3"},                                                 // ... plain ret
    {0x00473631, "8db780050000"},                                                      // the list at +0x580 (count)
    {0x004736d0, "8b8788050000 8b0cd8"},                                               // ... array +0x588, 8-byte rows
    {0x004743b0, "8b8124010000 c3"},                                                   // request state +0x124
    {0x004746ce, "8b963c010000"},                                                      // request size +0x13c
    {0x004740c7, "01af30010000"},                                                      // request bytes handed on +0x130
    {0x00473ce8, "8d7114"},                                                            // request path +0x14
    {0x005c1da0, "56 e8aa0debff 8b10 8bc8 8b4218 ffd0 8bf0 e89a0debff 8b10 8bc8 8b421c ffd0 83fe01"},   // poll 0x5c1da0
    {0x005d28d2, "8b421c ffd0 83fe01"},                                                // L0: fs Update itself
    {0x005ddff9, "e8a23dfeff"},                                                        // L1 -> 0x5c1da0
    {0x005de14b, "e8503cfeff"},                                                        // L2
    {0x005de1e0, "e8bb3bfeff"},                                                        // L3
    {0x005de430, "e86b39feff"},                                                        // L4
    {0x005de6c1, "e8da36feff"},                                                        // L5 (death reload)
};
// 0.23.43 (LDB1b): the resolver between the wait loops and the MultiFS (see the head)
const DWORD kLdRetWrap = 0x00552f39;          // ResolveDecompressor Update 0x552ed0: call [inner vf+0x1c] at 0x552f37
const int kLdWrapSkip = 0x1f4 / 4;            // its frame at that call: edi, esi, 0x1e8 locals, then its return address
const LdCheck kLdWrapChecks[] = {
    {0x0084cd90, "d02e5500"},                                                          // vtable 0x84cd74 +0x1c = 0x552ed0
    {0x0055317a, "c70674cd8400"},                                                      // ctor 0x553160: vtable 0x84cd74
    {0x00553183, "894608"},                                                            // ... inner fs at +8
    {0x00472aa7, "8b0d78e29c00 51 8bc8 e8ab060e00 a378e29c00"},                        // 0x472a90: [0x9ce278] = it
    {0x00552ed0, "81ece8010000 56 8bf1 8b4e10"},                                       // Update: sub esp 0x1e8, push esi
    {0x00552f01, "57 8b7e40 85ff 741f 8b4650 0b4654 746a 8bcf e8b8e7f4ff 57 e8f23b0400 83c404 c7464000000000 8bce "
                 "e8f1f8ffff 8b4e08 8b11 8b421c ffd0 807e6000"},                       // push edi .. call inner Update
    {0x00552eec, "8b4e08 c6466001 8b01 8b501c 5e 81c4e8010000 ffe2"},                  // cancelled: jmp inner Update
};
const int kLdOpenMax = 192, kLdRecentMax = 10, kLdLastMax = 8, kLdHistMax = 256;
const DWORD kLdEndGapMs = 750, kLdWordOnlyMs = 15000;

struct LdOpenRec { DWORD fs, req, size, got, t0; bool known, sound, session; char name[72]; };
struct LdRecent { DWORD req, size, t0, ms; bool done, sound; char name[72]; };
struct LdSession {
    bool on, byState;                         // byState: no hooks, time only
    bool sawState2, sawWord;                  // 0.23.43: main state 2 / module Pad's loading screen seen in this load
    DWORD n, t0, lastPass, end;
    DWORD lastSeen, lastStrong;               // 0.23.43: last sign of loading at all / of main state 2 or a loop pass
    LONG passes, loops[6], maxOpen;
    double updMs, bytesReq, bytesDone, sndBytes;
    LONG files, sndFiles, untracked, unknown, opens, sndOpens;
    double expect;                            // bytes expected (history), 0 = none
    DWORD expectMs;
    char key[64], unitBefore[48], unitAfter[48], kind[32], why[48], endWhy[112];
};
struct LdHist { char key[64]; double bytes; DWORD ms; LONG files; };

typedef DWORD (__thiscall *LdReadFn)(void *fs, DWORD receiver, const char *name, DWORD offset);
typedef DWORD (__thiscall *LdOpenFn)(void *fs, const char *name);
typedef void (__thiscall *LdUpdateFn)(void *fs);

SRWLOCK g_ldLock = SRWLOCK_INIT;
LdOpenRec g_ldOpen[kLdOpenMax];               // guarded by g_ldLock (main thread writes, render thread reads)
int g_ldOpenN = 0;
LdRecent g_ldRecent[kLdRecentMax];
LONG g_ldRecentN = 0;
LdSession g_ldSes = {};
LdSession g_ldLast[kLdLastMax];
LONG g_ldLastN = 0;
LdHist g_ldHist[kLdHistMax];
int g_ldHistN = 0;
volatile LONG g_ldBar = 1, g_ldStyle = 1, g_ldFiles = 3, g_ldFileLog = 0, g_ldHistOn = 1;
volatile LONG g_ldPlayFiles = 0, g_ldReads = 0, g_ldUpdates = 0;
volatile LONG g_ldPassDirect = 0, g_ldPassWrap = 0;   // 0.23.43: loop passes seen directly / through the resolver
double g_ldPlayBytes = 0.0;                   // guarded by g_ldLock
bool g_ldOk = false, g_ldReadIn = false, g_ldOpenIn = false, g_ldUpdIn = false;
bool g_ldWrapOk = false;                      // 0.23.43: kLdWrapChecks (else only the direct loop calls are seen)
bool g_ldWordStale = false;                   // 0.23.43, guarded by g_ldLock: the loading screen outlived 15 s alone
char g_ldWhy[96] = "not checked", g_ldWrapWhy[96] = "not checked";
char g_ldHistPath[MAX_PATH] = "";
LARGE_INTEGER g_ldFreq = {};

double LdMb(double bytes) { return bytes / 1048576.0; }

void LdChecks() {
    int bad = 0;
    DWORD firstBad = 0;
    for (const LdCheck &c : kLdChecks) {
        if (HexBytesAt(c.at, c.hex)) continue;
        if (!bad) firstBad = c.at;
        ++bad;
    }
    g_ldOk = bad == 0;
    if (bad) Out(g_ldWhy, sizeof(g_ldWhy), "%d of %d rows differ, first 0x%08lx", bad, static_cast<int>(_countof(kLdChecks)),
                 firstBad);
    else Out(g_ldWhy, sizeof(g_ldWhy), "ok");
    Log(bad ? 0 : 1, "[Loading] byte checks %s (%d rows: MultiFS slots +0 / +4 / +0x1c, RequestRead / OpenFile / Update, "
        "list +0x580, request +0x14 / +0x124 / +0x130 / +0x13c, poll 0x5c1da0, wait loops L0 - L5)%s", bad ? g_ldWhy : "ok",
        static_cast<int>(_countof(kLdChecks)), bad ? " - hooks off, the bar shows the time only" : "");
}

// 0.23.43 (LDB1b): the resolver's frame, needed to find the wait loop above it
void LdWrapChecks() {
    int bad = 0;
    DWORD firstBad = 0;
    for (const LdCheck &c : kLdWrapChecks) {
        if (HexBytesAt(c.at, c.hex)) continue;
        if (!bad) firstBad = c.at;
        ++bad;
    }
    g_ldWrapOk = bad == 0;
    if (bad) Out(g_ldWrapWhy, sizeof(g_ldWrapWhy), "%d of %d rows differ, first 0x%08lx", bad,
                 static_cast<int>(_countof(kLdWrapChecks)), firstBad);
    else Out(g_ldWrapWhy, sizeof(g_ldWrapWhy), "ok");
    Log(bad ? 0 : 1, "[Loading] resolver checks %s (%d rows: ResolveDecompressor vtable 0x84cd74 +0x1c = 0x552ed0, inner "
        "fs +8, [0x9ce278] = it, its frame 0x1e8 + esi + edi at the inner Update call 0x552f37, the jump 0x552eff)%s",
        bad ? g_ldWrapWhy : "ok", static_cast<int>(_countof(kLdWrapChecks)),
        bad ? " - wait-loop passes only when the loop calls the MultiFS directly; main state 2 / the loading screen still "
              "tell a load" : "");
}

// the sound streams and cinematic sound (counted apart, not in the percent)
bool LdIsSound(const char *name) {
    char low[72];
    size_t i = 0;
    for (; name[i] && i + 1 < sizeof(low); ++i) low[i] = static_cast<char>(tolower(static_cast<unsigned char>(name[i])));
    low[i] = 0;
    return strstr(low, ".mul") || strstr(low, "audio\\") || strstr(low, "cinstream\\") || strstr(low, ".fsb") ||
           strstr(low, "music\\");
}

// the file name without folder and extension, lower case (the history key of a unit DRM)
void LdBase(const char *name, char *o, size_t n) {
    const char *s = name;
    for (const char *p = name; *p; ++p)
        if (*p == '\\' || *p == '/') s = p + 1;
    size_t i = 0;
    for (; s[i] && s[i] != '.' && i + 1 < n; ++i) o[i] = static_cast<char>(tolower(static_cast<unsigned char>(s[i])));
    o[i] = 0;
}

const LdHist *LdHistFind(const char *key) {
    for (int i = g_ldHistN - 1; i >= 0; --i)
        if (!_stricmp(g_ldHist[i].key, key)) return &g_ldHist[i];
    return nullptr;
}

void LdHistPut(const char *key, double bytes, DWORD ms, LONG files) {
    for (int i = 0; i < g_ldHistN; ++i) {
        if (_stricmp(g_ldHist[i].key, key)) continue;
        g_ldHist[i].bytes = bytes;
        g_ldHist[i].ms = ms;
        g_ldHist[i].files = files;
        return;
    }
    if (g_ldHistN >= kLdHistMax) {
        memmove(g_ldHist, g_ldHist + 1, sizeof(LdHist) * (kLdHistMax - 1));
        g_ldHistN = kLdHistMax - 1;
    }
    LdHist &h = g_ldHist[g_ldHistN++];
    strncpy_s(h.key, sizeof(h.key), key, _TRUNCATE);
    h.bytes = bytes;
    h.ms = ms;
    h.files = files;
}

// TruMenu.loadhistory.txt next to TruMenu.asi: key TAB bytes TAB files TAB ms TAB date (one line per load, newest last)
void LdHistPath() {
    HMODULE self = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(&LdHistPath), &self)) return;
    char path[MAX_PATH];
    const DWORD len = GetModuleFileNameA(self, path, MAX_PATH);
    if (!len || len >= MAX_PATH) return;
    char *slash = strrchr(path, '\\');
    if (!slash) return;
    slash[1] = 0;
    Out(g_ldHistPath, sizeof(g_ldHistPath), "%sTruMenu.loadhistory.txt", path);
}

void LdHistLine(char *line) {
    char *tab = strchr(line, '\t');
    if (!tab) return;
    *tab = 0;
    const char *rest = tab + 1;
    const double bytes = strtod(rest, nullptr);
    const char *t2 = strchr(rest, '\t');
    const LONG files = t2 ? strtol(t2 + 1, nullptr, 10) : 0;
    const char *t3 = t2 ? strchr(t2 + 1, '\t') : nullptr;
    const DWORD ms = t3 ? strtoul(t3 + 1, nullptr, 10) : 0;
    if (line[0] && bytes > 0.0) LdHistPut(line, bytes, ms, files);
}

void LdHistRead() {
    if (!g_ldHistPath[0]) return;
    FILE *f = nullptr;
    if (fopen_s(&f, g_ldHistPath, "r") || !f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        LdHistLine(line);
    }
    fclose(f);
}

void LdHistAppend(const LdSession &s) {
    if (!g_ldHistOn || !g_ldHistPath[0] || !s.key[0] || s.bytesReq <= 0.0) return;
    FILE *f = nullptr;
    if (fopen_s(&f, g_ldHistPath, "a") || !f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%s\t%.0f\t%ld\t%lu\t%04u-%02u-%02u %02u:%02u:%02u\n", s.key, s.bytesReq, s.files, s.end - s.t0,
            t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    fclose(f);
}

// ---- the load (session) ----
// the wait loop of a return address into the fs Update's caller (0 .. 5), -1 = none
int LdLoopAt(const DWORD *at) {
    if (at[0] == kLdRetL0) return 0;
    if (at[0] != kLdRetPoll) return -1;
    const DWORD caller = at[2];               // 0x5c1da0: [ret into it] [saved esi] [its caller's return]
    for (int i = 1; i < 6; ++i)
        if (caller == kLdLoopRet[i]) return i;
    return -1;
}

// 0.23.43 (LDB1b): a call from the resolver's Update (return 0x552f39) looks kLdWrapSkip words higher
int LdLoopOf(const DWORD *ra) {
    const bool wrapped = ra[0] == kLdRetWrap;
    if (wrapped && !g_ldWrapOk) return -1;
    const int loop = LdLoopAt(wrapped ? ra + kLdWrapSkip : ra);
    if (loop >= 0) InterlockedIncrement(wrapped ? &g_ldPassWrap : &g_ldPassDirect);
    return loop;
}

// lock held
void LdExpectFrom(const char *name) {
    if (g_ldSes.expect > 0.0 || !g_ldSes.sawState2) return;   // a reload without main state 2 keeps its reload key
    char base[64];
    LdBase(name, base, sizeof(base));
    const LdHist *h = base[0] ? LdHistFind(base) : nullptr;
    if (!h) return;
    g_ldSes.expect = h->bytes;
    g_ldSes.expectMs = h->ms;
    strncpy_s(g_ldSes.key, sizeof(g_ldSes.key), base, _TRUNCATE);
}

// lock held: main state 2 seen - a level load; a reload key from the start (main state 1 then) is dropped
void LdSeeState2(DWORD now) {
    g_ldSes.lastStrong = now;
    if (g_ldSes.sawState2) return;
    g_ldSes.sawState2 = true;
    if (strncmp(g_ldSes.key, "reload:", 7)) return;
    g_ldSes.key[0] = 0;
    g_ldSes.expect = 0.0;
    g_ldSes.expectMs = 0;
}

// lock held: the reload key (in-place reload, main state 1) and its expectation from the history
void LdReloadKey() {
    Out(g_ldSes.key, sizeof(g_ldSes.key), "reload:%s", g_ldSes.unitBefore[0] ? g_ldSes.unitBefore : "-");
    const LdHist *h = LdHistFind(g_ldSes.key);
    if (!h) return;
    g_ldSes.expect = h->bytes;
    g_ldSes.expectMs = h->ms;
}

// lock held: a load begins (why = the first sign); line = the begin line, logged by the caller after the lock
void LdStart(DWORD now, const char *why, DWORD state, char *line, size_t n) {
    const DWORD num = g_ldSes.n + 1;
    memset(&g_ldSes, 0, sizeof(g_ldSes));
    g_ldSes.on = true;
    g_ldSes.byState = !g_ldReadIn || !g_ldUpdIn;
    g_ldSes.n = num;
    g_ldSes.t0 = g_ldSes.lastSeen = g_ldSes.lastStrong = now;
    strncpy_s(g_ldSes.why, sizeof(g_ldSes.why), why, _TRUNCATE);
    CurrentUnit(g_ldSes.unitBefore, sizeof(g_ldSes.unitBefore));
    if (state == 2) LdSeeState2(now);
    else LdReloadKey();                       // death reload: the history key is the unit it reloads
    for (int i = 0; i < g_ldOpenN; ++i) {     // requests still open belong to this load
        LdOpenRec &r = g_ldOpen[i];
        r.session = true;
        ++g_ldSes.files;
        if (r.sound) { ++g_ldSes.sndFiles; g_ldSes.sndBytes += r.size; continue; }
        g_ldSes.bytesReq += r.size;
        g_ldSes.bytesDone += r.got;
        if (!r.known) ++g_ldSes.unknown;
        LdExpectFrom(r.name);
    }
    Out(line, n, "load #%lu begins (%s): unit %s, main state %lu, %d requests open (%ld files), %s", num, why,
        g_ldSes.unitBefore[0] ? g_ldSes.unitBefore : "-", state, g_ldOpenN, g_ldSes.files,
        g_ldSes.byState ? "hooks off - time only" : g_ldSes.expect > 0.0 ? "history found" : "no history yet");
}

// lock held: 750 ms without a sign of loading
void LdFinish(const char *endWhy, LdSession *out) {
    g_ldSes.on = false;
    g_ldSes.end = g_ldSes.lastSeen;
    strncpy_s(g_ldSes.endWhy, sizeof(g_ldSes.endWhy), endWhy, _TRUNCATE);
    CurrentUnit(g_ldSes.unitAfter, sizeof(g_ldSes.unitAfter));
    bool onlyL5 = g_ldSes.loops[5] > 0;
    for (int i = 0; i < 5; ++i)
        if (g_ldSes.loops[i]) onlyL5 = false;
    const char *kind = onlyL5 ? "death reload" : g_ldSes.sawState2 ? "level load" : "loading screen, main state 1";
    Out(g_ldSes.kind, sizeof(g_ldSes.kind), "%s", kind);
    if (!onlyL5 && g_ldSes.sawState2 && g_ldSes.unitAfter[0]) {
        char base[64];
        LdBase(g_ldSes.unitAfter, base, sizeof(base));
        strncpy_s(g_ldSes.key, sizeof(g_ldSes.key), base, _TRUNCATE);
    }
    for (int i = 0; i < g_ldOpenN; ++i) g_ldOpen[i].session = false;
    *out = g_ldSes;
    g_ldLast[g_ldLastN % kLdLastMax] = g_ldSes;
    ++g_ldLastN;
    if (g_ldSes.key[0] && g_ldSes.bytesReq > 0.0)
        LdHistPut(g_ldSes.key, g_ldSes.bytesReq, g_ldSes.end - g_ldSes.t0, g_ldSes.files);
}

void LdLine(const LdSession &s, char *o, size_t n) {
    const DWORD ms = s.end - s.t0;
    char loops[96];
    Out(loops, sizeof(loops), "L0 %ld, L1 %ld, L2 %ld, L3 %ld, L4 %ld, L5 %ld", s.loops[0], s.loops[1], s.loops[2],
        s.loops[3], s.loops[4], s.loops[5]);
    char expect[120] = "no history for this target";
    if (s.expect > 0.0)
        Out(expect, sizeof(expect), "expected %.1f MB from the history (%+.1f %%)", LdMb(s.expect),
            100.0 * (s.bytesReq - s.expect) / s.expect);
    char signs[200];
    Out(signs, sizeof(signs), "began by %s, ended: %s; main state 2 %s, loading screen (module Pad) %s", s.why,
        s.endWhy[0] ? s.endWhy : "-", s.sawState2 ? "seen" : "not seen", s.sawWord ? "seen" : "not seen");
    if (s.byState) {
        Out(o, n, "load #%lu (%s): unit %s (was %s), %.1f s - time only (hooks off: %s); %s", s.n, s.kind,
            s.unitAfter[0] ? s.unitAfter : "-", s.unitBefore[0] ? s.unitBefore : "-", ms / 1000.0, g_ldWhy, signs);
        return;
    }
    Out(o, n, "load #%lu (%s): unit %s (was %s, key %s), %.1f s, %.2f MB in %ld files (%ld without a size, %ld untracked); "
        "sound %ld files %.2f MB, %ld stream opens; %ld passes (%.1f / s; %s), fs Update %.0f ms (%.1f %% of the time), at "
        "most %ld requests open; %s; %s", s.n, s.kind, s.unitAfter[0] ? s.unitAfter : "-",
        s.unitBefore[0] ? s.unitBefore : "-", s.key[0] ? s.key : "-", ms / 1000.0, LdMb(s.bytesReq),
        s.files - s.sndFiles, s.unknown, s.untracked, s.sndFiles, LdMb(s.sndBytes), s.sndOpens, s.passes,
        ms ? 1000.0 * s.passes / ms : 0.0, loops, s.updMs, ms ? 100.0 * s.updMs / ms : 0.0, s.maxOpen, expect, signs);
}

void LdRecentDone(DWORD req, DWORD now);

// lock held: one record per request (any thread; mostly the main thread)
void LdAdd(DWORD fs, DWORD req, const char *nameIn, DWORD now) {
    char name[72] = "?";
    if (nameIn) ReadString(reinterpret_cast<DWORD>(nameIn), name, sizeof(name));
    DWORD vt = 0, size = 0;
    const bool known = req && ReadDword(req, &vt) && vt == kLdReqVt && ReadDword(req + 0x13c, &size);
    const bool sound = LdIsSound(name);
    for (int i = 0; i < g_ldOpenN; ++i) {     // a pooled object again: the old request is over
        const LdOpenRec &old = g_ldOpen[i];
        if (old.req != req) continue;
        if (old.session && !old.sound) g_ldSes.bytesDone += old.size - old.got;
        LdRecentDone(req, now);
        g_ldOpen[i] = g_ldOpen[--g_ldOpenN];
        break;
    }
    LdRecent &rc = g_ldRecent[g_ldRecentN % kLdRecentMax];
    ++g_ldRecentN;
    rc.req = req;
    rc.size = size;
    rc.t0 = now;
    rc.ms = 0;
    rc.done = false;
    rc.sound = sound;
    strncpy_s(rc.name, sizeof(rc.name), name, _TRUNCATE);
    if (!g_ldSes.on) { ++g_ldPlayFiles; g_ldPlayBytes += size; }
    else {
        ++g_ldSes.files;
        if (sound) { ++g_ldSes.sndFiles; g_ldSes.sndBytes += size; }
        else {
            g_ldSes.bytesReq += size;
            if (!known) ++g_ldSes.unknown;
            LdExpectFrom(name);
        }
    }
    if (g_ldOpenN >= kLdOpenMax) {            // not followed: counted as read at once
        if (g_ldSes.on && !sound) { g_ldSes.bytesDone += size; ++g_ldSes.untracked; }
        return;
    }
    LdOpenRec &r = g_ldOpen[g_ldOpenN++];
    r.fs = fs;
    r.req = req;
    r.size = size;
    r.got = 0;
    r.t0 = now;
    r.known = known;
    r.sound = sound;
    r.session = g_ldSes.on;
    strncpy_s(r.name, sizeof(r.name), name, _TRUNCATE);
    if (g_ldSes.on && g_ldOpenN > g_ldSes.maxOpen) g_ldSes.maxOpen = g_ldOpenN;
}

void LdRecentDone(DWORD req, DWORD now) {
    for (int i = 0; i < kLdRecentMax; ++i) {
        LdRecent &rc = g_ldRecent[i];
        if (rc.req != req || rc.done) continue;
        rc.done = true;
        rc.ms = now - rc.t0;
    }
}

bool LdInList(DWORD req, const DWORD *list, int n) {
    for (int i = 0; i < n; ++i)
        if (list[i] == req) return true;
    return false;
}

// lock held, main thread after the game's Update of fs: requests out of the fs list are over (done / cancelled)
void LdWalk(DWORD fs, DWORD now) {
    DWORD list[256];
    DWORD count = 0, arr = 0;
    int n = 0;
    if (!ReadDword(fs + 0x580, &count) || !ReadDword(fs + 0x588, &arr)) return;
    for (DWORD i = 0; i < count && n < 256; ++i)
        if (ReadDword(arr + i * 8, &list[n])) ++n;
    for (int i = 0; i < g_ldOpenN;) {
        LdOpenRec &r = g_ldOpen[i];
        if (r.fs != fs) { ++i; continue; }
        if (LdInList(r.req, list, n)) {
            DWORD got = 0;
            if (r.known && ReadDword(r.req + 0x130, &got) && got <= r.size && got > r.got) {
                if (r.session && !r.sound) g_ldSes.bytesDone += got - r.got;
                r.got = got;
            }
            ++i;
            continue;
        }
        if (r.session && !r.sound) g_ldSes.bytesDone += r.size - r.got;
        LdRecentDone(r.req, now);
        g_ldOpen[i] = g_ldOpen[--g_ldOpenN];
    }
}

void LdFileLine(DWORD n, const char *name, DWORD size, DWORD at) {
    if (!g_ldFileLog) return;
    char nm[72] = "?";
    if (name) ReadString(reinterpret_cast<DWORD>(name), nm, sizeof(nm));
    Log(1, "[Loading] load #%lu file at %.2f s: %s (%.2f MB)", n, at / 1000.0, nm, LdMb(size));
}

// lock held, main thread: one pass of wait loop L<loop> (a load begins at the first)
void LdPass(DWORD now, int loop, double ms, DWORD state, char *begun, size_t n) {
    if (!g_ldSes.on) {
        char why[24];
        Out(why, sizeof(why), "wait loop L%d", loop);
        LdStart(now, why, state, begun, n);
    }
    if (state == 2) LdSeeState2(now);
    ++g_ldSes.passes;
    ++g_ldSes.loops[loop];
    g_ldSes.lastPass = g_ldSes.lastSeen = g_ldSes.lastStrong = now;
    g_ldSes.updMs += ms;
}

// ---- the three slot functions ----
DWORD __fastcall LdReadHook(void *fs, void *, DWORD receiver, const char *asked, DWORD offset) {
    // 0.23.65 (GFX2): module Graphics may answer the request from its alternate folder (data A/B) - the only change
    const char *(*const redirect)(void *, const char *) = g_fileRedirect;
    const char *name = redirect && asked ? redirect(fs, asked) : asked;
    const DWORD req = reinterpret_cast<LdReadFn>(kLdRead)(fs, receiver, name, offset);
    InterlockedIncrement(&g_ldReads);
    const DWORD now = GetTickCount();
    DWORD state = 0;
    const bool state2 = ReadDword(kMainState, &state) && state == 2;
    char begun[240] = "";
    AcquireSRWLockExclusive(&g_ldLock);
    if (state2 && !g_ldSes.on) LdStart(now, "a file request in main state 2", state, begun, sizeof(begun));
    if (state2) LdSeeState2(now);             // 0.23.43 (LDB1b): the load begins before its first loading-screen frame
    LdAdd(reinterpret_cast<DWORD>(fs), req, name, now);
    const bool on = g_ldSes.on;
    const DWORD sn = g_ldSes.n, t0 = g_ldSes.t0;
    ReleaseSRWLockExclusive(&g_ldLock);
    if (begun[0]) Log(1, "[Loading] %s", begun);
    if (on) {
        DWORD size = 0;
        if (req) ReadDword(req + 0x13c, &size);
        LdFileLine(sn, name, size, now - t0);
    }
    return req;
}

DWORD __fastcall LdOpenHook(void *fs, void *, const char *name) {
    const DWORD f = reinterpret_cast<LdOpenFn>(kLdOpen)(fs, name);
    char nm[72] = "";
    if (name) ReadString(reinterpret_cast<DWORD>(name), nm, sizeof(nm));
    AcquireSRWLockExclusive(&g_ldLock);
    if (g_ldSes.on) {
        ++g_ldSes.opens;
        if (LdIsSound(nm)) ++g_ldSes.sndOpens;
    }
    ReleaseSRWLockExclusive(&g_ldLock);
    return f;
}

void __fastcall LdUpdateHook(void *fs, void *) {
    const int loop = LdLoopOf(static_cast<const DWORD *>(_AddressOfReturnAddress()));
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    reinterpret_cast<LdUpdateFn>(kLdUpdate)(fs);
    QueryPerformanceCounter(&t1);
    InterlockedIncrement(&g_ldUpdates);
    const double ms = g_ldFreq.QuadPart ? 1000.0 * static_cast<double>(t1.QuadPart - t0.QuadPart) /
                                          static_cast<double>(g_ldFreq.QuadPart) : 0.0;
    const DWORD now = GetTickCount();
    DWORD state = 0;
    if (loop >= 0) ReadDword(kMainState, &state);
    char begun[240] = "";
    AcquireSRWLockExclusive(&g_ldLock);
    if (loop >= 0) LdPass(now, loop, ms, state, begun, sizeof(begun));
    LdWalk(reinterpret_cast<DWORD>(fs), now);
    ReleaseSRWLockExclusive(&g_ldLock);
    if (begun[0]) Log(1, "[Loading] %s", begun);
}   // 0.23.43 (LDB1b): the end of a load is decided in LdTick (every Present), not here

// a slot: ours (on) or the game's (off); anything else in it is left alone
bool LdSlot(DWORD slot, DWORD game, DWORD ours, bool on, bool *in, const char *what) {
    const DWORD want = on ? ours : game, other = on ? game : ours;
    DWORD now = 0;
    if (!ReadDword(slot, &now)) return false;
    if (now == want) { *in = on; return true; }
    if (now != other) {
        Log(0, "[Loading] slot 0x%08lx (%s) holds 0x%08lx (neither 0x%08lx nor ours) - left alone", slot, what, now, game);
        return false;
    }
    const bool ok = WriteBytes(slot, &want, 4);
    if (ok) *in = on;
    Log(ok ? 1 : 0, "[Loading] slot 0x%08lx (%s) %s: %s", slot, what, ok ? "written" : "NOT written",
        on ? "our pass-through" : "the game's function again");
    return ok;
}

void LdHooks(bool on) {
    LdSlot(kLdSlotRead, kLdRead, reinterpret_cast<DWORD>(&LdReadHook), on, &g_ldReadIn, "RequestRead");
    LdSlot(kLdSlotUpdate, kLdUpdate, reinterpret_cast<DWORD>(&LdUpdateHook), on, &g_ldUpdIn, "Update");
    LdSlot(kLdSlotOpen, kLdOpen, reinterpret_cast<DWORD>(&LdOpenHook), on, &g_ldOpenIn, "OpenFile");
    InterlockedExchange(&g_fileReadHooked, g_ldReadIn ? 1 : 0);   // 0.23.65 (GFX2): module Graphics' redirect rides on it
}

// ---- drawing (render thread, TruMenu's Present) ----
struct LdView {
    LdSession s;                              // bytesDone already holds the bytes handed on of open requests (LdWalk)
    LdRecent recent[kLdRecentMax];
    LONG recentN;
};
// 0.23.43 (LDB1b): the signs of a load, read once per Present
struct LdSigns {
    DWORD state;                              // main state [0xe7ed60] (0 = not readable)
    bool state2, word;                        // main state 2; module Pad's loading screen "shown"
    int screen;                               // g_loadScreen(): 1 shown, 0 off, -1 unknown, -2 no module Pad
};

void LdReadSigns(LdSigns *g) {
    g->state = 0;
    g->state2 = ReadDword(kMainState, &g->state) && g->state == 2;
    int (*const screenFn)() = g_loadScreen;
    g->screen = screenFn ? screenFn() : -2;
    g->word = g->screen == 1;
}

const char *LdScreenName(int screen) {
    return screen == 1 ? "shown" : screen == 0 ? "off" : screen == -1 ? "?" : "no module Pad";
}

// lock held: the game loads now - main state 2, a wait-loop pass in the last 750 ms, or module Pad's loading screen
// (alone at most kLdWordOnlyMs after main state 2 / a pass; then ignored until it goes off - log.script switched off
// in the middle leaves "shown" standing)
bool LdLoadingNow(DWORD now, const LdSigns &g, const char **why) {
    if (!g.word) g_ldWordStale = false;
    if (g.state2) { *why = "main state 2"; return true; }
    if (g_ldSes.on && g_ldSes.passes && now - g_ldSes.lastPass < kLdEndGapMs) { *why = "a wait-loop pass"; return true; }
    if (!g.word || g_ldWordStale) return false;
    *why = "the loading screen (module Pad)";
    if (!g_ldSes.on || now - g_ldSes.lastStrong < kLdWordOnlyMs) return true;
    g_ldWordStale = true;
    return false;
}

// lock held: this Present's signs into the load; true = the load ends now (out = its copy)
bool LdTickLocked(DWORD now, const LdSigns &g, bool *loading, char *begun, size_t n, LdSession *out) {
    const char *why = "";
    *loading = LdLoadingNow(now, g, &why);
    if (*loading) {
        if (!g_ldSes.on) LdStart(now, why, g.state, begun, n);
        if (g.state2) LdSeeState2(now);
        if (g.word) g_ldSes.sawWord = true;
        g_ldSes.lastSeen = now;
        return false;
    }
    if (!g_ldSes.on || now - g_ldSes.lastSeen < kLdEndGapMs) return false;
    char endWhy[112];
    Out(endWhy, sizeof(endWhy), "main state %lu, loading screen %s%s, last wait-loop pass %s", g.state,
        LdScreenName(g.screen), g_ldWordStale ? " (ignored: 15 s alone)" : "", g_ldSes.passes ? "750 ms ago or more" : "none");
    LdFinish(endWhy, out);
    return true;
}

// render thread, every Present (also with the bar off): a load begins and ends here; true = the game loads now
bool LdTick(DWORD now) {
    LdSigns g;
    LdReadSigns(&g);
    char begun[240] = "";
    bool loading = false;
    LdSession done;
    AcquireSRWLockExclusive(&g_ldLock);
    const bool ended = LdTickLocked(now, g, &loading, begun, sizeof(begun), &done);
    ReleaseSRWLockExclusive(&g_ldLock);
    if (begun[0]) Log(1, "[Loading] %s", begun);
    if (!ended) return loading;
    char line[900];
    LdLine(done, line, sizeof(line));
    Log(1, "[Loading] ends: %s", line);
    LdHistAppend(done);
    return false;
}

bool LdWant() {
    const bool loading = LdTick(GetTickCount());
    return loading && g_ldBar;
}

void LdSnapshot(LdView *v) {
    AcquireSRWLockShared(&g_ldLock);
    v->s = g_ldSes;
    memcpy(v->recent, g_ldRecent, sizeof(v->recent));
    v->recentN = g_ldRecentN;
    ReleaseSRWLockShared(&g_ldLock);
}

// 0.23.44 (TRV1d): the load state for module Story (core g_loadState, TruMenu_Module.h) - the same session the bar and
// the [Loading] lines use (LdTick on every Present), no second detection
int LdState(LONG *loads, DWORD *endAt, char *kind, size_t kn) {
    AcquireSRWLockShared(&g_ldLock);
    const bool on = g_ldSes.on;
    if (loads) *loads = static_cast<LONG>(g_ldSes.n);
    if (endAt) *endAt = on ? 0 : g_ldSes.end;
    if (kind && kn) strncpy_s(kind, kn, on ? "" : g_ldSes.kind, _TRUNCATE);
    ReleaseSRWLockShared(&g_ldLock);
    return on ? 1 : 0;
}

// 0.23.43 (LDB1b): no file of this load (hooks off, or none asked yet): "Laden ... 8.1 s" (with a history time: the
// bar by time and "noch ~2 s")
void LdTimeText(const LdSession &s, double secs, bool de, char *o, size_t n, float *frac) {
    const double left = s.expectMs ? s.expectMs / 1000.0 - secs : -1.0;
    if (left <= 0.0) {
        Out(o, n, de ? "Laden ... %.1f s" : "Loading ... %.1f s", secs);
        return;
    }
    const double f = 1000.0 * secs / s.expectMs;
    *frac = static_cast<float>(f > 0.99 ? 0.99 : f);
    Out(o, n, de ? "Laden ... %.1f s \302\267 noch ~%.0f s" : "Loading ... %.1f s \302\267 ~%.0f s left", secs, left + 0.5);
}

// "Lade <file> · 12.3 / ~48.0 MB · 25 % · 8.1 s · noch ~24 s"
void LdText(const LdView &v, bool de, char *o, size_t n, float *frac) {
    const LdSession &s = v.s;
    const double secs = (GetTickCount() - s.t0) / 1000.0;
    *frac = -1.0f;
    if (s.byState || s.files - s.sndFiles <= 0) {
        LdTimeText(s, secs, de, o, n, frac);
        return;
    }
    char file[72] = "";
    for (LONG k = 0; k < kLdRecentMax && k < v.recentN; ++k) {
        const LdRecent &rc = v.recent[(v.recentN - 1 - k) % kLdRecentMax];
        if (rc.sound || rc.t0 < s.t0) continue;
        strncpy_s(file, sizeof(file), rc.name, _TRUNCATE);
        break;
    }
    const double done = s.bytesDone;
    char rest[48] = "";
    if (s.expect > 0.0) {
        double f = done / s.expect;
        if (f > 0.99) f = 0.99;
        *frac = static_cast<float>(f);
        double left = done > 0.0 ? secs * (s.expect - done) / done : -1.0;
        if (left < 0.0 && s.expectMs) left = s.expectMs / 1000.0 - secs;
        if (left > 0.0) Out(rest, sizeof(rest), de ? " \302\267 noch ~%.0f s" : " \302\267 ~%.0f s left", left + 0.5);
        Out(o, n, de ? "Lade %s \302\267 %.1f / ~%.1f MB \302\267 %.0f %% \302\267 %.1f s%s" :
                       "Loading %s \302\267 %.1f / ~%.1f MB \302\267 %.0f %% \302\267 %.1f s%s",
            file[0] ? file : "...", LdMb(done), LdMb(s.expect), 100.0 * f, secs, rest);
        return;
    }
    Out(o, n, de ? "Lade %s \302\267 %.1f MB von %.1f MB angefordert \302\267 %ld Dateien \302\267 %.1f s" :
                   "Loading %s \302\267 %.1f MB of %.1f MB asked \302\267 %ld files \302\267 %.1f s",
        file[0] ? file : "...", LdMb(done), LdMb(s.bytesReq), s.files, secs);
}

void LdFilesList(const LdView &v, bool de) {
    const LONG want = g_ldFiles;
    LONG shown = 0;
    for (LONG k = 0; k < kLdRecentMax && k < v.recentN && shown < want; ++k) {
        const LdRecent &rc = v.recent[(v.recentN - 1 - k) % kLdRecentMax];
        if (rc.t0 < v.s.t0 && !v.s.byState && rc.done) continue;   // an old file of the play before
        ++shown;
        const ImVec4 col = rc.done ? ImVec4(0.65f, 0.75f, 0.65f, 1.0f) : ImVec4(0.95f, 0.90f, 0.70f, 1.0f);
        ImGui::TextColored(col, "%s  %.2f MB  %s%s", rc.name, LdMb(rc.size), rc.done ? (de ? "fertig" : "done") :
                           (de ? "liest" : "reading"), rc.sound ? (de ? " (Ton)" : " (sound)") : "");
    }
}

void LdDraw() {
    LdView v;
    LdSnapshot(&v);                           // 0.23.43: one load record for both ways (hooks in / time only)
    const bool de = g_qbLang == 0;
    char text[300];
    float frac = -1.0f;
    LdText(v, de, text, sizeof(text), &frac);
    const LONG style = g_ldStyle;
    ImGuiViewport *vp = ImGui::GetMainViewport();
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoSavedSettings;
    const float bottom = vp->WorkPos.y + vp->WorkSize.y;
    if (style == 2) {                          // small, bottom right
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 24.0f, bottom - 24.0f), ImGuiCond_Always,
                                ImVec2(1.0f, 1.0f));
        ImGui::SetNextWindowBgAlpha(0.40f);
    } else if (style == 3) {                   // text only, bottom left
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + 24.0f, bottom - 16.0f), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
        ImGui::SetNextWindowBgAlpha(0.0f);
    } else {                                   // bar at the bottom, 60 % wide, below the loading screen's lower band
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, bottom - 16.0f), ImGuiCond_Always,
                                ImVec2(0.5f, 1.0f));
        ImGui::SetNextWindowBgAlpha(0.35f);
    }
    if (ImGui::Begin("##TruLoadingBar", nullptr, flags)) {
        ImGui::TextColored(ImVec4(0.95f, 0.95f, 0.85f, 1.0f), "%s", text);
        if (style == 1) {
            const float w = vp->WorkSize.x * 0.6f;
            if (frac >= 0.0f) ImGui::ProgressBar(frac, ImVec2(w, 10.0f), "");
            else ImGui::Dummy(ImVec2(w, 1.0f));
        } else if (style == 2 && frac >= 0.0f) {
            ImGui::ProgressBar(frac, ImVec2(260.0f, 6.0f), "");
        }
        if (!v.s.byState) LdFilesList(v, de);
    }
    ImGui::End();
}

// ---- items ----
void ValLdBar(char *o, size_t n) { Out(o, n, "%d", g_ldBar ? 1 : 0); }
bool RunLdBar(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_ldBar != 0);
    InterlockedExchange(&g_ldBar, on ? 1 : 0);
    IniKeepInt("Loading", "Bar", on ? 1 : 0);
    Out(o, n, "loading.bar %d: %s", on ? 1 : 0, on ? "the bar on the loading screen" : "no bar (the [Loading] line per load "
        "stays)");
    return true;
}
void ValLdStyle(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_ldStyle)); }
bool RunLdStyle(const char *arg, char *o, size_t n) {
    LONG v = arg && *arg ? strtol(arg, nullptr, 10) : g_ldStyle % 3 + 1;
    if (v < 1 || v > 3) { Out(o, n, "err loading.style: 1 bar at the bottom, 2 small in the corner, 3 text only"); return false; }
    InterlockedExchange(&g_ldStyle, v);
    IniKeepInt("Loading", "Style", v);
    Out(o, n, "loading.style %ld: %s", v, v == 1 ? "bar at the bottom" : v == 2 ? "small, bottom right" : "text only, bottom left");
    return true;
}
void ValLdFiles(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_ldFiles)); }
bool RunLdFiles(const char *arg, char *o, size_t n) {
    static const LONG kSteps[] = {0, 1, 3, 5, 8};
    LONG v = -1;
    if (arg && *arg) v = strtol(arg, nullptr, 10);
    else {
        v = kSteps[0];
        for (int i = 0; i < 5; ++i)
            if (kSteps[i] > g_ldFiles) { v = kSteps[i]; break; }
    }
    if (v < 0 || v > kLdRecentMax) { Out(o, n, "err loading.files: 0 .. %d", kLdRecentMax); return false; }
    InterlockedExchange(&g_ldFiles, v);
    IniKeepInt("Loading", "Files", v);
    Out(o, n, "loading.files %ld: the last %ld files under the bar", v, v);
    return true;
}
void ValLdFileLog(char *o, size_t n) { Out(o, n, "%d", g_ldFileLog ? 1 : 0); }
bool RunLdFileLog(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_ldFileLog != 0);
    InterlockedExchange(&g_ldFileLog, on ? 1 : 0);
    IniKeepInt("Loading", "FileLog", on ? 1 : 0);
    Out(o, n, "loading.filelog %d: %s", on ? 1 : 0, on ? "a [Loading] line per file while loading" : "no file lines");
    return true;
}
bool RunLdLast(const char *arg, char *o, size_t n) {
    (void)arg;
    LdSession copy[kLdLastMax];
    AcquireSRWLockShared(&g_ldLock);
    const LONG count = g_ldLastN;
    memcpy(copy, g_ldLast, sizeof(copy));
    ReleaseSRWLockShared(&g_ldLock);
    const LONG shown = count < kLdLastMax ? count : kLdLastMax;
    char line[900] = "none yet";
    for (LONG i = 0; i < shown; ++i) {
        LdLine(copy[(count - shown + i) % kLdLastMax], line, sizeof(line));
        Log(1, "[Loading] loading.last %ld/%ld: %s", i + 1, shown, line);
    }
    Out(o, n, "loading.last: %ld loads, %ld listed in the log; newest: %s", count, shown, line);
    return true;
}
void ValLdState(char *o, size_t n) {
    AcquireSRWLockShared(&g_ldLock);
    const bool on = g_ldSes.on;
    const DWORD sn = g_ldSes.n;
    const double play = g_ldPlayBytes;
    const int open = g_ldOpenN;
    ReleaseSRWLockShared(&g_ldLock);
    LdSigns g;                                // 0.23.43 (LDB1b): the signs a load is told by
    LdReadSigns(&g);
    Out(o, n, "hooks %s / %s / %s, load %s (#%lu), %d requests open, %ld reads / %ld updates, while playing %ld files "
        "%.1f MB, history %d targets; main state %lu, loading screen %s, wait-loop passes %ld direct / %ld through the "
        "resolver (checks %s)", g_ldReadIn ? "read" : "-", g_ldUpdIn ? "update" : "-", g_ldOpenIn ? "open" : "-",
        on ? "running" : "none", sn, open, static_cast<LONG>(g_ldReads), static_cast<LONG>(g_ldUpdates),
        static_cast<LONG>(g_ldPlayFiles), LdMb(play), g_ldHistN, g.state, LdScreenName(g.screen),
        static_cast<LONG>(g_ldPassDirect), static_cast<LONG>(g_ldPassWrap), g_ldWrapOk ? "ok" : g_ldWrapWhy);
}

// ---- module hooks ----
void LdReadOptions(const char *ini) {
    InterlockedExchange(&g_ldBar, OptInt(ini, "Loading", "Bar") ? 1 : 0);
    LONG v = OptInt(ini, "Loading", "Style");
    InterlockedExchange(&g_ldStyle, v < 1 || v > 3 ? 1 : v);
    v = OptInt(ini, "Loading", "Files");
    InterlockedExchange(&g_ldFiles, v < 0 || v > kLdRecentMax ? 3 : v);
    InterlockedExchange(&g_ldFileLog, OptInt(ini, "Loading", "FileLog") ? 1 : 0);
    InterlockedExchange(&g_ldHistOn, OptInt(ini, "Loading", "History") ? 1 : 0);
}
void LdStartModule() {
    QueryPerformanceFrequency(&g_ldFreq);
    LdChecks();
    LdWrapChecks();                           // 0.23.43 (LDB1b)
    LdHistPath();
    LdHistRead();
    if (g_ldOk) LdHooks(true);
    g_loadWant = LdWant;
    g_loadDraw = LdDraw;
    g_loadState = LdState;                    // 0.23.44 (TRV1d): module Story waits only for loading
    Log(1, "0.23.41 module Loading: hooks %s (RequestRead %s, Update %s, OpenFile %s); [Loading] Bar %ld, Style %ld, Files "
        "%ld, FileLog %ld, History %ld (%d targets in %s)", g_ldOk ? "ready" : "off (byte checks)", g_ldReadIn ? "in" : "out",
        g_ldUpdIn ? "in" : "out", g_ldOpenIn ? "in" : "out", static_cast<LONG>(g_ldBar), static_cast<LONG>(g_ldStyle),
        static_cast<LONG>(g_ldFiles), static_cast<LONG>(g_ldFileLog), static_cast<LONG>(g_ldHistOn), g_ldHistN,
        g_ldHistPath[0] ? g_ldHistPath : "-");
    Log(1, "0.23.43 module Loading: a load = main state 2, module Pad's loading screen (%s now) or a wait-loop pass "
        "(resolver checks %s), until 750 ms without any; the bar without files shows the time", g_loadScreen ? "read" :
        "not set yet - Pad starts later or is off", g_ldWrapOk ? "ok" : g_ldWrapWhy);
}
void LdShutdown() {
    g_loadWant = nullptr;
    g_loadDraw = nullptr;
    g_loadState = nullptr;
    if (g_ldReadIn || g_ldUpdIn || g_ldOpenIn) LdHooks(false);
}
void LdModuleState(char *o, size_t n) {
    char st[480];
    ValLdState(st, sizeof(st));
    Out(o, n, "Bar %s (bar %s, style %ld, files %ld); %s", g_ldOk ? "ok" : g_ldWhy, g_ldBar ? "on" : "off",
        static_cast<LONG>(g_ldStyle), static_cast<LONG>(g_ldFiles), st);
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kLoadingOpts[] = {   TRUMENU_MODULE_TABLE(Loading, OPTS)
    {"Loading", "Bar", "1", "0.23.41 (LDB1, loading.bar): 1 = a bar on the loading screen - the file being read, MB read / "
                            "expected, percent, time, the rest;\n0 = no bar (the [Loading] line per load stays)"},
    {"Loading", "Style", "1", "0.23.41 (LDB1, loading.style): 1 = bar at the bottom (60 % wide, below the loading screen's "
                              "lower band), 2 = small, bottom right,\n3 = text only, bottom left"},
    {"Loading", "Files", "3", "0.23.41 (LDB1, loading.files): the last files listed under the bar (0 .. 10)"},
    {"Loading", "FileLog", "0", "0.23.41 (LDB1, loading.filelog): 1 = a [Loading] line per file requested while loading "
                                "(name, MB, time; many lines); 0 = only the line per load", kTmSession},
    {"Loading", "History", "1", "0.23.41 (LDB1): 1 = every load appends key, bytes, files, ms to TruMenu.loadhistory.txt "
                                "next to TruMenu.asi - the next load of the same unit\nshows a percent from it; 0 = "
                                "nothing written (no percent after a restart)"},
};
const Item kLoadingItems[] = {   TRUMENU_MODULE_TABLE(Loading, ITEMS)
    {"loading.bar", "bool", "0.23.41: a bar on the loading screen (file, MB, percent, time, rest; [Loading] Bar)", false,
     ValLdBar, RunLdBar},
    {"loading.style", "action", "0.23.41 [Loading] Style <1 .. 3>: 1 bar at the bottom, 2 small in the corner, 3 text "
                                "only (no argument: the next one)", false, ValLdStyle, RunLdStyle},
    {"loading.files", "action", "0.23.41 [Loading] Files <0 .. 10>: the last files under the bar (no argument: 0 / 1 / 3 / "
                                "5 / 8)", false, ValLdFiles, RunLdFiles},
    {"loading.filelog", "bool", "0.23.41: a [Loading] line per file requested while loading ([Loading] FileLog)", false,
     ValLdFileLog, RunLdFileLog, kTmSession},
    {"loading.last", "action", "0.23.41: the last 8 loads, one [Loading] line each (unit, s, MB, files, sound, passes, fs "
                               "Update ms, expected)", false, nullptr, RunLdLast, kTmReading},
    {"loading.state", "info", "0.23.41: hooks, the load now, open requests, reads / updates, files while playing, history",
     false, ValLdState, nullptr, kTmReading},
};
const QbRow kLoadingRows[] = {   TRUMENU_MODULE_TABLE(Loading, ROWS)
    {"Ladebalken", "Loading bar", "-", "ld_bar", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Ladebalken im Ladebild", "Loading bar on the loading screen", "loading.bar", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Stil 1: Leiste unten", "Style 1: bar at the bottom", "loading.style", "1", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Stil 2: klein in der Ecke", "Style 2: small in the corner", "loading.style", "2", kQbAction, -1, kQcNone, 0, kQbWhite,
     0},
    {"Stil 3: nur Text", "Style 3: text only", "loading.style", "3", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Dateien darunter (0/1/3/5/8)", "Files below (0/1/3/5/8)", "loading.files", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Zeile je Datei (Log)", "Line per file (log)", "loading.filelog", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Letzte Ladevorg\303\244nge (Log)", "Last loads (log)", "loading.last", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Stand", "State", "loading.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kLoadingHelp[] = {   TRUMENU_MODULE_TABLE(Loading, HELP)
    // (help rows hold at most 60 characters per language)
    {"loading.bar", "", "Datei, MB, Prozent, Zeit im Ladebild|File, MB, percent, time on the loading screen"},
    {"loading.style", "*", "1 Leiste unten, 2 Ecke, 3 nur Text|1 bar at the bottom, 2 corner, 3 text only"},
    {"loading.files", "", "Letzte Dateien unter der Leiste|Last files under the bar"},
    {"loading.filelog", "", "Logzeile je Datei beim Laden (viele)|Log line per file while loading (many)"},
    {"loading.last", "", "Letzte 8 Ladevorg\303\244nge ins Log|Last 8 loads into the log"},
};
const TmSub kLoadingSubs[] = {
    {"Bar", "Ladebalken im Ladebild (loading.*)", "Loading bar on the loading screen (loading.*)"},
};
const TmModule kLoadingModule = {
    "Loading", "Laden", "Loading",
    kLoadingSubs, static_cast<int>(_countof(kLoadingSubs)),
    kLoadingOpts, static_cast<int>(_countof(kLoadingOpts)),
    kLoadingItems, static_cast<int>(_countof(kLoadingItems)),
    kLoadingRows, static_cast<int>(_countof(kLoadingRows)),
    kLoadingHelp, static_cast<int>(_countof(kLoadingHelp)),
    // itemWhy nullptr: without the hooks the bar still shows the time, the rows stay usable
    LdReadOptions, LdStartModule, nullptr, LdShutdown, nullptr, nullptr, LdModuleState,
};
TmRegistrar g_loadingRegistrar(kLoadingModule);

}  // namespace trumenu
