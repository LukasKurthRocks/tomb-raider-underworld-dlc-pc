// TruMenu module "Camera" - the game camera (CAM2b, TruMenu 0.23.47); interface: TruMenu_Module.h, README "Modules" and
// "0.23.47". First sub-module:
//   SceneEnd - the camera after a cutscene / an intro (the owner: "camera above Lara" after the DLC 1 intro and after the
//              DLC 2 ceremony flashback, pitch about -60 deg until Lara moves). cam.scene.log / [CamScene] Log (default 0 since 0.23.67):
//              one [CamScene] line per gamebase f54 call and one 30 frames later; cam.scene.repair / [CamScene] Repair
//              (default 0): f54 gets a repaired copy of its record; cam.scene.state.
// Facts (static, tru.exe 6905b046 and the Xbox TU image; workspace docs\Befund-CAM2-1012.md):
//   * the DLC scripts end a scene with "warp Lara" (instance f26) and then gamebase f54(rotationtarget) - the target yaw /
//     pitch of the gameplay camera. PC native 0x7980a0 (cdecl (instance, numArgs, DataValue *args), args[0] = the record)
//     copies the 0x1c-byte record and calls 0x7767e0: camera manager 0xe804f0 (0x5e7770) vf+0x4c (0x5e82f0) with
//     a = record +0x00 only when BYTE +0x18 != 0 (0x776803), b = record +0x0c only when BYTE +0x19 != 0 (0x7767e8).
//     Xbox 0x824a3a70: the same copy (r1+0x50), lbz 0x68(r1) / 0x69(r1) = bytes +0x18 / +0x19 -> r4 / r5.
//   * manager vf+0x4c passes the call on only while the gameplay camera ([mgr+0xb80]) is the current one ([mgr+0x44]),
//     or the current one is the transition camera mgr+0x670 heading for it ([mgr+0x7b0]); else it drops it.
//   * gameplay camera vf+0x7c (0x5fe9f0): a -> yaw tracker +0x1248, b -> pitch tracker +0x1278 (0x609f10: tracker
//     +0x10 = (value + 90) * pi / 180, +0x14 = rate * pi / 180, +0x18 = third word).
//   * the data fault: the converter wrote the record's word +0x18 as an s32 (Xbox bytes 01 01 00 00 -> PC 00 00 01 01):
//     the flags sit at +0x1a / +0x1b, the native applies nothing, the camera keeps the steep angle of the warp. 49 of 49
//     records in the DLC trees (CAM2 tool tmp_cam2_rotflags.py against the dlc: Xbox originals). In 3 scripts (6 records)
//     the yaw word +0x00 also went through the symbol map (Xbox f32 35.0 / -35.0 / -170.0 -> PC 0x000043ec / 0x0000c3ec /
//     0x0000c50a, denormals no angle can be). Every other word of the 49 records equals the Xbox value.
// Repair = variant A2 of the finding: the script memory is never written; the hook calls the native with a COPY in Xbox
// order (+0x18 = old +0x1b, +0x19 = old +0x1a, padding 0; the three yaw words back to the Xbox floats). The real fix is
// the data (variant A, pipeline step); with fixed data the record is already in Xbox order and the copy is not made.
// Writes: the first 5 bytes of 0x7980a0 (jmp to the hook, the original 5 bytes in a trampoline), placed on the game
// thread at the first game frame after the byte checks, put back at the unload when they are still ours.
// Second sub-module (CAM5, TruMenu 0.23.68):
//   Path - own camera paths on the photo mode's FreeCamera: campath.key / list / del / clear / save / load / play / stop /
//          orbit, [CamPath] Log / EaseMs (section "sub-module Path" below). 0.23.77 (CAM6): campath.spiral (a helix
//          around Lara / an intro / a point, keys relative to a moving target), shake per key (campath.key ... shake,
//          campath.shake), campath.play ... world (the world runs). 0.23.78 (MRB1): campath.spiral ... fade <s> (the
//          shake fades out over the last s seconds) / from <deg> (fixed start bearing) - module MachineRoom's camera.
// Third sub-module (CAM6, TruMenu 0.23.77):
//   Rides - the game's own camera rides (reveal_object 3586 with an autosplinecamera): [CamRides] SkipRides /
//           cam.skiprides ends a ride at once through the game's own end path, cam.rides lists the loaded rides
//           (section "sub-module Rides" below).
#include "TruMenu_Module.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <float.h>
#include <math.h>

