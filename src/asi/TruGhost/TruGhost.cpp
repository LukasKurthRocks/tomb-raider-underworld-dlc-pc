// TruGhost.asi - shows a remote player as a "ghost" in the same level of the PC tru.exe (Steam, Tomb Raider:
// Underworld, image base 0x400000). Display only: no interaction, no game object of the level is changed.
//
// What it does (README.md has the details and the section "Security"):
//   sample   Once per pad poll (at most every 10 ms) the plugin reads the own player's state from the game's memory:
//            main state [0xe7ed60] == 1, player instance [0xe7f094], main stream unit [0xe7f148], the player's unit
//            (+0xe0), position (+0x20), yaw (+0x38) and the animation id of section 0
//            ([[[inst+0x280]+0x14]+0x80]+0x5a, the read of the game's 0x5b1fc0). Reads only, no game call.
//   echo     [Ghost] Mode=echo: the ghost is the own player EchoDelayMs ago. No socket, no thread, no network.
//   net      [Ghost] Mode=net: one UDP socket bound to BindAddress:BindPort, served by a worker thread that never
//            touches the game. It sends the own state SendRate times a second to PeerAddress:PeerPort as one fixed
//            48-byte datagram (protocol v0, reference tools/ghost_net.py) and takes datagrams from exactly that
//            address and port; each one is validated completely before a field is used.
//   figure   [Ghost] Figure=1: a plain game object (FigureObject, default the DLC character "doppelganger") is born
//            with the game's INSTANCE_BirthObjectNoParent 0x5bd0f0 and placed every game frame with
//            INSTANCE_SetPosition 0x5b4100 / INSTANCE_SetRotation 0x5b4040 at the ghost's position; removed with
//            INSTANCE_ReallyRemoveInstance 0x5bc4e0 when the ghost is gone. Game thread only (the pad poll).
//            Without Figure=1 nothing is born: the ghost's state is logged and handed out by the export TruGhostPeer.
//
// Hook: only when Enabled=1, the per-frame pad poll (tru+0x84b82, call dword ptr [0x00a02b8c]) by the project's
// chaining rule shared with TruMenu / TruLink / TruShadowPower: wrap the pointer once, re-wrap only when the slot holds
// XInputGetState again, thread-local re-entry guard that calls the real function.
//
// Every game address is checked against the expected bytes first; on a mismatch that part stays off and the reason
// is logged. Every game call runs inside __try; an exception switches the figure off until the next game start.
// Positions are relative to the main stream unit (the game recentres the world at every unit change), so a ghost is
// shown only while both players have the same main unit.

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "../TruLog.h"                      // date + time in every log line, session header
#pragma comment(lib, "ws2_32.lib")

extern "C" __declspec(dllexport) const char *TruGhostVersion();

namespace {

const char *const kVersion =
    "TruGhost 0.2 (2026-12-05: a remote player's ghost in the same level - protocol v0, one 48-byte UDP datagram per "
    "tick; echo mode without any network; figure behind [Ghost] Figure=1; off by default; 0.2 = the fixes of the "
    "second code review, no new function)";

// ====================================================================================================================
// Protocol v0 (pure functions, no game access; the same rules as tools/ghost_net.py, compared by SelfTest.cpp)
// ====================================================================================================================
const int kPacketLen = 48;
const BYTE kMagic[4] = {'T', 'R', 'G', 'H'};
const BYTE kProtoVersion = 0, kKindState = 1;
const WORD kFlagPlaying = 1;
const WORD kUnitNone = 0xffff, kUnitMax = 0x7fff;
const WORD kAnimUnknown = 0xffff, kAnimMax = 4095;
const float kPosLimit = 500000.0f, kYawLimit = 100.0f;
const int kRatePerSecond = 60;              // datagrams taken per second (token bucket of the same size)
const double kSilenceMs = 3000.0;           // after this silence any sequence number is taken (the peer restarted)
const double kPeerTimeoutMs = 3000.0;       // no valid datagram for this long: the ghost is gone
const int kRecvBuffer = 128;                // fixed receive buffer; a longer datagram is dropped unread
const float kTwoPi = 6.28318530718f, kPi = 3.14159265359f;

enum Verdict { kOk = 0, kShort, kLong, kBadMagic, kBadVersion, kBadKind, kBadLength, kBadCrc, kBadRoom, kBadFlags,
               kBadUnit, kNonFinite, kRangePos, kRangeYaw, kBadAnim, kVerdictCount };
const char *const kVerdictNames[kVerdictCount] = {"ok", "short", "long", "magic", "version", "kind", "length", "crc",
                                                  "room", "flags", "unit", "nonfinite", "range_pos", "range_yaw",
                                                  "anim"};
enum Drop { kDropSender = 100, kDropRate = 101, kDropOld = 102 };

struct State {
    DWORD seq, timeMs;
    WORD mainUnit, playerUnit;
    float pos[3];
    float yaw;
    WORD anim, flags;
};

DWORD Crc32(const BYTE *data, int length) {                  // IEEE 802.3 (zlib crc32)
    DWORD crc = 0xffffffff;
    for (int i = 0; i < length; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320 & (0 - (crc & 1)));
    }
    return ~crc;
}
WORD Get16(const BYTE *p) { return static_cast<WORD>(p[0] | (p[1] << 8)); }
DWORD Get32(const BYTE *p) {
    return static_cast<DWORD>(p[0]) | (static_cast<DWORD>(p[1]) << 8) | (static_cast<DWORD>(p[2]) << 16) |
           (static_cast<DWORD>(p[3]) << 24);
}
void Put16(BYTE *p, WORD v) { p[0] = static_cast<BYTE>(v); p[1] = static_cast<BYTE>(v >> 8); }
void Put32(BYTE *p, DWORD v) {
    p[0] = static_cast<BYTE>(v); p[1] = static_cast<BYTE>(v >> 8);
    p[2] = static_cast<BYTE>(v >> 16); p[3] = static_cast<BYTE>(v >> 24);
}
float BitsToFloat(DWORD bits) { float f; memcpy(&f, &bits, 4); return f; }
DWORD FloatToBits(float f) { DWORD bits; memcpy(&bits, &f, 4); return bits; }
bool FiniteBits(DWORD bits) { return (bits & 0x7f800000) != 0x7f800000; }
bool Finite(float f) { return FiniteBits(FloatToBits(f)); }

// The whole datagram is checked before a field is used; the order is part of the protocol. `length` is what the
// socket returned for the fixed buffer - no field of the packet is ever used as a length, an index or an address.
int Validate(const BYTE *d, int length, DWORD room, State *out) {
    if (length < kPacketLen) return kShort;
    if (length > kPacketLen) return kLong;
    if (memcmp(d, kMagic, 4) != 0) return kBadMagic;
    if (d[4] != kProtoVersion) return kBadVersion;
    if (d[5] != kKindState) return kBadKind;
    if (Get16(d + 6) != kPacketLen) return kBadLength;
    if (Get32(d + 44) != Crc32(d, 44)) return kBadCrc;
    if (Get32(d + 8) != room) return kBadRoom;
    const WORD flags = Get16(d + 42);
    if (flags & ~kFlagPlaying) return kBadFlags;
    const WORD mainUnit = Get16(d + 20), playerUnit = Get16(d + 22);
    if (flags & kFlagPlaying) {
        if (mainUnit > kUnitMax || playerUnit > kUnitMax) return kBadUnit;
    } else if ((mainUnit > kUnitMax && mainUnit != kUnitNone) || (playerUnit > kUnitMax && playerUnit != kUnitNone)) {
        return kBadUnit;
    }
    for (int i = 0; i < 4; ++i)
        if (!FiniteBits(Get32(d + 24 + 4 * i))) return kNonFinite;
    float v[4];
    for (int i = 0; i < 4; ++i) v[i] = BitsToFloat(Get32(d + 24 + 4 * i));
    for (int i = 0; i < 3; ++i)
        if (fabsf(v[i]) > kPosLimit) return kRangePos;
    if (fabsf(v[3]) > kYawLimit) return kRangeYaw;
    const WORD anim = Get16(d + 40);
    if (anim > kAnimMax && anim != kAnimUnknown) return kBadAnim;
    if (out) {
        out->seq = Get32(d + 12);
        out->timeMs = Get32(d + 16);
        out->mainUnit = mainUnit;
        out->playerUnit = playerUnit;
        out->pos[0] = v[0]; out->pos[1] = v[1]; out->pos[2] = v[2];
        out->yaw = v[3];
        out->anim = anim;
        out->flags = flags;
    }
    return kOk;
}

void Pack(const State &s, DWORD room, BYTE *d) {
    memcpy(d, kMagic, 4);
    d[4] = kProtoVersion;
    d[5] = kKindState;
    Put16(d + 6, static_cast<WORD>(kPacketLen));
    Put32(d + 8, room);
    Put32(d + 12, s.seq);
    Put32(d + 16, s.timeMs);
    Put16(d + 20, s.mainUnit);
    Put16(d + 22, s.playerUnit);
    for (int i = 0; i < 3; ++i) Put32(d + 24 + 4 * i, FloatToBits(s.pos[i]));
    Put32(d + 36, FloatToBits(s.yaw));
    Put16(d + 40, s.anim);
    Put16(d + 42, s.flags);
    Put32(d + 44, Crc32(d, 44));
}

void IdleState(State *s) {                   // "not playing": the peer hides the ghost
    memset(s, 0, sizeof(*s));
    s->mainUnit = s->playerUnit = kUnitNone;
    s->anim = kAnimUnknown;
}

bool SeqNewer(DWORD seq, DWORD last) {       // 32-bit wrap-around order
    const DWORD diff = seq - last;
    return diff != 0 && diff < 0x80000000;
}

