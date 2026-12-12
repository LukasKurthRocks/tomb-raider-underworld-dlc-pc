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
#include "TruMenu_Module.h"
#include <string.h>
#include <stdio.h>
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
};
const Item kCameraItems[] = {   TRUMENU_MODULE_TABLE(Camera, ITEMS)
    {"cam.scene.log", "bool", "0.23.47: a [CamScene] line per gamebase f54 call (camera after a scene; [CamScene] Log)", false,
     ValCeLog, RunCeLog},
    {"cam.scene.repair", "bool", "0.23.47: f54 gets its record in Xbox order (flag bytes, 3 yaw words; [CamScene] Repair)",
     false, ValCeRepair, RunCeRepair},
    {"cam.scene.state", "info", "0.23.47: byte checks, hook, f54 calls / converter order / repaired / not current, last "
                                "record", false, ValCeState, nullptr, kTmReading},
};
const QbRow kCameraRows[] = {   TRUMENU_MODULE_TABLE(Camera, ROWS)
    {"Kamera nach Szene", "Camera after a scene", "-", "cam_scene", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Protokoll je Ausrichtung (f54)", "Log per orientation (f54)", "cam.scene.log", "", kQbBool, -1, kQcNone, 0, kQbWhite,
     0},
    {"Ausrichtung reparieren (wie Xbox)", "Repair orientation (as Xbox)", "cam.scene.repair", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Stand", "State", "cam.scene.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kCameraHelp[] = {   TRUMENU_MODULE_TABLE(Camera, HELP)
    // (help rows hold at most 60 characters per language)
    {"cam.scene.log", "", "Logzeile je Kamera-Ausrichtung nach Szene|Log line per camera orientation after a scene"},
    {"cam.scene.repair", "", "Kamera nach Szene hinter Lara wie Xbox|Camera behind Lara after a scene as on Xbox"},
    {"cam.scene.state", "", "Pr\303\274fungen, Haken, Z\303\244hler, letzter Datensatz|Checks, hook, counters, last record"},
};
const TmSub kCameraSubs[] = {
    {"SceneEnd", "Kamera nach Zwischensequenz / Intro (gamebase f54)", "Camera after a cutscene / intro (gamebase f54)"},
};
const TmModule kCameraModule = {
    "Camera", "Kamera", "Camera",
    kCameraSubs, static_cast<int>(_countof(kCameraSubs)),
    kCameraOpts, static_cast<int>(_countof(kCameraOpts)),
    kCameraItems, static_cast<int>(_countof(kCameraItems)),
    kCameraRows, static_cast<int>(_countof(kCameraRows)),
    kCameraHelp, static_cast<int>(_countof(kCameraHelp)),
    CeReadOptions, CeStart, CeTick, CeShutdown, nullptr, CeItemWhy, CeModuleState,
};
TmRegistrar g_cameraRegistrar(kCameraModule);

}  // namespace trumenu