namespace trumenu {
namespace {

const DWORD kCeF54 = 0x007980a0;             // gamebase f54 native (binder 0x7b46fa: push 0x7980a0, push 0x36)
const DWORD kCeMgr = 0x00e804f0;             // camera manager (0x5e7770: mov eax, 0xe804f0)
const DWORD kCePlayCam = kCeMgr + 0xb80;     // the gameplay camera
const DWORD kCeCurCam = kCeMgr + 0x44;       // the current camera
const DWORD kCeTrans = kCeMgr + 0x670;       // the transition camera (inside the manager)
const DWORD kCeTransTo = kCeMgr + 0x7b0;     // ... the camera it heads for
const DWORD kCeYawTrack = 0x1248, kCePitchTrack = 0x1278;   // trackers in the gameplay camera (0x5fe9f0)
const BYTE kCeOrig[5] = {0x8b, 0x44, 0x24, 0x0c, 0x56};    // mov eax,[esp+0xc]; push esi

struct CeCheck { DWORD at; const char *hex; };
const CeCheck kCeChecks[] = {                // read on tools/pe_bytes_check.py data/pc/tru.exe (CAM2b: 11 ok)
    {0x007980a0, "8b44240c 56 8b30 85f6 57 7418 83ec1c 8bfc b907000000 f3a5"},   // f54: args[0] = record, 7 words copied
    {0x007980bf, "e81ce7fdff 5f 5e c3"},                                         // ... call 0x7767e0, plain ret (cdecl)
    {0x007767e0, "56 6a00 e8880fe7ff 8a4c2425"},                                 // manager 0x5e7770, pitch flag +0x19
    {0x00776803, "8a4c2424"},                                                    // yaw flag +0x18
    {0x00776813, "c21c00"},                                                      // the record by value (0x1c bytes)
    {0x005e7770, "b8f004e800 c3"},                                               // the manager is 0xe804f0
    {0x005e82f0, "8b91800b0000 8b4144 3bc2 7414 56 8db170060000 3bc6 5e 7511 3991b0070000 7509"},   // current test
    {0x005fe9f0, "8b442404 85c0 56 8bf1 740c 50 8d8e48120000"},                  // gameplay vf+0x7c: yaw tracker
    {0x005fea10, "8d8e78120000"},                                                // ... pitch tracker
    {0x00609f7c, "d902 dc05a0148400"},                                           // tracker target = value + 90
    {0x00609f96, "d918 d84a04 d95804"},                                          // ... +0x10 target, +0x14 rate
};

// the yaw words the symbol map wrote (PC word -> Xbox f32), tmp_cam2_rotflags.py on the 2026-12-06 install
struct CeYaw { DWORD pc, xbox; };
const CeYaw kCeYawMap[] = {
    {0x000043ec, 0x420c0000},                // 35.0   script 25724 (ceremony room, halls, treasure room)
    {0x0000c3ec, 0xc20c0000},                // -35.0  script 22892 (dlc2_machine_room)
    {0x0000c50a, 0xc32a0000},                // -170.0 script 24707 (dlc_level2_start, dlc_yggdrasil_hall01)
};

// the records of the DLC trees in Xbox order (same tool) - for the log only: which script the record is, by content
struct CeKnown { float f[6]; BYTE yaw, pitch; const char *what; };
const CeKnown kCeKnown[] = {
    {{0, 2000, 0, 10, 2000, 0}, 1, 1, "script 23175 dlc_level1_start (DLC 1 intro end)"},
    {{0, 50000, 0, 0, 0, 0}, 1, 0, "script 23212 dlc_dungeon"},
    {{0, 50000, 0.001f, 0, 50000, 0.001f}, 1, 1, "script 25757 (ceremony dispatcher: ceremony room, halls, treasure room)"},
    {{35, 2000, 0, 0, 0, 0}, 1, 0, "script 25724 (ceremony room, halls, treasure room)"},
    {{-35, 500, 0, 0, 0, 0}, 1, 0, "script 22892 dlc2_machine_room"},
    {{-170, 3000, 0, 0, 3000, 0}, 1, 1, "script 24707 dlc_level2_start / dlc_yggdrasil_hall01"},
    {{0, 5000, 0.1f, 0, 5000, 0.1f}, 1, 1, "script 26809 / 22681 / 22865 (ceremony, goo room, yggdrasil end / hall02)"},
    {{0, 5000, 0, 0, 5000, 0}, 1, 1, "script 26417 (ceremony room, halls, treasure room)"},
    {{0, 0, 0, 0, 0, 0}, 1, 0, "script 22894 / 22887 (goo / machine units)"},
    {{0, 500, 0, 20, 500, 0}, 1, 1, "script 22893 (goo / machine units)"},
    {{0, 0, 0, 90, 500, 500}, 0, 1, "script 26527 - 26529 dlc2_machine_room"},
};

typedef DWORD(__cdecl *CeF54Fn)(DWORD instance, DWORD numArgs, DWORD *args);
CeF54Fn g_ceOrig = nullptr;
BYTE g_ceJmp[5] = {};                         // our 5 bytes at 0x7980a0 (the unload compares them)
bool g_ceOk = false, g_ceHooked = false, g_ceFailed = false, g_ceTried = false;
volatile LONG g_ceLog = 0, g_ceRepair = 0;   // 0.23.67 (BCS1): [CamScene] Log default 0
volatile LONG g_ceCalls = 0, g_ceSwapped = 0, g_ceRepaired = 0, g_ceDropped = 0;
char g_ceWhy[96] = "not started";
char g_ceLast[160] = "none yet";              // the last record (cam.scene.state)

// the pending "30 frames later" line (game thread only)
LONG g_ceLaterFrame = 0, g_ceLaterCall = 0;
DWORD g_ceLaterCam = 0;

bool CeGameplayCurrent(DWORD *play) {
    DWORD cur = 0, to = 0;
    *play = 0;
    if (!ReadDword(kCePlayCam, play) || !*play || !ReadDword(kCeCurCam, &cur)) return false;
    if (cur == *play) return true;
    if (cur != kCeTrans) return false;
    return ReadDword(kCeTransTo, &to) && to == *play;
}

bool CeTracker(DWORD play, DWORD off, float *target, float *rate) {
    DWORD t = 0, r = 0;
    if (!play || !ReadDword(play + off + 0x10, &t) || !ReadDword(play + off + 0x14, &r)) return false;
    memcpy(target, &t, 4);
    memcpy(rate, &r, 4);
    const float k = 57.29578f;
    *target = *target * k - 90.0f;           // 0x609f7c: stored as (value + 90) * pi / 180
    *rate *= k;
    return true;
}

void CeTrackText(DWORD play, char *o, size_t n) {
    float yaw = 0, yawRate = 0, pitch = 0, pitchRate = 0;
    if (!CeTracker(play, kCeYawTrack, &yaw, &yawRate) || !CeTracker(play, kCePitchTrack, &pitch, &pitchRate)) {
        Out(o, n, "trackers not read");
        return;
    }
    Out(o, n, "yaw target %.1f rate %g, pitch target %.1f rate %g", yaw, yawRate, pitch, pitchRate);
}

// the Xbox order of a record: flags back from the s32 swap, known yaw words back to the Xbox floats
struct CeView { BYTE rec[0x1c]; bool swapped, yawMapped; };
CeView CeXboxView(const BYTE *raw) {
    CeView v = {};
    memcpy(v.rec, raw, sizeof(v.rec));
    if (!raw[0x18] && !raw[0x19] && (raw[0x1a] || raw[0x1b])) {
        v.rec[0x18] = raw[0x1b];
        v.rec[0x19] = raw[0x1a];
        v.rec[0x1a] = v.rec[0x1b] = 0;
        v.swapped = true;
    }
    DWORD yaw = 0;
    memcpy(&yaw, raw, 4);
    for (const CeYaw &m : kCeYawMap) {
        if (yaw != m.pc) continue;
        memcpy(v.rec, &m.xbox, 4);
        v.yawMapped = true;
    }
    return v;
}

bool CeNear(float a, float b) { return fabsf(a - b) <= 1.0e-6f + 1.0e-4f * fabsf(b); }

const char *CeWhich(const CeView &v) {
    float f[6];
    memcpy(f, v.rec, sizeof(f));
    for (const CeKnown &k : kCeKnown) {
        if (k.yaw != (v.rec[0x18] ? 1 : 0) || k.pitch != (v.rec[0x19] ? 1 : 0)) continue;
        bool same = true;
        for (int i = 0; i < 6 && same; ++i) same = CeNear(f[i], k.f[i]);
        if (same) return k.what;
    }
    return "not one of the 11 known DLC records";
}

const char *CeOrderText(const CeView &v, bool repaired) {
    if (!v.swapped && !v.yawMapped) return "Xbox order";
    if (repaired) return "converter order - repaired copy used (Repair 1)";
    return "converter order - the game applies nothing (Repair 0)";
}

DWORD CeCallOriginal(DWORD instance, DWORD numArgs, DWORD *args, const CeView &v, bool repair) {
    if (!repair) return g_ceOrig(instance, numArgs, args);
    BYTE copy[0x1c];
    memcpy(copy, v.rec, sizeof(copy));
    DWORD fake[1] = {reinterpret_cast<DWORD>(copy)};   // the native reads args[0] only and copies the 7 words at once
    InterlockedIncrement(&g_ceRepaired);
    return g_ceOrig(instance, numArgs, fake);
}

void CeLogCall(LONG call, DWORD instance, DWORD src, const BYTE *raw, const CeView &v, bool repaired, bool current,
               const char *camBefore, const char *before, DWORD play) {
    char unit[48] = "", after[128] = "";
    float lara[3] = {}, f[6] = {};
    CurrentUnit(unit, sizeof(unit));
    TmLaraPos(lara);
    CeTrackText(play, after, sizeof(after));
    memcpy(f, v.rec, sizeof(f));
    Log(1, "[CamScene] f54 #%ld: unit %s, instance 0x%08lx, record 0x%08lx = %s; raw +0x18..+0x1b %02x %02x %02x %02x (%s); "
        "target yaw %g (rate %g, on %d), pitch %g (rate %g, on %d); gameplay camera %s; Lara %.0f %.0f %.0f; before: %s; "
        "trackers before: %s; after: %s", call, unit[0] ? unit : "-", instance, src, CeWhich(v), raw[0x18], raw[0x19],
        raw[0x1a], raw[0x1b], CeOrderText(v, repaired), f[0], f[1], v.rec[0x18] ? 1 : 0, f[3], f[4], v.rec[0x19] ? 1 : 0,
        current ? "current" : "NOT current (the game drops the call)", lara[0], lara[1], lara[2], camBefore, before, after);
    g_ceLaterCam = play;
    g_ceLaterCall = call;
    g_ceLaterFrame = g_dpFrame + 30;
}

DWORD __cdecl CeF54Hook(DWORD instance, DWORD numArgs, DWORD *args) {
    const LONG call = InterlockedIncrement(&g_ceCalls);
    DWORD src = 0, play = 0;
    BYTE raw[0x1c] = {};
    bool haveRec = args && ReadDword(reinterpret_cast<DWORD>(args), &src) && src;
    for (int i = 0; haveRec && i < 7; ++i) haveRec = ReadDword(src + 4 * i, reinterpret_cast<DWORD *>(raw + 4 * i));
    if (!haveRec) {
        if (g_ceLog) Log(1, "[CamScene] f54 #%ld: no readable record (args 0x%08lx) - passed on unchanged", call,
                         reinterpret_cast<DWORD>(args));
        return g_ceOrig(instance, numArgs, args);
    }
    const CeView v = CeXboxView(raw);
    if (v.swapped || v.yawMapped) InterlockedIncrement(&g_ceSwapped);
    const bool current = CeGameplayCurrent(&play);
    if (!current) InterlockedIncrement(&g_ceDropped);
    const bool repair = g_ceRepair && (v.swapped || v.yawMapped);
    Out(g_ceLast, sizeof(g_ceLast), "#%ld %02x %02x %02x %02x, %s, camera %s", call, raw[0x18], raw[0x19], raw[0x1a],
        raw[0x1b], repair ? "repaired" : (v.swapped || v.yawMapped) ? "converter order" : "Xbox order",
        current ? "current" : "not current");
    char camBefore[200] = "", before[128] = "";
    if (g_ceLog) {
        TmCamText(camBefore, sizeof(camBefore));
        CeTrackText(play, before, sizeof(before));
    }
    const DWORD result = CeCallOriginal(instance, numArgs, args, v, repair);
    if (g_ceLog) CeLogCall(call, instance, src, raw, v, repair, current, camBefore, before, play);
    return result;
}

void CeLaterTick() {
    if (!g_ceLaterFrame || g_dpFrame < g_ceLaterFrame) return;
    g_ceLaterFrame = 0;
    char cam[200] = "", t[128] = "";
    float lara[3] = {};
    TmLaraPos(lara);
    TmCamText(cam, sizeof(cam));
    CeTrackText(g_ceLaterCam, t, sizeof(t));
    Log(1, "[CamScene] f54 #%ld, 30 frames later: Lara %.0f %.0f %.0f; %s; trackers: %s", g_ceLaterCall, lara[0], lara[1],
        lara[2], cam, t);
}

void CeInstall() {
    BYTE now[5] = {};
    for (int i = 0; i < 5; ++i)
        if (!ReadByte(kCeF54 + i, &now[i])) now[i] = 0;
    if (memcmp(now, kCeOrig, 5) != 0) {
        Out(g_ceWhy, sizeof(g_ceWhy), "0x7980a0 already changed (%02x %02x %02x %02x %02x)", now[0], now[1], now[2], now[3],
            now[4]);
        g_ceFailed = true;
        return;
    }
    BYTE *t = static_cast<BYTE *>(VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!t) {
        Out(g_ceWhy, sizeof(g_ceWhy), "no trampoline memory");
        g_ceFailed = true;
        return;
    }
    memcpy(t, kCeOrig, 5);
    t[5] = 0xe9;
    const DWORD back = (kCeF54 + 5) - (reinterpret_cast<DWORD>(t) + 10);
    memcpy(t + 6, &back, 4);
    FlushInstructionCache(GetCurrentProcess(), t, 16);
    g_ceOrig = reinterpret_cast<CeF54Fn>(t);
    g_ceJmp[0] = 0xe9;
    const DWORD rel = reinterpret_cast<DWORD>(&CeF54Hook) - (kCeF54 + 5);
    memcpy(g_ceJmp + 1, &rel, 4);
    g_ceHooked = WriteBytes(kCeF54, g_ceJmp, 5);
    g_ceFailed = !g_ceHooked;
    Out(g_ceWhy, sizeof(g_ceWhy), "%s", g_ceHooked ? "hooked" : "write at 0x7980a0 failed");
}

// ---- module callbacks ----
void CeReadOptions(const char *ini) {
    InterlockedExchange(&g_ceLog, OptInt(ini, "CamScene", "Log") ? 1 : 0);
    InterlockedExchange(&g_ceRepair, OptInt(ini, "CamScene", "Repair") ? 1 : 0);
}

void CeStart() {
    for (const CeCheck &c : kCeChecks) {
        if (HexBytesAt(c.at, c.hex)) continue;
        Out(g_ceWhy, sizeof(g_ceWhy), "byte check 0x%08lx failed", c.at);
        g_ceFailed = true;
        Log(0, "0.23.47 module Camera: [CamScene] %s - sub-module SceneEnd off, gamebase f54 left alone", g_ceWhy);
        return;
    }
    g_ceOk = true;
    Out(g_ceWhy, sizeof(g_ceWhy), "%d byte checks ok, hook on the first game frame",
        static_cast<int>(_countof(kCeChecks)));
    Log(1, "0.23.47 module Camera: SceneEnd %s; [CamScene] Log %ld, Repair %ld", g_ceWhy, g_ceLog, g_ceRepair);
}

void CeTick() {                              // game thread, once per game frame (as AwTick 0.22.9 places its detour)
    if (g_ceOk && !g_ceTried) {
        g_ceTried = true;
        CeInstall();
        Log(g_ceHooked ? 1 : 0, "0.23.47 module Camera: [CamScene] gamebase f54 0x7980a0 %s; Log %ld, Repair %ld", g_ceWhy,
            g_ceLog, g_ceRepair);
    }
    if (g_ceHooked) CeLaterTick();
}

void CeShutdown() {                          // DLL unload: the original 5 bytes back while the jmp is still ours
    if (!g_ceHooked) return;
    BYTE now[5] = {};
    for (int i = 0; i < 5; ++i)
        if (!ReadByte(kCeF54 + i, &now[i])) now[i] = 0;
    if (memcmp(now, g_ceJmp, 5) == 0) WriteBytes(kCeF54, kCeOrig, 5);
    g_ceHooked = false;
}

bool CeItemWhy(const char *id, char *why, size_t n) {
    (void)id;
    if (!g_ceFailed) return false;
    Out(why, n, "SceneEnd: %s", g_ceWhy);
    return true;
}

void CeModuleState(char *o, size_t n) {
    Out(o, n, "SceneEnd %s (f54 calls %ld, in converter order %ld, repaired %ld, gameplay camera not current %ld; Log %ld, "
        "Repair %ld; last %s)", g_ceWhy, g_ceCalls, g_ceSwapped, g_ceRepaired, g_ceDropped, g_ceLog, g_ceRepair, g_ceLast);
}

void ValCeLog(char *o, size_t n) { Out(o, n, "%ld", g_ceLog); }
void ValCeRepair(char *o, size_t n) { Out(o, n, "%ld", g_ceRepair); }
bool RunCeLog(const char *a, char *o, size_t n) {
    const bool on = BoolArg(a, g_ceLog != 0);
    InterlockedExchange(&g_ceLog, on ? 1 : 0);
    IniKeepInt("CamScene", "Log", on ? 1 : 0);
    Out(o, n, "cam.scene.log %d: %s", on ? 1 : 0, on ? "a [CamScene] line per gamebase f54 call" : "no [CamScene] lines");
    return true;
}
bool RunCeRepair(const char *a, char *o, size_t n) {
    const bool on = BoolArg(a, g_ceRepair != 0);
    InterlockedExchange(&g_ceRepair, on ? 1 : 0);
    IniKeepInt("CamScene", "Repair", on ? 1 : 0);
    Out(o, n, "cam.scene.repair %d: %s", on ? 1 : 0, on ? "f54 gets a copy of the record in Xbox order (the data fix is "
        "the real one)" : "f54 gets the record as converted");
    return true;
}
void ValCeState(char *o, size_t n) { CeModuleState(o, n); }

// ---- sub-module Path (CAM5, TruMenu 0.23.68; workspace docs\Befund-CAM4-1212.md 2.2 / 5 / 5b, Befund-CAM5-1212.md) ----
// Own camera paths on the game's FreeCamera (photo mode, mode 5, 0xe8e9a0). Live 2026-12-12 (CAM4 T1d): photo.on makes
// it current, cam.set's write of +0x90 (position) / +0xe0 (forward row) places it with the right direction sign, the
// right stick does not pan it. Read in tru.exe: the update 0x5f9770 (vtable 0x855e54 +4) adds the stick / mouse step,
// builds the camera from +0x90 / +0xe0 (0x5f97c6 -> 0x5e0970; with +0xd4 set the look-at 0x5f9570 rewrites +0xe0) and at
// its end rewrites the FOV +0xb0 from data (0x5f9847: [eax+0x6c] * [0x843070] -> 0x5f9851) - a FOV written here lasts
// only when PadHook runs between that update and the draw (live CAM4 P5: camera.fov 0.6 read back 0.8727 two seconds
// later); the per-second line shows wanted / read.
// A path = up to 64 keys (position, look: free yaw / pitch, on Lara or on an intro's instance with a height, optional FOV,
// seconds from the key before), with Lara's unit and its shift as pos.save keeps them (a saved path fits after a reload).
// campath.play: photo mode on when it is off (the answer says so), then per module tick (PadHook, game thread; PERF3: it
// can run twice per frame at low fps - everything comes from the clock, QueryPerformanceCounter): path time = wall time
// * speed with a soft start / stop ([CamPath] EaseMs), the segment, centripetal Catmull-Rom over the positions, uniform
// Catmull-Rom over yaw (unwrapped) and pitch (clamped +-85 deg), a target look (Lara / an intro) from the current
// position when both keys of the segment share the target; FOV linear only when a key has one. Before every write: the
// FreeCamera is current and has its vtable. Ends with a reason: campath.stop, photo mode left (photo.off or the game's
// own leave), a cutscene, a level change, another player instance, the FreeCamera not current, the end of a path that
// does not loop. view.clean and time.pause stay as the owner set them. One [CamPath] line per start / end, at most one
// per second while it plays ([CamPath] Log). Writes: FreeCamera +0x90, +0xe0 and (FOV keys only) +0xb0 - game data,
// no code. 0.23.69 (TMB2): also per pollTick while the world is paused (CamPollTick), and FOV keys write the camera data
// record the update reads its FOV from (kCpFovChecks, put back at the end).
const DWORD kCpFreeCam = 0x00e8e9a0, kCpFreeCamVt = 0x00855e54;
const CeCheck kCpChecks[] = {                // read on tools/pe_dis.py data/pc/tru.exe 0x5f9770 (CAM5)
    {0x00855e54, "c0365e00 70975f00"},                                       // FreeCamera vtable: +4 update 0x5f9770
    {0x005f97a5, "83bed400000000 8bce 750c"},                                 // free rotation unless +0xd4 (look-at) is set
    {0x005f97c6, "8d8ee0000000 51 8d9690000000 52 8bce e89571feff"},         // camera built from +0x90 / +0xe0
    {0x005f9847, "d9406c 5f dc0d70308400 d99eb0000000"},                     // ... then FOV +0xb0 from data, every update
};
// 0.23.69 (TMB2): FOV keys where they last. The update's FOV source (tools/pe_dis.py 0x5f981b, 0x54df80, 0x5d4080):
// record = [0xc36f28 + id * 4] + 0x10 when that entry is set and its byte +4 is 0 (0x54df80), id = FreeCamera +0xd0, for
// -1 / no record [[0xe7ee50] + 0x134]; FOV = [record + 0x6c] in degrees * pi / 180 (the double at 0x843070). While FOV
// keys drive a path TruMenu writes the wanted degrees into [record + 0x6c] (and +0xb0 as before) and puts the old value
// back when the path ends - after "end of the path" when photo mode is left, so the last key's FOV stays for the shot.
// The record may be camera data the game cameras share (the level's default): never left changed. Checks failed = FOV
// keys write +0xb0 only (0.23.68 behaviour). The getter's head is the game's `mov eax, [id*4 + 0xc36f28]` or, on the
// upstream exe chain, the id guard `dtpg` (jmp 0x1242c00: id >= 0x8000 -> 0, else the same read; kIgChecks in the core):
// CpFovGetterForm accepts exactly these two, the read here stops at 0x8000 as the guard does.
// 0.23.70 (TMF1, TMB2b; live 12.12. 04:25 "FOV byte check 0x0054df80 failed"): the plugin TruDataGuard puts its own jump
// on the first 5 bytes (`e9 rel32` into TruDataGuard.asi, the tail from +5 stays the game's `04 85 28 6f c3 00 ...`;
// TruDataGuard.cpp kLookup / WriteJump) - the third form, the same test as TruShadowPower 0.26 CamSettingsState 2 (target
// in a loaded module named TruDataGuard.asi + the original tail). Its stub answers 0 for implausible records (entry not
// 16-aligned, below 0x10000, loading flag > 1, type > 0x7f) to the FreeCamera's call 0x5f9827 (a "tests for 0" caller),
// so with that form CpTuneRec refuses the same records and picks what the update picks.
const CeCheck kCpFovChecks[] = {
    {0x005f981b, "8b86d0000000 83f8ff 740d 50 e85447f5ff 83c404 85c0 7514 e848a8fdff 8b8034010000 50 e83c47f5ff 83c404"},
    {0x0054df8b, "85c0 740a 80780400 7504 83c010 c3"},                            // the record of an id: +4 = 0, +0x10
    {0x005d4080, "a150eee700 c3"},                                                // [0xe7ee50]
    {0x00843070, "000000a046df913f"},                                             // double pi / 180
};
bool g_cpFovDg = false;                      // 0.23.70: the getter is TruDataGuard's jump (CpTuneRec as its stub)
// 0.23.70: `e9 rel32` at 0x54df80 whose target lies in a loaded module named TruDataGuard.asi, the game's bytes from +5
bool CpFovDataGuardJump(DWORD *target) {
    BYTE op = 0;
    DWORD rel = 0;
    *target = 0;
    if (!ReadByte(0x0054df80, &op) || op != 0xe9 || !ReadDword(0x0054df81, &rel)) return false;
    *target = 0x0054df85 + rel;
    if (!HexBytesAt(0x0054df85, "0485286fc300")) return false;
    HMODULE mod = nullptr;
    char path[MAX_PATH] = "";
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(static_cast<ULONG_PTR>(*target)), &mod) || !mod ||
        !GetModuleFileNameA(mod, path, sizeof(path)))
        return false;
    const char *name = strrchr(path, '\\');
    return _stricmp(name ? name + 1 : path, "TruDataGuard.asi") == 0;
}
const char *CpFovGetterForm() {              // nullptr = none of the three forms
    g_cpFovDg = false;
    if (HexBytesAt(0x0054df80, "8b442404 8b0485286fc300")) return "the game's getter";
    if (HexBytesAt(0x0054df80, "e97b4ccf00") && HexBytesAt(0x01242c00, "8b442404 3d00800000 730c 8b0485286fc300 e974b330ff"))
        return "the upstream id guard dtpg";
    DWORD target = 0;
    if (!CpFovDataGuardJump(&target)) return nullptr;
    g_cpFovDg = true;
    return "TruDataGuard's jump + the game's tail";
}
const DWORD kCpTuneTable = 0x00c36f28, kCpGlobal = 0x00e7ee50;
bool g_cpFovOk = false;
struct CpFov { bool on, held; DWORD id, entry, rec; float orig, last; };
CpFov g_cpFov = {};                           // game thread
const float kCpDeg = 57.29578f, kCpKeySec = 3.0f, kCpLookZ = 100.0f;
// 0.23.77 (CAM6): kCpPoint = a fixed point (CpKey::at, campath.spiral x y z)
enum CpLook { kCpFree = 0, kCpLara, kCpIntro, kCpPoint };
const char *const kCpLookName[] = {"free", "lara", "intro", "point"};
// 0.23.77 (CAM6): the shake of a key (campath.key ... shake <amp> [hz], campath.shake): deterministic wobble from the path
// time on top of the curve - position amp units, yaw / pitch amp * kCpShakeDeg degrees (amp 20 = 1 deg)
const float kCpShakeHz = 6.0f, kCpShakeDeg = 0.05f, kCpShakeMax = 500.0f;
struct CpKey {
    float p[3], facing, pitch, lookZ, fov, sec, shift[3];   // fov in radians (0 = none); sec = seconds from the key before
    int look;
    LONG intro;
    bool shiftOk;
    char label[24], unit[48];
    // 0.23.77 (CAM6): anchor = kCpLara / kCpIntro: p is an offset from the anchor read every tick (x / y from the
    // instance of intro "around" when set, z from the anchor) - a path that follows a moving target (campath.spiral);
    // at = the point of a kCpPoint look; shake / shakeHz = the key's wobble (0 = none)
    int anchor;
    LONG anchorIntro, around;
    float at[3], shake, shakeHz;
};
const int kCpMax = 64;
CpKey g_cpKeys[kCpMax];                       // game thread (every campath item is queued)
int g_cpN = 0;
char g_cpName[40] = "";                       // the path's name (campath.save / .load / .orbit), "" = unsaved
bool g_cpOk = false, g_cpFailed = false, g_cpCoreDone = false, g_cpCoreOk = false;
char g_cpWhy[96] = "not started", g_cpCoreWhy[96] = "not checked yet";
volatile LONG g_cpLog = 1, g_cpEaseMs = 1000;
char g_cpLast[240] = "never played";

struct CpRun {
    bool on, loop;
    int n, segs, lastKey, startKeys;
    CpKey k[kCpMax];                          // the run's keys, positions with the unit shift of now
    float t[kCpMax + 1], total, ease, speed, fovBase, maxGapMs;
    bool fovDriven;
    LONG64 freq, start, prev;
    LONG ticks, pollTicks;                    // pollTicks (0.23.69): the ticks from pollTick (world paused)
    DWORD player, lastLog, instAt, inst[kCpMax];
    char name[40];
    // 0.23.77 (CAM6): a path relative to a moving target (key 1's anchor): read every tick, instances once a second
    bool anchored, anchorSeen;
    float anchorNow[3];
    DWORD anchorInst, aroundInst;
    // 0.23.79 (MRB2): campath.play ... floor <z> - the camera never goes below this world height (clamped, counted)
    bool floorOn;
    float floorZ, floorMaxBelow;
    LONG floorTicks;
};
CpRun g_cpRun = {};
LONG g_cpFrame = -1;                          // 0.23.69 (TMB2): Present number of the last tick (gameTick or pollTick)
DWORD g_cpFrameAt = 0;                        // its GetTickCount