// the receive rules: one peer, rate limit, full validation, newest sequence number only
struct Receiver {
    double tokens, lastFill, lastMs;
    bool haveFill, haveSeq;
    DWORD lastSeq;
    LONG counts[kVerdictCount];
    LONG dropSender, dropRate, dropOld;
};
void ReceiverInit(Receiver *r) {
    memset(r, 0, sizeof(*r));
    r->tokens = kRatePerSecond;
}
int ReceiverTake(Receiver *r, const BYTE *d, int length, bool fromPeer, DWORD room, double nowMs, State *out) {
    if (!fromPeer) { ++r->dropSender; return kDropSender; }
    if (r->haveFill) {
        r->tokens += (nowMs - r->lastFill) * kRatePerSecond / 1000.0;
        if (r->tokens > kRatePerSecond) r->tokens = kRatePerSecond;
    }
    r->haveFill = true;
    r->lastFill = nowMs;
    if (r->tokens < 1.0) { ++r->dropRate; return kDropRate; }
    r->tokens -= 1.0;
    State s;
    const int verdict = Validate(d, length, room, &s);
    if (verdict != kOk) { ++r->counts[verdict]; return verdict; }
    const bool silent = !r->haveSeq || nowMs - r->lastMs > kSilenceMs;
    if (!silent && !SeqNewer(s.seq, r->lastSeq)) { ++r->dropOld; return kDropOld; }
    r->haveSeq = true;
    r->lastSeq = s.seq;
    r->lastMs = nowMs;
    ++r->counts[kOk];
    *out = s;
    return kOk;
}

float LerpYaw(float a, float b, float t) {   // the short way round
    float d = fmodf(b - a, kTwoPi);
    if (d > kPi) d -= kTwoPi;
    if (d < -kPi) d += kTwoPi;
    return a + d * t;
}

// the ghost as the game thread uses it
struct View {
    bool have;                               // a state exists (not timed out)
    WORD flags, mainUnit, playerUnit, anim;
    float pos[3];
    float yaw;
    double ageMs;
};
void ViewFrom(const State &s, View *v) {
    v->have = true;
    v->flags = s.flags; v->mainUnit = s.mainUnit; v->playerUnit = s.playerUnit; v->anim = s.anim;
    memcpy(v->pos, s.pos, sizeof(v->pos));
    v->yaw = s.yaw;
}
// between a (older) and b (newer) at t = 0 .. 1; only when both are playing in the same main unit, else b / a as is
void ViewBetween(const State &a, const State &b, float t, View *v) {
    if (!(a.flags & kFlagPlaying) || !(b.flags & kFlagPlaying) || a.mainUnit != b.mainUnit) {
        ViewFrom(t >= 1.0f ? b : a, v);
        return;
    }
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    ViewFrom(b, v);
    for (int i = 0; i < 3; ++i) v->pos[i] = a.pos[i] + (b.pos[i] - a.pos[i]) * t;
    v->yaw = LerpYaw(a.yaw, b.yaw, t);
}
// defence in depth: checked again right before a game call takes the values
bool ViewSane(const View &v) {
    for (int i = 0; i < 3; ++i)
        if (!Finite(v.pos[i]) || fabsf(v.pos[i]) > kPosLimit) return false;
    return Finite(v.yaw) && fabsf(v.yaw) <= kYawLimit && v.mainUnit <= kUnitMax;
}

// ====================================================================================================================
// Options, log
// ====================================================================================================================
int g_enabled = 0;                           // [Ghost] Enabled - 0: nothing is hooked, no socket, no thread
int g_modeNet = 0;                           // Mode=net (1) / echo (0)
int g_echoDelayMs = 3000;
int g_figureOn = 0;                          // Figure (read again once a second)
char g_figureName[64] = "doppelganger";      // FigureObject; stays valid for the game (the tracker keeps the pointer)
int g_record = 0, g_logLevel = 1, g_sendRate = 20, g_bindPort = 47800, g_peerPort = 47801;
DWORD g_room = 0;
char g_bindText[32] = "127.0.0.1", g_peerText[32] = "127.0.0.1";
sockaddr_in g_bindAddr, g_peerAddr;

char g_dir[MAX_PATH], g_logPath[MAX_PATH], g_iniPath[MAX_PATH], g_tracePath[MAX_PATH];
CRITICAL_SECTION g_logLock, g_lock;          // g_lock: g_local / g_rx* / g_pub (game thread <-> net thread / exports)
volatile LONG g_stop = 0;

void Log(int level, _Printf_format_string_ const char *fmt, ...) {
    if (level > g_logLevel || !g_logPath[0]) return;
    char line[700];
    int n = TruLogStamp(line, sizeof(line));
    va_list ap;
    va_start(ap, fmt);
    if (n > 0) _vsnprintf_s(line + n, sizeof(line) - n, _TRUNCATE, fmt, ap);
    va_end(ap);
    EnterCriticalSection(&g_logLock);
    FILE *f = nullptr;
    if (fopen_s(&f, g_logPath, "a") == 0 && f) {
        TruLogSessionStart(f, "TruGhost", TruGhostVersion());
        fputs(line, f);
        fputs("\n", f);
        fclose(f);
    }
    LeaveCriticalSection(&g_logLock);
}

double NowMs() {
    static LARGE_INTEGER freq;
    LARGE_INTEGER now;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
}

int IniInt(const char *key, int fallback, int low, int high) {
    int v = static_cast<int>(GetPrivateProfileIntA("Ghost", key, fallback, g_iniPath));
    if (v < low) v = low;
    if (v > high) v = high;
    return v;
}

// a.b.c.d (numbers only - no host names, so no name lookup ever leaves the PC)
bool ParseIp(const char *text, sockaddr_in *out, int port) {
    memset(out, 0, sizeof(*out));
    out->sin_family = AF_INET;
    out->sin_port = htons(static_cast<u_short>(port));
    for (const char *p = text; *p; ++p)
        if (!(isdigit(static_cast<unsigned char>(*p)) || *p == '.')) return false;
    return inet_pton(AF_INET, text, &out->sin_addr) == 1;
}
bool IsLoopback(const sockaddr_in &a) { return (ntohl(a.sin_addr.s_addr) >> 24) == 127; }

void ReadOptions() {
    g_enabled = IniInt("Enabled", 0, 0, 1);
    char mode[16];
    GetPrivateProfileStringA("Ghost", "Mode", "echo", mode, sizeof(mode), g_iniPath);
    g_modeNet = _stricmp(mode, "net") == 0 ? 1 : 0;
    g_echoDelayMs = IniInt("EchoDelayMs", 3000, 500, 30000);
    g_figureOn = IniInt("Figure", 0, 0, 1);
    char name[64];
    GetPrivateProfileStringA("Ghost", "FigureObject", "doppelganger", name, sizeof(name), g_iniPath);
    size_t len = 0;
    bool clean = name[0] != 0;
    for (; name[len]; ++len) {
        const char c = name[len];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) clean = false;
    }
    if (clean) strncpy_s(g_figureName, sizeof(g_figureName), name, _TRUNCATE);   // else the default stays
    g_record = IniInt("Record", 0, 0, 1);
    g_logLevel = IniInt("LogLevel", 1, 0, 3);
    g_sendRate = IniInt("SendRate", 20, 1, 30);
    g_bindPort = IniInt("BindPort", 47800, 1024, 65535);
    g_peerPort = IniInt("PeerPort", 47801, 1024, 65535);
    g_room = static_cast<DWORD>(GetPrivateProfileIntA("Ghost", "Room", 0, g_iniPath));
    GetPrivateProfileStringA("Ghost", "BindAddress", "127.0.0.1", g_bindText, sizeof(g_bindText), g_iniPath);
    GetPrivateProfileStringA("Ghost", "PeerAddress", "127.0.0.1", g_peerText, sizeof(g_peerText), g_iniPath);
}

// ====================================================================================================================
// Game memory (reads inside __try; nothing below 64 KB is ever mapped in the game)
// ====================================================================================================================
const DWORD kImageBase = 0x00400000;
const DWORD kPadPointer = 0x00a02b8c;        // filled by the game: "XInputGetState"; called by the per-frame pad poll
const DWORD kGameTracker = 0x00e7f088;       // +0xc player instance, +0xb9 level change request, +0xc0 main unit id
const DWORD kPlayerPtr = 0x00e7f094;
const DWORD kUnitId = 0x00e7f148;            // id of the main stream unit (-1 while a main load is pending)
const DWORD kMainState = 0x00e7ed60;         // 1 = in a level
const DWORD kGameClock = 0x00e7f15c;
const DWORD kFirstInstance = 0x00d98d54;     // instance list, next = +8
const DWORD kInstancePool = 0x00d98f60;      // [..] = start of the instance pool, 0xbc000 long (0x5b40e0)
const DWORD kStreamUnits = 0x00dbab40, kStreamUnitsEnd = 0x00dbc640, kStreamUnitSize = 0xd8;   // +0 id, +4 state
const DWORD kObjectTable = 0x00db7400;       // 0xcc entries of 0x24: +8 object, +0xc s16 id, +0xe u16 status
const int kObjectEntries = 0xcc;
const DWORD kObjNames = 0x00db94d0;          // pointer: +0 count, name of object id n at +n*8
const DWORD kInstPosition = 0x20, kInstRotation = 0x30, kInstStamp = 0x44, kInstUnit = 0xe0, kInstAnim = 0x280;

