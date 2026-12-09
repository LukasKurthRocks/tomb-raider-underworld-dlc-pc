// TruMenu module "Sound" - compare a sound group's effect in the running game (SND1, TruMenu 0.23.10); interface:
// TruMenu_Module.h, README "Modules" and "0.23.10". The other snd.* items stay in the core (TruMenu.cpp) for now.
// Sub-module:
//   Compare - snd.dsp <group> on|off|state: the effect (DSP unit) of a sound group off / on at once; snd.dsp.77 /
//             snd.dsp.78: the same as bar switches; snd.ab <s<id>|<id>> [group] [gap=<ms>] [on]: one sound twice, first
//             with the effect off, then (after the gap) with it on - "on" turns the order round; snd.dsp.state: the units.
//             Lines [SndDsp] / [SndAb] in TruMenu.log.
// Facts (static, tru.exe 6905b046; ENGINE 18.3 "Group DSP effect" / "Game DSP kinds"; workspace docs\Befund-SND1-0812.md):
//   * the sound group table: [0x8a80d8] = first entry, [0x8a80dc] = count, 0x84 bytes per entry (the loop at 0x58de50:
//     mov eax, [esi] / add eax, edi ... add edi, 0x84 / cmp ebx, [esi+4]); entry +0x7c = the u16 DSP kind, +0x80 = its
//     parameter block (floats), +0x64 = the group object.
//   * 0x58de50 calls 0x58dad0 (thiscall, ecx = object +0x50, argument = entry +0x7c) when the kind is not 0 and the
//     object's DSP list is empty ([object+0x5c] = 0). 0x58dad0 creates the unit by kind (0x587620), appends a 12-byte
//     record {id, DSP, entry +0x7c} to the list at object +0x5c (count) / +0x64 (array) (0x58db14, 0x58db6e .. 0x58db7a)
//     and inserts the unit into the group's channel group [object+0x6c] (ChannelGroup::addDSP 0x7b94fe, call 0x58db87).
//   * DSPI +0xc0 = the FMOD DSP type (Echo 6, Chorus 12, ParamEQ 10), +0x54 = the unit name (W10 in the core).
//   * DSP::setParameter = 0x7b9420 (stdcall: dsp, index, float, ret 0xc; handle check 0x7c4cd3, then unit vtable +0x28) -
//     the game's own parameter call (0x582ec0). DSP::setBypass is not linked into tru.exe: in the DSP wrapper row
//     setActive 0x7b93ec is followed directly by setParameter 0x7b9420 (FMOD's order has getActive / setBypass /
//     getBypass between them), and no FMOD code writes a bypass bit into DSPI +0xf4 (tools/pe_disp_scan.py +0xf4 over
//     0x7b9000 .. 0x810000). setActive 0 is not used: FMOD Ex documents that an inactive unit does not process its
//     inputs either (the group would go silent, not dry).
//   * so "effect off" = the unit's mix parameters set as a bypass: dry 1, wet 0 (Echo [3] dry / [4] wet; Chorus [0] dry,
//     [1] .. [3] wet taps; ParamEQ [2] gain 1 = flat). "effect on" = the values the game set from the block (0x582ec0,
//     table 0x5831d8: Echo f2 -> [3], f3 -> [4]; Chorus f4 -> [0], f5 / f6 / f7 -> [1] / [2] / [3]; ParamEQ f2 -> [2]).
//   * kit form of globalsoundinfo.drm (groups 77 / 78 kind word 0): no unit - the commands say "no DSP on group 77 (kit
//     form installed?)" and the bar switches are greyed with that reason.
// snd.ab plays through the core's snd.play (ItemRunNow, the same way as the bar's play rows); the gap between the two
// plays is fixed ([SoundCompare] GapMs or gap=<ms>), the end of a sound is not detected.
#include "TruMenu_Module.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

