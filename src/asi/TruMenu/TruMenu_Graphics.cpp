// TruMenu module "Graphics" (GFX2, TruMenu 0.23.65) - graphics switches for side-by-side looks; interface:
// TruMenu_Module.h, README "Modules" and "0.23.65". Two sub-modules:
//   Ab  - data A/B per file group (gfx.ab, gfx.ab.<group>, gfx.ab.state; [Graphics] Folder / Bloom / Doppel / Thralls):
//         with a group on "kit" the game's request of one of the group's DRMs is answered from mods\<Folder>\ (default
//         mods\gfxkit\, filled by a helper script with the upstream kit's files; never game data in the repository).
//         Only whole files, only files whose md5 there is the recorded kit md5 of kGxFiles, only where the alternate is
//         visible to the game's file system. Takes effect on the next load of the file (level.start; a checkpoint / death
//         reload requests no files).
//   Dof - depth of field live with the guard of finding 17t (gfx.dofguard, gfx.dofstate).
// Facts (static, tru.exe ba0568fb = chain stage 42 c0730dfb at every checked row; workspace docs\Befund-GFX2-1112.md):
//   * a DRM load (0x551470) looks the name up in the loaded list (0x54eea0), else makes a tracker with the name
//     (0x5512e0) and a receiver (0x54eb90) and calls GetFS() [0x9ce278] (0x472b50) vf+0 RequestRead(receiver, name, 0) -
//     no size query before; the resolver at [0x9ce278] (vtable 0x84cd74, RequestRead 0x553290) wraps the receiver and
//     calls its inner MultiFS vf+0 (0x5532d4). Module Loading's pass-through sits in MultiFS slot +0 (0x8440ec) and
//     asks g_fileRedirect before the game's RequestRead 0x473600 - the only place this module changes a request.
//   * the MultiFS takes the first child whose FileExists (child vf+8, 0x472b87) is true (0x473560); ModLoader's
//     HookFileSystem is the front child and answers mods\ files. The redirect asks the MultiFS FileExists 0x472bc0
//     (vtable +8) with the alternate name first: false = no redirect (a miss would end in the fatal "Can't open file").
//   * depth of field: device manager dm = [0xad75e4], DoF byte dm+0x182 (= active block +0x26), fullscreen effects
//     dm+0x181; PCRenderDevice [0xa1407c] (store 0x509aa3), its listener at +4 (0x5088b4 / 0x5088cc, vf+4 = create
//     0x507fb0, device = listener - 4 at 0x50805c) creates the post-effect manager (0x5080d3) into listener +0xfdd0 =
//     device +0xfdd4 (0x5080dc); the manager holds the two PCColorDOFEffect at +0xc / +0x10 (0x5192a4 / 0x5192d7); an
//     effect's LUT effect+0x1534 is set to 0 (0x517498) and made only when DoF and FS were on at that create
//     (0x5174bb .. 0x517504); Draw 0x5177e0 hands it to 0x523ae0 (0x517a04 / 0x517a25) - LUT 0 = the 0x523ae6 crash of
//     17t. So gfx.dofguard writes dm+0x182 directly (no rebuild, the LUT stays) and only while every effect has its LUT.
#include "TruMenu_Module.h"
#include <wincrypt.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace trumenu {
namespace {

struct GxCheck { DWORD at; const char *hex; };
// the request path and the file system's FileExists (sub-module Ab)
const GxCheck kGxRedirChecks[] = {
    {0x008440f4, "c02b4700"},                                                          // MultiFS vtable +8 = 0x472bc0
    {0x00472bc0, "8b442404 50 e8a6ffffff 85c0 0f9dc0 c20400"},                         // FileExists(name): index >= 0
    {0x00472b87, "8b0f 8b01 8b5008 55 ffd2"},                                          // ... asks child vf+8
    {0x00473569, "e802f6ffff"},                                                        // GetFS 0x473560 -> 0x472b70
    {0x005532d4, "8b4e08 8b742410 8b11 57 56 50 8b02 ffd0"},                           // resolver -> inner vf+0
    {0x005514ed, "e85e16f2ff 8b10 6a00 53 8bc8 8b02 57 ffd0"},                         // DRM load: GetFS()->vf+0
    {0x00472b50, "a178e29c00 c3"},                                                     // GetFS = [0x9ce278]
};
// the depth-of-field object chain and the LUT (sub-module Dof)
const GxCheck kGxDofChecks[] = {
    {0x00509aa3, "a37c40a100"},                                                        // [0xa1407c] = PCRenderDevice
    {0x005088b4, "8d7e04"},                                                            // ctor: listener at +4
    {0x005088cc, "c707e8938400"},                                                      // ... vtable 0x8493e8
    {0x008493ec, "b07f5000"},                                                          // listener vf+4 = 0x507fb0
    {0x0050805c, "8d4dfc"},                                                            // device = listener - 4
    {0x005080d3, "e858100100"},                                                        // call manager ctor 0x519130
    {0x005080dc, "8985d0fd0000"},                                                      // manager -> listener +0xfdd0
    {0x005192a4, "89460c"},                                                            // effect A -> manager +0xc
    {0x005192d7, "894610"},                                                            // effect B -> manager +0x10
    {0x0051747b, "898638150000"},                                                      // effect +0x1538 = manager
    {0x00517498, "c7863415000000000000"},                                              // LUT := 0
    {0x005174bb, "a1e475ad00 80b88201000000 7441 80b88101000000 7438"},                // LUT only with DoF and FS
    {0x00517504, "898634150000"},                                                      // LUT stored
    {0x005177fc, "8b4710"},                                                            // Draw: effect = drawable +0x10
    {0x00517a04, "8b8834150000"},                                                      // ... LUT
    {0x00517a25, "e8b6c00000"},                                                        // ... call 0x523ae0
};
const DWORD kGxDm = 0x00ad75e4, kGxDevice = 0x00a1407c, kGxImage = 0x00890388, kGxFileExists = 0x00472bc0;
const DWORD kGxMgrOff = 0xfdd4, kGxLutOff = 0x1534;

// ---- sub-module Ab: groups and files ----
struct GxGroup { const char *key, *ini, *de, *en; };
const GxGroup kGxGroups[] = {
    {"bloom", "Bloom", "Bloom-Objekt", "bloom object"},
    {"doppel", "Doppel", "Doppelg\303\244ngerin", "doppelganger"},
    {"thralls", "Thralls", "Thralls", "thralls"},
};
const int kGxGroupN = static_cast<int>(_countof(kGxGroups));
// the kit files (upstream B289 kit, local_results\pru1b_1012\kit_in - md5 recorded there); file-safe = proven to load
// with our other data: dlc_fx_bloom (DFX2 smoke, 12 units), doppelganger_casual (GFX1 goo room A/B), the 4 thralls
struct GxFile { const char *name, *md5; int group; };
const GxFile kGxFiles[] = {
    {"dlc_fx_bloom.drm", "12bf3fff7f2dc9a74c2bb42ef745f1d2", 0},
    {"doppelganger_casual.drm", "c18e9eb775a1a81d3f89e4ad2b73697b", 1},
    {"viking_thrall_dlc2_.drm", "a4a2625ff92853d86ed170943e6cf04c", 2},
    {"viking_thrall_tutorial_dlc2_.drm", "f4c79abf3a0f5916d972d623a6835c61", 2},
    {"yeti_thrall_dlc2_.drm", "483a542f09035b9428e3acf1d8f42b1f", 2},
    {"yeti_thrall_armored_dlc2_.drm", "acc1e13d4929b87846b0c18324241549", 2},
};
const int kGxFileN = static_cast<int>(_countof(kGxFiles));
enum GxFileState { kGfUnchecked = 0, kGfOk, kGfMissing, kGfMd5, kGfError };
const char *const kGxFileStateNames[] = {"not checked", "ok", "missing", "md5 differs", "read error"};

volatile LONG g_gxKit[kGxGroupN];             // 1 = the group's requests go to the alternate folder
volatile LONG g_gxAny = 0;                    // any group on kit (the redirect's fast test)
volatile LONG g_gxState[kGxFileN];            // GxFileState of mods\<Folder>\<file>
volatile LONG g_gxHits[kGxFileN], g_gxRefused[kGxFileN];
char g_gxMd5Have[kGxFileN][36];               // md5 found in the alternate folder (last check)
char g_gxFolder[32] = "gfxkit";               // [Graphics] Folder (one folder name below mods\)
char g_gxGameDir[MAX_PATH] = "";
bool g_gxRedirOk = false, g_gxDofOk = false;
char g_gxRedirWhy[96] = "not checked", g_gxDofWhy[96] = "not checked";
volatile LONG g_gxNameLogged = 0;             // the first .drm request name is logged once (format of the names)
SRWLOCK g_gxLock = SRWLOCK_INIT;
// alternate names handed to the game: kept for the process (the request may hold the pointer beyond the call)
struct GxAlt { char from[128], to[160]; };
const int kGxAltMax = 32;
GxAlt g_gxAlt[kGxAltMax];
int g_gxAltN = 0;

bool GxChecks(const GxCheck *rows, int n, char *why, size_t wn) {
    int bad = 0;
    DWORD first = 0;
    for (int i = 0; i < n; ++i) {
        if (HexBytesAt(rows[i].at, rows[i].hex)) continue;
        if (!bad) first = rows[i].at;
        ++bad;
    }
    if (bad) Out(why, wn, "%d of %d rows differ, first 0x%08lx", bad, n, first);
    else Out(why, wn, "ok");
    return bad == 0;
}

void GxGameDir() {
    char path[MAX_PATH] = "";
    if (!GetModuleFileNameA(nullptr, path, MAX_PATH)) return;
    char *slash = strrchr(path, '\\');
    if (!slash) return;
    slash[1] = 0;
    Out(g_gxGameDir, sizeof(g_gxGameDir), "%s", path);
}

void GxAltPath(int file, char *o, size_t n) {
    Out(o, n, "%smods\\%s\\%s", g_gxGameDir, g_gxFolder, kGxFiles[file].name);
}

void GxHex(const BYTE *b, int n, char *o) {
    static const char kDigits[] = "0123456789abcdef";
    for (int i = 0; i < n; ++i) {
        o[2 * i] = kDigits[b[i] >> 4];
        o[2 * i + 1] = kDigits[b[i] & 15];
    }
    o[2 * n] = 0;
}

// md5 of a whole file; false = not there (*missing) or not readable
bool GxMd5File(const char *path, char *hex, bool *missing) {
    *missing = false;
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        const DWORD e = GetLastError();
        *missing = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND;
        return false;
    }
    HCRYPTPROV prov = 0;
    HCRYPTHASH hash = 0;
    const DWORD kChunk = 1 << 16;
    BYTE *buf = static_cast<BYTE *>(HeapAlloc(GetProcessHeap(), 0, kChunk));
    bool ok = buf && CryptAcquireContextA(&prov, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT) &&
              CryptCreateHash(prov, CALG_MD5, 0, 0, &hash);
    DWORD got = 0;
    while (ok && ReadFile(f, buf, kChunk, &got, nullptr) && got) ok = CryptHashData(hash, buf, got, 0) != FALSE;
    BYTE digest[16];
    DWORD len = sizeof(digest);
    if (ok) ok = CryptGetHashParam(hash, HP_HASHVAL, digest, &len, 0) && len == 16;
    if (ok) GxHex(digest, 16, hex);
    if (hash) CryptDestroyHash(hash);
    if (prov) CryptReleaseContext(prov, 0);
    if (buf) HeapFree(GetProcessHeap(), 0, buf);
    CloseHandle(f);
    return ok;
}