bool ReadBytes(DWORD address, void *out, size_t size) {
    if (address < 0x10000) return false;
    __try {
        memcpy(out, reinterpret_cast<const void *>(address), size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool ReadDword(DWORD address, DWORD *value) { return ReadBytes(address, value, 4); }
bool ReadWord(DWORD address, WORD *value) { return ReadBytes(address, value, 2); }
bool ReadByte(DWORD address, BYTE *value) { return ReadBytes(address, value, 1); }
bool ReadFloats(DWORD address, float *out, int count) { return ReadBytes(address, out, 4 * static_cast<size_t>(count)); }
bool ReadString(DWORD address, char *out, size_t size) {
    out[0] = 0;
    if (address < 0x10000 || !size) return false;
    __try {
        const volatile char *p = reinterpret_cast<const volatile char *>(address);
        size_t i = 0;
        for (; i + 1 < size && p[i]; ++i) out[i] = p[i];
        out[i] = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = 0;
        return false;
    }
}

bool HexBytesAt(DWORD address, const char *hex) {
    BYTE expected[64], found[64];
    size_t n = 0;
    for (const char *p = hex; *p && n < sizeof(expected);) {
        if (*p == ' ') { ++p; continue; }
        const char pair[3] = {p[0], p[1], 0};
        expected[n++] = static_cast<BYTE>(strtoul(pair, nullptr, 16));
        p += 2;
    }
    return ReadBytes(address, found, n) && memcmp(found, expected, n) == 0;
}

struct Check { DWORD at; const char *hex; const char *what; };
// needed for every mode: the hook site and what the sampler reads
const Check kBaseChecks[] = {
    {0x00484b82, "ff158c2ba000", "per-frame pad poll: call [0xa02b8c]"},
    {0x00741764, "8b0d94f0e700", "a reader of the player instance [0xe7f094]"},
    {0x005d56e0, "a160ede700 83f806", "main state [0xe7ed60]"},
    {0x005dfc88, "8b1548f1e700 3b90e0000000", "game loop: main unit [0xe7f148] against player +0xe0"},
    {0x005df8c0, "56 8b742408 57 56 e8d45e0600 8b7c2414 83c404 80bfb900000000 754d 834f2c01",
     "level change request: GameTracker +0xb9"},
    {0x005b6e6e, "f7461800000010 8b4e20 8b5624 8b4628 898ec0000000", "instance loop: old position +0xc0 = +0x20"},
    {0x005b4053, "8d7b30", "INSTANCE_SetRotation: rotation at +0x30"},
    {0x005b1fc0, "8b442404 8b8880020000 8b542408 8b4914 52 e8191de8ff 0fb7405a c3",
     "current animation: [[inst+0x280]+0x14] section, id u16 +0x5a"},
    {0x00433cf0, "8b442404 6bc070 038180000000 c20400", "animation section n = [processor+0x80] + n * 0x70"},
};
// needed for Figure=1: every game function the figure calls and every field it relies on
const Check kFigureChecks[] = {
    {0x005bf7b0, "81ec04010000 a1e8d78b00 33c4 89842400010000 8b842408010000 50 8d442404 50 e89a81ebff 83c408 "
                 "e87233ebff 8b10 8b5208 8d0c24 51 8bc8 ffd2", "DRM exists 0x5bf7b0"},
    {0x00477970, "8b442408 8b4c2404 50 682438a000 68bc438400 51 e86cc23900 83c410 c3", "LOAD_UnitFileName"},
    {0x008443bc, "25732573 2e64726d 00", "format \"%s%s.drm\""},
    {0x00472b50, "a178e29c00 c3", "GetFS"},
    {0x005c17d0, "56 57 8b7c240c 57 e894dfffff 8bf0 83c404 85f6 750e 57 68b8418500 e86073ebff 83c408 6a00 56 "
                 "e855fdffff", "STREAM_GetObjectTrackerByName"},
    {0x005c17fb, "83c408 83f8ff 5f 5e 7503 33c0 c3 8d04c0 8d04850074db00 c3", "... returns the tracker entry"},
    {0x005c15c6, "66837e0e00 7459", "tracker status +0xe"},
    {0x005c1670, "66c7460e0100 66896e0c", "new tracker entry: status 1, id +0xc"},
    {0x005bf2d4, "b80074db00 b9cc000000 57 90 6683780e02 7508 0fbf780c 3bfa", "loaded test: status 2"},
    {0x005bd0f0, "55 8bec 83e4f0 83ec24 53 56 57 8b7d18 85ff 897c242c 0f8455010000 8b07 f6400810 0f8549010000 "
                 "e8d45dffff 8bf0 85f6", "INSTANCE_BirthObjectNoParent"},
    {0x005bd180, "8b03 f30f10051c118400 894620 8b4b04 894e24 8b5308 895628 8b430c 89462c 8b0f 894e30",
     "birth copies position / rotation into +0x20 / +0x30"},
    {0x005bd257, "8bc6 5f 5e 5b 8be5 5d c3", "birth returns the instance"},
    {0x00780aaf, "6a01 6a00 53 52 83c030 50 57 51 e830c6e3ff 8bf0 83c41c",
     "script native: birth(unit, &pos, &rot, x, object, 0, 1)"},
    {0x005bf770, "8b0dd094db00 56 33f6 3931 57 7e27 8b7c240c 8b44f108", "object name -> id over [0xdb94d0]"},
    {0x005c5410, "56 8b742408 f7461400000200 8b4610 57 8b7834", "object init dispatcher: type = object +0x34"},
    {0x005c545e, "85ff 7d0d 6888f0e700 56 e8036fffff", "type < 0 -> generic init 0x5bc370"},
    {0x005b4100, "e9ab140100", "INSTANCE_SetPosition -> 0x5c55b0"},
    {0x005c55b0, "55 8bec 83e4f0 83ec24 8b450c 0f2800", "... aligned vector (movaps)"},
    {0x005b4040, "55 8bec 83e4f0 83ec54 53 8b5d08 56 8b750c 57 56 8d7b30", "INSTANCE_SetRotation"},
    {0x005bc4e0, "53 56 8b74240c 33db 395e60 57", "INSTANCE_ReallyRemoveInstance"},
    {0x005b39d0, "8b4c2404 85c9 740e 8b01 85c0 7408 8b5044 3b5104 7402 33c0 c3", "handle rule: [inst+0x44] == stamp"},
    {0x005b2ec6, "890d548dd900", "instance list head [0xd98d54]"},
    {0x005d467d, "8b35548dd900 85f6 7410 56 e8e377feff 8b7608", "instance list walk: next = +8"},
    {0x005b40e0, "8b442404 8b0d608fd900 3bc1 720a 81c100c00b00 3bc1 7202", "instance pool [0xd98f60] + 0xbc000"},
    {0x005c1b50, "56 8b742408 33c0 33d2 b940abdb00 8bff 80790402 7504 3931 7413 81c1d8000000 83c201 81f940c6db00",
     "stream unit lookup: table 0xdbab40, state 2 = loaded"},
};
bool RunChecks(const Check *rows, int count, const char *group) {
    int bad = 0;
    for (int i = 0; i < count; ++i) {
        if (HexBytesAt(rows[i].at, rows[i].hex)) continue;
        ++bad;
        Log(0, "%s check failed at 0x%08lx (%s)", group, rows[i].at, rows[i].what);
    }
    Log(1, "%s checks: %d of %d ok", group, count - bad, count);
    return bad == 0;
}
bool g_baseOk = false, g_figureOk = false;

bool LevelChangePending() {                  // GameTracker +0xb9: a level change request waits
    BYTE busy = 1;
    return !ReadByte(kGameTracker + 0xb9, &busy) || busy != 0;
}

bool UnitLoaded(DWORD unit) {                // the game's lookup 0x5c1b50: id at +0, state byte +4 == 2
    for (DWORD e = kStreamUnits; e < kStreamUnitsEnd; e += kStreamUnitSize) {
        DWORD id = 0;
        BYTE state = 0;
        if (ReadByte(e + 4, &state) && state == 2 && ReadDword(e, &id) && id == unit) return true;
    }
    return false;
}

// the own player's state; flags 0 (not playing) unless everything is readable and inside the protocol's ranges
DWORD g_localPlayer = 0;                     // the player instance of the last sample (0 = no level)
void SampleLocal(State *s) {
    IdleState(s);
    DWORD state = 0, player = 0, mainUnit = 0, playerUnit = 0;
    g_localPlayer = 0;
    if (!g_baseOk || !ReadDword(kPlayerPtr, &player) || !player) return;
    g_localPlayer = player;
    if (!ReadDword(kMainState, &state) || state != 1) return;   // pause, cinematic states, loading: "not playing"
    if (!ReadDword(kUnitId, &mainUnit) || mainUnit > kUnitMax) return;
    if (!ReadDword(player + kInstUnit, &playerUnit) || playerUnit > kUnitMax) return;
    float p[3], r[3];
    if (!ReadFloats(player + kInstPosition, p, 3) || !ReadFloats(player + kInstRotation, r, 3)) return;
    for (int i = 0; i < 3; ++i)
        if (!Finite(p[i]) || fabsf(p[i]) > kPosLimit) return;
    if (!Finite(r[2])) return;
    float yaw = r[2];
    if (fabsf(yaw) > kYawLimit) yaw = fmodf(yaw, kTwoPi);
    s->mainUnit = static_cast<WORD>(mainUnit);
    s->playerUnit = static_cast<WORD>(playerUnit);
    memcpy(s->pos, p, sizeof(s->pos));
    s->yaw = yaw;
    s->flags = kFlagPlaying;
    // animation id of section 0, the read of the game's 0x5b1fc0 without the call (anim component -> processor ->
    // section array -> u16 +0x5a); a compare / log value only
    DWORD component = 0, processor = 0, sections = 0;
    WORD anim = 0;
    if (ReadDword(player + kInstAnim, &component) && component && ReadDword(component + 0x14, &processor) && processor &&
        ReadDword(processor + 0x80, &sections) && sections && ReadWord(sections + 0x5a, &anim) && anim <= kAnimMax)
        s->anim = anim;
}

// ====================================================================================================================
// Shared state: game thread <-> net thread / exports (under g_lock)
// ====================================================================================================================
State g_local;                               // the newest own sample (game thread writes, net thread sends it)
double g_localAt = 0.0;
State g_rxPrev, g_rxLast;                    // the two newest valid peer states (net thread writes)
double g_rxPrevAt = 0.0, g_rxLastAt = 0.0;
int g_rxCount = 0;
View g_pub;                                  // what the game thread showed last (export TruGhostPeer)
bool g_pubVisible = false;
LONG g_rxOk = 0, g_rxDropped = 0, g_txSent = 0, g_txErrors = 0;   // totals for the status line

// ---- echo mode: the own samples of the last 40 s (game thread only) ----
struct Sample { State s; double at; };
const int kRingSize = 4096;
Sample g_ring[kRingSize];
int g_ringHead = 0, g_ringCount = 0;         // head = next write position

void RingPush(const State &s, double at) {
    g_ring[g_ringHead].s = s;
    g_ring[g_ringHead].at = at;
    g_ringHead = (g_ringHead + 1) % kRingSize;
    if (g_ringCount < kRingSize) ++g_ringCount;
}
void EchoView(double now, View *v) {
    memset(v, 0, sizeof(*v));
    const double want = now - g_echoDelayMs;
    for (int back = 1; back <= g_ringCount; ++back) {
        const Sample &a = g_ring[(g_ringHead - back + 2 * kRingSize) % kRingSize];
        if (a.at > want) continue;
        if (back == 1) { ViewFrom(a.s, v); v->ageMs = now - a.at; return; }
        const Sample &b = g_ring[(g_ringHead - back + 1 + 2 * kRingSize) % kRingSize];
        const double span = b.at - a.at;
        ViewBetween(a.s, b.s, span > 0.0 ? static_cast<float>((want - a.at) / span) : 0.0f, v);
        v->ageMs = now - want;
        return;
    }
}
void NetView(double now, View *v) {
    memset(v, 0, sizeof(*v));
    State prev, last;
    double prevAt, lastAt;
    int count;
    EnterCriticalSection(&g_lock);
    prev = g_rxPrev; last = g_rxLast; prevAt = g_rxPrevAt; lastAt = g_rxLastAt; count = g_rxCount;
    LeaveCriticalSection(&g_lock);
    if (count < 1 || now - lastAt > kPeerTimeoutMs) return;
    const double span = lastAt - prevAt;
    if (count >= 2 && span > 0.0 && span <= 500.0) ViewBetween(prev, last, static_cast<float>((now - lastAt) / span), v);
    else ViewFrom(last, v);
    v->ageMs = now - lastAt;
}

// ====================================================================================================================
// Net thread (Mode=net only). It never reads game memory and never calls the game.
// ====================================================================================================================
DWORD WINAPI NetThread(LPVOID) {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { Log(0, "net: WSAStartup failed - no network"); return 0; }
    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) { Log(0, "net: socket failed (%d) - no network", WSAGetLastError()); WSACleanup(); return 0; }
    BOOL exclusive = TRUE;                   // no other process may bind the same port next to this one
    setsockopt(sock, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char *>(&exclusive), sizeof(exclusive));
    u_long nonBlocking = 1;
    ioctlsocket(sock, FIONBIO, &nonBlocking);
    if (bind(sock, reinterpret_cast<const sockaddr *>(&g_bindAddr), sizeof(g_bindAddr)) != 0) {
        Log(0, "net: bind %s:%d failed (%d) - no network (port in use, or the address is not one of this PC)",
            g_bindText, g_bindPort, WSAGetLastError());
        closesocket(sock);
        WSACleanup();
        return 0;
    }
    Log(1, "net: UDP socket bound to %s:%d, peer %s:%d (datagrams from any other address or port are dropped), room "
        "%lu, %d packets a second out, at most %d a second in", g_bindText, g_bindPort, g_peerText, g_peerPort, g_room,
        g_sendRate, kRatePerSecond);
    Receiver rx;
    ReceiverInit(&rx);
    DWORD seq = 0;
    const double interval = 1000.0 / g_sendRate, start = NowMs();
    double nextSend = start, nextStat = start + 10000.0;
    LONG statOk = 0, statDropped = 0, statTxErrors = 0;
    int sendError = 0;                       // 0.2: the code of the last failed send, for the status line
    bool first = true, selectFailed = false;
    while (!g_stop) {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(sock, &readable);
        timeval wait = {0, 5000};
        const int ready = select(0, &readable, nullptr, nullptr, &wait);
        if (ready < 0) {                     // 0.2: a failed select returns at once - the loop's only wait is gone
            if (!selectFailed) {
                selectFailed = true;
                Log(0, "net: select failed (%d) - the thread now waits 5 ms a round itself (sending goes on)",
                    WSAGetLastError());
            }
            Sleep(5);
        }
        if (ready > 0) {
            for (int i = 0; i < 32; ++i) {   // at most 32 datagrams per round, then the send gets its turn
                BYTE buffer[kRecvBuffer];
                sockaddr_in from;
                int fromSize = sizeof(from);
                memset(&from, 0, sizeof(from));
                int length = recvfrom(sock, reinterpret_cast<char *>(buffer), sizeof(buffer), 0,
                                      reinterpret_cast<sockaddr *>(&from), &fromSize);
                if (length == SOCKET_ERROR) {
                    const int error = WSAGetLastError();
                    if (error == WSAEWOULDBLOCK) break;
                    if (error == WSAEMSGSIZE) { ++rx.counts[kLong]; InterlockedIncrement(&g_rxDropped); }
                    continue;                // e.g. WSAECONNRESET after a send to a closed port
                }
                const bool fromPeer = fromSize >= static_cast<int>(sizeof(sockaddr_in)) && from.sin_family == AF_INET &&
                                      from.sin_addr.s_addr == g_peerAddr.sin_addr.s_addr &&
                                      from.sin_port == g_peerAddr.sin_port;
                State s;
                const double now = NowMs();
                if (ReceiverTake(&rx, buffer, length, fromPeer, g_room, now, &s) != kOk) {
                    InterlockedIncrement(&g_rxDropped);
                    continue;
                }
                InterlockedIncrement(&g_rxOk);
                EnterCriticalSection(&g_lock);
                g_rxPrev = g_rxLast; g_rxPrevAt = g_rxLastAt;
                g_rxLast = s; g_rxLastAt = now;
                if (g_rxCount < 2) ++g_rxCount;
                LeaveCriticalSection(&g_lock);
                if (first) {
                    first = false;
                    Log(1, "net: first valid packet from the peer: seq %lu, flags %u, unit %u / %u, position %.0f %.0f "
                        "%.0f, yaw %.2f, anim %u", s.seq, s.flags, s.mainUnit, s.playerUnit, s.pos[0], s.pos[1], s.pos[2],
                        s.yaw, s.anim);
                }
            }
        }
        const double now = NowMs();
        if (now >= nextSend) {
            State s;
            double at;
            EnterCriticalSection(&g_lock);
            s = g_local; at = g_localAt;
            LeaveCriticalSection(&g_lock);
            const bool fresh = at > 0.0 && now - at <= 1000.0;
            if (!fresh) IdleState(&s);       // the game does not poll (loading, front end): "not playing", twice a second
            s.seq = ++seq;
            s.timeMs = static_cast<DWORD>(now - start);
            BYTE packet[kPacketLen];
            Pack(s, g_room, packet);
            const int sent = sendto(sock, reinterpret_cast<const char *>(packet), kPacketLen, 0,
                                    reinterpret_cast<const sockaddr *>(&g_peerAddr), sizeof(g_peerAddr));
            if (sent == kPacketLen) InterlockedIncrement(&g_txSent);
            else { sendError = sent == SOCKET_ERROR ? WSAGetLastError() : -1; InterlockedIncrement(&g_txErrors); }
            nextSend += fresh ? interval : 500.0;
            if (nextSend < now) nextSend = now + (fresh ? interval : 500.0);
        }
        if (now >= nextStat) {
            nextStat = now + 10000.0;
            const LONG dropped = g_rxDropped, txErrors = g_txErrors;
            // 0.2: new send errors are a reason for the line too (before, they showed only with LogLevel 2)
            if (g_logLevel >= 2 || dropped != statDropped || txErrors != statTxErrors ||
                (rx.counts[kOk] != 0) != (statOk != 0)) {
                char drops[260] = "";
                size_t used = 0;
                for (int v = 1; v < kVerdictCount; ++v) {
                    if (!rx.counts[v]) continue;
                    const int w = _snprintf_s(drops + used, sizeof(drops) - used, _TRUNCATE, " %s %ld", kVerdictNames[v],
                                              rx.counts[v]);
                    if (w > 0) used += static_cast<size_t>(w);
                }
                Log(1, "net: in ok %ld; dropped: other sender %ld, rate %ld, old %ld,%s%s; out %ld (send errors %ld, "
                    "last code %d)", rx.counts[kOk], rx.dropSender, rx.dropRate, rx.dropOld, drops,
                    used ? "" : " broken 0", g_txSent, txErrors, sendError);
            }
            statOk = rx.counts[kOk];
            statDropped = dropped;
            statTxErrors = txErrors;
        }
    }
    closesocket(sock);
    WSACleanup();
    return 0;
}

// ====================================================================================================================
// Figure (Figure=1; game thread only). The game's own functions, each behind the byte checks above.
// ====================================================================================================================
typedef bool(__cdecl *DrmExistsFn)(const char *name);
typedef DWORD(__cdecl *TrackerByNameFn)(const char *name);
typedef DWORD(__cdecl *BirthObjectFn)(DWORD unitId, const float *pos, const float *rot, void *intro, DWORD object, int a,
                                      int b);
typedef void(__cdecl *SetVectorFn)(DWORD inst, const float *vector);
typedef void(__cdecl *RemoveFn)(void *inst, int a, int b);
const DWORD kDrmExists = 0x005bf7b0, kTrackerByName = 0x005c17d0, kBirthObject = 0x005bd0f0, kSetPosition = 0x005b4100,
            kSetRotation = 0x005b4040, kRemoveInstance = 0x005bc4e0;

enum FigureState { kFigNone = 0, kFigLoading, kFigAlive };
struct Figure {
    FigureState state;
    DWORD tracker, inst, stamp, lastUnit;
    WORD objectId;                           // the id the tracker entry must still hold at the birth
    double since, nextTry, lastVisible;
    LONG births, removes, moves;
    bool fault;                              // an exception inside a game call: off until the next game start
} g_fig;

void FigureFault(const char *where) {
    g_fig.fault = true;
    g_fig.state = kFigNone;
    Log(0, "figure: exception in %s - the figure is off until the next game start (instance 0x%08lx is left alone)", where,
        g_fig.inst);
}

int ObjectId(const char *name) {             // as the game's 0x5bf770 (0 = not in the object list)
    DWORD table = 0, count = 0;
    if (!ReadDword(kObjNames, &table) || !table || !ReadDword(table, &count) || count > 4096) return 0;
    for (DWORD id = 1; id <= count; ++id) {
        DWORD p = 0;
        char other[128];
        if (ReadDword(table + id * 8, &p) && ReadString(p, other, sizeof(other)) && _stricmp(other, name) == 0)
            return static_cast<int>(id);
    }
    return 0;
}
int TrackerFree() {
    int unused = 0;
    for (int i = 0; i < kObjectEntries; ++i) {
        WORD status = 1;
        if (ReadWord(kObjectTable + static_cast<DWORD>(i) * 0x24 + 0xe, &status) && !status) ++unused;
    }
    return unused;
}

// the figure is still the instance that was born: inside the pool, in the game's instance list, same stamp
bool InstanceListed(DWORD want) {
    __try {
        DWORD inst = *reinterpret_cast<const volatile DWORD *>(kFirstInstance);
        for (int n = 0; inst >= 0x10000 && n < 8192; ++n) {
            if (inst == want) return true;
            inst = *reinterpret_cast<const volatile DWORD *>(inst + 8);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return false;
}
bool FigureAlive() {
    DWORD pool = 0, stamp = 0, player = 0;
    if (!g_fig.inst || !ReadDword(kInstancePool, &pool) || g_fig.inst < pool || g_fig.inst >= pool + 0xbc000) return false;
    if (ReadDword(kPlayerPtr, &player) && player == g_fig.inst) return false;   // never the player
    return InstanceListed(g_fig.inst) && ReadDword(g_fig.inst + kInstStamp, &stamp) && stamp == g_fig.stamp;
}

bool CallDrmExists(const char *name, bool *exists) {
    __try {
        *exists = reinterpret_cast<DrmExistsFn>(kDrmExists)(name);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool CallTrackerByName(const char *name, DWORD *tracker) {
    __try {
        *tracker = reinterpret_cast<TrackerByNameFn>(kTrackerByName)(name);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool CallBirth(DWORD unit, const float *pos, const float *rot, DWORD object, DWORD *inst) {
    __try {
        *inst = reinterpret_cast<BirthObjectFn>(kBirthObject)(unit, pos, rot, nullptr, object, 0, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool CallPlace(DWORD inst, const float *pos, const float *rot) {
    __try {
        reinterpret_cast<SetVectorFn>(kSetPosition)(inst, pos);
        reinterpret_cast<SetVectorFn>(kSetRotation)(inst, rot);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool CallRemove(DWORD inst) {
    __try {
        reinterpret_cast<RemoveFn>(kRemoveInstance)(reinterpret_cast<void *>(inst), 0, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// step 1: ask the game for the object (its own loader goes on by itself; nothing blocks here)
void FigureRequest(double now) {
    g_fig.nextTry = now + 10000.0;           // whatever happens: the next request at the earliest in 10 s
    const int id = ObjectId(g_figureName);
    if (!id) {
        Log(1, "figure: '%s' is not in the game's object list - no figure (FigureObject; co_doppelganger is in the base "
            "game)", g_figureName);
        g_fig.nextTry = now + 60000.0;
        return;
    }
    const int unused = TrackerFree();
    if (unused < 4) { Log(1, "figure: object tracker nearly full (%d free) - no request", unused); return; }
    bool exists = false;
    if (!CallDrmExists(g_figureName, &exists)) { FigureFault("the DRM check 0x5bf7b0"); return; }
    if (!exists) {
        Log(1, "figure: no %s.drm (the game's FileExists answered 0) - no figure", g_figureName);
        g_fig.nextTry = now + 60000.0;
        return;
    }
    DWORD tracker = 0;
    if (!CallTrackerByName(g_figureName, &tracker)) { FigureFault("STREAM_GetObjectTrackerByName 0x5c17d0"); return; }
    if (!tracker) { Log(1, "figure: STREAM_GetObjectTrackerByName(\"%s\") = 0", g_figureName); return; }
    WORD status = 0;
    ReadWord(tracker + 0xe, &status);
    g_fig.tracker = tracker;
    g_fig.objectId = static_cast<WORD>(id);
    g_fig.since = now;
    g_fig.state = kFigLoading;
    Log(1, "figure: %s (id %d) requested, tracker 0x%08lx status %u (2 = loaded), %d tracker entries were free", g_figureName,
        id, tracker, status, unused);
}

// step 2: the object is loaded -> birth at the ghost's place in the main unit
void FigureBirth(double now, const View &view, const State &local) {
    WORD status = 0, held = 0;
    DWORD object = 0, type = 0;
    if (!ReadWord(g_fig.tracker + 0xe, &status) || !ReadWord(g_fig.tracker + 0xc, &held) || held != g_fig.objectId) {
        Log(1, "figure: tracker entry 0x%08lx no longer holds object %u (now %u) - asked again later", g_fig.tracker,
            g_fig.objectId, held);
        g_fig.state = kFigNone;
        g_fig.nextTry = now + 10000.0;
        return;
    }
    if (status != 2) {
        if (now - g_fig.since > 10000.0) {
            Log(1, "figure: %s not loaded after 10 s (tracker status %u) - given up for 10 s", g_figureName, status);
            g_fig.state = kFigNone;
            g_fig.nextTry = now + 10000.0;
        }
        return;
    }
    g_fig.state = kFigNone;                  // from here on: alive or a new request later
    g_fig.nextTry = now + 10000.0;
    if (!ReadDword(g_fig.tracker + 8, &object) || !object || !ReadDword(object + 0x34, &type)) {
        Log(1, "figure: tracker 0x%08lx has no object", g_fig.tracker);
        return;
    }
    if (static_cast<LONG>(type) >= 0) {      // player / enemy / physical objects have a type: their init does far more
        Log(0, "figure: %s has the object type %ld (a player, enemy or physical object) - only plain objects (type -1, "
            "generic init) are born; no figure", g_figureName, static_cast<LONG>(type));
        g_fig.nextTry = now + 3600000.0;
        return;
    }
    if (!UnitLoaded(local.mainUnit)) { Log(1, "figure: main unit %u is not in state 2 - not born yet", local.mainUnit); return; }
    DWORD player = 0;
    __declspec(align(16)) float pos[4], rot[4];
    if (!ReadDword(kPlayerPtr, &player) || !player || !ReadFloats(player + kInstPosition, pos, 4) ||
        !ReadFloats(player + kInstRotation, rot, 4)) return;
    pos[0] = view.pos[0]; pos[1] = view.pos[1]; pos[2] = view.pos[2];   // w as the player's
    rot[0] = 0.0f; rot[1] = 0.0f; rot[2] = view.yaw;
    DWORD inst = 0;
    if (!CallBirth(local.mainUnit, pos, rot, object, &inst)) { FigureFault("INSTANCE_BirthObjectNoParent 0x5bd0f0"); return; }
    if (!inst || inst == player) { Log(0, "figure: birth returned 0x%08lx - no figure", inst); return; }
    g_fig.inst = inst;
    g_fig.stamp = 0;
    g_fig.lastUnit = 0;
    ReadDword(inst + kInstStamp, &g_fig.stamp);
    ReadDword(inst + kInstUnit, &g_fig.lastUnit);
    if (!FigureAlive()) {
        Log(0, "figure: instance 0x%08lx is not in the game's instance list right after the birth - left alone", inst);
        return;
    }
    g_fig.state = kFigAlive;
    g_fig.lastVisible = now;
    ++g_fig.births;
    Log(1, "figure: %s born as instance 0x%08lx (stamp 0x%08lx) in unit %lu at %.0f %.0f %.0f, yaw %.2f (birth %ld of "
        "this session)", g_figureName, inst, g_fig.stamp, g_fig.lastUnit, pos[0], pos[1], pos[2], rot[2], g_fig.births);
}

void FigureRemove(double now, const char *why) {
    const bool alive = FigureAlive();
    g_fig.state = kFigNone;
    g_fig.nextTry = now + 2000.0;
    if (!alive) { Log(1, "figure: gone already (%s) - nothing removed", why); return; }
    if (!CallRemove(g_fig.inst)) { FigureFault("INSTANCE_ReallyRemoveInstance 0x5bc4e0"); return; }
    ++g_fig.removes;
    Log(1, "figure: instance 0x%08lx removed (%s), %ld moves", g_fig.inst, why, g_fig.moves);
    g_fig.inst = 0;
}

void FigureMove(const View &view) {
    __declspec(align(16)) float pos[4], rot[4];
    if (!ReadFloats(g_fig.inst + kInstPosition, pos, 4) || !ReadFloats(g_fig.inst + kInstRotation, rot, 4)) return;
    pos[0] = view.pos[0]; pos[1] = view.pos[1]; pos[2] = view.pos[2];   // w stays the instance's own
    rot[2] = view.yaw;
    if (!CallPlace(g_fig.inst, pos, rot)) { FigureFault("INSTANCE_SetPosition 0x5b4100 / INSTANCE_SetRotation 0x5b4040"); return; }
    ++g_fig.moves;
    DWORD unit = 0;
    if (ReadDword(g_fig.inst + kInstUnit, &unit) && unit != g_fig.lastUnit) {   // the game's portal signals moved it
        Log(1, "figure: instance 0x%08lx changed its unit %lu -> %lu (portal signal) at %.0f %.0f %.0f", g_fig.inst,
            g_fig.lastUnit, unit, pos[0], pos[1], pos[2]);
        g_fig.lastUnit = unit;
    }
}

// once a second: [Ghost] Figure again, so the figure can be switched off in the running game
void FigureSwitchRead(double now) {
    static double last = 0.0;
    if (now - last < 1000.0) return;
    last = now;
    const int on = IniInt("Figure", g_figureOn, 0, 1);
    if (on != g_figureOn) Log(1, "figure: [Ghost] Figure is now %d", on);
    g_figureOn = on;
}

void FigureTick(double now, const View &view, bool visible, const State &local, bool frame) {
    if (g_fig.fault || !g_figureOk) return;
    FigureSwitchRead(now);
    if (!g_localPlayer) {                    // no player instance: front end, level end - the game cleared the level
        if (g_fig.state != kFigNone) {
            Log(1, "figure: no level any more - instance 0x%08lx forgotten (the game clears a level itself)", g_fig.inst);
            g_fig.state = kFigNone;
            g_fig.nextTry = now + 2000.0;
        }
        return;
    }
    if (!(local.flags & kFlagPlaying)) return;   // a level, but main state != 1 (pause, loading): touch nothing
    if (LevelChangePending()) return;
    if (g_fig.state == kFigAlive && !FigureAlive()) {
        Log(1, "figure: instance 0x%08lx is gone (the game removed it: its unit was dumped, a portal to a unit that is "
            "not loaded, or a checkpoint reload)", g_fig.inst);
        g_fig.state = kFigNone;
        g_fig.nextTry = now + 2000.0;
    }
    const bool show = g_figureOn && visible && ViewSane(view);
    if (show) g_fig.lastVisible = now;
    switch (g_fig.state) {
    case kFigNone:
        if (g_fig.inst && FigureAlive()) {   // e.g. after a pause or a reload that kept it: no second figure
            Log(1, "figure: instance 0x%08lx is still in the level - taken over again", g_fig.inst);
            g_fig.state = kFigAlive;
            g_fig.lastVisible = now;
        } else if (show && now >= g_fig.nextTry) {
            g_fig.inst = 0;
            FigureRequest(now);
        }
        break;
    case kFigLoading:
        if (!g_figureOn) g_fig.state = kFigNone;
        else if (show) FigureBirth(now, view, local);
        else if (now - g_fig.since > 10000.0) g_fig.state = kFigNone;
        break;
    case kFigAlive:
        if (!g_figureOn) FigureRemove(now, "[Ghost] Figure=0");
        else if (!show && now - g_fig.lastVisible > 1000.0) FigureRemove(now, "no ghost for 1 s (peer gone, not playing or in another main unit)");
        else if (show && frame) FigureMove(view);
        break;
    }
}

// ====================================================================================================================
// Game thread tick (inside the pad poll)
// ====================================================================================================================
FILE *g_trace = nullptr;
int g_traceLines = 0;
const int kTraceMax = 24000;                 // 20 minutes at 20 samples a second

void RecordTick(const State &s, double now) {
    static double next = 0.0, first = 0.0;
    if (!g_record || g_traceLines >= kTraceMax || now < next || !(s.flags & kFlagPlaying)) return;
    next = now + 1000.0 / g_sendRate;
    if (!g_trace) {
        if (fopen_s(&g_trace, g_tracePath, "w") != 0 || !g_trace) { g_record = 0; Log(0, "record: cannot write the trace file"); return; }
        fputs("# TruGhost trace v0: time_ms,main_unit,player_unit,x,y,z,yaw,anim,flags\n", g_trace);
        first = now;
        Log(1, "record: writing the own states to TruGhost.trace.txt (%d a second, at most %d lines)", g_sendRate, kTraceMax);
    }
    fprintf(g_trace, "%lu,%u,%u,%.3f,%.3f,%.3f,%.5f,%u,%u\n", static_cast<DWORD>(now - first), s.mainUnit, s.playerUnit,
            s.pos[0], s.pos[1], s.pos[2], s.yaw, s.anim, s.flags);
    if (++g_traceLines % 40 == 0 || g_traceLines >= kTraceMax) fflush(g_trace);
    if (g_traceLines >= kTraceMax) { fclose(g_trace); g_trace = nullptr; Log(1, "record: %d lines written, trace closed", g_traceLines); }
}

// log lines that settle the open questions of the first live test (each limited)
void Notes(const State &local, const View &view, bool visible) {
    static WORD lastAnim = kAnimUnknown, lastPeerAnim = kAnimUnknown, lastMain = kUnitNone, lastFlags = 0xffff;
    static int animLines = 0, peerAnimLines = 0;
    static int lastVisible = -1;
    static DWORD threads[4];
    static int threadCount = 0;
    const DWORD thread = GetCurrentThreadId();
    bool known = false;
    for (int i = 0; i < threadCount; ++i) known = known || threads[i] == thread;
    if (!known && threadCount < 4) {
        threads[threadCount++] = thread;
        Log(1, "tick: pad poll on thread %lu (thread %d seen by the tick)", thread, threadCount);
    }
    if (local.flags != lastFlags || local.mainUnit != lastMain) {
        Log(1, "local: %s, main unit %u, player unit %u, position %.0f %.0f %.0f, yaw %.2f, anim %u",
            local.flags & kFlagPlaying ? "playing" : "not playing (front end, loading, or a value out of range)",
            local.mainUnit, local.playerUnit, local.pos[0], local.pos[1], local.pos[2], local.yaw, local.anim);
        lastFlags = local.flags;
        lastMain = local.mainUnit;
    }
    if (local.anim != lastAnim && g_logLevel >= 2 && animLines < 300) {
        ++animLines;
        Log(2, "local anim: section 0 id %u -> %u (line %d of 300)", lastAnim, local.anim, animLines);
    }
    lastAnim = local.anim;
    if (view.have && view.anim != lastPeerAnim && g_logLevel >= 2 && peerAnimLines < 300) {
        ++peerAnimLines;
        Log(2, "ghost anim: id %u -> %u (line %d of 300)", lastPeerAnim, view.anim, peerAnimLines);
    }
    if (view.have) lastPeerAnim = view.anim;
    const int now = !view.have ? 0 : visible ? 2 : 1;
    if (now != lastVisible) {
        lastVisible = now;
        if (now == 0) Log(1, "ghost: none (no state from the %s)", g_modeNet ? "peer for 3 s" : "echo buffer yet");
        else Log(1, "ghost: %s - flags %u, main unit %u (own %u), position %.0f %.0f %.0f, yaw %.2f, anim %u, age %.0f ms",
                 now == 2 ? "VISIBLE (same main unit)" : "hidden (not playing or another main unit)", view.flags,
                 view.mainUnit, local.mainUnit, view.pos[0], view.pos[1], view.pos[2], view.yaw, view.anim, view.ageMs);
    }
}

void GhostTick() {
    static double lastTick = 0.0, nextStatus = 0.0;
    static DWORD lastClock = 0;
    const double now = NowMs();
    if (now - lastTick < 10.0) return;
    lastTick = now;
    State local;
    SampleLocal(&local);
    View view;
    if (g_modeNet) {
        EnterCriticalSection(&g_lock);
        g_local = local;
        g_localAt = now;
        LeaveCriticalSection(&g_lock);
        NetView(now, &view);
    } else {
        RingPush(local, now);
        EchoView(now, &view);
    }
    RecordTick(local, now);
    const bool visible = view.have && (view.flags & kFlagPlaying) && (local.flags & kFlagPlaying) &&
                         view.mainUnit == local.mainUnit;
    EnterCriticalSection(&g_lock);
    g_pub = view;
    g_pubVisible = visible;
    LeaveCriticalSection(&g_lock);
    Notes(local, view, visible);
    DWORD clock = 0;
    ReadDword(kGameClock, &clock);
    const bool frame = clock != lastClock;   // the game clock moved: a new game frame (it stands still while paused)
    lastClock = clock;
    FigureTick(now, view, visible, local, frame);
    if (g_logLevel >= 2 && now >= nextStatus) {
        nextStatus = now + 5000.0;
        Log(2, "status: local %s unit %u; ghost %s age %.0f ms; figure state %d inst 0x%08lx births %ld removes %ld moves "
            "%ld; net in %ld dropped %ld out %ld", local.flags & kFlagPlaying ? "playing" : "idle", local.mainUnit,
            !view.have ? "none" : visible ? "visible" : "hidden", view.ageMs, g_fig.state, g_fig.inst, g_fig.births,
            g_fig.removes, g_fig.moves, g_rxOk, g_rxDropped, g_txSent);
    }
}

// ====================================================================================================================
// Pad hook (the project's chaining rule, as TruLink)
// ====================================================================================================================
typedef DWORD(WINAPI *XInputGetStateFn)(DWORD index, void *state);
volatile XInputGetStateFn g_next = nullptr;  // what TruGhost calls
volatile XInputGetStateFn g_real = nullptr;  // XInputGetState itself
DWORD g_tls = TLS_OUT_OF_INDEXES;
volatile LONG g_reentries = 0;

void ModuleName(DWORD address, char *name, size_t size) {
    name[0] = 0;
    HMODULE mod = nullptr;
    char path[MAX_PATH];
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(static_cast<DWORD_PTR>(address)), &mod) || !mod) {
        strncpy_s(name, size, "?", _TRUNCATE);
        return;
    }
    const DWORD len = GetModuleFileNameA(mod, path, MAX_PATH);
    const char *base = path;
    for (DWORD i = 0; i < len; ++i)
        if (path[i] == '\\' || path[i] == '/') base = path + i + 1;
    strncpy_s(name, size, len ? base : "?", _TRUNCATE);
}
void ResolveReal() {
    const char *const dlls[] = {"xinput9_1_0.dll", "xinput1_4.dll", "xinput1_3.dll"};
    for (const char *dll : dlls) {
        HMODULE mod = GetModuleHandleA(dll);
        FARPROC fn = mod ? GetProcAddress(mod, "XInputGetState") : nullptr;
        if (!fn) continue;
        g_real = reinterpret_cast<XInputGetStateFn>(fn);
        Log(1, "XInputGetState resolved in %s", dll);
        return;
    }
}

DWORD WINAPI PadHook(DWORD index, void *state) {
    if (TlsGetValue(g_tls)) {                // re-entered on the same thread: the chain loops back - end it here
        if (InterlockedIncrement(&g_reentries) == 1)
            Log(1, "pad hook re-entered (the hook chain loops back to TruGhost) - calling XInputGetState directly from now on");
        XInputGetStateFn real = g_real;
        if (real) g_next = real;
        return real ? real(index, state) : ERROR_DEVICE_NOT_CONNECTED;
    }
    TlsSetValue(g_tls, reinterpret_cast<void *>(1));
    XInputGetStateFn next = g_next;
    if (!next) next = g_real;
    const DWORD result = next ? next(index, state) : ERROR_DEVICE_NOT_CONNECTED;
    GhostTick();                             // reads and, with Figure=1, the figure's game calls
    TlsSetValue(g_tls, nullptr);
    return result;
}

DWORD WINAPI HookThread(LPVOID) {
    volatile LONG *slot = reinterpret_cast<volatile LONG *>(static_cast<DWORD_PTR>(kPadPointer));
    const LONG ours = static_cast<LONG>(reinterpret_cast<LONG_PTR>(&PadHook));
    bool installed = false;
    for (int waited = 0; !g_stop; ++waited) {
        const LONG current = *slot;
        if (current && !g_real) ResolveReal();
        if (current == 0) {
            if (waited == 600) Log(1, "pad pointer still empty after 60 s - still waiting");
        } else if (current != ours) {
            char name[MAX_PATH];
            ModuleName(static_cast<DWORD>(current), name, sizeof(name));
            const bool isReal = _strnicmp(name, "xinput", 6) == 0 ||
                                (g_real && current == static_cast<LONG>(reinterpret_cast<LONG_PTR>(g_real)));
            if (isReal || !installed) {
                g_next = reinterpret_cast<XInputGetStateFn>(static_cast<LONG_PTR>(current));
                if (InterlockedCompareExchange(slot, ours, current) == current) {
                    Log(1, "pad pointer 0x%08lx %shooked, TruGhost calls 0x%08lx (%s%s)", kPadPointer, installed ? "re-" : "",
                        current, name, isReal ? ", XInputGetState" : ", another plugin - chained");
                    installed = true;
                }
            } else if (g_real && static_cast<LONG>(reinterpret_cast<LONG_PTR>(g_next)) == current) {
                g_next = g_real;             // the plugin TruGhost calls took the slot over: calling it back would loop
                Log(1, "pad pointer taken over by %s, which TruGhost called - TruGhost now calls XInputGetState directly", name);
            } else {
                static LONG lastForeign = 0;
                if (lastForeign != current) {
                    lastForeign = current;
                    Log(1, "pad pointer now 0x%08lx (%s) - assumed to chain to TruGhost, left in place", current, name);
                }
            }
        }
        Sleep(installed ? 500 : 100);
    }
    return 0;
}

// ====================================================================================================================
// Start
// ====================================================================================================================
void Start(HMODULE self) {
    DWORD len = GetModuleFileNameA(self, g_dir, MAX_PATH);
    while (len > 0 && g_dir[len - 1] != '\\' && g_dir[len - 1] != '/') --len;
    g_dir[len] = 0;
    _snprintf_s(g_logPath, sizeof(g_logPath), _TRUNCATE, "%sTruGhost.log", g_dir);
    _snprintf_s(g_iniPath, sizeof(g_iniPath), _TRUNCATE, "%sTruGhost.ini", g_dir);
    _snprintf_s(g_tracePath, sizeof(g_tracePath), _TRUNCATE, "%sTruGhost.trace.txt", g_dir);
    ReadOptions();
    if (!g_enabled) {                        // the default: one line, then nothing - no hook, no socket, no thread
        Log(1, "%s loaded - disabled ([Ghost] Enabled=0): no hook, no socket, no thread", kVersion);
        return;
    }
    Log(1, "%s loaded: mode %s, echo delay %d ms, figure %d (%s), record %d, log level %d", kVersion,
        g_modeNet ? "net" : "echo", g_echoDelayMs, g_figureOn, g_figureName, g_record, g_logLevel);
    const DWORD base = static_cast<DWORD>(reinterpret_cast<DWORD_PTR>(GetModuleHandleA(nullptr)));
    if (base != kImageBase) { Log(0, "image base 0x%08lx, expected 0x%08lx - not started", base, kImageBase); return; }
    g_baseOk = RunChecks(kBaseChecks, sizeof(kBaseChecks) / sizeof(kBaseChecks[0]), "base");
    if (!g_baseOk) { Log(0, "the exe does not match - not started (no hook, no socket)"); return; }
    g_figureOk = RunChecks(kFigureChecks, sizeof(kFigureChecks) / sizeof(kFigureChecks[0]), "figure");
    if (!g_figureOk) Log(0, "figure: off (code differs) - the ghost is only logged / exported");
    IdleState(&g_local);
    g_tls = TlsAlloc();
    if (g_tls == TLS_OUT_OF_INDEXES) { Log(0, "TlsAlloc failed - not started"); return; }
    if (g_modeNet) {
        const bool bindOk = ParseIp(g_bindText, &g_bindAddr, g_bindPort), peerOk = ParseIp(g_peerText, &g_peerAddr, g_peerPort);
        const DWORD peerHost = ntohl(g_peerAddr.sin_addr.s_addr);
        if (!bindOk || !peerOk) {
            Log(0, "net: BindAddress / PeerAddress must be a.b.c.d (numbers only, no host names) - no network");
        } else if (g_bindAddr.sin_addr.s_addr == htonl(INADDR_ANY)) {
            Log(0, "net: BindAddress 0.0.0.0 (every network card) is refused - give this PC's one LAN / VPN address");
        } else if (peerHost == 0 || (peerHost >> 24) >= 224) {
            Log(0, "net: PeerAddress %s is not one PC (0.0.0.0, multicast or broadcast) - no network", g_peerText);
        } else {
            if (!IsLoopback(g_bindAddr))
                Log(0, "net: NOTE - BindAddress %s is not a loopback address: UDP port %d of this PC is open to that "
                    "network while the game runs (packets are still taken from %s:%d only)", g_bindText, g_bindPort,
                    g_peerText, g_peerPort);
            HANDLE net = CreateThread(nullptr, 0, NetThread, nullptr, 0, nullptr);
            if (net) CloseHandle(net);
            else Log(0, "CreateThread (net) failed (%lu)", GetLastError());
        }
    } else {
        Log(1, "echo mode: the ghost is the own player %d ms ago - no socket, no network", g_echoDelayMs);
    }
    HANDLE hook = CreateThread(nullptr, 0, HookThread, nullptr, 0, nullptr);
    if (hook) CloseHandle(hook);
    else Log(0, "CreateThread (hook) failed (%lu)", GetLastError());
}

// ---- self test of the pure parts (SelfTest.cpp; no game, no socket) ----
void TestLine(char *report, int size, int *failed, const char *name, bool ok) {
    if (ok) return;
    ++*failed;
    strncat_s(report, static_cast<size_t>(size), "FAIL ", _TRUNCATE);
    strncat_s(report, static_cast<size_t>(size), name, _TRUNCATE);
    strncat_s(report, static_cast<size_t>(size), "\n", _TRUNCATE);
}
int SelfTest(char *report, int size, int *checks) {
    int failed = 0, n = 0;
    report[0] = 0;
#define T(name, cond) do { ++n; TestLine(report, size, &failed, name, (cond)); } while (0)
    const DWORD room = 0x1234;
    T("crc32 known value", Crc32(reinterpret_cast<const BYTE *>("123456789"), 9) == 0xcbf43926);
    State s = {1, 1000, 91, 91, {1200.5f, -340.25f, 88.0f}, 1.5f, 17, kFlagPlaying}, back;
    BYTE d[kPacketLen];
    Pack(s, room, d);
    T("pack: magic / version / kind / length", memcmp(d, "TRGH", 4) == 0 && d[4] == 0 && d[5] == 1 && d[6] == 48 && d[7] == 0);
    T("round trip verdict", Validate(d, kPacketLen, room, &back) == kOk);
    T("round trip fields", back.seq == 1 && back.timeMs == 1000 && back.mainUnit == 91 && back.playerUnit == 91 &&
      back.pos[0] == 1200.5f && back.pos[1] == -340.25f && back.pos[2] == 88.0f && back.yaw == 1.5f && back.anim == 17 &&
      back.flags == kFlagPlaying);
    int survivors = 0;
    for (int bit = 0; bit < kPacketLen * 8; ++bit) {
        BYTE b[kPacketLen];
        memcpy(b, d, kPacketLen);
        b[bit / 8] ^= static_cast<BYTE>(1 << (bit % 8));
        if (Validate(b, kPacketLen, room, nullptr) == kOk) ++survivors;
    }
    T("384 single bit flips all rejected", survivors == 0);
    bool cuts = true;
    for (int len = 0; len < kPacketLen; ++len) cuts = cuts && Validate(d, len, room, nullptr) == kShort;
    T("every truncation is short", cuts);
    T("longer is long", Validate(d, kPacketLen + 1, room, nullptr) == kLong);
    T("other room", Validate(d, kPacketLen, room + 1, nullptr) == kBadRoom);
    T("seq newer", SeqNewer(2, 1) && !SeqNewer(1, 1) && !SeqNewer(1, 2) && SeqNewer(0, 0xffffffff) && !SeqNewer(0xffffffff, 0));
    Receiver r;
    ReceiverInit(&r);
    T("receiver takes the peer", ReceiverTake(&r, d, kPacketLen, true, room, 0.0, &back) == kOk);
    T("receiver drops another sender", ReceiverTake(&r, d, kPacketLen, false, room, 10.0, &back) == kDropSender);
    T("receiver drops a repeat", ReceiverTake(&r, d, kPacketLen, true, room, 20.0, &back) == kDropOld);
    s.seq = 2;
    Pack(s, room, d);
    T("receiver takes the next", ReceiverTake(&r, d, kPacketLen, true, room, 40.0, &back) == kOk && back.seq == 2);
    T("receiver drops a broken one", ReceiverTake(&r, d, 4, true, room, 50.0, &back) == kShort);
    s.seq = 1;
    Pack(s, room, d);
    T("receiver: restart after silence", ReceiverTake(&r, d, kPacketLen, true, room, 40.0 + kSilenceMs + 1.0, &back) == kOk);
    ReceiverInit(&r);
    int taken = 0;
    for (int i = 0; i < 1000; ++i) {
        s.seq = static_cast<DWORD>(i + 1);
        Pack(s, room, d);
        if (ReceiverTake(&r, d, kPacketLen, true, room, 0.0, &back) == kOk) ++taken;
    }
    T("rate limit: burst of 1000 -> 60", taken == kRatePerSecond && r.dropRate == 1000 - kRatePerSecond);
    taken = 0;
    for (int i = 0; i < 1000; ++i) {
        s.seq = static_cast<DWORD>(2000 + i);
        Pack(s, room, d);
        if (ReceiverTake(&r, d, kPacketLen, true, room, 500.0, &back) == kOk) ++taken;
    }
    T("rate limit: half a second later -> 30", taken == kRatePerSecond / 2);
    State a = {}, b = {};
    a.flags = b.flags = kFlagPlaying;
    a.mainUnit = b.mainUnit = 5;
    a.yaw = 3.0f; b.yaw = -3.0f;
    b.pos[0] = 10.0f; b.pos[1] = 20.0f; b.pos[2] = -30.0f;
    View v;
    ViewBetween(a, b, 0.5f, &v);
    T("lerp position", v.pos[0] == 5.0f && v.pos[1] == 10.0f && v.pos[2] == -15.0f);
    T("lerp yaw takes the short way", fabsf(v.yaw - (3.0f + (kTwoPi - 6.0f) / 2.0f)) < 1e-4f);
    ViewBetween(a, b, 7.0f, &v);
    T("lerp clamps", v.pos[0] == 10.0f);
    b.mainUnit = 6;
    ViewBetween(a, b, 0.5f, &v);
    T("no lerp across main units", v.pos[0] == 0.0f && v.mainUnit == 5);
    v.pos[0] = BitsToFloat(0x7fc00000);
    T("view sanity rejects NaN", !ViewSane(v));
    State idle;
    IdleState(&idle);
    Pack(idle, room, d);
    T("idle state is valid", Validate(d, kPacketLen, room, &back) == kOk && back.flags == 0 && back.mainUnit == kUnitNone);
#undef T
    *checks = n;
    return failed;
}

// ---- offline test of the real socket code on 127.0.0.1 (SelfTest.cpp "net"; refused while the plugin is enabled) ----
// Starts NetThread on a free loopback port, plays the peer and a stranger from two other loopback sockets and counts
// what the thread took. About one second, then the thread is stopped.
int NetSelfTest(char *report, int size, int *checks) {
    int failed = 0, n = 0;
    report[0] = 0;
    *checks = 0;
    if (g_enabled || g_baseOk) {
        strncat_s(report, static_cast<size_t>(size), "refused: offline test only ([Ghost] Enabled=0, outside the game)\n", _TRUNCATE);
        return 1;
    }
    // 0.2: with Enabled=0 Start() returns before the base checks, so inside the game both flags above are 0 as well.
    // The pad poll site of the game (base check 0, read only, guarded) tells the game from the test program.
    if (HexBytesAt(kBaseChecks[0].at, kBaseChecks[0].hex)) {
        strncat_s(report, static_cast<size_t>(size), "refused: offline test only (this process is the game)\n", _TRUNCATE);
        Log(1, "net self test refused: this process is the game (the test opens sockets; it is for SelfTest.exe only)");
        return 1;
    }
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 1;
#define T(name, cond) do { ++n; TestLine(report, size, &failed, name, (cond)); } while (0)
    SOCKET socks[3];                         // 0 = the peer, 1 = a stranger, 2 = only to find a free port
    u_short ports[3] = {0, 0, 0};
    bool ready = true;
    for (int i = 0; i < 3; ++i) {
        sockaddr_in a;
        int length = sizeof(a);
        memset(&a, 0, sizeof(a));
        socks[i] = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        ready = ready && socks[i] != INVALID_SOCKET && ParseIp("127.0.0.1", &a, 0) &&
                bind(socks[i], reinterpret_cast<const sockaddr *>(&a), sizeof(a)) == 0 &&
                getsockname(socks[i], reinterpret_cast<sockaddr *>(&a), &length) == 0;
        if (ready) ports[i] = ntohs(a.sin_port);
    }
    T("three loopback sockets", ready);
    if (ready) {
        closesocket(socks[2]);               // its port is the plugin's bind port now
        strncpy_s(g_bindText, sizeof(g_bindText), "127.0.0.1", _TRUNCATE);
        strncpy_s(g_peerText, sizeof(g_peerText), "127.0.0.1", _TRUNCATE);
        g_bindPort = ports[2];
        g_peerPort = ports[0];
        g_room = 77;
        g_sendRate = 20;
        ParseIp(g_bindText, &g_bindAddr, g_bindPort);
        ParseIp(g_peerText, &g_peerAddr, g_peerPort);
        IdleState(&g_local);
        HANDLE thread = CreateThread(nullptr, 0, NetThread, nullptr, 0, nullptr);
        T("net thread started", thread != nullptr);
        Sleep(200);
        const sockaddr *to = reinterpret_cast<const sockaddr *>(&g_bindAddr);
        State s = {0, 0, 91, 91, {1.0f, 2.0f, 3.0f}, 0.5f, 7, kFlagPlaying};
        BYTE d[kPacketLen], big[300];
        for (int i = 1; i <= 20; ++i) {      // 20 valid states from the peer
            s.seq = static_cast<DWORD>(i);
            Pack(s, g_room, d);
            sendto(socks[0], reinterpret_cast<const char *>(d), kPacketLen, 0, to, sizeof(sockaddr_in));
        }
        s.seq = 21;                          // 5 broken ones from the peer: short, long, longer than the buffer, crc, NaN
        Pack(s, g_room, d);
        memset(big, 0x41, sizeof(big));
        memcpy(big, d, kPacketLen);
        sendto(socks[0], reinterpret_cast<const char *>(d), 10, 0, to, sizeof(sockaddr_in));
        sendto(socks[0], reinterpret_cast<const char *>(big), 60, 0, to, sizeof(sockaddr_in));
        sendto(socks[0], reinterpret_cast<const char *>(big), sizeof(big), 0, to, sizeof(sockaddr_in));
        d[44] ^= 0xff;
        sendto(socks[0], reinterpret_cast<const char *>(d), kPacketLen, 0, to, sizeof(sockaddr_in));
        s.pos[0] = BitsToFloat(0x7fc00000);
        Pack(s, g_room, d);
        sendto(socks[0], reinterpret_cast<const char *>(d), kPacketLen, 0, to, sizeof(sockaddr_in));
        s.pos[0] = 1.0f;
        for (int i = 0; i < 10; ++i) {       // 10 valid states from another port: a stranger
            s.seq = static_cast<DWORD>(100 + i);
            Pack(s, g_room, d);
            sendto(socks[1], reinterpret_cast<const char *>(d), kPacketLen, 0, to, sizeof(sockaddr_in));
        }
        Sleep(400);
        T("20 valid states of the peer taken", g_rxOk == 20);
        T("5 broken + 10 of a stranger dropped", g_rxDropped == 15);
        EnterCriticalSection(&g_lock);
        const bool newest = g_rxCount == 2 && g_rxLast.seq == 20 && g_rxPrev.seq == 19 && g_rxLast.pos[2] == 3.0f;
        LeaveCriticalSection(&g_lock);
        T("the two newest states are buffered", newest);
        DWORD timeout = 1500;                // what the thread sends: valid "not playing" states, to the peer only
        setsockopt(socks[0], SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeout), sizeof(timeout));
        sockaddr_in from;
        int fromSize = sizeof(from);
        State got;
        const int length = recvfrom(socks[0], reinterpret_cast<char *>(big), sizeof(big), 0,
                                    reinterpret_cast<sockaddr *>(&from), &fromSize);
        T("the peer gets a 48-byte datagram from the bind port", length == kPacketLen && ntohs(from.sin_port) == ports[2]);
        T("it is a valid 'not playing' state", length == kPacketLen && Validate(big, length, g_room, &got) == kOk &&
          got.flags == 0 && got.mainUnit == kUnitNone);
        timeout = 300;
        setsockopt(socks[1], SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeout), sizeof(timeout));
        fromSize = sizeof(from);
        T("the stranger gets nothing", recvfrom(socks[1], reinterpret_cast<char *>(big), sizeof(big), 0,
                                               reinterpret_cast<sockaddr *>(&from), &fromSize) == SOCKET_ERROR);
        g_stop = 1;
        if (thread) {
            T("net thread ends", WaitForSingleObject(thread, 3000) == WAIT_OBJECT_0);
            CloseHandle(thread);
        }
        closesocket(socks[0]);
        closesocket(socks[1]);
    }
#undef T
    WSACleanup();
    *checks = n;
    return failed;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);
        InitializeCriticalSection(&g_logLock);
        InitializeCriticalSection(&g_lock);
        Start(instance);
    } else if (reason == DLL_PROCESS_DETACH) {
        g_stop = 1;                          // the threads end by themselves; no game call from here
    }
    return TRUE;
}

extern "C" __declspec(dllexport) const char *TruGhostVersion() { return kVersion; }

// the ghost as the game thread saw it last: 1 = visible (same main unit), 0 = none / hidden. For an overlay marker
// (TruMenu) - read only.
extern "C" __declspec(dllexport) int TruGhostPeer(float *pos3, float *yaw, int *mainUnit, int *ageMs) {
    if (!g_enabled) return 0;
    View v;
    bool visible;
    EnterCriticalSection(&g_lock);
    v = g_pub;
    visible = g_pubVisible;
    LeaveCriticalSection(&g_lock);
    if (!v.have) return 0;
    if (pos3) memcpy(pos3, v.pos, sizeof(v.pos));
    if (yaw) *yaw = v.yaw;
    if (mainUnit) *mainUnit = v.mainUnit;
    if (ageMs) *ageMs = static_cast<int>(v.ageMs);
    return visible ? 1 : 0;
}

// verdict of the packet validator (0 = ok, numbers as tools/ghost_net.py) - offline tests
extern "C" __declspec(dllexport) int TruGhostValidate(const unsigned char *data, int length, unsigned long room) {
    static const BYTE none[1] = {0};
    return Validate(data ? data : none, data ? length : 0, room, nullptr);
}

// self test of the protocol / receiver / interpolation code; returns the number of failed checks
extern "C" __declspec(dllexport) int TruGhostSelfTest(char *report, int size, int *checks) {
    int n = 0;
    char local[2048];
    const int failed = SelfTest(report && size > 0 ? report : local, report && size > 0 ? size : static_cast<int>(sizeof(local)), &n);
    if (checks) *checks = n;
    return failed;
}

// offline test of the socket code on 127.0.0.1 only (refused while the plugin is enabled); returns the failed checks
extern "C" __declspec(dllexport) int TruGhostNetSelfTest(char *report, int size, int *checks) {
    int n = 0;
    char local[2048];
    const int failed = NetSelfTest(report && size > 0 ? report : local, report && size > 0 ? size : static_cast<int>(sizeof(local)), &n);
    if (checks) *checks = n;
    return failed;
}