bool CpFinite(const float *v, int n) {
    for (int i = 0; i < n; ++i)
        if (!_finite(v[i])) return false;
    return true;
}
bool CpRead3(DWORD at, float *v) {
    DWORD w[3] = {};
    for (int i = 0; i < 3; ++i)
        if (!ReadDword(at + 4 * i, &w[i])) return false;
    memcpy(v, w, sizeof(w));
    return CpFinite(v, 3);
}
float CpWrap180(float d) {
    d = fmodf(d + 180.0f, 360.0f);
    if (d < 0.0f) d += 360.0f;
    return d - 180.0f;
}
float CpBearing(float x, float y) {          // the overlay's facing: 0 = +y (N), 90 = +x (E)
    const float b = atan2f(x, y) * kCpDeg;
    return b < 0.0f ? b + 360.0f : b;
}
void CpDir(float facing, float pitch, float *d) {   // cam.set's forward row
    const float b = facing / kCpDeg, p = pitch / kCpDeg;
    d[0] = sinf(b) * cosf(p);
    d[1] = cosf(b) * cosf(p);
    d[2] = sinf(p);
}
bool CpAnglesTo(const float *from, const float *to, float *facing, float *pitch) {
    const float dx = to[0] - from[0], dy = to[1] - from[1], dz = to[2] - from[2];
    const float h = sqrtf(dx * dx + dy * dy);
    if (h < 1.0f && fabsf(dz) < 1.0f) return false;
    *facing = CpBearing(dx, dy);
    *pitch = atan2f(dz, h) * kCpDeg;
    return true;
}
float CpDist(const float *a, const float *b) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}
bool CpFreeCamCurrent(DWORD *cur) {
    DWORD vt = 0;
    *cur = 0;
    return ReadDword(kCeCurCam, cur) && *cur == kCpFreeCam && ReadDword(kCpFreeCam, &vt) && vt == kCpFreeCamVt;
}
// the camera for a key: the FreeCamera's own +0x90 / +0xe0 while it is current, else the overlay's camera (FcCamera)
bool CpReadCam(float *p, float *facing, float *pitch, const char **src) {
    DWORD cur = 0;
    float d[3];
    if (CpFreeCamCurrent(&cur) && CpRead3(kCpFreeCam + 0x90, p) && CpRead3(kCpFreeCam + 0xe0, d)) {
        const float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (len > 1.0e-4f) {
            *facing = CpBearing(d[0], d[1]);
            *pitch = asinf(fmaxf(-1.0f, fminf(1.0f, d[2] / len))) * kCpDeg;
            *src = "FreeCamera +0x90 / +0xe0";
            return true;
        }
    }
    *src = "camera matrix (FcCamera)";
    return TmCamRead(p, facing, pitch);
}
// the look target of a key now (Lara + z, an intro's instance + z); inst = the instance the run found (CpRefreshTargets,
// once a second); lookup = walk the instance list when inst is 0 (campath.key only, never per frame)
bool CpTarget(const CpKey &k, DWORD inst, float *t, bool lookup = false) {
    if (k.look == kCpLara) {
        if (!TmLaraPos(t)) return false;
    } else if (k.look == kCpIntro) {
        DWORD intro = 0;
        if (!inst && lookup) inst = TmIntroInst(k.intro);
        if (!inst || !ReadDword(inst + 0x58, &intro) || static_cast<LONG>(intro) != k.intro || !CpRead3(inst + 0x20, t))
            return false;
    } else if (k.look == kCpPoint) {
        memcpy(t, k.at, 12);
    } else {
        return false;
    }
    t[2] += k.lookZ;
    return true;
}
bool CpSameTarget(const CpKey &a, const CpKey &b) {
    if (a.look == kCpFree || a.look != b.look) return false;
    if (a.look == kCpPoint) return !memcmp(a.at, b.at, 12);
    return a.look == kCpLara || a.intro == b.intro;
}
void CpLookText(const CpKey &k, char *o, size_t n) {
    if (k.look == kCpLara) Out(o, n, "lara %+.0f", k.lookZ);
    else if (k.look == kCpIntro) Out(o, n, "intro %ld %+.0f", k.intro, k.lookZ);
    else if (k.look == kCpPoint) Out(o, n, "point %.0f %.0f %.0f %+.0f", k.at[0], k.at[1], k.at[2], k.lookZ);
    else Out(o, n, "free");
}
// 0.23.77 (CAM6): an instance position by intro (inst = the run's cached instance; lookup = walk the list when it is 0)
bool CpIntroPos(LONG intro, DWORD *inst, float *p, bool lookup) {
    DWORD id = 0;
    if (!*inst && lookup) *inst = TmIntroInst(intro);
    return *inst && ReadDword(*inst + 0x58, &id) && static_cast<LONG>(id) == intro && CpRead3(*inst + 0x20, p);
}
// the anchor point now: x / y from the "around" instance when set, else from the anchor; z from the anchor (Lara or an
// intro's instance); false = not readable (the caller keeps its last value)
bool CpAnchorRead(const CpKey &k, DWORD *instA, DWORD *instB, float *a, bool lookup) {
    if (k.anchor == kCpLara) {
        if (!TmLaraPos(a)) return false;
    } else if (k.anchor == kCpIntro) {
        if (!CpIntroPos(k.anchorIntro, instA, a, lookup)) return false;
    } else {
        return false;
    }
    if (!k.around) return true;
    float c[3];
    if (!CpIntroPos(k.around, instB, c, lookup)) return false;
    a[0] = c[0];
    a[1] = c[1];
    return true;
}
void CpAnchorText(const CpKey &k, char *o, size_t n) {
    if (!k.anchor) { Out(o, n, "-"); return; }
    char around[32] = "";
    if (k.around) Out(around, sizeof(around), " around %ld", k.around);
    if (k.anchor == kCpLara) Out(o, n, "lara%s", around);
    else Out(o, n, "intro %ld%s", k.anchorIntro, around);
}
bool CpNumber(const char *s, float *v) {
    char *end = nullptr;
    const double d = strtod(s, &end);
    if (end == s || *end || !_finite(d)) return false;
    *v = static_cast<float>(d);
    return true;
}
int CpSplit(const char *arg, char *buf, size_t bn, char **tok, int max) {
    strncpy_s(buf, bn, arg ? arg : "", _TRUNCATE);
    int k = 0;
    char *context = nullptr;
    for (char *t = strtok_s(buf, " \t", &context); t && k < max; t = strtok_s(nullptr, " \t", &context)) tok[k++] = t;
    return k;
}
void CpCleanName(const char *in, char *o, size_t n) {
    strncpy_s(o, n, in ? in : "", _TRUNCATE);
    for (char *c = o; *c; ++c)
        if (!(isalnum(static_cast<unsigned char>(*c)) || *c == '_' || *c == '-')) *c = '_';
}
float CpPathSeconds() {
    float s = 0.0f;
    for (int i = 1; i < g_cpN; ++i) s += g_cpKeys[i].sec;
    return s;
}
// the byte checks of the module start and, once at the first use, the core's photo-mode / cam.set checks
bool CpNeedOk(char *o, size_t n) {
    if (!g_cpOk) { Out(o, n, "disabled: Path %s", g_cpWhy); return false; }
    if (!g_cpCoreDone) {
        g_cpCoreDone = true;
        g_cpCoreOk = TmFreeCamOk(g_cpCoreWhy, sizeof(g_cpCoreWhy));
        Log(g_cpCoreOk ? 1 : 0, "[CamPath] core checks: %s", g_cpCoreWhy);
    }
    if (!g_cpCoreOk) { Out(o, n, "disabled: %s", g_cpCoreWhy); return false; }
    return true;
}

// ---- the run: clock, segment, curve, look, write (game thread) ----
float CpKnot(const float *a, const float *b) { return fmaxf(sqrtf(CpDist(a, b)), 1.0e-2f); }   // centripetal: |d| ^ 0.5
void CpCatmull(const float *p0, const float *p1, const float *p2, const float *p3, float s, float *out) {
    const float t0 = 0.0f, t1 = t0 + CpKnot(p0, p1), t2 = t1 + CpKnot(p1, p2), t3 = t2 + CpKnot(p2, p3);
    const float t = t1 + (t2 - t1) * s;
    for (int c = 0; c < 3; ++c) {
        const float a1 = ((t1 - t) * p0[c] + (t - t0) * p1[c]) / (t1 - t0);
        const float a2 = ((t2 - t) * p1[c] + (t - t1) * p2[c]) / (t2 - t1);
        const float a3 = ((t3 - t) * p2[c] + (t - t2) * p3[c]) / (t3 - t2);
        const float b1 = ((t2 - t) * a1 + (t - t0) * a2) / (t2 - t0);
        const float b2 = ((t3 - t) * a2 + (t - t1) * a3) / (t3 - t1);
        out[c] = ((t2 - t) * b1 + (t - t1) * b2) / (t2 - t1);
    }
}
float CpCr1(float a0, float a1, float a2, float a3, float s) {   // uniform Catmull-Rom of one value
    const float s2 = s * s, s3 = s2 * s;
    return 0.5f * (2.0f * a1 + (a2 - a0) * s + (2.0f * a0 - 5.0f * a1 + 4.0f * a2 - a3) * s2 +
                   (3.0f * a1 - a0 - 3.0f * a2 + a3) * s3);
}
int CpIdx(const CpRun &r, int i) { return r.loop ? ((i % r.n) + r.n) % r.n : i; }
// a key's world position now (0.23.77: an anchored path adds the anchor of this tick)
void CpKeyPos(const CpRun &r, int j, float *p) {
    for (int c = 0; c < 3; ++c) p[c] = r.k[j].p[c] + (r.anchored ? r.anchorNow[c] : 0.0f);
}
// a key's position; outside an open path the mirrored neighbour (no overshoot at the ends)
void CpPoint(const CpRun &r, int i, float *p) {
    if (r.loop || (i >= 0 && i < r.n)) {
        CpKeyPos(r, CpIdx(r, i), p);
        return;
    }
    const int a = i < 0 ? 0 : r.n - 1, b = i < 0 ? 1 : r.n - 2;
    float pa[3], pb[3];
    CpKeyPos(r, a, pa);
    CpKeyPos(r, b, pb);
    for (int c = 0; c < 3; ++c) p[c] = 2.0f * pa[c] - pb[c];
}
// a key's yaw / pitch now: a target key looks from its own position at the target
void CpKeyAngles(const CpRun &r, int i, float *facing, float *pitch) {
    if (!r.loop) i = i < 0 ? 0 : (i >= r.n ? r.n - 1 : i);
    const int j = CpIdx(r, i);
    const CpKey &k = r.k[j];
    float t[3], p[3];
    *facing = k.facing;
    *pitch = k.pitch;
    CpKeyPos(r, j, p);
    if (CpTarget(k, r.inst[j], t)) CpAnglesTo(p, t, facing, pitch);
}
// 0.23.77 (CAM6): the shake at path time u - a sum of sines per axis with fixed, unrelated frequency ratios and phases
// (the same wobble at every play of the path, no random numbers); position amp units, yaw / pitch amp * kCpShakeDeg
void CpShake(float u, float amp, float hz, float *p, float *facing, float *pitch) {
    const float w = 6.2831853f * hz * u;
    p[0] += amp * (0.6f * sinf(w) + 0.4f * sinf(2.31f * w + 1.3f));
    p[1] += amp * (0.6f * sinf(1.17f * w + 2.1f) + 0.4f * sinf(2.73f * w + 0.4f));
    p[2] += amp * 0.6f * (0.6f * sinf(1.41f * w + 4.2f) + 0.4f * sinf(3.07f * w + 2.9f));
    *facing += amp * kCpShakeDeg * (0.7f * sinf(0.93f * w + 0.7f) + 0.3f * sinf(2.11f * w + 3.3f));
    *pitch += amp * kCpShakeDeg * (0.7f * sinf(1.29f * w + 5.1f) + 0.3f * sinf(2.57f * w + 1.9f));
}
// path time from the run's time: soft start / stop over r.ease path seconds (a loop eases in only); done = past the end
float CpWarp(const CpRun &r, float tau, bool *done) {
    const float e = r.ease, T = r.total;
    *done = false;
    if (r.loop) {
        const float u = e > 0.0f && tau < e ? tau * tau / (2.0f * e) : tau - 0.5f * e;
        return fmodf(fmaxf(u, 0.0f), T);
    }
    const float d = T + e;
    if (tau >= d) { *done = true; return T; }
    if (e <= 0.0f) return fminf(tau, T);
    if (tau < e) return tau * tau / (2.0f * e);
    if (tau <= d - e) return tau - 0.5f * e;
    return T - (d - tau) * (d - tau) / (2.0f * e);
}
struct CpPose { float p[3], facing, pitch, fov; int from, to; float s; };
CpPose CpPoseAt(const CpRun &r, float u) {
    CpPose q = {};
    int i = 0;
    while (i < r.segs - 1 && u >= r.t[i + 1]) ++i;
    const float span = r.t[i + 1] - r.t[i];
    q.s = span > 0.0f ? fmaxf(0.0f, fminf(1.0f, (u - r.t[i]) / span)) : 1.0f;
    q.from = CpIdx(r, i);
    q.to = CpIdx(r, i + 1);
    float p0[3], p1[3], p2[3], p3[3];
    CpPoint(r, i - 1, p0);
    CpPoint(r, i, p1);
    CpPoint(r, i + 1, p2);
    CpPoint(r, i + 2, p3);
    CpCatmull(p0, p1, p2, p3, q.s, q.p);
    float y[4], pt[4];
    for (int k = 0; k < 4; ++k) CpKeyAngles(r, i - 1 + k, &y[k], &pt[k]);
    y[0] = y[1] + CpWrap180(y[0] - y[1]);    // unwrapped: the short way round
    y[2] = y[1] + CpWrap180(y[2] - y[1]);
    y[3] = y[2] + CpWrap180(y[3] - y[2]);
    q.facing = CpCr1(y[0], y[1], y[2], y[3], q.s);
    q.pitch = CpCr1(pt[0], pt[1], pt[2], pt[3], q.s);
    const CpKey &a = r.k[q.from], &b = r.k[q.to];
    if (CpSameTarget(a, b)) {                // one target for the segment: look at it from where the camera is now
        CpKey live = a;
        live.lookZ = a.lookZ + (b.lookZ - a.lookZ) * q.s;
        float t[3];
        if (CpTarget(live, r.inst[q.from], t)) CpAnglesTo(q.p, t, &q.facing, &q.pitch);
    }
    const float amp = a.shake + (b.shake - a.shake) * q.s;   // 0.23.77 (CAM6): shake on top, ramped between the keys
    if (amp > 0.0f) {
        const float ha = a.shakeHz > 0.0f ? a.shakeHz : kCpShakeHz, hb = b.shakeHz > 0.0f ? b.shakeHz : kCpShakeHz;
        CpShake(u, amp, ha + (hb - ha) * q.s, q.p, &q.facing, &q.pitch);
    }
    q.facing = fmodf(q.facing, 360.0f);
    if (q.facing < 0.0f) q.facing += 360.0f;
    q.pitch = fmaxf(-85.0f, fminf(85.0f, q.pitch));
    if (r.fovDriven) {
        const float fa = a.fov > 0.0f ? a.fov : r.fovBase, fb = b.fov > 0.0f ? b.fov : r.fovBase;
        q.fov = fa + (fb - fa) * q.s;
    }
    return q;
}
bool CpWrite(const float *pos, const float *dir, float fov) {   // the cam.set write path (+ FOV when driven)
    bool ok = true;
    __try {
        memcpy(reinterpret_cast<void *>(kCpFreeCam + 0x90), pos, 12);
        memcpy(reinterpret_cast<void *>(kCpFreeCam + 0xe0), dir, 12);
        if (fov > 0.0f) memcpy(reinterpret_cast<void *>(kCpFreeCam + 0xb0), &fov, 4);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        ok = false;
    }
    return ok;
}
float CpFovNow() {
    DWORD w = 0;
    float f = 0.0f;
    if (ReadDword(kCpFreeCam + 0xb0, &w)) memcpy(&f, &w, 4);
    return _finite(f) ? f : 0.0f;
}
// ---- 0.23.69 (TMB2): FOV keys through the camera data record (kCpFovChecks) ----
DWORD CpTuneRec(DWORD id, DWORD *entry) {    // 0x54df80, read only; 0 = no record
    BYTE busy = 1, type = 0;
    *entry = 0;
    if (id >= 0x8000 || !ReadDword(kCpTuneTable + id * 4, entry) || !*entry || !ReadByte(*entry + 4, &busy) || busy) return 0;
    // 0.23.70: TruDataGuard's stub (LookupStub) answers 0 to this "tests for 0" caller for an implausible record
    if (g_cpFovDg && ((*entry & 0x0f) || *entry < 0x10000 || !ReadByte(*entry + 5, &type) || type > 0x7f)) return 0;
    return *entry + 0x10;
}
bool CpFovRecord(DWORD *id, DWORD *entry, DWORD *rec) {   // the update's choice (0x5f981b .. 0x5f9844)
    DWORD gi = 0;
    *rec = 0;
    if (ReadDword(kCpFreeCam + 0xd0, id) && *id != 0xffffffffUL) *rec = CpTuneRec(*id, entry);
    if (!*rec && ReadDword(kCpGlobal, &gi) && gi && ReadDword(gi + 0x134, id)) *rec = CpTuneRec(*id, entry);
    return *rec != 0;
}
bool CpFloatAt(DWORD at, float *v) {
    DWORD w = 0;
    if (!ReadDword(at, &w)) return false;
    memcpy(v, &w, 4);
    return _finite(*v) != 0;
}
bool CpFloatWrite(DWORD at, float v) {
    __try {
        *reinterpret_cast<volatile float *>(at) = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        return false;
    }
}
// the old degrees back - only when the table entry still points at the same record and it holds TruMenu's last value
void CpFovRestore(const char *why, bool log = true) {
    CpFov &f = g_cpFov;
    if (!f.on) return;
    f.on = f.held = false;
    DWORD entry = 0;
    float v = 0.0f;
    const bool same = ReadDword(kCpTuneTable + f.id * 4, &entry) && entry == f.entry && CpFloatAt(f.rec + 0x6c, &v) &&
                      v == f.last;
    const bool put = same && CpFloatWrite(f.rec + 0x6c, f.orig);
    if (!log) return;
    Log(put ? 1 : 0, "[CamPath] FOV: camera data %lu (record 0x%08lx +0x6c) %s %.1f deg (%s)", f.id, f.rec,
        put ? "put back to" : "NOT put back (the record moved or holds another value) - it wanted", f.orig, why);
}
// game thread, every tick of a run with FOV keys: the wanted FOV (radians) into the record in degrees
bool CpFovWrite(float rad) {
    CpFov &f = g_cpFov;
    DWORD id = 0, entry = 0, rec = 0;
    if (!g_cpFovOk || !CpFovRecord(&id, &entry, &rec)) return false;
    if (f.on && rec != f.rec) CpFovRestore("the FreeCamera's camera data changed");
    if (!f.on) {
        // 0.23.70: the getter's form again at the first write of a path (TruDataGuard may have written its jump after
        // the module start) - none of the three forms = +0xb0 only, one line per session
        static bool lostLogged = false;
        if (!CpFovGetterForm()) {
            if (!lostLogged) Log(0, "[CamPath] FOV: 0x0054df80 is no longer one of the three getter forms - FOV keys write "
                                    "FreeCamera +0xb0 only");
            lostLogged = true;
            return false;
        }
        if (!CpFovRecord(&id, &entry, &rec)) return false;   // the record by the form now (CpTuneRec)
        float v = 0.0f;
        if (!CpFloatAt(rec + 0x6c, &v) || !(v > 1.0f && v < 179.0f)) return false;   // no FOV in degrees there
        f.on = true;
        f.held = false;
        f.id = id;
        f.entry = entry;
        f.rec = rec;
        f.orig = f.last = v;
        Log(1, "[CamPath] FOV keys: camera data %lu (record 0x%08lx +0x6c) %.1f deg - written while the path plays, put "
            "back at its end", id, rec, v);
    }
    const float deg = rad * kCpDeg;
    if (!CpFloatWrite(rec + 0x6c, deg)) return false;
    f.last = deg;
    return true;
}
void CpFovHoldTick() {                       // after "end of the path": the last FOV stays until photo mode is left
    if (!g_cpFov.held) return;
    char last[200] = "";
    if (TmPhotoActive(last, sizeof(last))) return;
    CpFovRestore("photo mode left after the end of the path");
}
void CpEnd(const char *reason) {
    CpRun &r = g_cpRun;
    if (!r.on) return;
    LONG64 now = 0;
    QueryPerformanceCounter(reinterpret_cast<LARGE_INTEGER *>(&now));
    const double ms = r.freq ? 1000.0 * static_cast<double>(now - r.start) / static_cast<double>(r.freq) : 0.0;
    r.on = false;
    Out(g_cpLast, sizeof(g_cpLast), "%s: end (%s) after %.0f ms, %ld ticks (%ld while the world stood), max tick gap %.0f "
        "ms, last key %d of %d", r.name, reason, ms, r.ticks, r.pollTicks, r.maxGapMs, r.lastKey + 1, r.startKeys);
    char floorText[120] = "", pool[48];       // 0.23.79 (MRB2): floor clamp count; the instance pool (CRS1)
    if (r.floorOn) Out(floorText, sizeof(floorText), ", floor %.0f: clamped in %ld ticks (at most %.0f u below)", r.floorZ,
                       r.floorTicks, r.floorMaxBelow);
    TmPoolText(pool, sizeof(pool));
    Log(1, "[CamPath] end (%s) after %.0f ms: %ld ticks (%ld while the world stood), max tick gap %.0f ms, last key %d of "
        "%d, path %s%s; %s", reason, ms, r.ticks, r.pollTicks, r.maxGapMs, r.lastKey + 1, r.startKeys, r.name, floorText, pool);
    if (g_cpFov.on && !g_cpFov.held) CpFovRestore(reason);
}
// why the run must end now ("" = it goes on)
bool CpStopWhy(const CpRun &r, char *why, size_t n) {
    char last[200] = "";
    DWORD player = 0, cur = 0;
    why[0] = 0;
    if (!TmPhotoActive(last, sizeof(last))) Out(why, n, "photo mode left: %s", last);
    else if (CinematicNow()) Out(why, n, "a cutscene started");
    else if (TmLevelChange(last, sizeof(last))) Out(why, n, "level change: %s", last);
    else if (!InLevel()) Out(why, n, "not in a level");
    else if (!ReadDword(kPlayerPtr, &player) || player != r.player) Out(why, n, "player instance 0x%08lx -> 0x%08lx",
                                                                        r.player, player);
    else if (!CpFreeCamCurrent(&cur)) Out(why, n, "the FreeCamera is not current (0x%08lx)", cur);
    return why[0] != 0;
}
void CpRefreshTargets(CpRun &r) {             // the intro instances once a second (the list walk is not per frame)
    const DWORD now = GetTickCount();
    if (r.instAt && now - r.instAt < 1000) return;
    r.instAt = now;
    for (int i = 0; i < r.n; ++i) r.inst[i] = r.k[i].look == kCpIntro ? TmIntroInst(r.k[i].intro) : 0;
    if (!r.anchored) return;                  // 0.23.77 (CAM6): the anchor / "around" instances
    r.anchorInst = r.k[0].anchor == kCpIntro ? TmIntroInst(r.k[0].anchorIntro) : 0;
    r.aroundInst = r.k[0].around ? TmIntroInst(r.k[0].around) : 0;
}
// 0.23.77 (CAM6): the anchor of this tick; false = never read yet (the run ends), a later miss keeps the last value
bool CpAnchorTick(CpRun &r) {
    if (!r.anchored) return true;
    float a[3];
    if (CpAnchorRead(r.k[0], &r.anchorInst, &r.aroundInst, a, false) && CpFinite(a, 3)) {
        memcpy(r.anchorNow, a, 12);
        r.anchorSeen = true;
    }
    return r.anchorSeen;
}
void CpSecondLine(const CpRun &r, double el, float u, const CpPose &q) {
    float cam[3] = {}, f = 0.0f, p = 0.0f;
    char camText[120] = "camera not read", fov[64] = "";
    if (TmCamRead(cam, &f, &p))
        Out(camText, sizeof(camText), "camera read %.0f %.0f %.0f facing %.0f pitch %+.0f (%.0f away)", cam[0], cam[1],
            cam[2], f, p, CpDist(cam, q.p));
    float recDeg = 0.0f;                     // 0.23.69: the camera data record's degrees while FOV keys write it
    if (r.fovDriven) Out(fov, sizeof(fov), ", fov wanted %.3f read %.3f%s", q.fov, CpFovNow(), g_cpFov.on &&
                         CpFloatAt(g_cpFov.rec + 0x6c, &recDeg) ? (recDeg == g_cpFov.last ? " (record held)" :
                         " (record changed by the game)") : " (record not written)");
    char anchor[64] = "";                    // 0.23.77 (CAM6): the moving target (e.g. Lara on the rising column)
    if (r.anchored) Out(anchor, sizeof(anchor), "; anchor %.0f %.0f %.0f", r.anchorNow[0], r.anchorNow[1], r.anchorNow[2]);
    Log(1, "[CamPath] %.1f s (path %.2f of %.2f s): key %d -> %d (%.2f), wanted %.0f %.0f %.0f facing %.0f pitch %+.0f%s; %s%s",
        el, u, r.total, q.from + 1, q.to + 1, q.s, q.p[0], q.p[1], q.p[2], q.facing, q.pitch, fov, camText, anchor);
}
// 0.23.79 (MRB2, live 13.12. "goes through the floor"): campath.play ... floor <z> - a pose below z is lifted to z and
// looks again at the segment's target (Lara / an intro / a point) from there; the first clamp of a run gets a line,
// the end line counts the ticks and the deepest point asked for
void CpFloorClamp(CpRun &r, CpPose &q) {
    if (!r.floorOn || !(q.p[2] < r.floorZ)) return;
    const float below = r.floorZ - q.p[2];
    if (!r.floorTicks) Log(1, "[CamPath] floor: the path wants %.0f %.0f %.0f, %.0f u below the floor %.0f - clamped (one line "
                              "per run; the end line counts)", q.p[0], q.p[1], q.p[2], below, r.floorZ);
    ++r.floorTicks;
    if (below > r.floorMaxBelow) r.floorMaxBelow = below;
    q.p[2] = r.floorZ;
    const CpKey &k = r.k[q.from];
    float t[3];
    if (k.look != kCpFree && CpTarget(k, r.inst[q.from], t)) {
        CpAnglesTo(q.p, t, &q.facing, &q.pitch);
        q.pitch = fmaxf(-85.0f, fminf(85.0f, q.pitch));
    }
}
void CpTick() {                              // game thread: gameTick (PadHook, game frame) or pollTick (world paused)
    CpRun &r = g_cpRun;
    if (!r.on) {
        CpFovHoldTick();                     // 0.23.69: one flag while no FOV is held
        return;
    }
    char why[240];
    if (CpStopWhy(r, why, sizeof(why))) { CpEnd(why); return; }
    LONG64 now = 0;
    QueryPerformanceCounter(reinterpret_cast<LARGE_INTEGER *>(&now));
    const float gap = static_cast<float>(1000.0 * static_cast<double>(now - r.prev) / static_cast<double>(r.freq));
    if (r.ticks && gap > r.maxGapMs) r.maxGapMs = gap;
    r.prev = now;
    ++r.ticks;
    CpRefreshTargets(r);
    if (!CpAnchorTick(r)) { CpEnd("the path's anchor (Lara / the intro's instance) is not readable"); return; }
    const double el = static_cast<double>(now - r.start) / static_cast<double>(r.freq);
    bool done = false;
    const float u = CpWarp(r, static_cast<float>(el) * r.speed, &done);
    CpPose q = CpPoseAt(r, u);
    CpFloorClamp(r, q);                      // 0.23.79 (MRB2): never below the floor height
    float dir[3];
    CpDir(q.facing, q.pitch, dir);
    if (!CpFinite(q.p, 3) || !CpFinite(dir, 3)) { CpEnd("the curve gave no finite position"); return; }
    if (!CpWrite(q.p, dir, r.fovDriven ? q.fov : 0.0f)) { CpEnd("write faulted"); return; }
    if (r.fovDriven) CpFovWrite(q.fov);      // 0.23.69 (TMB2): the record the update reads its FOV from
    r.lastKey = q.from;
    const DWORD tick = GetTickCount();
    if (g_cpLog && tick - r.lastLog >= 1000) {
        r.lastLog = tick;
        CpSecondLine(r, el, u, q);
    }
    if (done) {
        r.lastKey = r.n - 1;
        g_cpFov.held = g_cpFov.on;           // 0.23.69: the last key's FOV stays until photo mode is left
        CpEnd("end of the path - the camera stays at the last key (photo.off = back)");
    }
}
// 0.23.69 (TMB2, CAM5b): live 2026-12-12 02:54 campath.play in photo mode with the world paused gave 0 ticks in 13.7 s -
// gameTick runs only when the game clock moves. pollTick runs on every PadHook poll without a clock step, on the game
// thread like gameTick and the FreeCamera update 0x5f9770 (which still runs in the pause: pad.stick moved the camera
// there), so the write needs no lock and the world stays paused (not time.pause 0). One tick per presented frame
// (g_dpFrame; without Present at most every 100 ms) - the game polls several pads per frame (PERF3: no double work).
void CamPollTick() {
    if (!g_cpRun.on && !g_cpFov.held) return;
    const LONG frame = g_dpFrame;
    const DWORD now = GetTickCount();
    if (frame == g_cpFrame && now - g_cpFrameAt < 100) return;
    g_cpFrame = frame;
    g_cpFrameAt = now;
    if (g_cpRun.on) ++g_cpRun.pollTicks;
    CpTick();
}