// one file of the alternate folder against its recorded md5 (menu / TruLink thread, never inside the request)
int GxCheckFile(int file) {
    char path[MAX_PATH + 64], hex[36] = "";
    GxAltPath(file, path, sizeof(path));
    bool missing = false;
    int state = kGfOk;
    if (!GxMd5File(path, hex, &missing)) state = missing ? kGfMissing : kGfError;
    else if (_stricmp(hex, kGxFiles[file].md5)) state = kGfMd5;
    AcquireSRWLockExclusive(&g_gxLock);
    Out(g_gxMd5Have[file], sizeof(g_gxMd5Have[file]), "%s", hex[0] ? hex : "-");
    ReleaseSRWLockExclusive(&g_gxLock);
    InterlockedExchange(&g_gxState[file], state);
    Log(state == kGfOk ? 1 : 0, "[Graphics] %s: %s (md5 %s, recorded kit md5 %.8s)", path, kGxFileStateNames[state],
        hex[0] ? hex : "-", kGxFiles[file].md5);
    return state;
}

// every file of a group; false + why = not all usable
bool GxCheckGroup(int g, char *why, size_t wn) {
    int bad = 0;
    char first[96] = "";
    for (int i = 0; i < kGxFileN; ++i) {
        if (kGxFiles[i].group != g) continue;
        const int s = GxCheckFile(i);
        if (s == kGfOk) continue;
        if (!bad) Out(first, sizeof(first), "mods\\%s\\%s %s", g_gxFolder, kGxFiles[i].name, kGxFileStateNames[s]);
        ++bad;
    }
    if (bad) Out(why, wn, "%d file(s) not usable, first %s", bad, first);
    return bad == 0;
}