namespace trumenu {
namespace {

// ---- sub-module Compare ----
const DWORD kSdTable = 0x008a80d8, kSdCount = 0x008a80dc, kSdStride = 0x84, kSdSetParam = 0x007b9420;
const int kSdGroupMax = 128;
struct SdCheck { DWORD at; const char *hex; };
const SdCheck kSdChecks[] = {
    {0x0058de54, "6683787c00 8d487c 7412 8b4064 83785c00 7509 51 8d4850 e8"},   // kind +0x7c, object +0x64, list +0x5c
    {0x0058de70, "83c301 81c784000000 3b5e04"},                                 // 0x84 per entry, count at table +4
    {0x0058db14, "8d770c"},                                                       // the list at this +0xc = object +0x5c
    {0x0058db6e, "8b4c2424 8918 896804 894808 830601"},                           // record {id, DSP, entry +0x7c}, count + 1
    {0x0058db81, "8b16 6a00 55 52 e872b92200"},                                   // addDSP([object+0x6c], DSP, 0)
    {0x007b9420, "55 8bec 8d4508 50 ff7508 e8a4b80000 85c0 59 59 7512 8b4d08 d94510 8b01 51 d91c24 ff750c ff5028"},
};
bool g_sdOk = false;
char g_sdWhy[96] = "not checked";
LONG g_sdGap = 3000;                          // [SoundCompare] GapMs

struct SdFx { int group, kind, type; DWORD entry, obj, dsp, block; float f[8]; char name[32]; };
struct SdParam { int index; float off; int blockIndex; };
const SdParam kSdEcho[] = {{3, 1.0f, 2}, {4, 0.0f, 3}};                                   // dry, wet
const SdParam kSdChorus[] = {{0, 1.0f, 4}, {1, 0.0f, 5}, {2, 0.0f, 6}, {3, 0.0f, 7}};   // dry, wet taps 1 .. 3
const SdParam kSdEq[] = {{2, 1.0f, 2}};                                                   // gain (1 = flat)
struct SdState { DWORD dsp; LONG off; };      // off = TruMenu set this unit's bypass values (game thread writes)
SdState g_sdState[kSdGroupMax];
// the bar rows' cache (game thread every second): 1 = a unit, 0 = none (g_sdNone says why), -1 = not looked yet
const int kSdBarGroups[2] = {77, 78};
volatile LONG g_sdHave[2] = {-1, -1}, g_sdKind[2] = {0, 0};
char g_sdNone[2][128];
DWORD g_sdCacheTick = 0;

void SdChecks() {
    int bad = 0;
    DWORD firstBad = 0;
    for (const SdCheck &c : kSdChecks) {
        if (HexBytesAt(c.at, c.hex)) continue;
        if (!bad) firstBad = c.at;
        ++bad;
    }
    g_sdOk = bad == 0;
    if (bad) Out(g_sdWhy, sizeof(g_sdWhy), "%d of %d rows differ, first 0x%08lx", bad,
                 static_cast<int>(_countof(kSdChecks)), firstBad);
    else Out(g_sdWhy, sizeof(g_sdWhy), "ok");
    Log(bad ? 0 : 1, "[SndDsp] byte checks %s (6 rows: 0x58de54, 0x58de70, 0x58db14, 0x58db6e, 0x58db81, setParameter "
        "0x7b9420)%s", bad ? g_sdWhy : "ok", bad ? " - snd.dsp / snd.ab off" : "");
}
bool SdFloat(DWORD at, float *out) {
    DWORD v = 0;
    if (!ReadDword(at, &v)) return false;
    memcpy(out, &v, sizeof(v));
    return true;
}
int SdTypeOfKind(int kind) { return kind == 1 ? 12 : kind == 4 ? 6 : kind == 5 ? 10 : -1; }
const char *SdKindName(int kind) {
    return kind == 1 ? "chorus" : kind == 4 ? "echo" : kind == 5 ? "ParamEQ" : kind ? "other" : "none";
}
int SdParams(int kind, const SdParam **out) {
    if (kind == 4) { *out = kSdEcho; return static_cast<int>(_countof(kSdEcho)); }
    if (kind == 1) { *out = kSdChorus; return static_cast<int>(_countof(kSdChorus)); }
    if (kind == 5) { *out = kSdEq; return static_cast<int>(_countof(kSdEq)); }
    *out = nullptr;
    return 0;
}
bool SdObject(SdFx *fx, char *why, size_t n) {
    DWORD num = 0, arr = 0, arg = 0;
    if (!ReadDword(fx->entry + 0x64, &fx->obj) || !fx->obj || !ReadDword(fx->obj + 0x5c, &num)) {
        Out(why, n, "group %d: no group object (entry +0x64)", fx->group);
        return false;
    }
    if (!num || !ReadDword(fx->obj + 0x64, &arr) || !arr) {
        Out(why, n, "no DSP on group %d (kit form installed?): kind %d (%s) in the table, but no unit attached",
            fx->group, fx->kind, SdKindName(fx->kind));
        return false;
    }
    if (!ReadDword(arr + 4, &fx->dsp) || !fx->dsp || !ReadDword(arr + 8, &arg) || arg != fx->entry + 0x7c) {
        Out(why, n, "group %d: the first DSP record does not point back to the entry (record +8 0x%08lx, want 0x%08lx) "
            "- not touched", fx->group, arg, fx->entry + 0x7c);
        return false;
    }
    return true;
}
// the unit of a group (game thread); false + why = none, the why names the step
bool SdFind(int group, SdFx *fx, char *why, size_t n) {
    memset(fx, 0, sizeof(*fx));
    fx->group = group;
    DWORD tab = 0, cnt = 0;
    if (!ReadDword(kSdTable, &tab) || !tab || !ReadDword(kSdCount, &cnt) || cnt > 256) {
        Out(why, n, "no sound group table ([0x8a80d8] 0x%08lx, count %lu)", tab, cnt);
        return false;
    }
    if (group < 0 || group >= kSdGroupMax || static_cast<DWORD>(group) >= cnt) {
        Out(why, n, "group %d is not in the table (%lu groups)", group, cnt);
        return false;
    }
    fx->entry = tab + static_cast<DWORD>(group) * kSdStride;
    WORD kind = 0;
    ReadWord(fx->entry + 0x7c, &kind);
    fx->kind = kind;
    if (!kind) {
        Out(why, n, "no DSP on group %d (kit form installed?): kind word +0x7c = 0", group);
        return false;
    }
    if (!SdObject(fx, why, n)) return false;
    DWORD type = 0;
    ReadDword(fx->dsp + 0xc0, &type);
    fx->type = static_cast<int>(type);
    if (fx->type != SdTypeOfKind(fx->kind)) {
        Out(why, n, "group %d: kind %d wants FMOD type %d, the unit 0x%08lx has %d - not touched", group, fx->kind,
            SdTypeOfKind(fx->kind), fx->dsp, fx->type);
        return false;
    }
    ReadString(fx->dsp + 0x54, fx->name, sizeof(fx->name));
    if (!ReadDword(fx->entry + 0x80, &fx->block) || !fx->block) {
        Out(why, n, "group %d: no parameter block (entry +0x80)", group);
        return false;
    }
    for (int i = 0; i < 8; ++i)
        if (!SdFloat(fx->block + static_cast<DWORD>(i) * 4, &fx->f[i])) fx->f[i] = 0.0f;
    return true;
}
// a new unit since TruMenu set one off (a reload): the game's values hold, our mark goes
void SdForgetIfNew(const SdFx &fx) {
    SdState &s = g_sdState[fx.group];
    if (!s.dsp || s.dsp == fx.dsp) return;
    Log(1, "[SndDsp] group %d: a new unit 0x%08lx (was 0x%08lx%s) - the game's values hold", fx.group, fx.dsp, s.dsp,
        s.off ? ", TruMenu had it off" : "");
    s.dsp = 0;
    InterlockedExchange(&s.off, 0);
}
typedef int(__stdcall *SdSetParamFn)(DWORD dsp, int index, float value);
int SdSet(DWORD dsp, int index, float value, bool *fault) {
    int result = -1;
    __try {
        result = reinterpret_cast<SdSetParamFn>(kSdSetParam)(dsp, index, value);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *fault = true;
        InterlockedIncrement(&g_ownExceptions);
    }
    return result;
}
void SdAppend(char *o, size_t n, size_t *used, const char *fmt, int index, double value, int result) {
    if (*used >= n) return;
    const int w = _snprintf_s(o + *used, n - *used, _TRUNCATE, fmt, index, value, result);
    if (w > 0) *used += static_cast<size_t>(w);
}
// the effect on (the game's block values) or off (bypass values), game thread; why = the caller's word for the log
bool SdApply(const SdFx &fx, bool on, const char *why, char *o, size_t n) {
    SdForgetIfNew(fx);
    const SdParam *p = nullptr;
    const int pn = SdParams(fx.kind, &p);
    char list[200] = "";
    size_t used = 0;
    int bad = 0;
    bool fault = false;
    for (int i = 0; i < pn; ++i) {
        const float v = on ? fx.f[p[i].blockIndex] : p[i].off;
        const int r = SdSet(fx.dsp, p[i].index, v, &fault);
        if (r || fault) ++bad;
        SdAppend(list, sizeof(list), &used, used ? ", [%d] %.4f (FMOD %d)" : "[%d] %.4f (FMOD %d)", p[i].index,
                 static_cast<double>(v), r);
    }
    SdState &s = g_sdState[fx.group];
    s.dsp = fx.dsp;
    InterlockedExchange(&s.off, on ? 0 : 1);
    Log(bad ? 0 : 1, "[SndDsp] group %d %s %s (%s, unit 0x%08lx '%s', FMOD type %d; %s): setParameter 0x7b9420 %s%s",
        fx.group, SdKindName(fx.kind), on ? "on (the game's values)" : "off (bypass: dry 1, wet 0)",
        why, fx.dsp, fx.name, fx.type, bad ? "FAILED" : "ok", list, fault ? " - EXCEPTION (caught)" : "");
    if (bad) {
        Out(o, n, "group %d %s: setParameter failed (%s)%s", fx.group, SdKindName(fx.kind), list,
            fault ? ", exception caught" : "");
        return false;
    }
    Out(o, n, "group %d %s %s (%s)", fx.group, SdKindName(fx.kind), on ? "on" : "off", list);
    return true;
}
bool SdOffNow(const SdFx &fx) { return g_sdState[fx.group].dsp == fx.dsp && g_sdState[fx.group].off; }
void SdStateLine(const SdFx &fx, char *o, size_t n) {
    Out(o, n, "group %d: %s (kind %d), unit 0x%08lx '%s' FMOD type %d, effect %s; block %.3f %.3f %.3f %.3f %.3f %.3f "
        "%.3f %.3f", fx.group, SdKindName(fx.kind), fx.kind, fx.dsp, fx.name, fx.type,
        SdOffNow(fx) ? "off (TruMenu bypass)" : "on (the game's values)", static_cast<double>(fx.f[0]),
        static_cast<double>(fx.f[1]), static_cast<double>(fx.f[2]), static_cast<double>(fx.f[3]),
        static_cast<double>(fx.f[4]), static_cast<double>(fx.f[5]), static_cast<double>(fx.f[6]),
        static_cast<double>(fx.f[7]));
}
bool SdGroupArg(const char *s, int *group) {
    char *end = nullptr;
    const long g = strtol(s, &end, 10);
    if (!s[0] || (*end && *end != ' ') || g < 0 || g >= kSdGroupMax) return false;
    *group = static_cast<int>(g);
    return true;
}

// snd.dsp <group> on|off|state (game thread); no argument = state of 77 and 78
bool RunSdDsp(const char *arg, char *o, size_t n) {
    const char *a = arg ? arg : "";
    while (*a == ' ') ++a;
    char why[160];
    SdFx fx;
    if (!a[0]) {
        char l77[200], l78[200];
        if (SdFind(77, &fx, why, sizeof(why))) SdStateLine(fx, l77, sizeof(l77));
        else Out(l77, sizeof(l77), "%s", why);
        if (SdFind(78, &fx, why, sizeof(why))) SdStateLine(fx, l78, sizeof(l78));
        else Out(l78, sizeof(l78), "%s", why);
        Log(1, "[SndDsp] state: %s | %s", l77, l78);
        Out(o, n, "%s | %s", l77, l78);
        return true;
    }
    int group = 0;
    if (!SdGroupArg(a, &group)) { Out(o, n, "snd.dsp %s: <group 0 .. 127> on|off|state", a); return false; }
    const char *verb = strchr(a, ' ');
    while (verb && *verb == ' ') ++verb;
    if (!SdFind(group, &fx, why, sizeof(why))) {
        Log(1, "[SndDsp] snd.dsp %s: %s", a, why);
        Out(o, n, "%s", why);
        return false;
    }
    SdForgetIfNew(fx);
    if (!verb || !verb[0] || !_stricmp(verb, "state")) {
        SdStateLine(fx, o, n);
        Log(1, "[SndDsp] %s", o);
        return true;
    }
    if (!_stricmp(verb, "on") || !strcmp(verb, "1")) return SdApply(fx, true, "snd.dsp", o, n);
    if (!_stricmp(verb, "off") || !strcmp(verb, "0")) return SdApply(fx, false, "snd.dsp", o, n);
    Out(o, n, "snd.dsp %d %s: on, off or state", group, verb);
    return false;
}
void ValSdDsp(char *o, size_t n) {
    Out(o, n, "77 %s, 78 %s", g_sdHave[0] > 0 ? (g_sdState[77].off ? "off" : "on") : "no DSP",
        g_sdHave[1] > 0 ? (g_sdState[78].off ? "off" : "on") : "no DSP");
}
// the bar switches snd.dsp.77 / snd.dsp.78: 1 = the effect sounds (the game's values), 0 = TruMenu's bypass
template <int Slot> void ValSdBar(char *o, size_t n) {
    if (g_sdHave[Slot] <= 0) { Out(o, n, "0 (no DSP)"); return; }
    const bool off = g_sdState[kSdBarGroups[Slot]].off != 0;
    Out(o, n, "%d (%s %s)", off ? 0 : 1, SdKindName(static_cast<int>(g_sdKind[Slot])), off ? "off" : "on");
}
template <int Slot> bool RunSdBar(const char *arg, char *o, size_t n) {
    const int group = kSdBarGroups[Slot];
    char why[160];
    SdFx fx;
    if (!SdFind(group, &fx, why, sizeof(why))) { Out(o, n, "%s", why); return false; }
    SdForgetIfNew(fx);
    const bool on = BoolArg(arg ? arg : "", !SdOffNow(fx));
    return SdApply(fx, on, "bar switch", o, n);
}

// ---- snd.ab ----
struct SdAb { int phase, group; DWORD id, gap, t0, next; bool onFirst; LONG prevOff; };
SdAb g_ab = {};                              // game thread only
volatile LONG g_abPhase = 0;                 // copy for the value (render thread)
void SdClock(char *o, size_t n) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    Out(o, n, "%02u:%02u:%02u.%03u", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
}
bool SdPlay(DWORD id, char *o, size_t n) {
    char spec[24];
    Out(spec, sizeof(spec), "s%lu", id);
    return ItemRunNow("snd.play", spec, o, n);
}
// one step of snd.ab: the effect as wanted, then the sound (game thread)
bool SdAbStep(const char *tag, bool effectOn, char *o, size_t n) {
    char why[160], res[200], clock[16];
    SdFx fx;
    if (!SdFind(g_ab.group, &fx, why, sizeof(why))) { Out(o, n, "%s", why); return false; }
    if (!SdApply(fx, effectOn, "snd.ab", res, sizeof(res))) { Out(o, n, "%s", res); return false; }
    const bool played = SdPlay(g_ab.id, res, sizeof(res));
    SdClock(clock, sizeof(clock));
    Log(played ? 1 : 0, "[SndAb] %s %s: s%lu, group %d %s effect %s, +%lu ms after the start; snd.play: %s", tag, clock,
        g_ab.id, g_ab.group, SdKindName(fx.kind), effectOn ? "ON" : "OFF", GetTickCount() - g_ab.t0, res);
    Out(o, n, "%s s%lu with group %d effect %s%s", tag, g_ab.id, g_ab.group, effectOn ? "on" : "off",
        played ? "" : " - snd.play refused (see TruMenu.log)");
    return played;
}
void SdAbEnd(const char *why) {
    char res[200];
    SdFx fx;
    char miss[160];
    const bool found = SdFind(g_ab.group, &fx, miss, sizeof(miss));
    if (found) SdApply(fx, !g_ab.prevOff, "snd.ab end", res, sizeof(res));
    Log(1, "[SndAb] end (%s): group %d effect back to %s%s%s, %lu ms after the start", why, g_ab.group,
        g_ab.prevOff ? "off" : "on", found ? "" : " - not set: ", found ? "" : miss, GetTickCount() - g_ab.t0);
    g_ab.phase = 0;
    InterlockedExchange(&g_abPhase, 0);
}
bool SdAbParse(const char *a, DWORD *id, int *group, DWORD *gap, bool *onFirst, char *o, size_t n) {
    char buf[96];
    strncpy_s(buf, sizeof(buf), a, _TRUNCATE);
    char *ctx = nullptr;
    int pos = 0;
    for (char *t = strtok_s(buf, " ", &ctx); t; t = strtok_s(nullptr, " ", &ctx)) {
        if (!_strnicmp(t, "gap=", 4)) { *gap = static_cast<DWORD>(strtoul(t + 4, nullptr, 10)); continue; }
        if (!_stricmp(t, "on")) { *onFirst = true; continue; }
        if (!_stricmp(t, "off")) { *onFirst = false; continue; }
        if (pos == 0 && (t[0] == 'w' || t[0] == 'W')) {
            Out(o, n, "snd.ab %s: a single wave cannot be played (no checked call, see toast wave:) - give its section "
                "s<id> (snd.loaded lists every section with its first wave)", t);
            return false;
        }
        const char *num = (pos == 0 && (t[0] == 's' || t[0] == 'S')) ? t + 1 : t;
        char *end = nullptr;
        const long v = strtol(num, &end, 10);
        if (*end || v <= 0) { Out(o, n, "snd.ab: '%s' is no number", t); return false; }
        if (pos == 0) *id = static_cast<DWORD>(v);
        else if (pos == 1) *group = static_cast<int>(v);
        ++pos;
    }
    if (!*id || *id >= 0x8000) { Out(o, n, "snd.ab <s<id> | id> [group, default 78] [gap=<ms>] [on] | stop"); return false; }
    if (*group < 0 || *group >= kSdGroupMax) { Out(o, n, "snd.ab: group %d out of range 0 .. 127", *group); return false; }
    if (*gap < 500 || *gap > 20000) { Out(o, n, "snd.ab: gap=%lu out of range 500 .. 20000 ms", *gap); return false; }
    return true;
}
// snd.ab <s<id> | id> [group] [gap=<ms>] [on] | stop (game thread)
bool RunSdAb(const char *arg, char *o, size_t n) {
    const char *a = arg ? arg : "";
    while (*a == ' ') ++a;
    if (!_stricmp(a, "stop")) {
        if (!g_ab.phase) { Out(o, n, "snd.ab: nothing runs"); return true; }
        SdAbEnd("snd.ab stop");
        Out(o, n, "snd.ab stopped, group %d effect back to %s", g_ab.group, g_ab.prevOff ? "off" : "on");
        return true;
    }
    if (g_ab.phase) { Out(o, n, "snd.ab: still running (s%lu, step %d) - wait or snd.ab stop", g_ab.id, g_ab.phase); return false; }
    DWORD id = 0, gap = static_cast<DWORD>(g_sdGap);
    int group = 78;
    bool onFirst = false;
    if (!SdAbParse(a, &id, &group, &gap, &onFirst, o, n)) return false;
    char why[160];
    SdFx fx;
    if (!SdFind(group, &fx, why, sizeof(why))) { Out(o, n, "%s", why); return false; }
    SdForgetIfNew(fx);
    g_ab.group = group;
    g_ab.id = id;
    g_ab.gap = gap;
    g_ab.onFirst = onFirst;
    g_ab.prevOff = SdOffNow(fx) ? 1 : 0;
    g_ab.t0 = GetTickCount();
    char clock[16];
    SdClock(clock, sizeof(clock));
    Log(1, "[SndAb] start %s: s%lu, group %d (%s), A = effect %s, B = effect %s after %lu ms, effect before: %s", clock, id,
        group, SdKindName(fx.kind), onFirst ? "on" : "off", onFirst ? "off" : "on", gap, g_ab.prevOff ? "off" : "on");
    g_ab.phase = 1;
    InterlockedExchange(&g_abPhase, 1);
    if (!SdAbStep("A", onFirst, o, n)) { SdAbEnd("A failed"); return false; }
    g_ab.next = GetTickCount() + gap;
    char first[160];
    strncpy_s(first, sizeof(first), o, _TRUNCATE);
    Out(o, n, "%s; B (effect %s) in %lu ms", first, onFirst ? "off" : "on", gap);
    return true;
}
void SdAbTick(DWORD now) {
    if (!g_ab.phase || static_cast<LONG>(now - g_ab.next) < 0) return;
    if (g_ab.phase == 1) {
        char res[200];
        g_ab.phase = 2;
        InterlockedExchange(&g_abPhase, 2);
        if (!SdAbStep("B", !g_ab.onFirst, res, sizeof(res))) { SdAbEnd("B failed"); return; }
        g_ab.next = now + g_ab.gap;
        return;
    }
    SdAbEnd("done");
}
void ValSdAb(char *o, size_t n) {
    const LONG phase = g_abPhase;
    if (!phase) { Out(o, n, "idle (gap %ld ms)", static_cast<LONG>(g_sdGap)); return; }
    Out(o, n, "%s played (s%lu, group %d)", phase == 1 ? "A" : "B", g_ab.id, g_ab.group);
}
void ValSdState(char *o, size_t n) {
    Out(o, n, "checks %s; 77 %s; 78 %s; A/B %s", g_sdWhy,
        g_sdHave[0] > 0 ? (g_sdState[77].off ? "echo off (TruMenu)" : "echo on") : g_sdHave[0] ? "?" : g_sdNone[0],
        g_sdHave[1] > 0 ? (g_sdState[78].off ? "chorus off (TruMenu)" : "chorus on") : g_sdHave[1] ? "?" : g_sdNone[1],
        g_abPhase ? "runs" : "idle");
}

// the bar cache: once a second, game thread
void SdCacheTick(DWORD now) {
    if (g_sdCacheTick && now - g_sdCacheTick < 1000) return;
    g_sdCacheTick = now ? now : 1;
    for (int i = 0; i < 2; ++i) {
        SdFx fx;
        char why[128];
        const bool have = SdFind(kSdBarGroups[i], &fx, why, sizeof(why));
        if (have) SdForgetIfNew(fx);
        else strncpy_s(g_sdNone[i], sizeof(g_sdNone[i]), why, _TRUNCATE);
        InterlockedExchange(&g_sdKind[i], fx.kind);
        const LONG was = InterlockedExchange(&g_sdHave[i], have ? 1 : 0);
        if (was != (have ? 1 : 0))
            Log(1, "[SndDsp] group %d: %s", kSdBarGroups[i], have ? "unit found (bar switch on)" : why);
    }
}

// ---- module calls ----
void SdReadOptions(const char *ini) {
    LONG v = OptInt(ini, "SoundCompare", "GapMs");
    if (v < 500 || v > 20000) v = 3000;
    InterlockedExchange(&g_sdGap, v);
}
void SdStart() {
    SdChecks();
    Log(1, "0.23.10 module Sound: snd.dsp / snd.ab / snd.dsp.77 / snd.dsp.78 %s; [SoundCompare] GapMs %ld",
        g_sdOk ? "ready" : "off (byte checks)", static_cast<LONG>(g_sdGap));
}
void SdTick() {
    if (!g_sdOk) return;
    const DWORD now = GetTickCount();
    SdCacheTick(now);
    SdAbTick(now);
}
bool SdItemWhy(const char *id, char *why, size_t n) {
    if (!g_sdOk) { Out(why, n, "sub-module Compare: byte checks %s", g_sdWhy); return true; }
    const int slot = !_stricmp(id, "snd.dsp.77") ? 0 : !_stricmp(id, "snd.dsp.78") ? 1 : -1;
    if (slot < 0 || g_sdHave[slot] != 0) return false;
    Out(why, n, "%s", g_sdNone[slot]);
    return true;
}
void SdModuleState(char *o, size_t n) {
    Out(o, n, "Compare %s (77 %s, 78 %s, A/B %s)", g_sdOk ? "ok" : g_sdWhy,
        g_sdHave[0] > 0 ? "unit" : "no DSP", g_sdHave[1] > 0 ? "unit" : "no DSP", g_abPhase ? "runs" : "idle");
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kSoundOpts[] = {   TRUMENU_MODULE_TABLE(Sound, OPTS)
    {"SoundCompare", "GapMs", "3000", "0.23.10 (SND1, snd.ab): ms between the two plays of snd.ab (500 .. 20000; the end of "
                                      "a sound is not detected - a long sound needs gap=<ms>)"},
};
const Item kSoundItems[] = {   TRUMENU_MODULE_TABLE(Sound, ITEMS)
    {"snd.dsp", "action", "0.23.10 <group> on|off|state: the effect (DSP unit) of a sound group off = bypass values (dry 1, "
                          "wet 0 by DSP::setParameter 0x7b9420; setBypass is not in tru.exe) / on = the game's values from "
                          "the group's block; no argument = state of 77 and 78; kit form = 'no DSP on group 77 (kit form "
                          "installed?)'; [SndDsp] lines", true, ValSdDsp, RunSdDsp},
    {"snd.dsp.77", "bool", "0.23.10: the echo of group 77 (DLC 2 player calls / drowning, the corkscrew pillars of the "
                           "machine room; group 78 hangs below 77) on / off at once (= snd.dsp 77 on|off)", true,
     ValSdBar<0>, RunSdBar<0>},
    {"snd.dsp.78", "bool", "0.23.10: the chorus of group 78 (DLC 2 player: landing sounds, short voice sounds, grunts) on / "
                           "off at once (= snd.dsp 78 on|off)", true, ValSdBar<1>, RunSdBar<1>},
    {"snd.ab", "action", "0.23.10 <s<id> | id> [group, default 78] [gap=<ms>] [on] | stop: one SoundPlex section twice "
                         "through snd.play - first with the group's effect off, after the gap ([SoundCompare] GapMs) with "
                         "it on ('on' = the other order), then the effect as before; [SndAb] lines with the times",
     true, ValSdAb, RunSdAb},
    {"snd.dsp.state", "info", "0.23.10: byte checks, the units of groups 77 / 78 (found / no DSP), effect on / off, A/B",
     false, ValSdState, nullptr},
};
const QbRow kSoundRows[] = {   TRUMENU_MODULE_TABLE(Sound, ROWS)
    {"Vergleich (Effekt an / aus)", "Compare (effect on / off)", "-", "ton_vergleich", kQbGroup, -1, kQcNone, 0, 0, kQfSub},
    {"Effekt Gruppe 77 (Echo)", "Effect group 77 (echo)", "snd.dsp.77", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Effekt Gruppe 78 (Chorus)", "Effect group 78 (chorus)", "snd.dsp.78", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    // 0.23.16 (SND2, workspace docs\Befund-DSP2-0812.md section 3): 22711 is the landing sound since Q28 (its old row
    // name came from a wrong wave list); the bad-water voice left out - no trigger in the game
    // 0.23.25 (SND3, workspace docs\Befund-CL2-0912.md part SND3): played from the menu, 22711 / 22713 / 26183 / 22714
    // get a handle and an emitter but no voice ("voice made: no", owner test 2026-12-09 00:09 - 00:10; 22708 "yes (2)").
    // Those four are heard in the game only (jump / climb / call, then flip the effect switch above) - their rows are
    // game guides now; snd.ab s<id> stays as a command. 22708 keeps its A/B row.
    {"A/B: \303\204chzen (78)", "A/B: grunt (78)", "snd.ab", "s22708 78", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Nur im Spiel h\303\266rbar (aus dem Men\303\274 keine Stimme):", "Heard in the game only (no voice from the menu):",
     "-", "", kQbNote, -1, kQcNone, 0, 0, 0},
    {"Lande-Laut 22711 / 22713 (78): im Spiel springen, dabei Effekt 78 kippen", "Landing 22711 / 22713 (78): jump in the "
     "game, flip effect 78 meanwhile", "-", "", kQbNote, -1, kQcNone, 0, 0, 0},
    {"Stimmlaute 26183 (78): im Spiel klettern / hangeln, Effekt 78 kippen", "Voice sounds 26183 (78): climb / hang in the "
     "game, flip effect 78", "-", "", kQbNote, -1, kQcNone, 0, 0, 0},
    {"Rufe 22714 (77): im Spiel rufen lassen, Effekt 77 kippen", "Calls 22714 (77): let Lara call in the game, flip effect "
     "77", "-", "", kQbNote, -1, kQcNone, 0, 0, 0},
    {"Echo 77 im Spiel: Gruppe 78 aus, dann 77 kippen und springen", "Echo 77 in the game: group 78 off, then flip 77 and "
     "jump", "-", "", kQbNote, -1, kQcNone, 0, 0, 0},
    {"Stand", "State", "snd.dsp.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kSoundHelp[] = {   TRUMENU_MODULE_TABLE(Sound, HELP)
    // (help rows hold at most 60 characters per language)
    {"snd.dsp.77", "", "Echo der Gruppe 77 sofort an / aus|Echo of group 77 on / off at once"},
    {"snd.dsp.78", "", "Chorus der Gruppe 78 sofort an / aus|Chorus of group 78 on / off at once"},
    {"snd.ab", "*", "Erst ohne, nach der Pause mit Effekt|First without, after the gap with the effect"},
    {"snd.dsp.state", "", "Effekt-Einheiten 77 / 78, an / aus, A/B|Effect units 77 / 78, on / off, A/B"},
};
const TmSub kSoundSubs[] = {
    {"Compare", "Effekt einer Ton-Gruppe an / aus, A/B (snd.dsp, snd.ab)",
     "Effect of a sound group on / off, A/B (snd.dsp, snd.ab)"},
};
const TmModule kSoundModule = {
    "Sound", "Ton", "Sound",
    kSoundSubs, static_cast<int>(_countof(kSoundSubs)),
    kSoundOpts, static_cast<int>(_countof(kSoundOpts)),
    kSoundItems, static_cast<int>(_countof(kSoundItems)),
    kSoundRows, static_cast<int>(_countof(kSoundRows)),
    kSoundHelp, static_cast<int>(_countof(kSoundHelp)),
    SdReadOptions, SdStart, SdTick, nullptr, nullptr, SdItemWhy, SdModuleState,
};
TmRegistrar g_soundRegistrar(kSoundModule);

}  // namespace trumenu