// ---- the items (all queued: game thread) ----
// 0.23.77 (CAM6): "shake <amp> [hz]" at tok[*i] (the word "shake"); *i ends on the last word used; false = no amplitude
bool CpShakeArgs(char **tok, int t, int *i, float *amp, float *hz) {
    float v = 0.0f;
    if (*i + 1 >= t || !CpNumber(tok[*i + 1], &v) || v < 0.0f || v > kCpShakeMax) return false;
    *amp = v;
    *hz = 0.0f;
    ++*i;
    if (*i + 1 < t && CpNumber(tok[*i + 1], &v) && v >= 0.1f && v <= 30.0f) {
        *hz = v;
        ++*i;
    }
    return true;
}
// 0.23.77 (CAM6): a key added to an anchored path (campath.spiral) becomes an offset from the anchor now
bool CpKeyToAnchor(CpKey *k, char *o, size_t n) {
    const CpKey &first = g_cpKeys[0];
    DWORD ia = 0, ib = 0;
    float a[3];
    if (!CpAnchorRead(first, &ia, &ib, a, true)) {
        Out(o, n, "refused: the path follows a target that is not readable now (campath.clear starts a free path)");
        return false;
    }
    for (int c = 0; c < 3; ++c) k->p[c] -= a[c];
    k->anchor = first.anchor;
    k->anchorIntro = first.anchorIntro;
    k->around = first.around;
    k->shiftOk = false;                      // an offset needs no unit shift
    return true;
}
bool RunCpKey(const char *arg, char *o, size_t n) {
    if (!CpNeedOk(o, n)) return false;
    if (g_cpN >= kCpMax) { Out(o, n, "refused: %d keys already (campath.del / campath.clear)", kCpMax); return false; }
    char buf[200], *tok[16];
    const int t = CpSplit(arg, buf, sizeof(buf), tok, 16);
    CpKey k = {};
    k.sec = kCpKeySec;
    k.lookZ = kCpLookZ;
    bool secSet = false;
    float v = 0.0f;
    for (int i = 0; i < t; ++i) {
        if (!_stricmp(tok[i], "free")) {
            k.look = kCpFree;
        } else if (!_stricmp(tok[i], "lara")) {
            k.look = kCpLara;
            if (i + 1 < t && CpNumber(tok[i + 1], &v)) { k.lookZ = v; ++i; }
        } else if (!_stricmp(tok[i], "intro") && i + 1 < t && CpNumber(tok[i + 1], &v) && v > 0.0f) {
            k.look = kCpIntro;
            k.intro = static_cast<LONG>(v);
            ++i;
            if (i + 1 < t && CpNumber(tok[i + 1], &v)) { k.lookZ = v; ++i; }
        } else if (!_stricmp(tok[i], "fov") && i + 1 < t && CpNumber(tok[i + 1], &v) && v >= 5.0f && v <= 150.0f) {
            k.fov = v / kCpDeg;
            ++i;
        } else if (!_stricmp(tok[i], "shake") && i + 1 < t && CpShakeArgs(tok, t, &i, &k.shake, &k.shakeHz)) {
            // 0.23.77 (CAM6): shake <amp> [hz] (the hz right after the amp)
        } else if (!secSet && CpNumber(tok[i], &v) && v >= 0.05f && v <= 600.0f) {
            k.sec = v;
            secSet = true;
        } else if (!k.label[0] && !CpNumber(tok[i], &v)) {
            CpCleanName(tok[i], k.label, sizeof(k.label));
        } else {
            Out(o, n, "usage: campath.key [seconds 0.05 .. 600] [name] [free | lara [z] | intro <id> [z]] [fov <deg 5 .. 150>] "
                "[shake <amp 0 .. %.0f> [hz]] (at '%s')", kCpShakeMax, tok[i]);
            return false;
        }
    }
    const char *src = "";
    if (!CpReadCam(k.p, &k.facing, &k.pitch, &src)) { Out(o, n, "refused: the camera is not readable"); return false; }
    if (k.look != kCpFree) {
        float target[3];
        if (!CpTarget(k, 0, target, true)) {
            Out(o, n, "refused: %s not found now", k.look == kCpLara ? "Lara" : "the intro's instance");
            return false;
        }
        CpAnglesTo(k.p, target, &k.facing, &k.pitch);
    }
    TmLaraUnit(k.unit, sizeof(k.unit));
    k.shiftOk = TmUnitShift(k.unit, k.shift);
    if (g_cpN && g_cpKeys[0].anchor && !CpKeyToAnchor(&k, o, n)) return false;   // 0.23.77: an anchored path stays one
    if (g_cpRun.on) CpEnd("keys changed (campath.key)");
    g_cpKeys[g_cpN++] = k;
    char look[48];
    CpLookText(k, look, sizeof(look));
    char fov[24] = "-";
    if (k.fov > 0.0f) Out(fov, sizeof(fov), "%.0f deg", k.fov * kCpDeg);
    char anchor[48];
    CpAnchorText(k, anchor, sizeof(anchor));
    Log(1, "[CamPath] key %d%s%s: %.1f %.1f %.1f%s facing %.1f pitch %.1f (%s), look %s, %.2f s after the key before, fov %s, "
        "shake %.0f (%.1f Hz), anchor %s, unit %s%s", g_cpN, k.label[0] ? " " : "", k.label, k.p[0], k.p[1], k.p[2],
        k.anchor ? " (offset)" : "", k.facing, k.pitch, src, look, k.sec, fov, k.shake, k.shakeHz > 0.0f ? k.shakeHz :
        kCpShakeHz, anchor, k.unit[0] ? k.unit : "-", k.shiftOk || k.anchor ? "" : " (shift not read)");
    char when[32] = "first key";
    if (g_cpN > 1) Out(when, sizeof(when), "%.2f s after key %d", k.sec, g_cpN - 1);
    Out(o, n, "campath.key %d%s%s: %.0f %.0f %.0f facing %.0f pitch %+.0f (%s), look %s, %s, fov %s; path %d keys, %.1f s "
        "(campath.play)", g_cpN, k.label[0] ? " " : "", k.label, k.p[0], k.p[1], k.p[2], k.facing, k.pitch, src, look,
        when, fov, g_cpN, CpPathSeconds());
    return true;
}
void CpListText(char *o, size_t n) {
    Out(o, n, "%d key(s), %.1f s%s%s%s", g_cpN, CpPathSeconds(), g_cpName[0] ? ", path " : "", g_cpName,
        g_cpN ? ":" : " (campath.key)");
    for (int i = 0; i < g_cpN; ++i) {
        const CpKey &k = g_cpKeys[i];
        char look[48], fov[24] = "", shake[24] = "", part[220];
        CpLookText(k, look, sizeof(look));
        if (k.fov > 0.0f) Out(fov, sizeof(fov), " fov %.0f", k.fov * kCpDeg);
        if (k.shake > 0.0f) Out(shake, sizeof(shake), " shake %.0f", k.shake);   // 0.23.77 (CAM6)
        Out(part, sizeof(part), " %d%s%s %s%.0f %.0f %.0f f%.0f p%+.0f %s%s%s +%.1fs;", i + 1, k.label[0] ? " " : "", k.label,
            k.anchor ? "rel " : "", k.p[0], k.p[1], k.p[2], k.facing, k.pitch, look, fov, shake, i ? k.sec : 0.0f);
        strncat_s(o, n, part, _TRUNCATE);
    }
}
void ValCpList(char *o, size_t n) { CpListText(o, n); }
bool RunCpList(const char *, char *o, size_t n) {
    CpListText(o, n);
    return true;
}
bool RunCpClear(const char *, char *o, size_t n) {
    if (g_cpRun.on) CpEnd("keys changed (campath.clear)");
    const int had = g_cpN;
    g_cpN = 0;
    g_cpName[0] = 0;
    Log(1, "[CamPath] clear: %d key(s) dropped", had);
    Out(o, n, "campath.clear: %d key(s) dropped", had);
    return true;
}
bool RunCpDel(const char *arg, char *o, size_t n) {
    char a[16] = "";
    strncpy_s(a, sizeof(a), arg ? arg : "", _TRUNCATE);
    float v = 0.0f;
    int k = 0;
    if (!_stricmp(a, "last")) k = g_cpN;
    else if (CpNumber(a, &v)) k = static_cast<int>(v);
    if (k < 1 || k > g_cpN) { Out(o, n, "usage: campath.del <1 .. %d | last>", g_cpN); return false; }
    if (g_cpRun.on) CpEnd("keys changed (campath.del)");
    for (int i = k; i < g_cpN; ++i) g_cpKeys[i - 1] = g_cpKeys[i];
    --g_cpN;
    Out(o, n, "campath.del %d: %d key(s) left, %.1f s", k, g_cpN, CpPathSeconds());
    return true;
}
void CpFile(char *o, size_t n) { TmGameFile("TruMenu.campaths.txt", o, n); }
// name|key|unit|x y z|facing pitch|look|intro|lookz|fov|sec|shift x y z|label (one line per key)
// 0.23.77 (CAM6): two more fields (older lines without them load as before): anchor (- / lara / intro, its intro, the
// "around" intro, the point of a "point" look) and shake (amplitude, Hz; 0 = none / the default 6 Hz)
const char kCpHeader[] = "# TruMenu camera paths (0.23.68 campath.save, 0.23.77 anchor + shake): name|key|unit|x y z|facing "
                         "pitch|look free/lara/intro/point|intro|look z|fov rad (0 = none)|seconds from the key before|unit "
                         "shift P|label|anchor -/lara/intro, its intro, around intro, point x y z|shake amp hz\n";