void GxAnyUpdate() {
    LONG any = 0;
    for (int g = 0; g < kGxGroupN; ++g) any |= g_gxKit[g];
    InterlockedExchange(&g_gxAny, any ? 1 : 0);
}

// ---- the redirect (main thread, inside module Loading's RequestRead pass-through) ----
typedef bool(__thiscall *GxExistsFn)(void *fs, const char *name);
bool GxFsExists(void *fs, const char *name) {
    __try {
        return reinterpret_cast<GxExistsFn>(kGxFileExists)(fs, name);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        return false;
    }
}

int GxFileOf(const char *base) {
    for (int i = 0; i < kGxFileN; ++i)
        if (!_stricmp(base, kGxFiles[i].name)) return i;
    return -1;
}

// lock held: the kept alternate of a request name (made once)
const char *GxAltOf(const char *from, size_t dirLen, const char *base) {
    for (int i = 0; i < g_gxAltN; ++i)
        if (!strcmp(g_gxAlt[i].from, from)) return g_gxAlt[i].to;
    if (g_gxAltN >= kGxAltMax) return nullptr;
    GxAlt &a = g_gxAlt[g_gxAltN];
    Out(a.from, sizeof(a.from), "%s", from);
    Out(a.to, sizeof(a.to), "%.*s%s\\%s", static_cast<int>(dirLen), from, g_gxFolder, base);
    return g_gxAlt[g_gxAltN++].to;
}