bool CpLineName(const char *line, const char *name) {
    const char *bar = strchr(line, '|');
    const size_t len = strlen(name);
    return bar && static_cast<size_t>(bar - line) == len && !_strnicmp(line, name, len);
}
bool RunCpSave(const char *arg, char *o, size_t n) {
    char name[40];
    CpCleanName(arg, name, sizeof(name));
    if (!name[0]) { Out(o, n, "usage: campath.save <name> (file TruMenu.campaths.txt next to tru.exe)"); return false; }
    if (!g_cpN) { Out(o, n, "refused: no keys (campath.key)"); return false; }
    char path[MAX_PATH], tmp[MAX_PATH + 8];
    CpFile(path, sizeof(path));
    Out(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *out = nullptr, *in = nullptr;
    if (fopen_s(&out, tmp, "w") || !out) { Out(o, n, "cannot write %s", tmp); return false; }
    fputs(kCpHeader, out);
    int kept = 0, replaced = 0;
    if (!fopen_s(&in, path, "r") && in) {     // the other paths stay, an older path of this name goes
        char line[600];
        while (fgets(line, sizeof(line), in)) {
            if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
            if (CpLineName(line, name)) { ++replaced; continue; }
            fputs(line, out);
            ++kept;
        }
        fclose(in);
    }
    for (int i = 0; i < g_cpN; ++i) {
        const CpKey &k = g_cpKeys[i];
        fprintf(out, "%s|%d|%s|%.2f %.2f %.2f|%.3f %.3f|%s|%ld|%.1f|%.4f|%.3f|%.3f %.3f %.3f|%s|%s %ld %ld %.2f %.2f %.2f|"
                "%.2f %.2f\n", name, i + 1,
                k.unit[0] ? k.unit : "-", k.p[0], k.p[1], k.p[2], k.facing, k.pitch, kCpLookName[k.look], k.intro, k.lookZ,
                k.fov, k.sec, k.shiftOk ? k.shift[0] : 0.0f, k.shiftOk ? k.shift[1] : 0.0f, k.shiftOk ? k.shift[2] : 0.0f,
                k.label[0] ? k.label : "-", k.anchor == kCpLara ? "lara" : k.anchor == kCpIntro ? "intro" : "-",
                k.anchorIntro, k.around, k.at[0], k.at[1], k.at[2], k.shake, k.shakeHz);
    }
    const bool ok = fclose(out) == 0 && MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;
    if (!ok) { Out(o, n, "cannot replace %s (error %lu)", path, GetLastError()); return false; }
    strncpy_s(g_cpName, sizeof(g_cpName), name, _TRUNCATE);
    Log(1, "[CamPath] save %s: %d keys, %.1f s -> %s (%d other lines kept, %d old lines of this name replaced)", name, g_cpN,
        CpPathSeconds(), path, kept, replaced);
    Out(o, n, "campath.save %s: %d keys, %.1f s (TruMenu.campaths.txt%s)", name, g_cpN, CpPathSeconds(),
        replaced ? ", the older path of this name replaced" : "");
    return true;
}
// 0.23.77 (CAM6): the anchor and shake fields (13, 14) when the line has them
void CpParseExtra(char **f, int c, CpKey *k) {
    if (c >= 13) {
        char kind[12] = "";
        long intro = 0, around = 0;
        float a[3] = {};
        if (sscanf_s(f[12], "%11s %ld %ld %f %f %f", kind, static_cast<unsigned>(sizeof(kind)), &intro, &around, &a[0], &a[1],
                     &a[2]) == 6 && CpFinite(a, 3)) {
            k->anchor = !_stricmp(kind, "lara") ? kCpLara : !_stricmp(kind, "intro") ? kCpIntro : kCpFree;
            k->anchorIntro = intro;
            k->around = around;
            memcpy(k->at, a, 12);
        }
    }
    if (c >= 14) {
        float s[2] = {};
        if (sscanf_s(f[13], "%f %f", &s[0], &s[1]) == 2 && CpFinite(s, 2)) {
            k->shake = fmaxf(0.0f, fminf(kCpShakeMax, s[0]));
            k->shakeHz = s[1] >= 0.1f && s[1] <= 30.0f ? s[1] : 0.0f;
        }
    }
    if (k->anchor) k->shiftOk = false;
}
bool CpParseLine(char *line, CpKey *k) {
    char *context = nullptr, *f[15] = {};
    int c = 0;
    for (char *t = strtok_s(line, "|\r\n", &context); t && c < 15; t = strtok_s(nullptr, "|\r\n", &context)) f[c++] = t;
    if (c < 12) return false;
    memset(k, 0, sizeof(*k));
    float fp[2] = {};
    if (sscanf_s(f[3], "%f %f %f", &k->p[0], &k->p[1], &k->p[2]) != 3 || sscanf_s(f[4], "%f %f", &fp[0], &fp[1]) != 2)
        return false;
    k->facing = fp[0];
    k->pitch = fp[1];
    strncpy_s(k->unit, sizeof(k->unit), strcmp(f[2], "-") ? f[2] : "", _TRUNCATE);
    k->look = !_stricmp(f[5], "lara") ? kCpLara : !_stricmp(f[5], "intro") ? kCpIntro : !_stricmp(f[5], "point") ? kCpPoint :
              kCpFree;
    k->intro = atol(f[6]);
    k->lookZ = static_cast<float>(atof(f[7]));
    k->fov = static_cast<float>(atof(f[8]));
    k->sec = fmaxf(0.05f, static_cast<float>(atof(f[9])));
    k->shiftOk = sscanf_s(f[10], "%f %f %f", &k->shift[0], &k->shift[1], &k->shift[2]) == 3 && k->unit[0];
    if (c >= 12 && strcmp(f[11], "-")) strncpy_s(k->label, sizeof(k->label), f[11], _TRUNCATE);
    CpParseExtra(f, c, k);
    return CpFinite(k->p, 3);
}
bool RunCpLoad(const char *arg, char *o, size_t n) {
    char name[40], path[MAX_PATH];
    CpCleanName(arg, name, sizeof(name));
    if (!name[0]) { Out(o, n, "usage: campath.load <name> (TruMenu.campaths.txt)"); return false; }
    CpFile(path, sizeof(path));
    FILE *in = nullptr;
    if (fopen_s(&in, path, "r") || !in) { Out(o, n, "no file %s (campath.save first)", path); return false; }
    static CpKey loaded[kCpMax];
    int k = 0, bad = 0;
    char line[600];
    while (fgets(line, sizeof(line), in)) {
        if (line[0] == '#' || !CpLineName(line, name)) continue;
        if (k >= kCpMax) break;
        if (CpParseLine(line, &loaded[k])) ++k;
        else ++bad;
    }
    fclose(in);
    if (!k) { Out(o, n, "no path '%s' in TruMenu.campaths.txt%s", name, bad ? " (only unreadable lines)" : ""); return false; }
    if (g_cpRun.on) CpEnd("keys changed (campath.load)");
    memcpy(g_cpKeys, loaded, sizeof(CpKey) * static_cast<size_t>(k));
    g_cpN = k;
    strncpy_s(g_cpName, sizeof(g_cpName), name, _TRUNCATE);
    Log(1, "[CamPath] load %s: %d keys, %.1f s from %s%s", name, k, CpPathSeconds(), path, bad ? " (unreadable lines left out)"
        : "");
    Out(o, n, "campath.load %s: %d keys, %.1f s%s (campath.play)", name, k, CpPathSeconds(),
        bad ? ", unreadable lines left out" : "");
    return true;
}
bool RunCpOrbit(const char *arg, char *o, size_t n) {
    if (!CpNeedOk(o, n)) return false;
    char buf[160], *tok[8];
    const int t = CpSplit(arg, buf, sizeof(buf), tok, 8);
    float v[6] = {0.0f, 0.0f, 0.0f, 0.0f, 360.0f, kCpLookZ};
    bool ok = t >= 4 && t <= 6;
    for (int i = 0; ok && i < t; ++i) ok = CpNumber(tok[i], &v[i]);
    const LONG intro = static_cast<LONG>(v[0]);
    if (!ok || intro <= 0 || v[1] < 10.0f || v[1] > 100000.0f || v[3] < 1.0f || v[3] > 600.0f || fabsf(v[4]) < 10.0f ||
        fabsf(v[4]) > 720.0f) {
        Out(o, n, "usage: campath.orbit <intro> <radius 10 ..> <height> <seconds 1 .. 600> [degrees 360, - = the other way] "
            "[look z %.0f] (replaces the keys)", kCpLookZ);
        return false;
    }
    float c[3];
    char unit[48];
    if (!TmIntroPos(intro, c, unit, sizeof(unit))) { Out(o, n, "refused: no instance with intro %ld", intro); return false; }
    if (!unit[0]) TmLaraUnit(unit, sizeof(unit));
    float cam[3], f = 0.0f, p = 0.0f, a0 = 0.0f;
    if (TmCamRead(cam, &f, &p) && (fabsf(cam[0] - c[0]) > 1.0f || fabsf(cam[1] - c[1]) > 1.0f))
        a0 = CpBearing(cam[0] - c[0], cam[1] - c[1]);   // start where the camera is now, seen from the object
    const int steps = static_cast<int>(fmaxf(4.0f, ceilf(fabsf(v[4]) / 45.0f)));
    if (g_cpRun.on) CpEnd("keys changed (campath.orbit)");
    g_cpN = 0;
    for (int i = 0; i <= steps && g_cpN < kCpMax; ++i) {
        CpKey k = {};
        const float a = (a0 + v[4] * static_cast<float>(i) / static_cast<float>(steps)) / kCpDeg;
        k.p[0] = c[0] + v[1] * sinf(a);
        k.p[1] = c[1] + v[1] * cosf(a);
        k.p[2] = c[2] + v[2];
        k.look = kCpIntro;
        k.intro = intro;
        k.lookZ = v[5];
        k.sec = v[3] / static_cast<float>(steps);
        const float target[3] = {c[0], c[1], c[2] + v[5]};
        CpAnglesTo(k.p, target, &k.facing, &k.pitch);
        strncpy_s(k.unit, sizeof(k.unit), unit, _TRUNCATE);
        k.shiftOk = TmUnitShift(k.unit, k.shift);
        Out(k.label, sizeof(k.label), "orbit%d", i + 1);
        g_cpKeys[g_cpN++] = k;
    }
    Out(g_cpName, sizeof(g_cpName), "orbit%ld", intro);
    Log(1, "[CamPath] orbit %ld: centre %.0f %.0f %.0f (unit %s), radius %.0f, height %+.0f, %.0f deg from %.0f in %.1f s, look "
        "z %+.0f: %d keys", intro, c[0], c[1], c[2], unit[0] ? unit : "-", v[1], v[2], v[4], a0, v[3], v[5], g_cpN);
    Out(o, n, "campath.orbit %ld: %d keys around %.0f %.0f %.0f (radius %.0f, height %+.0f, %.0f deg from %.0f deg, %.1f s, "
        "look z %+.0f) - campath.play [speed] [loop]", intro, g_cpN, c[0], c[1], c[2], v[1], v[2], v[4], a0, v[3], v[5]);
    return true;
}
// ---- 0.23.77 (CAM6): campath.spiral - a helix of keys around a target (workspace docs\Befund-CAM6-1212.md 2) ----
// campath.spiral <lara | intro | x y z> <r0> <r1> <h0> <h1> <turns> <seconds> [fov0 fov1] [look <z>] [around <intro>]
//   [shake <amp> [hz]]: one key per 30 deg (more turns: wider steps, at most 64 keys), radius r0 -> r1, height h0 -> h1
//   above the target, from the angle the camera has now (seen from the centre), every key looking at the target + look z
//   (Lara / an intro: 100, a point: 0). Lara / an intro = the keys are offsets from the target, read every tick while the
//   path plays (Lara on the rising machine column: the helix rises with her); "around <intro>" takes the centre's x / y
//   from that instance (the column's axis) while height and look stay on the target. A point = absolute keys.
// The numbers decide the target: 7 = intro, 11 = x y z (both + fov0 fov1 = 9 / 13 is not possible: 9 = an intro with
// fov when an instance with that id exists, else x y z). Replaces the keys like campath.orbit.
// 0.23.78 (MRB1): [fade <s>] = the shake fades out linearly over the last s seconds of the path (per key, 0 at the end);
// [from <deg>] = the helix starts at this bearing around the centre (0 = +y, 90 = +x) instead of the camera's angle now
// 0.23.79 (MRB2): [point] first = the numbers are x y z (never an intro); [watch lara] = every key looks at Lara (+ look
// z) instead of the centre / the point - a fixed camera that follows her (the machine room's tower); turns 0 = no turn
// (all keys at the start bearing: a fixed position)
struct CpSpiralMore { float fade, from; bool fromSet, point, watchLara; };
int CpSpiralNumbers(char **tok, int t, float *num, int max, bool *lara, float *lookZ, bool *lookSet, LONG *around,
                    float *shake, float *shakeHz, CpSpiralMore *more) {
    int nn = 0;
    for (int i = 0; i < t; ++i) {
        float v = 0.0f;
        if (i == 0 && !_stricmp(tok[i], "lara")) {
            *lara = true;
        } else if (i == 0 && !_stricmp(tok[i], "point")) {
            more->point = true;
        } else if (!_stricmp(tok[i], "watch") && i + 1 < t && !_stricmp(tok[i + 1], "lara")) {
            more->watchLara = true;
            ++i;
        } else if (!_stricmp(tok[i], "fade") && i + 1 < t && CpNumber(tok[i + 1], &v) && v >= 0.0f && v <= 600.0f) {
            more->fade = v;
            ++i;
        } else if (!_stricmp(tok[i], "from") && i + 1 < t && CpNumber(tok[i + 1], &v) && fabsf(v) <= 3600.0f) {
            more->from = v;
            more->fromSet = true;
            ++i;
        } else if (!_stricmp(tok[i], "look") && i + 1 < t && CpNumber(tok[i + 1], &v)) {
            *lookZ = v;
            *lookSet = true;
            ++i;
        } else if (!_stricmp(tok[i], "around") && i + 1 < t && CpNumber(tok[i + 1], &v) && v > 0.0f) {
            *around = static_cast<LONG>(v);
            ++i;
        } else if (!_stricmp(tok[i], "shake")) {
            if (!CpShakeArgs(tok, t, &i, shake, shakeHz)) return -1;
        } else if (nn < max && CpNumber(tok[i], &v)) {
            num[nn++] = v;
        } else {
            return -1;
        }
    }
    return nn;
}
// how many leading numbers name the target: 0 = lara, 1 = an intro, 3 = x y z; -1 = no valid shape
int CpSpiralHead(const float *num, int nn, bool lara, bool point) {
    if (lara) return nn == 6 || nn == 8 ? 0 : -1;
    if (point) return nn == 9 || nn == 11 ? 3 : -1;   // 0.23.79 (MRB2)
    if (nn == 7) return 1;
    if (nn == 11) return 3;
    if (nn != 9) return -1;
    const bool introLike = num[0] > 0.0f && num[0] == floorf(num[0]) && num[0] < 2147483647.0f;
    return introLike && TmIntroInst(static_cast<LONG>(num[0])) ? 1 : 3;
}
void CpSpiralUsage(char *o, size_t n) {
    Out(o, n, "usage: campath.spiral <lara | intro | [point] x y z> <r0> <r1> <h0> <h1> <turns 0 or 0.1 .. 20, - = the "
        "other way> <seconds 1 .. 600> [fov0 fov1] [look <z>] [around <intro>] [watch lara] [shake <amp> [hz]] [fade <s>] "
        "[from <deg>] (replaces the keys)");
}
bool RunCpSpiral(const char *arg, char *o, size_t n) {
    if (!CpNeedOk(o, n)) return false;
    char buf[240], *tok[24];
    const int t = CpSplit(arg, buf, sizeof(buf), tok, 24);
    float num[11] = {}, lookZ = kCpLookZ, shake = 0.0f, shakeHz = 0.0f;
    bool lara = false, lookSet = false;
    LONG around = 0;
    CpSpiralMore more = {};                  // 0.23.78 (MRB1): fade / from
    const int nn = CpSpiralNumbers(tok, t, num, 11, &lara, &lookZ, &lookSet, &around, &shake, &shakeHz, &more);
    const int head = nn < 0 ? -1 : CpSpiralHead(num, nn, lara, more.point);
    if (head < 0) { CpSpiralUsage(o, n); return false; }
    const float *v = num + head;             // r0 r1 h0 h1 turns seconds [fov0 fov1]
    const bool fovs = nn - head == 8;
    const bool turnsBad = v[4] != 0.0f && (fabsf(v[4]) < 0.1f || fabsf(v[4]) > 20.0f);   // 0.23.79: 0 = fixed
    if (v[0] < 10.0f || v[0] > 100000.0f || v[1] < 10.0f || v[1] > 100000.0f || turnsBad ||
        v[5] < 1.0f || v[5] > 600.0f || (fovs && (v[6] < 5.0f || v[6] > 150.0f || v[7] < 5.0f || v[7] > 150.0f))) {
        CpSpiralUsage(o, n);
        return false;
    }
    CpKey proto = {};
    proto.anchor = lara ? kCpLara : head == 1 ? kCpIntro : kCpFree;
    proto.anchorIntro = head == 1 ? static_cast<LONG>(num[0]) : 0;
    proto.around = around;
    proto.look = lara || more.watchLara ? kCpLara : head == 1 ? kCpIntro : kCpPoint;
    proto.intro = proto.anchorIntro;
    proto.lookZ = lookSet ? lookZ : head == 3 && !more.watchLara ? 0.0f : kCpLookZ;
    if (head == 3) memcpy(proto.at, num, 12);
    proto.shake = shake;
    proto.shakeHz = shakeHz;
    float c[3], target[3];                   // the helix centre and the look target now
    DWORD ia = 0, ib = 0;
    bool ok = proto.anchor ? CpAnchorRead(proto, &ia, &ib, c, true) : true;
    if (ok && !proto.anchor) {
        memcpy(c, proto.at, 12);
        float ac[3];
        if (around) ok = CpIntroPos(around, &ib, ac, true);
        if (ok && around) { c[0] = ac[0]; c[1] = ac[1]; }
    }
    if (!ok || !CpTarget(proto, ia, target, true)) {
        Out(o, n, "refused: %s not found now", lara || more.watchLara ? "Lara" : head == 1 ? "the intro's instance" :
            "the around intro's instance");
        return false;
    }
    float cam[3], f = 0.0f, p = 0.0f, a0 = 0.0f;
    if (TmCamRead(cam, &f, &p) && (fabsf(cam[0] - c[0]) > 1.0f || fabsf(cam[1] - c[1]) > 1.0f))
        a0 = CpBearing(cam[0] - c[0], cam[1] - c[1]);   // start where the camera is now, seen from the centre
    if (more.fromSet) a0 = more.from;        // 0.23.78 (MRB1): a fixed start bearing
    const float sweep = v[4] * 360.0f, stepDeg = fmaxf(30.0f, fabsf(sweep) / static_cast<float>(kCpMax - 1));
    // (turns 0: sweep 0 -> 4 steps at one bearing; the centripetal knots keep 1e-2 apart, CpKnot)
    const int steps = static_cast<int>(fminf(static_cast<float>(kCpMax - 1), fmaxf(4.0f, ceilf(fabsf(sweep) / stepDeg))));
    if (g_cpRun.on) CpEnd("keys changed (campath.spiral)");
    char unit[48];
    TmLaraUnit(unit, sizeof(unit));
    g_cpN = 0;
    for (int i = 0; i <= steps; ++i) {
        const float fr = static_cast<float>(i) / static_cast<float>(steps), ang = (a0 + sweep * fr) / kCpDeg;
        const float r = v[0] + (v[1] - v[0]) * fr, off[3] = {r * sinf(ang), r * cosf(ang), v[2] + (v[3] - v[2]) * fr};
        CpKey k = proto;
        float wp[3];                         // the key's world position now
        for (int a = 0; a < 3; ++a) {
            wp[a] = c[a] + off[a];
            k.p[a] = proto.anchor ? off[a] : wp[a];
        }
        k.sec = v[5] / static_cast<float>(steps);
        if (more.fade > 0.0f) k.shake = shake * fminf(1.0f, fmaxf(0.0f, (v[5] - v[5] * fr) / more.fade));   // 0.23.78
        if (fovs) k.fov = (v[6] + (v[7] - v[6]) * fr) / kCpDeg;
        CpAnglesTo(wp, target, &k.facing, &k.pitch);
        strncpy_s(k.unit, sizeof(k.unit), unit, _TRUNCATE);
        k.shiftOk = !proto.anchor && TmUnitShift(k.unit, k.shift);
        Out(k.label, sizeof(k.label), "spiral%d", i + 1);
        g_cpKeys[g_cpN++] = k;
    }
    char who[64];
    CpAnchorText(proto, who, sizeof(who));
    if (head == 3) Out(who, sizeof(who), "point %.0f %.0f %.0f%s%s", num[0], num[1], num[2], around ? " (around)" : "",
                       more.watchLara ? ", watching Lara" : "");
    Out(g_cpName, sizeof(g_cpName), "spiral_%s", lara ? "lara" : head == 1 ? "intro" : "point");
    Log(1, "[CamPath] spiral around %s: centre %.0f %.0f %.0f, radius %.0f -> %.0f, height %+.0f -> %+.0f, %.2f turns from %.0f "
        "deg%s in %.1f s, look z %+.0f, fov %s, shake %.0f (fade %.1f s): %d keys (%s)", who, c[0], c[1], c[2], v[0], v[1], v[2],
        v[3], v[4], a0, more.fromSet ? " (from)" : "", v[5], proto.lookZ, fovs ? "keyed" : "the game's", shake, more.fade, g_cpN,
        proto.anchor ? "offsets from the target, read every tick while it plays" : "absolute keys");
    Out(o, n, "campath.spiral %s: %d keys, radius %.0f -> %.0f, height %+.0f -> %+.0f, %.2f turns, %.1f s%s%s - campath.play "
        "[speed] [loop] [world]", who, g_cpN, v[0], v[1], v[2], v[3], v[4], v[5], fovs ? ", fov keyed" : "",
        proto.anchor ? ", follows the target every tick" : "");
    return true;
}
// 0.23.77 (CAM6): campath.shake <amp 0 .. 500> [hz]: the shake of every key (0 = off); campath.key ... shake sets one key
bool RunCpShake(const char *arg, char *o, size_t n) {
    char buf[64], *tok[4];
    const int t = CpSplit(arg, buf, sizeof(buf), tok, 4);
    float amp = 0.0f, hz = 0.0f;
    char *words[5] = {const_cast<char *>("shake"), t > 0 ? tok[0] : nullptr, t > 1 ? tok[1] : nullptr};
    int at = 0;
    if (t < 1 || t > 2 || !CpShakeArgs(words, t + 1, &at, &amp, &hz) || at != t) {
        Out(o, n, "usage: campath.shake <amp 0 .. %.0f units (20 = 1 deg wobble)> [hz 0.1 .. 30, %.0f]", kCpShakeMax, kCpShakeHz);
        return false;
    }
    if (!g_cpN) { Out(o, n, "refused: no keys (campath.key, campath.spiral, campath.orbit)"); return false; }
    for (int i = 0; i < g_cpN; ++i) {
        g_cpKeys[i].shake = amp;
        g_cpKeys[i].shakeHz = hz;
    }
    if (g_cpRun.on) CpEnd("keys changed (campath.shake)");
    Log(1, "[CamPath] shake %.0f (%.1f Hz) on all %d keys", amp, hz > 0.0f ? hz : kCpShakeHz, g_cpN);
    Out(o, n, "campath.shake %.0f (%.1f Hz) on %d keys: position +-%.0f units, yaw / pitch +-%.1f deg - campath.play", amp,
        hz > 0.0f ? hz : kCpShakeHz, g_cpN, amp, amp * kCpShakeDeg);
    return true;
}
// the run's keys: positions with the unit shift of now (pos.go's frame); false + o = a unit is not loaded
bool CpRunKeys(CpRun &r, char *o, size_t n) {
    char lara[48];
    TmLaraUnit(lara, sizeof(lara));
    r.anchored = g_cpKeys[0].anchor != 0;    // 0.23.77 (CAM6): every key relative to key 1's anchor, or none
    for (int i = 1; i < g_cpN; ++i) {
        const CpKey &k = g_cpKeys[i], &f = g_cpKeys[0];
        if (k.anchor == f.anchor && k.anchorIntro == f.anchorIntro && k.around == f.around) continue;
        Out(o, n, "refused: key %d follows another target than key 1 (one anchor per path; campath.list)", i + 1);
        return false;
    }
    for (int i = 0; i < g_cpN; ++i) {
        CpKey k = g_cpKeys[i];
        float now[3];
        if (k.shiftOk) {
            if (!TmUnitShift(k.unit, now)) {
                Out(o, n, "refused: key %d's unit %s is not loaded (Lara is in %s)", i + 1, k.unit, lara[0] ? lara : "-");
                return false;
            }
            for (int c = 0; c < 3; ++c) k.p[c] = k.p[c] - k.shift[c] + now[c];
        }
        r.k[i] = k;
    }
    return true;
}
void CpRunTimes(CpRun &r) {
    int nk = g_cpN;
    float closing = r.k[0].sec;
    if (r.loop && nk >= 3 && CpDist(r.k[0].p, r.k[nk - 1].p) < 1.0f) {   // the end is the start: one key less
        closing = r.k[nk - 1].sec;
        --nk;
    }
    r.n = nk;
    r.t[0] = 0.0f;
    for (int i = 1; i < nk; ++i) r.t[i] = r.t[i - 1] + fmaxf(r.k[i].sec, 0.05f);
    r.segs = r.loop ? nk : nk - 1;
    if (r.loop) r.t[nk] = r.t[nk - 1] + fmaxf(closing, 0.05f);
    r.total = r.t[r.segs];
}
bool RunCpPlay(const char *arg, char *o, size_t n) {
    if (!CpNeedOk(o, n)) return false;
    if (g_cpN < 2) { Out(o, n, "refused: %d key(s) - a path needs 2 (campath.key, campath.load, campath.orbit)", g_cpN); return false; }
    char buf[96], *all[9], *tok[4];
    const int ta = CpSplit(arg, buf, sizeof(buf), all, 9);
    int t = 0;
    // 0.23.77 (CAM6): "world" = time.pause 0 after photo.on (the world runs). 0.23.79 (MRB2, CRS1 crash 13.12. 00:58: the
    // instance pool filled while the world stood ~160 s): the world runs by default, "still" keeps photo mode's pause;
    // "flight" = photo mode also while flight is on (a module that carries Lara, mr.solve); "floor <z>" = CpFloorClamp
    bool world = true, flight = false, floorOn = false;
    float floorZ = 0.0f;
    for (int i = 0; i < ta; ++i) {
        if (!_stricmp(all[i], "world")) world = true;
        else if (!_stricmp(all[i], "still")) world = false;
        else if (!_stricmp(all[i], "flight")) flight = true;
        else if (!_stricmp(all[i], "floor") && i + 1 < ta && CpNumber(all[i + 1], &floorZ)) { floorOn = true; ++i; }
        else if (t < 4) tok[t++] = all[i];
        else t = 5;
    }
    float speed = 1.0f, loop = 0.0f;
    if ((t >= 1 && (!CpNumber(tok[0], &speed) || speed < 0.05f || speed > 10.0f)) ||
        (t >= 2 && (!CpNumber(tok[1], &loop) || (loop != 0.0f && loop != 1.0f))) || t > 2) {
        Out(o, n, "usage: campath.play [speed 0.05 .. 10, 1 = as keyed] [loop 0|1] [still] [flight] [floor <z>] (0.23.79: the "
            "world runs unless still)");
        return false;
    }
    if (g_cpRun.on) CpEnd("campath.play again");
    if (g_cpFov.held) CpFovRestore("campath.play again");   // 0.23.69: a held FOV of the path before
    static CpRun r;
    memset(&r, 0, sizeof(r));
    r.loop = loop != 0.0f;
    r.speed = speed;
    r.floorOn = floorOn;
    r.floorZ = floorZ;
    if (!CpRunKeys(r, o, n)) return false;
    CpRunTimes(r);
    char pm[300] = "on already";
    if (!TmPhotoActive(nullptr, 0)) {
        char res[300];
        const bool on = flight ? TmPhotoOnFlight(res, sizeof(res)) : TmPhotoOn(res, sizeof(res));
        if (!on) { Out(o, n, "refused: photo.on: %s", res); return false; }
        Out(pm, sizeof(pm), "switched on for the path%s (photo.off = back)", flight ? " (flight allowed)" : "");
    }
    DWORD cur = 0, flags = 0, lookAt = 0;
    if (!CpFreeCamCurrent(&cur)) { Out(o, n, "refused: the FreeCamera is not current (0x%08lx)", cur); return false; }
    if (r.anchored) {                        // 0.23.77 (CAM6): the target must be readable at the start
        CpRefreshTargets(r);
        if (!CpAnchorTick(r)) { Out(o, n, "refused: the path follows a target that is not readable now"); return false; }
    }
    if (world) {                             // 0.23.77 (CAM6): the core's time.pause 0 (the world runs under the path)
        char res[200];
        if (!ItemRunNow("time.pause", "0", res, sizeof(res))) Log(0, "[CamPath] play ... world: time.pause 0 refused: %s", res);
    }
    ReadDword(kCpFreeCam + 0xd4, &lookAt);
    const bool paused = ReadDword(kStreamFlags, &flags) && (flags & 0x1000);
    r.ease = fminf(static_cast<float>(g_cpEaseMs) / 1000.0f, 0.25f * r.total);
    for (int i = 0; i < r.n; ++i) r.fovDriven = r.fovDriven || r.k[i].fov > 0.0f;
    r.fovBase = CpFovNow();
    if (!(r.fovBase > 0.05f && r.fovBase < 3.1f)) r.fovBase = 0.8727f;   // DTP 16: 50 deg (CAM4 P5)
    QueryPerformanceFrequency(reinterpret_cast<LARGE_INTEGER *>(&r.freq));
    QueryPerformanceCounter(reinterpret_cast<LARGE_INTEGER *>(&r.start));
    r.prev = r.start;
    ReadDword(kPlayerPtr, &r.player);
    r.startKeys = g_cpN;
    Out(r.name, sizeof(r.name), "%s", g_cpName[0] ? g_cpName : "unsaved");
    CpRefreshTargets(r);
    r.on = r.freq > 0;
    if (!r.on) { Out(o, n, "refused: no performance counter"); return false; }
    g_cpRun = r;
    const float real = (r.total + (r.loop ? 0.5f * r.ease : r.ease)) / r.speed;
    char anchor[120] = "absolute keys";   // 0.23.77 (CAM6)
    if (r.anchored) {
        char who[48];
        CpAnchorText(r.k[0], who, sizeof(who));
        Out(anchor, sizeof(anchor), "keys relative to %s, read every tick (now %.0f %.0f %.0f)", who, r.anchorNow[0],
            r.anchorNow[1], r.anchorNow[2]);
    }
    char floorText[48] = "no floor", pool[48];   // 0.23.79 (MRB2)
    if (r.floorOn) Out(floorText, sizeof(floorText), "floor %.0f", r.floorZ);
    TmPoolText(pool, sizeof(pool));
    Log(1, "[CamPath] play %s: %d keys (%d in the run%s), path %.2f s at speed %.2f = %.2f s%s, ease %.2f s; photo mode %s; "
        "world %s; FOV %s (now %.3f); FreeCamera +0xd4 look-at 0x%08lx; key 1 at %.0f %.0f %.0f facing %.0f pitch %+.0f; %s; "
        "%s; %s", r.name, g_cpN, r.n, r.loop ? ", loop" : "", r.total, r.speed, real, r.loop ? " per round" : "", r.ease, pm,
        paused ? "paused (still: the path ticks on the pad polls; the pool guard watches)" : "runs",
        !r.fovDriven ? "the game's" : g_cpFovOk ? "driven by the keys (camera data record + FreeCamera +0xb0)" :
        "driven by the keys (FreeCamera +0xb0 only: FOV byte checks failed)", r.fovBase,
        lookAt, r.k[0].p[0], r.k[0].p[1], r.k[0].p[2], r.k[0].facing, r.k[0].pitch, anchor, floorText, pool);
    Out(o, n, "campath.play %s: %d keys, %.1f s%s at speed %.2f; photo mode %s; world %s; %s; campath.stop ends", r.name,
        g_cpN, real, r.loop ? " per round, loop" : "", r.speed, pm, paused ? "paused (still; the path runs anyway)" : "runs",
        floorText);
    return true;
}
bool RunCpStop(const char *, char *o, size_t n) {
    if (!g_cpRun.on) { Out(o, n, "no path plays (last: %s)", g_cpLast); return true; }
    CpEnd("campath.stop");
    Out(o, n, "campath.stop: %s - the camera stays where it is (photo.off = back)", g_cpLast);
    return true;
}
void ValCpLog(char *o, size_t n) { Out(o, n, "%ld", g_cpLog); }
bool RunCpLog(const char *a, char *o, size_t n) {
    const bool on = BoolArg(a, g_cpLog != 0);
    InterlockedExchange(&g_cpLog, on ? 1 : 0);
    IniKeepInt("CamPath", "Log", on ? 1 : 0);
    Out(o, n, "campath.log %d: %s", on ? 1 : 0, on ? "one [CamPath] line per second while a path plays" :
        "only the start / end lines");
    return true;
}
void ValCpEase(char *o, size_t n) { Out(o, n, "%ld", g_cpEaseMs); }
bool RunCpEase(const char *a, char *o, size_t n) {
    float v = 0.0f;
    if (!a || !CpNumber(a, &v) || v < 0.0f || v > 5000.0f) { Out(o, n, "usage: campath.ease <ms 0 .. 5000> (now %ld)", g_cpEaseMs); return false; }
    InterlockedExchange(&g_cpEaseMs, static_cast<LONG>(v));
    IniKeepInt("CamPath", "EaseMs", g_cpEaseMs);
    Out(o, n, "campath.ease %ld ms: soft start / stop of campath.play (at most a quarter of the path)", g_cpEaseMs);
    return true;
}
void CpStateText(char *o, size_t n) {
    char run[200] = "not playing";
    const CpRun &r = g_cpRun;
    if (r.on) {
        LONG64 now = 0;
        QueryPerformanceCounter(reinterpret_cast<LARGE_INTEGER *>(&now));
        Out(run, sizeof(run), "plays %s %.1f s (key %d of %d, speed %.2f, loop %d, %ld ticks, %ld while the world stood)",
            r.name, static_cast<double>(now - r.start) / static_cast<double>(r.freq), r.lastKey + 1, r.n, r.speed,
            r.loop ? 1 : 0, r.ticks, r.pollTicks);
    }
    Out(o, n, "Path %s, core %s; %d key(s), %.1f s%s%s; %s; last: %s; Log %ld, EaseMs %ld", g_cpWhy, g_cpCoreWhy, g_cpN,
        CpPathSeconds(), g_cpName[0] ? ", path " : "", g_cpName, run, g_cpLast, g_cpLog, g_cpEaseMs);
}
void ValCpState(char *o, size_t n) { CpStateText(o, n); }

void CpReadOptions(const char *ini) {
    InterlockedExchange(&g_cpLog, OptInt(ini, "CamPath", "Log") ? 1 : 0);
    const int ease = OptInt(ini, "CamPath", "EaseMs");
    InterlockedExchange(&g_cpEaseMs, ease < 0 ? 0 : (ease > 5000 ? 5000 : ease));
}
void CpStart() {
    for (const CeCheck &c : kCpChecks) {
        if (HexBytesAt(c.at, c.hex)) continue;
        Out(g_cpWhy, sizeof(g_cpWhy), "byte check 0x%08lx failed", c.at);
        g_cpFailed = true;
        Log(0, "0.23.68 module Camera: [CamPath] %s - sub-module Path off, campath.* refuse", g_cpWhy);
        return;
    }
    g_cpOk = true;
    Out(g_cpWhy, sizeof(g_cpWhy), "%d byte checks ok", static_cast<int>(_countof(kCpChecks)));
    Log(1, "0.23.68 module Camera: Path %s; [CamPath] Log %ld, EaseMs %ld", g_cpWhy, g_cpLog, g_cpEaseMs);
    const CeCheck *bad = nullptr;            // 0.23.69 (TMB2): the FOV source of the update
    for (const CeCheck &c : kCpFovChecks)
        if (!bad && !HexBytesAt(c.at, c.hex)) bad = &c;
    const char *getter = CpFovGetterForm();
    g_cpFovOk = !bad && getter;
    if (!g_cpFovOk) Log(0, "0.23.69 module Camera: [CamPath] FOV byte check 0x%08lx failed%s - FOV keys write FreeCamera +0xb0 "
                           "only", bad ? bad->at : 0x0054df80UL, bad ? "" : " (0.23.70: neither the game's getter, the "
                           "upstream dtpg guard nor TruDataGuard's jump + the game's tail)");
    else Log(1, "0.23.69 module Camera: Path FOV %d byte checks ok (camera data record +0x6c, %s); paths tick while the "
                "world is paused (pollTick)", static_cast<int>(_countof(kCpFovChecks)) + 1, getter);
}

// ---- sub-module Rides (CAM6, TruMenu 0.23.77; workspace docs\Befund-CAM6-1212.md 1) ----
// The game's camera rides are reveal_object scripts on the generalbank base 3586 (ENGINE "Camera drives (reveals) and
// their skip (SKC1)"): state 1 = 3586 f7 sets +41 = 1, starts `autosplinecamera` f0 on the subclass's spline and puts
// the camera manager into mode 8 (gamebase f52 / f53(8) -> manager vf+0x50 / +0x54 -> layer 3, slot 8 = the
// AutoSplineCamera, vtable 0x8556b4). How such a ride ends (tru.exe 6905b046, read with tools/pe_dis.py):
//   * the camera's update 0x5e2d90 (vtable +4): its spline player +0xe0 has its state at +0x1c (= camera +0xfc:
//     1 plays, 2 waits, 3 = reached the end - written by the player 0x60a7d0 / 0x60aadf); with state 3 the update only
//     calls 0x5e2ca0 and returns (0x5e2daa) - no further movement;
//   * 0x5e2ca0, once (+0x1a0): a camera that ends itself (+0x1a1) puts the manager back to mode 1, else it posts the end
//     to the listener list [0xfae874] (0x5e2cfb -> 0x77a3d0): every NsDispatcherBase object is on that list (vtable
//     0x846418 slot 5 = 0x4af980 adds itself) and gets the script call vt [0x105b814] with one argument (the camera's
//     handle) through the exe's own 0x575fb0 + 0x57b380 (0x7972e0); [0x105b814] = the vtable index of dispatcherbase
//     (3564) prototype 7 (binder 0x7b3eea) = vt 60, Symbol 6197 - the same as 3586 f5;
//   * 3586 f5 (+41 == 1): +41 = 0, wait +48 (0 in all 14 machine-room rides), state 2 -> f8: corebase f19 (= one frame,
//     1 / 30 s), +41 = 0, gamebase f52 / f53(1) (manager mode 1 -> 11 = the gameplay camera, 0x5ee0a1), own vt 64 (the
//     subclass's end hook: puzzles advance there, e.g. 22892 -> f54 + script25414 vt 60), gamebase f30(1), control back
//     (script205 vt 58), uigamedata f14(0);
//   * leaving the camera (manager switch 0x5edd70 -> old vf+0x20 = 0x5e30f0) calls 0x5e2ca0 too - after the end it does
//     nothing (+0x1a0), and 3586 f5 ignores a second vt 60 (+41 = 0).
// Section [CamRides], not [Camera]: the module's keys stand after [CamPath] in TruMenu.ini, a second [Camera] header
// there would come first and hide the core's [Camera] ShakeScale / Rumble from the INI reads (first section wins).
// So [CamRides] SkipRides writes 3 into the running ride camera's player state (+0xfc): on its next update the game runs
// its own end exactly as after the last key - the same message, the same handle, to every dispatcher, from the camera
// update - only earlier. Not run: the last key's events (0x5e3430 -> 0x5e3100: per key event list, e.g. a vt 61 "key
// event" message) - the game's own skip (3586 f4, +43 == 0 + input action 0x32) drops them too; a ride whose script
// answers key events itself (own vt 61) is left alone. Other ways weighed (Befund 1.3): TruMenu calling vt 60 itself
// (one listener only, the camera keeps moving, the real end message arrives later at the camera switch), vt 65
// "StopRevealForced" / the game's skip (no end message before f8), +43 = 0 (needs the unknown button of action 0x32).
// Only a ride is touched: the current camera has the AutoSplineCamera vtable, its player plays (1) or waits (2), it has
// not ended (+0x1a0 0) and does not end itself (+0x1a1 0), [0x105b814] is 60 and an instance of a 3586 class has
// +41 = 1. 150 ms after the ride camera became current (the start hook vt 63 ran in f7 before), one write of the DWORD
// +0xfc on the game thread (gameTick, PadHook). Lines: "[Camera] ride <intro> ... skipping" at the write and
// "[Camera] ride <intro> skipped - end hook <vt64 / none> ran" once +41 is 0 and the camera is back (f8 calls vt 64 right
// after its camera switch, no wait in between) or "... NOT confirmed" after 5 s.
const DWORD kRdSplineVt = 0x008556b4;        // AutoSplineCamera
const DWORD kRdState = 0xfc, kRdSent = 0x1a0, kRdSelf = 0x1a1;   // player +0xe0 state +0x1c; end posted; ends itself
const DWORD kRdEndVtAt = 0x0105b814;         // dispatcherbase proto 7's vt index (binder 0x7b3eea)
const DWORD kRdEndVt = 60;
const DWORD kRdRevealScript = 3586;          // reveal_object base (generalbank)
const DWORD kRdRunning = 0x29, kRdLock = 0x2b;   // 3586 data bytes +41 running, +43 "no skip"
const DWORD kRdInstFirst = 0x00d98d54;       // first instance, +8 next (core kFirstInstance)
const DWORD kRdScriptTypeVt = 0x0084e4d4;    // runtime ScriptType (core kS5ScrObjVt)
const DWORD kRdDelayMs = 150, kRdConfirmMs = 5000;
const CeCheck kRdChecks[] = {                // tools/pe_dis.py data/pc/tru.exe (CAM6)
    {0x008556b4, "10335e00 902d5e00"},                                          // AutoSplineCamera vtable +0, +4 update
    {0x008556d4, "f0305e00"},                                                   // ... +0x20 (leave) 0x5e30f0
    {0x005e2daa, "83bffc00000003 d95c241c 750c e8e4feffff"},                    // update: player state 3 -> 0x5e2ca0, return
    {0x005e2ca0, "56 8bf1 80bea001000000 57 7565 80bea101000000 7428"},         // once (+0x1a0), ends itself (+0x1a1)
    {0x005e2cfb, "e8302d1900 8b0d74e8fa00 e8c5761900 c686a001000001"},          // end message to the list [0xfae874]
    {0x005e30f0, "e8abfbffff c20400"},                                          // leave = 0x5e2ca0
    {0x0077a3d0, "51 56 57 8b7904 85ff 7504 33f6 eb02 8b37 3bf7 741b 8b4608 8d4c2410 51 8d4c240c 8944240c e8e7ce0100"},
    {0x007972fb, "6a00 8d54240c 52 8b1514b80501 6a01 0fb6c0 52 50 e89cecddff 8b0e 50 e86440deff"},   // vt [0x105b814], 1 arg
    {0x007b3eea, "0fb791ca000000 891514b80501"},                                // dispatcherbase proto 7 -> [0x105b814]
    {0x004af980, "56 8bf1 8b0df03ea100 56 e871faffff"},                         // NsDispatcherBase slot 5: onto the list
    {0x0077a34e, "893574e8fa00 8935f03ea100"},                                  // the list object 0xfae874 = 0xa13ef0
    {0x0060a7d0, "c7461c03000000 894628"},                                      // the player's own end: state 3
    {0x007767a0, "6a00 e8c90fe7ff 8b4c2408 8b10 8b5250 83c404 6a01 51 8bc8 ffd2"},   // gamebase f52 -> manager vf+0x50
    {0x005ee0a1, "83ff01 750c bf0b000000"},                                     // ... mode 1 -> 11 (gameplay camera)
};
volatile LONG g_rdWant = 0;                   // [CamRides] SkipRides
volatile LONG g_rdSkips = 0;
bool g_rdOk = false, g_rdFailed = false;
char g_rdWhy[96] = "not started";
char g_rdLast[260] = "none yet";
struct RdRide {
    DWORD cam, inst, so, data, seenAt, skipAt;
    LONG intro;
    int phase;                               // 0 none, 1 ride camera seen (waiting kRdDelayMs), 2 written (confirming)
    bool hook;                               // the subclass has its own vt 64 (end hook)
    BYTE lock;                               // +43 when found
    char unit[48];
};
RdRide g_rd = {};                             // game thread
bool g_rdDecided = false;                     // this activation of the ride camera is decided (left alone / done)

void RdNote(int level, const char *text) {
    strncpy_s(g_rdLast, sizeof(g_rdLast), text, _TRUNCATE);
    Log(level, "[Camera] %s", text);
}
bool RdChainHas(DWORD so, DWORD base) {      // the script class chain of so holds the runtime ScriptType base
    DWORD type = 0;
    if (!ReadDword(so + 8, &type)) return false;
    for (int depth = 0; type && depth < 16; ++depth) {
        DWORD vt = 0, root = 0;
        if (!ReadDword(type, &vt) || vt != kRdScriptTypeVt) return false;
        if (type == base) return true;
        if (!ReadDword(type + 8, &root) || !root || !ReadDword(root + 0x18, &type)) return false;
    }
    return false;
}
// the chain's functions of a vt: 3586 has f3 (vt 64, empty), 3564 f8 (vt 61, empty) - a second one is the subclass's
int RdVtCount(DWORD so, WORD vt) {
    DWORD e[8];
    return SpVtEntries(so, vt, e, 8);
}
struct RdInst { DWORD inst, so, data; LONG intro; BYTE running, lock; };
// the instances of a 3586 class (cam.rides) or the first one with +41 = 1 (running = true); count
int RdReveals(DWORD base, bool running, RdInst *out, int max) {
    DWORD inst = 0;
    int k = 0;
    ReadDword(kRdInstFirst, &inst);
    for (int guard = 0; inst && guard < 4096 && k < max; ++guard) {
        RdInst r = {inst};
        DWORD intro = 0, next = 0;
        if (ReadDword(inst + 0x60, &r.so) && r.so && ReadDword(r.so + 0xc, &r.data) && r.data &&
            ReadByte(r.data + kRdRunning, &r.running) && (!running || r.running == 1) && RdChainHas(r.so, base)) {
            ReadByte(r.data + kRdLock, &r.lock);
            ReadDword(inst + 0x58, &intro);
            r.intro = static_cast<LONG>(intro);
            out[k++] = r;
            if (running) return k;
        }
        if (!ReadDword(inst + 8, &next)) break;
        inst = next;
    }
    return k;
}
bool RdSame() {                               // the ride's instance still has the same script object and data
    DWORD so = 0, data = 0;
    return g_rd.inst && ReadDword(g_rd.inst + 0x60, &so) && so == g_rd.so && ReadDword(so + 0xc, &data) && data == g_rd.data;
}
bool RdRideCamera(DWORD *cur, DWORD *state, BYTE *self) {   // the current camera is a playing AutoSplineCamera
    DWORD vt = 0;
    BYTE sent = 1;
    *cur = 0;
    if (!ReadDword(kCeCurCam, cur) || !*cur || !ReadDword(*cur, &vt) || vt != kRdSplineVt) return false;
    if (!ReadDword(*cur + kRdState, state) || !ReadByte(*cur + kRdSent, &sent) || !ReadByte(*cur + kRdSelf, self)) return false;
    return !sent && (*state == 1 || *state == 2);
}
// a new ride camera: find its reveal (or leave it alone with one line)
void RdFind(DWORD cur, BYTE self, DWORD now) {
    g_rdDecided = true;
    char why[200] = "";
    DWORD endVt = 0;
    const DWORD base = S5ScriptObject(kRdRevealScript);
    RdInst r = {};
    if (!base) Out(why, sizeof(why), "script 3586 is not resident");
    else if (self) Out(why, sizeof(why), "the spline camera ends itself (+0x1a1 = 1: camera mode 1, no end message)");
    else if (!ReadDword(kRdEndVtAt, &endVt) || endVt != kRdEndVt)
        Out(why, sizeof(why), "the spline end calls vt %lu, not %lu ([0x0105b814])", endVt, kRdEndVt);
    else if (!RdReveals(base, true, &r, 1)) Out(why, sizeof(why), "no reveal_object (3586) has +41 = 1 - not a camera ride");
    else if (RdVtCount(r.so, 61) > 1)
        Out(why, sizeof(why), "intro %ld answers spline key events itself (own vt 61) - the skip would drop them", r.intro);
    if (why[0]) {
        char line[260];
        Out(line, sizeof(line), "ride camera 0x%08lx left alone: %s", cur, why);
        RdNote(1, line);
        return;
    }
    g_rd = {};
    g_rd.cam = cur;
    g_rd.inst = r.inst;
    g_rd.so = r.so;
    g_rd.data = r.data;
    g_rd.intro = r.intro;
    g_rd.lock = r.lock;
    g_rd.hook = RdVtCount(r.so, 64) > 1;
    g_rd.seenAt = now ? now : 1;
    g_rd.phase = 1;
    TmInstUnit(r.inst, g_rd.unit, sizeof(g_rd.unit));
}
bool RdStateWrite(DWORD at, DWORD v) {        // game data (the camera object), no code: a guarded store like CpWrite
    __try {
        *reinterpret_cast<volatile DWORD *>(at) = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        return false;
    }
}
void RdSkip(DWORD cur, DWORD state, DWORD now) {
    BYTE run = 0;
    if (!RdSame() || !ReadByte(g_rd.data + kRdRunning, &run) || run != 1) { g_rd = {}; return; }
    char line[260];
    if (!RdStateWrite(cur + kRdState, 3)) {
        Out(line, sizeof(line), "ride %ld: write of the spline camera 0x%08lx +0xfc failed - left alone", g_rd.intro, cur);
        RdNote(0, line);
        g_rd = {};
        return;
    }
    g_rd.phase = 2;
    g_rd.skipAt = now ? now : 1;
    InterlockedIncrement(&g_rdSkips);
    Out(line, sizeof(line), "ride %ld (unit %s, lock +43 = %u, end hook %s) skipping: spline camera 0x%08lx player state %lu "
        "-> 3 after %lu ms - the game's own end follows on its next camera update (vt %lu to the dispatchers -> 3586 f5 -> "
        "state 2 -> f8)", g_rd.intro, g_rd.unit[0] ? g_rd.unit : "-", g_rd.lock, g_rd.hook ? "vt64" : "none", cur, state,
        now - g_rd.seenAt, kRdEndVt);
    RdNote(1, line);
}
void RdFollow(DWORD now) {                    // phase 2: +41 back to 0 and the camera switched back = f8 ran
    BYTE run = 1;
    DWORD cur = 0, vt = 0;
    const bool gone = !RdSame();
    const bool ended = gone || (ReadByte(g_rd.data + kRdRunning, &run) && run == 0);
    const bool back = ReadDword(kCeCurCam, &cur) && cur && ReadDword(cur, &vt) && vt != kRdSplineVt;
    char line[260];
    if (ended && back) {
        Out(line, sizeof(line), "ride %ld skipped - end hook %s ran (+41 0%s, camera back to 0x%08lx after %lu ms; f8 calls "
            "its end hook right after the camera switch)", g_rd.intro, g_rd.hook ? "vt64" : "none",
            gone ? ", instance gone" : "", cur, now - g_rd.skipAt);
        RdNote(1, line);
        g_rd = {};
        return;
    }
    if (now - g_rd.skipAt < kRdConfirmMs) return;
    Out(line, sizeof(line), "ride %ld skip NOT confirmed after %lu ms: +41 %u, current camera 0x%08lx (vtable 0x%08lx) - "
        "end path not seen", g_rd.intro, now - g_rd.skipAt, run, cur, vt);
    RdNote(0, line);
    g_rd = {};
}
void RdTick() {                               // game thread, gameTick (a ride plays only while the world runs)
    if (!g_rdOk) return;
    const DWORD now = GetTickCount();
    if (g_rd.phase == 2) { RdFollow(now); return; }   // followed to its end even when the switch went off
    DWORD cur = 0, state = 0;
    BYTE self = 0;
    if (!RdRideCamera(&cur, &state, &self)) {
        g_rd = {};                           // no playing ride camera (none, another camera, ended by itself)
        DWORD vt = 0;
        if (!cur || !ReadDword(cur, &vt) || vt != kRdSplineVt) g_rdDecided = false;   // next activation is new
        return;
    }
    if (!g_rdWant) { g_rd = {}; return; }
    if (g_rd.phase == 1 && g_rd.cam == cur) {
        if (now - g_rd.seenAt >= kRdDelayMs) RdSkip(cur, state, now);
        return;
    }
    if (!g_rdDecided) RdFind(cur, self, now);
}
void RdReadOptions(const char *ini) { InterlockedExchange(&g_rdWant, OptInt(ini, "CamRides", "SkipRides") ? 1 : 0); }
void RdStart() {
    for (const CeCheck &c : kRdChecks) {
        if (HexBytesAt(c.at, c.hex)) continue;
        Out(g_rdWhy, sizeof(g_rdWhy), "byte check 0x%08lx failed", c.at);
        g_rdFailed = true;
        Log(0, "0.23.77 module Camera: [Camera] Rides %s - sub-module Rides off, cam.skiprides / cam.rides grey", g_rdWhy);
        return;
    }
    g_rdOk = true;
    Out(g_rdWhy, sizeof(g_rdWhy), "%d byte checks ok", static_cast<int>(_countof(kRdChecks)));
    Log(1, "0.23.77 module Camera: Rides %s; [CamRides] SkipRides %ld", g_rdWhy, g_rdWant);
}
void ValRdWant(char *o, size_t n) { Out(o, n, "%ld", g_rdWant); }
bool RunRdWant(const char *a, char *o, size_t n) {
    const bool on = BoolArg(a, g_rdWant != 0);
    InterlockedExchange(&g_rdWant, on ? 1 : 0);
    IniKeepInt("CamRides", "SkipRides", on ? 1 : 0);
    Out(o, n, "cam.skiprides %d: %s", on ? 1 : 0, on ? "a camera ride of the game (reveal_object) ends 150 ms after its "
        "start through the game's own end path (end hook, puzzle steps run) - [Camera] ride lines" : "the game's camera "
        "rides play as usual");
    return true;
}
// cam.rides (game thread): the reveal rides of the loaded units - intro, unit, running, lock +43, own end hook (vt 64)
bool RunRdList(const char *, char *o, size_t n) {
    const DWORD base = S5ScriptObject(kRdRevealScript);
    if (!base) { Out(o, n, "cam.rides: script 3586 (reveal_object) is not resident - no rides loaded"); return true; }
    static RdInst list[64];
    const int k = RdReveals(base, false, list, 64);
    Out(o, n, "cam.rides: %d reveal ride(s) loaded (SkipRides %ld, skipped so far %ld)%s", k, g_rdWant, g_rdSkips,
        k ? ":" : "");
    for (int i = 0; i < k; ++i) {
        char unit[48], part[120];
        TmInstUnit(list[i].inst, unit, sizeof(unit));
        Out(part, sizeof(part), " %ld (%s) lock %u, end hook %s, key events %s%s;", list[i].intro, unit[0] ? unit : "-",
            list[i].lock, RdVtCount(list[i].so, 64) > 1 ? "yes" : "no", RdVtCount(list[i].so, 61) > 1 ? "own" : "-",
            list[i].running == 1 ? ", RUNNING" : "");
        strncat_s(o, n, part, _TRUNCATE);
    }
    Log(1, "[Camera] %s", o);
    return true;
}
void RdStateText(char *o, size_t n) {
    Out(o, n, "Rides %s, SkipRides %ld, skipped %ld, now %s; last: %s", g_rdWhy, g_rdWant, g_rdSkips,
        g_rd.phase == 2 ? "confirming a skip" : g_rd.phase == 1 ? "a ride seen" : "idle", g_rdLast);
}

// ---- the module's callbacks: SceneEnd + Path + Rides ----
void CamReadOptions(const char *ini) {
    CeReadOptions(ini);
    CpReadOptions(ini);
    RdReadOptions(ini);                      // 0.23.77 (CAM6)
}
void CamStart() {
    CeStart();
    CpStart();
    RdStart();
}
void CamTick() {
    CeTick();
    CpTick();
    RdTick();
    g_cpFrame = g_dpFrame;                   // 0.23.69: CamPollTick skips the further polls of this frame
    g_cpFrameAt = GetTickCount();
}
void CamShutdown() {                         // 0.23.69: DLL unload - a FOV record back (no log line), then SceneEnd's hook
    CpFovRestore("unload", false);
    CeShutdown();
}
bool CamItemWhy(const char *id, char *why, size_t n) {
    if (!_stricmp(id, "cam.skiprides") || !_stricmp(id, "cam.rides")) {   // 0.23.77 (CAM6): sub-module Rides
        if (!g_rdFailed) return false;
        Out(why, n, "Rides: %s", g_rdWhy);
        return true;
    }
    if (_strnicmp(id, "campath.", 8)) return CeItemWhy(id, why, n);
    if (!g_cpFailed) return false;
    Out(why, n, "Path: %s", g_cpWhy);
    return true;
}
void CamModuleState(char *o, size_t n) {
    char scene[400], path[400], rides[400];
    CeModuleState(scene, sizeof(scene));
    CpStateText(path, sizeof(path));
    RdStateText(rides, sizeof(rides));
    Out(o, n, "%s; %s; %s", scene, path, rides);
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kCameraOpts[] = {   TRUMENU_MODULE_TABLE(Camera, OPTS)
    {"CamScene", "Log", "0", "0.23.47 (CAM2b, cam.scene.log): 1 = a [CamScene] line per gamebase f54 call (camera "
                             "orientation after a scene: record, flag bytes,\ngameplay camera current, camera and trackers "
                             "before / after) and one 30 frames later; 0 = no lines; 0.23.67 (BCS1): default 0\n(log noise; "
                             "owner 2026-12-11)"},
    {"CamScene", "Repair", "0", "0.23.47 (CAM2b, cam.scene.repair): 1 = gamebase f54 gets a copy of a record in converter "
                                "order (flag word +0x18 swapped as an s32,\nthree yaw words through the symbol map) in Xbox "
                                "order - the camera turns behind Lara after a scene as on the Xbox;\n0 = the record as "
                                "converted (nothing applied). The data fix makes it unnecessary"},
    {"CamPath", "Log", "1", "0.23.68 (CAM5, campath.log): 1 = while a camera path plays, one [CamPath] line per second (path "
                            "time, key, wanted and read camera,\nFOV wanted / read); 0 = only the start / end lines"},
    {"CamPath", "EaseMs", "1000", "0.23.68 (CAM5, campath.ease): soft start / stop of campath.play in ms (0 .. 5000, at most "
                                  "a quarter of the path; 0 = full speed\nfrom the first frame); a loop eases in only"},
    {"CamRides", "SkipRides", "0", "0.23.77 (CAM6, cam.skiprides): 1 = a camera ride of the game (reveal_object 3586) ends "
                                   "150 ms after its start:\nthe ride camera's player state is set to its end, the game runs "
                                   "its own end path (end message vt 60, 3586 f5 -> f8,\nthe subclass's end hook vt 64: "
                                   "puzzles advance as after a full ride); 0 = rides play as usual"},
};
const Item kCameraItems[] = {   TRUMENU_MODULE_TABLE(Camera, ITEMS)
    {"cam.scene.log", "bool", "0.23.47: a [CamScene] line per gamebase f54 call (camera after a scene; [CamScene] Log)", false,
     ValCeLog, RunCeLog},
    {"cam.scene.repair", "bool", "0.23.47: f54 gets its record in Xbox order (flag bytes, 3 yaw words; [CamScene] Repair)",
     false, ValCeRepair, RunCeRepair},
    {"cam.scene.state", "info", "0.23.47: byte checks, hook, f54 calls / converter order / repaired / not current, last "
                                "record", false, ValCeState, nullptr, kTmReading},
    // 0.23.68 (CAM5): sub-module Path - every item queued (game thread: the keys, the run and photo.on share it)
    {"campath.key", "action", "0.23.68 [s] [name] [free|lara [z]|intro <id> [z]] [fov <deg>]: the current camera (photo mode: "
                              "the FreeCamera) as the next key, s = seconds from the key before (3)", true, ValCpList,
     RunCpKey, kTmSession},
    {"campath.list", "action", "0.23.68: the keys (position, facing, pitch, look, fov, seconds)", true, ValCpList, RunCpList,
     kTmSession},
    {"campath.del", "action", "0.23.68 <n>|last: drop one key", true, ValCpList, RunCpDel, kTmSession},
    {"campath.clear", "action", "0.23.68: drop every key (a playing path ends)", true, ValCpList, RunCpClear, kTmSession},
    {"campath.save", "action", "0.23.68 <name>: the keys into TruMenu.campaths.txt next to tru.exe (unit + shift as pos.save; "
                               "an older path of the name is replaced)", true, ValCpList, RunCpSave, kTmSession},
    {"campath.load", "action", "0.23.68 <name>: the keys of a saved path (positions follow the unit's shift at play)", true,
     ValCpList, RunCpLoad, kTmSession},
    {"campath.play", "action", "0.23.68 [speed] [loop 0|1]: play the keys on the FreeCamera (photo.on when off; Catmull-Rom, "
                               "from the clock, [CamPath] EaseMs); 0.23.79: the world runs (still = paused), flight = "
                               "photo mode with flight on, floor <z> = never below z", true, ValCpState, RunCpPlay, kTmSession},
    {"campath.stop", "action", "0.23.68: end the path; the camera stays where it is (photo.off = back)", true, ValCpState,
     RunCpStop, kTmSession},
    {"campath.orbit", "action", "0.23.68 <intro> <radius> <height> <s> [deg] [look z]: keys around an object, looking at it "
                                "(replaces the keys)", true, ValCpList, RunCpOrbit, kTmSession},
    {"campath.log", "bool", "0.23.68: one [CamPath] line per second while a path plays ([CamPath] Log)", true, ValCpLog,
     RunCpLog},
    {"campath.ease", "int", "0.23.68 <ms 0 .. 5000>: soft start / stop of campath.play ([CamPath] EaseMs)", true, ValCpEase,
     RunCpEase},
    {"campath.state", "info", "0.23.68: byte checks, keys, the running path, the last end with its reason", false, ValCpState,
     nullptr, kTmReading},
    // 0.23.77 (CAM6): Path - helix keys, shake; sub-module Rides - the game's camera rides
    {"campath.spiral", "action", "0.23.77 <lara|intro|x y z> <r0> <r1> <h0> <h1> <turns> <s> [fov0 fov1] [look z] [around "
                                 "intro] [shake amp [hz]] [fade s] [from deg]: helix keys around a target (replaces the "
                                 "keys; 0.23.78: fade = shake out over the last s, from = start bearing; 0.23.79: point x y "
                                 "z, watch lara, turns 0 = fixed)", true, ValCpList,
     RunCpSpiral, kTmSession},
    {"campath.shake", "action", "0.23.77 <amp 0 .. 500> [hz]: shake on every key (units; 20 = 1 deg wobble; 0 = off)", true,
     ValCpList, RunCpShake, kTmSession},
    {"cam.skiprides", "bool", "0.23.77 0|1: end the game's camera rides at once through the game's own end path (end hook, "
                              "puzzle steps; [CamRides] SkipRides)", false, ValRdWant, RunRdWant},
    {"cam.rides", "action", "0.23.77: the camera rides (reveal_object) of the loaded units: intro, unit, lock +43, end hook, "
                            "running", true, nullptr, RunRdList, kTmSession},
};
const QbRow kCameraRows[] = {   TRUMENU_MODULE_TABLE(Camera, ROWS)
    {"Kamera nach Szene", "Camera after a scene", "-", "cam_scene", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Protokoll je Ausrichtung (f54)", "Log per orientation (f54)", "cam.scene.log", "", kQbBool, -1, kQcNone, 0, kQbWhite,
     0},
    {"Ausrichtung reparieren (wie Xbox)", "Repair orientation (as Xbox)", "cam.scene.repair", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Stand", "State", "cam.scene.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    // 0.23.68 (CAM5): sub-module Path - own camera paths (photo mode's FreeCamera)
    {"Kamerafahrt (eigene)", "Camera path (own)", "-", "cam_path", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Punkt setzen (aktuelle Kamera)", "Add key (current camera)", "campath.key", "", kQbAction, -1, kQcNone, 0, kQbWhite,
     kQfLine},
    {"Punkte auflisten", "List keys", "campath.list", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Abspielen", "Play", "campath.play", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Abspielen in Schleife", "Play looped", "campath.play", "1 1", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Anhalten", "Stop", "campath.stop", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Kreisfahrt um Objekt (Intro Radius H\303\266he s)", "Orbit an object (intro radius height s)", "campath.orbit", "",
     kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Fahrt speichern (Name)", "Save path (name)", "campath.save", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Fahrt laden (Name)", "Load path (name)", "campath.load", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Letzten Punkt l\303\266schen", "Delete last key", "campath.del", "last", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"Alle Punkte l\303\266schen", "Clear all keys", "campath.clear", "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfConfirm},
    {"Protokoll je Sekunde ([CamPath])", "Log every second ([CamPath])", "campath.log", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    // 0.23.77 (CAM6)
    {"Spirale um Ziel (Ziel r0 r1 h0 h1 Runden s)", "Spiral around a target (target r0 r1 h0 h1 turns s)", "campath.spiral",
     "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Wackeln aller Punkte (Weite Hz)", "Shake all keys (amplitude Hz)", "campath.shake", "", kQbAction, -1, kQcNone, 0,
     kQbWhite, kQfLine},
    {"Abspielen, Welt l\303\244uft", "Play, the world runs", "campath.play", "1 0 world", kQbAction, -1, kQcNone, 0, kQbWhite,
     0},
    {"Stand", "State", "campath.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    // 0.23.77 (CAM6): sub-module Rides - the game's own camera rides
    {"Kamerafahrten (Spiel)", "Camera rides (game)", "-", "cam_rides", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Kamerafahrten des Spiels \303\274berspringen", "Skip the game's camera rides", "cam.skiprides", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Kamerafahrten auflisten (geladene Units)", "List camera rides (loaded units)", "cam.rides", "", kQbAction, -1, kQcNone,
     0, kQbWhite, 0},
};
const QbHelp kCameraHelp[] = {   TRUMENU_MODULE_TABLE(Camera, HELP)
    // (help rows hold at most 60 characters per language)
    {"cam.scene.log", "", "Logzeile je Kamera-Ausrichtung nach Szene|Log line per camera orientation after a scene"},
    {"cam.scene.repair", "", "Kamera nach Szene hinter Lara wie Xbox|Camera behind Lara after a scene as on Xbox"},
    {"cam.scene.state", "", "Pr\303\274fungen, Haken, Z\303\244hler, letzter Datensatz|Checks, hook, counters, last record"},
    {"campath.key", "", "Aktuelle Kamera als n\303\244chster Punkt (s, lara, intro)|Current camera as the next key (s, lara, "
                        "intro)"},
    {"campath.list", "", "Punkte: Ort, Blick, Ziel, Sekunden|Keys: place, look, target, seconds"},
    {"campath.play", "", "Fahrt abspielen (Foto-Modus, Tempo, Schleife)|Play the path (photo mode, speed, loop)"},
    {"campath.stop", "", "Fahrt beenden, Kamera bleibt stehen|End the path, the camera stays"},
    {"campath.orbit", "", "Punkte im Kreis um ein Objekt (Intro-Id)|Keys in a circle around an object (intro id)"},
    {"campath.save", "", "Punkte speichern (TruMenu.campaths.txt)|Save the keys (TruMenu.campaths.txt)"},
    {"campath.load", "", "Gespeicherte Fahrt laden|Load a saved path"},
    {"campath.del", "*", "Einen Punkt l\303\266schen (n oder last)|Delete one key (n or last)"},
    {"campath.clear", "", "Alle Punkte l\303\266schen|Delete every key"},
    {"campath.log", "", "Eine [CamPath]-Zeile je Sekunde|One [CamPath] line per second"},
    {"campath.state", "", "Pr\303\274fungen, Punkte, laufende Fahrt, letztes Ende|Checks, keys, running path, last end"},
    {"campath.spiral", "", "Spirale um Ziel (lara / Intro / x y z), r, h, Runden, s|Helix around a target (lara / intro / x y "
                           "z), r, h, turns"},
    {"campath.shake", "", "Wackeln aller Punkte (Weite in Einheiten, Hz), 0 = aus|Shake on every key (amplitude units, Hz), "
                          "0 = off"},
    {"cam.skiprides", "", "Spielfahrten sofort beenden, Ende wie im Spiel (0 / 1)|End the game's camera rides at once (0 / "
                          "1)"},
    {"cam.rides", "", "Kamerafahrten der Units: Intro, Sperre +43, Ende-Haken|Camera rides of the units: intro, lock +43, "
                      "end hook"},
};
const TmSub kCameraSubs[] = {
    {"SceneEnd", "Kamera nach Zwischensequenz / Intro (gamebase f54)", "Camera after a cutscene / intro (gamebase f54)"},
    {"Path", "Eigene Kamerafahrten (Freikamera des Foto-Modus)", "Own camera paths (the photo mode's FreeCamera)"},
    {"Rides", "Kamerafahrten des Spiels \303\274berspringen (reveal_object)", "Skip the game's camera rides (reveal_object)"},
};
const TmModule kCameraModule = {
    "Camera", "Kamera", "Camera",
    kCameraSubs, static_cast<int>(_countof(kCameraSubs)),
    kCameraOpts, static_cast<int>(_countof(kCameraOpts)),
    kCameraItems, static_cast<int>(_countof(kCameraItems)),
    kCameraRows, static_cast<int>(_countof(kCameraRows)),
    kCameraHelp, static_cast<int>(_countof(kCameraHelp)),
    CamReadOptions, CamStart, CamTick, CamShutdown, nullptr, CamItemWhy, CamModuleState,
    nullptr, nullptr, CamPollTick,           // 0.23.69 (TMB2): pollTick - camera paths while the world is paused
};
TmRegistrar g_cameraRegistrar(kCameraModule);

}  // namespace trumenu