void GxLogFirstName(const char *nm) {
    const size_t len = strlen(nm);
    if (len < 4 || _stricmp(nm + len - 4, ".drm")) return;
    if (InterlockedExchange(&g_gxNameLogged, 1)) return;
    Log(1, "[Graphics] first DRM request with a kit group on: '%s' (the form of the request names)", nm);
}

const char *GxRedirect(void *fs, const char *name) {
    if (!g_gxAny || !name || !g_gxRedirOk) return name;
    char nm[128];
    if (!ReadString(reinterpret_cast<DWORD>(name), nm, sizeof(nm))) return name;
    GxLogFirstName(nm);
    const char *slash = strrchr(nm, '\\'), *fwd = strrchr(nm, '/');
    if (fwd && (!slash || fwd > slash)) slash = fwd;
    const char *base = slash ? slash + 1 : nm;
    const int file = GxFileOf(base);
    if (file < 0 || !g_gxKit[kGxFiles[file].group] || g_gxState[file] != kGfOk) return name;
    AcquireSRWLockExclusive(&g_gxLock);
    const char *alt = GxAltOf(nm, static_cast<size_t>(base - nm), base);
    ReleaseSRWLockExclusive(&g_gxLock);
    const char *group = kGxGroups[kGxFiles[file].group].key;
    if (!alt) {
        InterlockedIncrement(&g_gxRefused[file]);
        Log(0, "[Graphics] %s: '%s' NOT redirected - list of kept names full (%d)", group, nm, kGxAltMax);
        return name;
    }
    if (!GxFsExists(fs, alt)) {
        InterlockedIncrement(&g_gxRefused[file]);
        Log(0, "[Graphics] %s: '%s' NOT redirected - '%s' is not visible to the game's file system (MultiFS FileExists "
            "0x472bc0 false); the game loads its own file", group, nm, alt);
        return name;
    }
    InterlockedIncrement(&g_gxHits[file]);
    Log(1, "[Graphics] %s: '%s' -> '%s' (kit file, md5 %.8s)", group, nm, alt, kGxFiles[file].md5);
    return alt;
}

// ---- sub-module Ab: items ----
int GxGroupOf(const char *key) {
    for (int g = 0; g < kGxGroupN; ++g)
        if (!_stricmp(key, kGxGroups[g].key)) return g;
    return -1;
}

bool GxRedirUsable(char *why, size_t wn) {
    if (!g_gxRedirOk) { Out(why, wn, "byte checks: %s", g_gxRedirWhy); return false; }
    if (!g_fileReadHooked) {
        Out(why, wn, "module Loading's RequestRead pass-through is not in ([Modules] Loading=0 or its byte checks)");
        return false;
    }
    if (!g_fileRedirect) { Out(why, wn, "redirect not registered"); return false; }
    return true;
}

// one group to ours (0) / kit (1); kit only when every file of the group checks out now
bool GxSet(int g, bool kit, char *o, size_t n) {
    char why[160] = "";
    if (kit && !GxCheckGroup(g, why, sizeof(why))) {
        Out(o, n, "gfx.ab %s kit refused: %s (helper script fills mods\\%s\\)", kGxGroups[g].key, why, g_gxFolder);
        Log(0, "[Graphics] gfx.ab %s kit refused: %s", kGxGroups[g].key, why);
        return false;
    }
    InterlockedExchange(&g_gxKit[g], kit ? 1 : 0);
    GxAnyUpdate();
    IniKeepInt("Graphics", kGxGroups[g].ini, kit ? 1 : 0);
    Log(1, "[Graphics] gfx.ab %s %s - from the next load of its files", kGxGroups[g].key, kit ? "kit" : "ours");
    Out(o, n, "gfx.ab %s %s - takes effect on the next load of its files (level.start; a checkpoint reload loads no "
        "files)", kGxGroups[g].key, kit ? "kit" : "ours");
    return true;
}

bool GxParseKit(const char *arg, bool current, bool *kit) {
    if (!arg || !arg[0]) { *kit = !current; return true; }
    if (!_stricmp(arg, "kit")) { *kit = true; return true; }
    if (!_stricmp(arg, "ours")) { *kit = false; return true; }
    if (!strcmp(arg, "1") || !strcmp(arg, "0") || !_stricmp(arg, "on") || !_stricmp(arg, "off") || !_stricmp(arg, "true")
        || !_stricmp(arg, "false")) {
        *kit = BoolArg(arg, current);
        return true;
    }
    return false;
}

void GxGroupLine(int g, char *o, size_t n) {
    char files[400] = "";
    size_t used = 0;
    for (int i = 0; i < kGxFileN && used + 1 < sizeof(files); ++i) {
        if (kGxFiles[i].group != g) continue;
        const int w = _snprintf_s(files + used, sizeof(files) - used, _TRUNCATE, "%s%s %s (hits %ld, refused %ld)",
                                  used ? ", " : "", kGxFiles[i].name, kGxFileStateNames[g_gxState[i]],
                                  static_cast<LONG>(g_gxHits[i]), static_cast<LONG>(g_gxRefused[i]));
        if (w < 0) break;
        used += static_cast<size_t>(w);
    }
    Out(o, n, "%s %s: %s", kGxGroups[g].key, g_gxKit[g] ? "kit" : "ours", files);
}

template <int G> void ValGxGroup(char *o, size_t n) { Out(o, n, "%d", g_gxKit[G] ? 1 : 0); }
template <int G> bool RunGxGroup(const char *arg, char *o, size_t n) {
    bool kit = false;
    if (!GxParseKit(arg, g_gxKit[G] != 0, &kit)) { Out(o, n, "usage: gfx.ab.%s ours|kit|0|1", kGxGroups[G].key); return false; }
    return GxSet(G, kit, o, n);
}

void ValGxAbState(char *o, size_t n) {
    char why[160] = "";
    const bool usable = GxRedirUsable(why, sizeof(why));
    char line[3][460];
    for (int g = 0; g < kGxGroupN; ++g) GxGroupLine(g, line[g], sizeof(line[g]));
    Out(o, n, "redirect %s; folder mods\\%s\\; %s; %s; %s", usable ? "ready" : why, g_gxFolder, line[0], line[1], line[2]);
}

// gfx.ab [<group>|s1|all [ours|kit]] - TruLink's form; no argument = the state
bool RunGxAb(const char *arg, char *o, size_t n) {
    char a[64] = "";
    Out(a, sizeof(a), "%s", arg ? arg : "");
    char *sp = strchr(a, ' ');
    const char *what = sp ? sp + 1 : "";
    if (sp) *sp = 0;
    if (!a[0]) { ValGxAbState(o, n); return true; }
    if (!_stricmp(a, "check")) {
        char why[160];
        for (int g = 0; g < kGxGroupN; ++g) GxCheckGroup(g, why, sizeof(why));
        ValGxAbState(o, n);
        return true;
    }
    const bool s1 = !_stricmp(a, "s1"), all = !_stricmp(a, "all");
    const int g = GxGroupOf(a);
    if (g < 0 && !s1 && !all) { Out(o, n, "usage: gfx.ab [bloom|doppel|thralls|s1|all|check] [ours|kit]"); return false; }
    char why[160] = "";
    if (!GxRedirUsable(why, sizeof(why))) { Out(o, n, "gfx.ab: %s", why); return false; }
    if (g >= 0) {
        bool kit = false;
        if (!GxParseKit(what, g_gxKit[g] != 0, &kit)) { Out(o, n, "usage: gfx.ab %s ours|kit", a); return false; }
        return GxSet(g, kit, o, n);
    }
    bool kit = false;
    if (!what[0] || !GxParseKit(what, false, &kit)) { Out(o, n, "usage: gfx.ab %s ours|kit", a); return false; }
    // s1 = the eitr / glow / refraction PR group: its file-safe DRMs are the doppelganger and the thralls
    const int groups[3] = {1, 2, 0};
    const int count = s1 ? 2 : 3;
    bool ok = true;
    char part[300];
    size_t used = 0;
    o[0] = 0;
    for (int k = 0; k < count; ++k) {
        ok = GxSet(groups[k], kit, part, sizeof(part)) && ok;
        const int w = _snprintf_s(o + used, n - used, _TRUNCATE, "%s%s", used ? " | " : "", part);
        if (w > 0) used += static_cast<size_t>(w);
    }
    return ok;
}

// ---- sub-module Dof ----
struct GxDof {
    DWORD dm, device, mgr, eff[2], lut[2];
    BYTE dof, fs, image;
    DWORD regDof, regFs;
    bool regDofOk, regFsOk;
};

// registry = the two HKCU values too (menu / TruLink answers only - the bar asks the row's state every frame)
void GxDofRead(GxDof *d, bool registry) {
    memset(d, 0, sizeof(*d));
    if (ReadDword(kGxDm, &d->dm) && d->dm) {
        ReadByte(d->dm + 0x182, &d->dof);
        ReadByte(d->dm + 0x181, &d->fs);
    }
    ReadByte(kGxImage + 0x26, &d->image);
    if (ReadDword(kGxDevice, &d->device) && d->device && ReadDword(d->device + kGxMgrOff, &d->mgr) && d->mgr) {
        for (int k = 0; k < 2; ++k)
            if (ReadDword(d->mgr + 0xc + 4 * k, &d->eff[k]) && d->eff[k]) ReadDword(d->eff[k] + kGxLutOff, &d->lut[k]);
    }
    if (!registry) return;
    d->regDofOk = GnRead("EnableDepthOfField", &d->regDof);
    d->regFsOk = GnRead("EnableFullscreenEffects", &d->regFs);
}

// "" = switchable now; else why the row is grey
bool GxDofWhy(const GxDof &d, char *why, size_t wn) {
    const bool de = g_qbLang == 0;
    if (!g_gxDofOk) { Out(why, wn, de ? "Byte-Pr\303\274fung: %s" : "byte checks: %s", g_gxDofWhy); return true; }
    if (!d.dm || !d.device) { Out(why, wn, de ? "noch kein Grafikger\303\244t" : "no graphics device yet"); return true; }
    if (!d.mgr || (!d.eff[0] && !d.eff[1])) {
        Out(why, wn, de ? "keine Nachbearbeitung (Vollbild-Effekte beim letzten Aufbau aus)" : "no post effects (fullscreen "
            "effects off at the last device create)");
        return true;
    }
    if (!d.fs) { Out(why, wn, de ? "Vollbild-Effekte aus" : "fullscreen effects off"); return true; }
    for (int k = 0; k < 2; ++k) {
        if (!d.eff[k] || d.lut[k]) continue;
        Out(why, wn, de ? "Hilfstextur (LUT +0x1534) fehlt: Ger\303\244t ohne Tiefenunsch\303\244rfe aufgebaut - "
                          "Registry EnableDepthOfField 1 + Neustart"
                        : "helper texture (LUT +0x1534) missing: device made without depth of field - registry "
                          "EnableDepthOfField 1 + restart");
        return true;
    }
    return false;
}

void ValGxDof(char *o, size_t n) {
    GxDof d;
    GxDofRead(&d, false);
    Out(o, n, "%d", d.dof ? 1 : 0);
}

bool RunGxDof(const char *arg, char *o, size_t n) {   // game thread
    GxDof d;
    GxDofRead(&d, true);
    char why[200];
    if (GxDofWhy(d, why, sizeof(why))) { Out(o, n, "gfx.dofguard: %s", why); return false; }
    const bool on = BoolArg(arg, d.dof != 0);
    const BYTE v = on ? 1 : 0;
    if (!WriteBytes(d.dm + 0x182, &v, 1)) { Out(o, n, "gfx.dofguard: write to dm+0x182 failed"); return false; }
    Log(1, "[Graphics] gfx.dofguard %d: dm 0x%08lx +0x182 %u -> %u (no rebuild; LUT effect A 0x%08lx, B 0x%08lx; registry "
        "EnableDepthOfField %s, image +0x26 %u)", on ? 1 : 0, d.dm, d.dof, v, d.lut[0], d.lut[1],
        d.regDofOk ? (d.regDof ? "1" : "0") : "?", d.image);
    Out(o, n, "gfx.dofguard %d - live (dm+0x182, the LUT stays); registry EnableDepthOfField %s unchanged (gfx.save / "
        "gfx.next keep it)", on ? 1 : 0, d.regDofOk ? (d.regDof ? "1" : "0") : "?");
    return true;
}

void ValGxDofState(char *o, size_t n) {
    GxDof d;
    GxDofRead(&d, true);
    char why[200] = "";
    const bool grey = GxDofWhy(d, why, sizeof(why));
    Out(o, n, "DoF %u, FS %u (dm 0x%08lx +0x182 / +0x181); registry EnableDepthOfField %s, EnableFullscreenEffects %s, "
        "image +0x26 %u; post effects 0x%08lx, LUT A 0x%08lx, B 0x%08lx; switch %s", d.dof, d.fs, d.dm,
        d.regDofOk ? (d.regDof ? "1" : "0") : "?", d.regFsOk ? (d.regFs ? "1" : "0") : "?", d.image, d.mgr, d.lut[0],
        d.lut[1], grey ? why : "usable");
}

// ---- module hooks ----
void GxReadOptions(const char *ini) {
    char folder[32] = "";
    OptString(ini, "Graphics", "Folder", folder, sizeof(folder));
    bool clean = folder[0] != 0;
    for (const char *p = folder; *p && clean; ++p) clean = isalnum(static_cast<unsigned char>(*p)) || *p == '_' || *p == '-';
    Out(g_gxFolder, sizeof(g_gxFolder), "%s", clean ? folder : "gfxkit");
    for (int g = 0; g < kGxGroupN; ++g) InterlockedExchange(&g_gxKit[g], OptInt(ini, "Graphics", kGxGroups[g].ini) ? 1 : 0);
}

void GxStart() {
    GxGameDir();
    g_gxRedirOk = GxChecks(kGxRedirChecks, static_cast<int>(_countof(kGxRedirChecks)), g_gxRedirWhy, sizeof(g_gxRedirWhy));
    g_gxDofOk = GxChecks(kGxDofChecks, static_cast<int>(_countof(kGxDofChecks)), g_gxDofWhy, sizeof(g_gxDofWhy));
    // a group the INI starts on "kit" must check out like a switch does
    for (int g = 0; g < kGxGroupN; ++g) {
        if (!g_gxKit[g]) continue;
        char why[160];
        if (GxCheckGroup(g, why, sizeof(why))) continue;
        InterlockedExchange(&g_gxKit[g], 0);
        Log(0, "[Graphics] [Graphics] %s=1 dropped at the start: %s", kGxGroups[g].ini, why);
    }
    GxAnyUpdate();
    g_fileRedirect = GxRedirect;
    Log(g_gxRedirOk && g_gxDofOk ? 1 : 0, "0.23.65 module Graphics: redirect checks %s (%d rows), DoF checks %s (%d rows); "
        "folder mods\\%s\\; module Loading's read hook %s; groups bloom %ld, doppel %ld, thralls %ld (1 = kit)",
        g_gxRedirWhy, static_cast<int>(_countof(kGxRedirChecks)), g_gxDofWhy, static_cast<int>(_countof(kGxDofChecks)),
        g_gxFolder, g_fileReadHooked ? "in" : "NOT in (no redirect)", static_cast<LONG>(g_gxKit[0]),
        static_cast<LONG>(g_gxKit[1]), static_cast<LONG>(g_gxKit[2]));
}

void GxShutdown() {
    g_fileRedirect = nullptr;
}

bool GxItemWhy(const char *id, char *why, size_t n) {
    if (!_strnicmp(id, "gfx.ab", 6) && _stricmp(id, "gfx.ab.state") && _stricmp(id, "gfx.ab"))
        return !GxRedirUsable(why, n);
    if (!_stricmp(id, "gfx.dofguard")) {
        GxDof d;
        GxDofRead(&d, false);
        return GxDofWhy(d, why, n);
    }
    return false;
}

void GxModuleState(char *o, size_t n) {
    char why[160] = "";
    const bool usable = GxRedirUsable(why, sizeof(why));
    Out(o, n, "Ab %s (any kit %ld); Dof checks %s", usable ? "ready" : why, static_cast<LONG>(g_gxAny), g_gxDofWhy);
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kGraphicsOpts[] = {   TRUMENU_MODULE_TABLE(Graphics, OPTS)
    {"Graphics", "Folder", "gfxkit", "0.23.65 (GFX2, gfx.ab, module Graphics): the alternate folder below mods\\ that answers "
                                     "the requests of a group on \"kit\"\n(letters, digits, _ and - only; filled by the "
                                     "helper script with the upstream kit's files, md5 recorded in TruMenu)"},
    {"Graphics", "Bloom", "0", "0.23.65 (GFX2, gfx.ab.bloom): 1 = dlc_fx_bloom.drm from the alternate folder (kit), 0 = ours; "
                               "for the session only, from the next load", kTmSession},
    {"Graphics", "Doppel", "0", "0.23.65 (GFX2, gfx.ab.doppel): 1 = doppelganger_casual.drm from the alternate folder (kit), "
                                "0 = ours; for the session only, from the next load", kTmSession},
    {"Graphics", "Thralls", "0", "0.23.65 (GFX2, gfx.ab.thralls): 1 = the four thrall DRMs (viking / viking tutorial / yeti / "
                                 "armoured yeti) from the alternate folder (kit),\n0 = ours; for the session only, from the "
                                 "next load", kTmSession},
};
const Item kGraphicsItems[] = {   TRUMENU_MODULE_TABLE(Graphics, ITEMS)
    {"gfx.ab", "action", "0.23.65 (GFX2) [bloom|doppel|thralls|s1|all|check] [ours|kit]: data A/B - a group's DRMs from "
                         "mods\\<Folder>\\ (kit, md5 checked) or ours, from the next load; no argument = the state; check = "
                         "md5 of every kit file now", false, ValGxAbState, RunGxAb, kTmSession},
    {"gfx.ab.bloom", "bool", "0.23.65 (GFX2) 1 = kit dlc_fx_bloom.drm (bloom object 1038, machine room), 0 = ours; from the "
                             "next load", false, ValGxGroup<0>, RunGxGroup<0>, kTmSession},
    {"gfx.ab.doppel", "bool", "0.23.65 (GFX2) 1 = kit doppelganger_casual.drm (outfit, eitr glow), 0 = ours; from the next "
                              "load", false, ValGxGroup<1>, RunGxGroup<1>, kTmSession},
    {"gfx.ab.thralls", "bool", "0.23.65 (GFX2) 1 = the kit's four thrall DRMs (bodies, eitr glow, refraction), 0 = ours; from "
                               "the next load", false, ValGxGroup<2>, RunGxGroup<2>, kTmSession},
    {"gfx.ab.state", "info", "0.23.65 (GFX2): redirect ready?, folder, per group ours / kit and per file the md5 state, hits "
                             "(requests answered from the folder), refused", false, ValGxAbState, nullptr, kTmReading},
    {"gfx.dofguard", "bool", "0.23.65 (GFX2) 1|0: depth of field live by its byte dm+0x182 (no rebuild) - only while every "
                             "DoF effect has its LUT (effect+0x1534, made only when the game started with DoF and FS on)",
     true, ValGxDof, RunGxDof, kTmReading},
    {"gfx.dofstate", "info", "0.23.65 (GFX2): DoF / FS bytes, registry EnableDepthOfField / EnableFullscreenEffects, registry "
                             "image +0x26, post effects, LUT A / B, why the switch is grey", false, ValGxDofState, nullptr,
     kTmReading},
};
const QbRow kGraphicsRows[] = {   TRUMENU_MODULE_TABLE(Graphics, ROWS)
    {"Grafik A/B (Kit / unser Port)", "Graphics A/B (kit / our port)", "-", "gfx_ab", kQbGroup, -1, kQcNone, 0, 0, 0},
    {"Bloom: Kit-Datei (ab n\303\244chstem Laden)", "Bloom: kit file (from the next load)", "gfx.ab.bloom", "", kQbBool, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Doppelg\303\244ngerin: Kit-Datei (ab n\303\244chstem Laden)", "Doppelganger: kit file (from the next load)",
     "gfx.ab.doppel", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Thralls: Kit-Dateien (ab n\303\244chstem Laden)", "Thralls: kit files (from the next load)", "gfx.ab.thralls", "",
     kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Kit-Dateien pr\303\274fen (md5)", "Check kit files (md5)", "gfx.ab", "check", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
    {"A/B: Stand", "A/B: state", "gfx.ab.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
    {"Tiefenunsch\303\244rfe live (mit Schutz)", "Depth of field live (guarded)", "gfx.dofguard", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Tiefenunsch\303\244rfe: Stand", "Depth of field: state", "gfx.dofstate", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kGraphicsHelp[] = {   TRUMENU_MODULE_TABLE(Graphics, HELP)
    // (help rows hold at most 60 characters per language)
    {"gfx.ab.bloom", "", "An = Kit-Datei aus mods\\gfxkit, wirkt ab Laden|On = kit file from mods\\gfxkit, acts on load"},
    {"gfx.ab.doppel", "", "An = Kit-Datei aus mods\\gfxkit, wirkt ab Laden|On = kit file from mods\\gfxkit, acts on load"},
    {"gfx.ab.thralls", "", "An = Kit-Dateien aus mods\\gfxkit, ab Laden|On = kit files from mods\\gfxkit, on load"},
    {"gfx.ab", "check", "md5 der Kit-Dateien jetzt pr\303\274fen|Check the kit files' md5 now"},
    {"gfx.dofguard", "", "Nur mit Hilfstextur (Start mit DoF 1)|Only with the LUT (game started with DoF 1)"},
};
const TmSub kGraphicsSubs[] = {
    {"Ab", "Daten-A/B je Dateigruppe (gfx.ab*)", "Data A/B per file group (gfx.ab*)"},
    {"Dof", "Tiefenunsch\303\244rfe live mit Schutz (gfx.dofguard)", "Depth of field live, guarded (gfx.dofguard)"},
};
const TmModule kGraphicsModule = {
    "Graphics", "Grafik-Schalter", "Graphics switches",
    kGraphicsSubs, static_cast<int>(_countof(kGraphicsSubs)),
    kGraphicsOpts, static_cast<int>(_countof(kGraphicsOpts)),
    kGraphicsItems, static_cast<int>(_countof(kGraphicsItems)),
    kGraphicsRows, static_cast<int>(_countof(kGraphicsRows)),
    kGraphicsHelp, static_cast<int>(_countof(kGraphicsHelp)),
    GxReadOptions, GxStart, nullptr, GxShutdown, nullptr, GxItemWhy, GxModuleState,
};
TmRegistrar g_graphicsRegistrar(kGraphicsModule);

}  // namespace trumenu
