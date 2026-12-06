// TruMenu_Continue_Colors.cpp - DRAFT v2 (RING-A, 2026-12-07; v1 = work/cl1_0612/TruMenu_Continue_Colors.cpp, CL1).
// NOT built, NOT in Build-TruAsi.ps1 Sources. Sub-module "Colors" of the module "Continue" ("Spielstand & Fortsetzen /
// DLC laden", Lukas 06.12. 19:12). Written against the module interface TruMenu_Module.h (MOD1, TruMenu 0.23.1): it uses
// only Log, Out, BoolArg, OptInt, IniKeepInt, ReadDword, ReadByte, WriteBytes, HexBytesAt, g_qbLang from the core.
// From the Continue module (today still in TruMenu.cpp, section 0.22.90 "continue choice") it reads g_as3Esc,
// g_as3Swapped, g_as3Shown and As3MenuNow() - when Continue is cut into TruMenu_Continue.cpp these go into a small
// header TruMenu_Continue.h (proposal). Integration points are marked "HOOK".
//
// What changed against v1 (CL1):
//   A8 ring: NO memory scan any more. The ring script instance is reached by a fixed chain from a global (RING-A P2,
//   statically proven, workspace docs\Befund-RING-0612.md section 2):
//     M = [0xa13f58]            the screen manager of script 7 (created once at start, 0x4ccd3d; vtable 0x847c7c,
//                               vf0 0x4bdd00 = FindResource([GlobalInfo + 0xe0] = 7))
//     S = [M + 4]               the ring screen object (NsUIScreen, vtable 0x847724), 0 = no ring now; set by vf+4
//                               0x4c7bc0 (0x4c7c11), cleared by vf+8 0x4c7c40 (0x4c7c94)
//     D = [S + 0xc]             the member block: member k lives at D + k (0x57c22a `add eax, [esi+0xc]`)
//     G = D + 0x324             the glow's handle {0x8477f4, bitmap, byte}; B = [G + 4] = cdc::UIBitmap (0x85211c)
//   Colour: B's active colour property [B + 0x1f0] (= [B + 0x34] in the normal state) holds r, g, b, a at +0x10..+0x1c;
//   the draw (UIBitmap slot 33 0x59cc80) reads them every frame and packs them with 0x474c40 into ONE D3DCOLOR vertex
//   colour WITHOUT clamping (each channel * 255, shifted and ORed): values above 1.0 spill into the next channel. So
//   TruMenu clamps to 0 .. 1. Texture 11 is flat blue 24/86/143 (DXT5): a tint gives only darker / blue-green results;
//   gold needs the data step "white texture 11" (Befund-RING section 3.3) - then the same code gives any colour.
//   The pulse is the scale timeline 0xb28 (f37 +0xac44 .. +0xac60) - colour and pulse are independent.
//   New: the tint follows the Continue target automatically (gameTick), comes back by itself when the game rebuilds the
//   ring (new S) or resets the colour, and is put back (the floats read before) for "main game", when the menu is left,
//   when the switch goes off and at unload.
//   The glow is the FOCUS glow (f37 moves it to the focused slot): ContinueRingCentreOnly 1 (default) tints it only while
//   it stands in the centre (position x / y near 0) - which bitmap property holds the position is 🔶 (kRgPosProp, probe
//   P2.4 in Befund-RING section 5).

namespace trumenu {
// from the Continue module (HOOK: TruMenu_Continue.h once Continue is its own file)
extern volatile LONG g_as3Esc;
extern bool g_as3Swapped;
extern int g_as3Shown;
bool As3MenuNow();

namespace {

// ---------------------------------------------------------------------------------------------------------------------
// shared helpers (module-local; the core API has no ReadFloats / string INI)
// ---------------------------------------------------------------------------------------------------------------------
struct ClCheckRow { DWORD at; const char *hex; const char *what; };
char g_clIni[MAX_PATH] = "";                         // TruMenu.ini path from readOptions (for the hex colour keys)

bool ClChecks(const ClCheckRow *rows, int n, char *why, size_t wn) {
    for (int k = 0; k < n; ++k) {
        if (HexBytesAt(rows[k].at, rows[k].hex)) continue;
        Out(why, wn, "0x%08lx differs (%s)", rows[k].at, rows[k].what);
        return false;
    }
    Out(why, wn, "ok");
    return true;
}
bool ClReadFloats(DWORD at, float *out, int n) {
    for (int k = 0; k < n; ++k) {
        DWORD w = 0;
        if (!ReadDword(at + 4 * k, &w)) return false;
        memcpy(&out[k], &w, 4);
    }
    return true;
}
float ClClamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
void ClArgbToFloats(DWORD argb, float *rgba) {      // order r, g, b, a = the vector the draw reads (0x59ccc1 / 0x474c40)
    rgba[0] = ((argb >> 16) & 0xff) / 255.0f;
    rgba[1] = ((argb >> 8) & 0xff) / 255.0f;
    rgba[2] = (argb & 0xff) / 255.0f;
    rgba[3] = ((argb >> 24) & 0xff) / 255.0f;
}
bool ClSameFloats(const float *a, const float *b) {
    for (int k = 0; k < 4; ++k) {
        const float d = a[k] - b[k];
        if (d > 0.002f || d < -0.002f) return false;
    }
    return true;
}

// colour arguments: rrggbb hex, a name, "default", next / prev (the bar's step row)
struct ClNamed { const char *name; DWORD rgb; const char *de; };
const DWORD kClDefault = 0xffffffff;                 // "default" = the game's own colour (label: 0x63d1f7, ring: as read)
const ClNamed kClNamed[] = {
    {"default", kClDefault, "Spiel"}, {"blue", 0x0063d1f7, "hellblau"}, {"gold", 0x00f7c040, "gold"},
    {"green", 0x0060e060, "gr\303\274n"}, {"red", 0x00f05050, "rot"}, {"white", 0x00ffffff, "wei\303\237"},
    {"violet", 0x00c080ff, "violett"}, {"orange", 0x00ff9030, "orange"},
};
const int kClNamedCount = static_cast<int>(_countof(kClNamed));
int ClNamedIndex(DWORD rgb) {
    for (int k = 0; k < kClNamedCount; ++k) {
        if (kClNamed[k].rgb == rgb) return k;
    }
    return -1;
}
bool ClParseColour(const char *arg, DWORD cur, DWORD *out) {
    if (!arg || !arg[0]) return false;
    if (!_stricmp(arg, "next") || !_stricmp(arg, "prev")) {
        const int at = ClNamedIndex(cur), step = !_stricmp(arg, "next") ? 1 : kClNamedCount - 1;
        *out = kClNamed[at < 0 ? 0 : (at + step) % kClNamedCount].rgb;
        return true;
    }
    for (const ClNamed &c : kClNamed) {
        if (_stricmp(arg, c.name)) continue;
        *out = c.rgb;
        return true;
    }
    char *end = nullptr;
    const unsigned long v = strtoul(arg[0] == '#' ? arg + 1 : arg, &end, 16);
    if (!end || *end || v > 0xffffff) return false;
    *out = static_cast<DWORD>(v);
    return true;
}
void ClColourText(DWORD rgb, char *o, size_t n) {
    const int at = ClNamedIndex(rgb);
    if (rgb == kClDefault) { Out(o, n, "default"); return; }
    Out(o, n, "%06lx%s%s", rgb, at >= 0 ? " " : "", at >= 0 ? kClNamed[at].name : "");
}
DWORD ClIniColour(const char *ini, const char *key, const char *def) {
    char text[24];
    DWORD v = 0, d = 0;
    GetPrivateProfileStringA("Saves", key, def, text, sizeof(text), ini);
    ClParseColour(def, 0, &d);
    return ClParseColour(text, d, &v) ? v : d;
}
void ClIniKeepColour(const char *key, DWORD rgb) {
    char text[24];
    if (!g_clIni[0]) return;
    ClColourText(rgb, text, sizeof(text));
    char *space = strchr(text, ' ');
    if (space) *space = 0;
    WritePrivateProfileStringA("Saves", key, text, g_clIni);
}

// ---------------------------------------------------------------------------------------------------------------------
// A7: label colour (unchanged logic from CL1; WriteBytes = VirtualProtect + write + FlushInstructionCache in the core)
// ---------------------------------------------------------------------------------------------------------------------
const ClCheckRow kClChecks[] = {
    {0x0047760a, "c1e018 0d", "shl eax, 0x18; or eax, imm32"},
    {0x00477612, "d96c2418 03f9 89442454", "the ESC colour becomes the glyph colour"},
    {0x004775b3, "83fb1b 0f8582000000 8074241b01", "cmp ebx, 0x1b; jne; xor byte [esp+0x1b], 1"},
};
const DWORD kClImm = 0x0047760e, kClOrig = 0x0063d1f7;
DWORD g_clRgb[3] = {kClDefault, kClDefault, 0x00f7c040};   // -, [Saves] ContinueColorDlc1 / Dlc2 (kClDefault = 63d1f7)
int g_clChk = 0;                                     // 0 = not checked, 1 = ok, -1 = failed / foreign value
DWORD g_clMine = 0;                                  // the value TruMenu wrote (0 = the original is there)
char g_clWhy[96] = "not checked yet";

void ClCheck() {
    DWORD imm = 0;
    const bool code = ClChecks(kClChecks, static_cast<int>(_countof(kClChecks)), g_clWhy, sizeof(g_clWhy));
    const bool orig = ReadDword(kClImm, &imm) && imm == kClOrig;
    g_clChk = code && orig ? 1 : -1;
    if (code && !orig) Out(g_clWhy, sizeof(g_clWhy), "immediate 0x47760e = 0x%08lx, not 0x63d1f7 (another patch?)", imm);
    Log(g_clChk > 0 ? 1 : 0, "[Saves] continue colours: %d byte checks %s (ESC colour 0x47760e)",
        static_cast<int>(_countof(kClChecks)) + 1, g_clWhy);
}
// game thread; want = 0x00RRGGBB (kClOrig = back to the game's colour)
void ClWrite(DWORD want, const char *why) {
    DWORD cur = 0;
    if (g_clChk == 0) ClCheck();
    if (g_clChk <= 0) return;
    want &= 0x00ffffff;                              // the top byte is ORed into the alpha: always 0
    if (!ReadDword(kClImm, &cur)) return;
    if (cur != kClOrig && !(g_clMine && cur == g_clMine)) {
        g_clChk = -1;
        Out(g_clWhy, sizeof(g_clWhy), "immediate changed by someone else (0x%08lx)", cur);
        Log(0, "[Saves] continue colour: 0x47760e holds 0x%08lx (not 0x63d1f7, not TruMenu's) - left alone, colours off", cur);
        return;
    }
    if (cur == want) return;
    if (!WriteBytes(kClImm, &want, 4)) {
        Log(0, "[Saves] continue colour: 0x47760e not writable - stays 0x%08lx", cur);
        return;
    }
    g_clMine = want == kClOrig ? 0 : want;
    Log(want == kClOrig ? 2 : 1, "[Saves] continue colour (%s): ESC colour 0x%06lx -> 0x%06lx", why, cur & 0xffffff, want);
}
void ClLabelOn(int part) {
    if (part < 1 || part > 2) return;
    ClWrite(g_clRgb[part] == kClDefault ? kClOrig : g_clRgb[part], part == 1 ? "DLC 1" : "DLC 2");
}
void ClLabelOff(const char *why) {
    if (g_clMine) ClWrite(kClOrig, why);
}

// ---------------------------------------------------------------------------------------------------------------------
// A8: the ring centre's pulsing glow (script 7 member 0x324) - fixed chain, no scan
// ---------------------------------------------------------------------------------------------------------------------
const DWORD kRgMgrPtr = 0x00a13f58, kRgMgrVt = 0x00847c7c, kRgScreenVt = 0x00847724;
const DWORD kRgHandleVt = 0x008477f4, kRgTextHandleVt = 0x00847a0c, kRgBitmapVt = 0x0085211c, kRgTextVt = 0x008533ac;
const DWORD kRgSetColour = 0x005a1180;               // UIBitmap vtable slot 14 (0x852154): [this+0x34] vf+0x1c, then +0x1f0
const DWORD kRgGlow = 0x324;                         // the pulsing focus glow (texture 11)
const DWORD kRgPosProp = 0x24;                       // 🔶 the position property of a bitmap: vec3 setters slot 12 -> +0x24,
                                                     // slot 10 -> +0x28 (= f40 scale, ENGINE), slot 11 -> +0x2c; probe P2.4
const ClCheckRow kRgChecks[] = {
    {0x004ccd3d, "c7067c7c8400 8935583fa100", "manager of script 7 -> [0xa13f58]"},
    {0x004bdd00, "a150eee700 8b88e0000000", "manager vf0: FindResource([GlobalInfo+0xe0])"},
    {0x00847c7c, "00dd4b00", "manager vtable slot 0 = 0x4bdd00"},
    {0x004c7c0b, "83c604 50 8bce", "create: the screen handle at manager +4"},
    {0x004c7c94, "c7460400000000", "destroy: manager +4 = 0"},
    {0x0057c225, "8b4704 8b0f 03460c", "members at [screen+0xc] + offset"},
    {0x00852154, "80115a00", "UIBitmap slot 14 = 0x5a1180"},
    {0x005a1180, "558bec83e4f083ec1c", "colour setter prologue"},
    {0x005a11a7, "8b4e34 8b01 8b401c", "setter: property [this+0x34] vf+0x1c"},
    {0x005a11ea, "8b4e34 898ef0010000", "setter: [this+0x1f0] = [this+0x34] (normal state)"},
    {0x0059ccc1, "8b86f0010000 d94018", "draw reads the colour through [this+0x1f0]"},
    {0x00474c40, "56 8bf1 d9460c 57 dd05f0398400", "float colour -> D3DCOLOR packer (no clamp)"},
};
typedef void(__fastcall *RgSetColourFn)(void *bitmap, void *edx, float r, float g, float b, float a);   // thiscall, ret 0x10
int g_rgChk = 0;                                     // 0 = not checked, 1 = ok, -1 = failed
char g_rgWhy[96] = "not checked yet";
volatile LONG g_rgAuto = 0;                          // [Saves] ContinueRingTint (save.contring)
volatile LONG g_rgCentreOnly = 1;                    // [Saves] ContinueRingCentreOnly
DWORD g_rgRgb[3] = {kClDefault, kClDefault, 0x00f7c040};   // -, ContinueRingDlc1 / Dlc2 (kClDefault = the game's floats)
DWORD g_rgScreen = 0;                                // S of the last resolve (a new S = a new ring: saved floats void)
bool g_rgSavedOk = false;
float g_rgSaved[4] = {};                             // the glow's floats before TruMenu's first tint on this S
bool g_rgMine = false;                               // the glow holds TruMenu's colour now
float g_rgMineVal[4] = {};
DWORD g_rgNextMs = 0;
LONG g_rgSets = 0;

void RgCheck() {
    g_rgChk = ClChecks(kRgChecks, static_cast<int>(_countof(kRgChecks)), g_rgWhy, sizeof(g_rgWhy)) ? 1 : -1;
    Log(g_rgChk > 0 ? 1 : 0, "[Ring] glow colour: %d byte checks %s (chain [[[0xa13f58]+4]+0xc]+0x324, setter 0x5a1180)%s",
        static_cast<int>(_countof(kRgChecks)), g_rgWhy, g_rgChk > 0 ? "" : " - ring tint off");
}
bool RgIs(DWORD at, DWORD want) { DWORD v = 0; return ReadDword(at, &v) && v == want; }
DWORD RgTextId(DWORD d, DWORD member) {              // the text id of a uitext member (0xffffffff = not built / not readable)
    DWORD w = 0, p = 0, id = 0xffffffff;
    if (!RgIs(d + member, kRgTextHandleVt) || !ReadDword(d + member + 4, &w) || !w) return 0xffffffff;
    if (!RgIs(w, kRgTextVt) || !ReadDword(w + 0x210, &p) || !p || !ReadDword(p + 4, &id)) return 0xffffffff;
    return id;
}
// the member block still looks like script 7 of the ring: 9 bitmap handles + 2 text handles (+ texts 122 / 123 if built)
bool RgCheckMembers(DWORD d) {
    static const DWORD kHandles[] = {0x324, 0x6c0, 0x6cc, 0x6d8, 0x8ac, 0x8b8, 0x8c4, 0x8d0, 0x8e8};
    for (DWORD off : kHandles) {
        if (!RgIs(d + off, kRgHandleVt)) return false;
    }
    if (!RgIs(d + 0x330, kRgTextHandleVt) || !RgIs(d + 0x33c, kRgTextHandleVt)) return false;
    const DWORD t1 = RgTextId(d, 0x330), t2 = RgTextId(d, 0x33c);
    return (t1 == 0xffffffff || t1 == 122) && (t2 == 0xffffffff || t2 == 123);
}
struct RgRef { DWORD mgr, screen, members, bitmap; };
// the chain, read only (any thread); false + why = no ring now / not the expected shape
bool RgResolve(RgRef *r, char *why, size_t n) {
    memset(r, 0, sizeof(*r));
    if (!ReadDword(kRgMgrPtr, &r->mgr) || !r->mgr || !RgIs(r->mgr, kRgMgrVt)) {
        Out(why, n, "manager [0xa13f58] missing or not vtable 0x847c7c");
        return false;
    }
    if (!ReadDword(r->mgr + 4, &r->screen) || !r->screen) { Out(why, n, "no ring screen now ([manager+4] = 0)"); return false; }
    if (!RgIs(r->screen, kRgScreenVt)) { Out(why, n, "screen 0x%08lx is not vtable 0x847724", r->screen); return false; }
    if (!ReadDword(r->screen + 0xc, &r->members) || !r->members) { Out(why, n, "screen has no member block"); return false; }
    if (!RgCheckMembers(r->members)) { Out(why, n, "member block 0x%08lx is not the ring's", r->members); return false; }
    if (!ReadDword(r->members + kRgGlow + 4, &r->bitmap) || !r->bitmap || !RgIs(r->bitmap, kRgBitmapVt)) {
        r->bitmap = 0;
        Out(why, n, "glow 0x324 has no bitmap yet");
        return false;
    }
    Out(why, n, "ok");
    return true;
}
bool RgReadColour(DWORD bmp, float *rgba) {          // the floats the draw uses now ([bmp+0x1f0]), 0x59ccc1
    DWORD prop = 0;
    return ReadDword(bmp + 0x1f0, &prop) && prop && ClReadFloats(prop + 0x10, rgba, 4);
}
bool RgNormalState(DWORD bmp) {                      // [bmp+0x1f0] = [bmp+0x34]: the setter's colour is the drawn one
    DWORD active = 0, normal = 0;
    return ReadDword(bmp + 0x1f0, &active) && ReadDword(bmp + 0x34, &normal) && active && active == normal;
}
bool RgAtCentre(DWORD bmp) {                         // 🔶 kRgPosProp; x / y near 0 = f37 put the glow in the centre
    DWORD prop = 0;
    float pos[3] = {};
    if (!ReadDword(bmp + kRgPosProp, &prop) || !prop || !ClReadFloats(prop + 0x10, pos, 3)) return false;
    return pos[0] > -0.05f && pos[0] < 0.05f && pos[1] > -0.05f && pos[1] < 0.05f;
}
// game thread only: the game's own setter, guarded, values clamped (the packer 0x474c40 does not clamp)
bool RgSet(DWORD bmp, const float *in) {
    float v[4];
    for (int k = 0; k < 4; ++k) v[k] = ClClamp01(in[k]);
    __try {
        reinterpret_cast<RgSetColourFn>(kRgSetColour)(reinterpret_cast<void *>(bmp), nullptr, v[0], v[1], v[2], v[3]);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        return false;
    }
    InterlockedIncrement(&g_rgSets);
    return true;
}
// the colour the glow should have now: false = the game's own (put the saved floats back if TruMenu changed them)
bool RgWanted(DWORD bmp, float *rgba) {
    const int part = g_as3Swapped && (g_as3Shown == 1 || g_as3Shown == 2) ? g_as3Shown : 0;
    if (!part || g_rgRgb[part] == kClDefault) return false;
    if (g_rgCentreOnly && !RgAtCentre(bmp)) return false;
    float now[4] = {1, 1, 1, 1};
    RgReadColour(bmp, now);
    ClArgbToFloats(0xff000000 | g_rgRgb[part], rgba);
    rgba[3] = g_rgSavedOk ? g_rgSaved[3] : now[3];  // keep the game's alpha
    return true;
}
void RgPutBack(DWORD bmp, const char *why) {
    if (!g_rgMine) return;
    g_rgMine = false;
    if (!bmp || !g_rgSavedOk) return;
    if (RgSet(bmp, g_rgSaved)) Log(2, "[Ring] glow back to the game's %.3f %.3f %.3f %.3f (%s)", g_rgSaved[0], g_rgSaved[1],
                                   g_rgSaved[2], g_rgSaved[3], why);
}
// the top main menu was left / the switch went off: forget S WITHOUT a call when the menu is gone (S may be freed)
void RgForget(const char *why) {
    if (g_rgScreen) Log(2, "[Ring] instance 0x%08lx forgotten (%s)", g_rgScreen, why);
    g_rgScreen = 0;
    g_rgSavedOk = false;
    g_rgMine = false;
}
// HOOK module gameTick (game thread, every frame; work every 100 ms): the glow follows the Continue target
void RgTick() {
    char why[96];
    RgRef r;
    const DWORD now = GetTickCount();
    if (static_cast<LONG>(now - g_rgNextMs) < 0) return;
    g_rgNextMs = now + 100;
    if (!g_rgAuto && !g_rgMine) return;
    if (!As3MenuNow()) { if (g_rgScreen) RgForget("not in the top main menu"); return; }
    if (g_rgChk == 0) RgCheck();
    if (g_rgChk < 0) return;
    if (!RgResolve(&r, why, sizeof(why))) { if (g_rgScreen) RgForget(why); return; }
    if (r.screen != g_rgScreen) {
        RgForget("new ring instance");
        g_rgScreen = r.screen;
        Log(1, "[Ring] ring instance: manager 0x%08lx screen 0x%08lx members 0x%08lx glow bitmap 0x%08lx", r.mgr, r.screen,
            r.members, r.bitmap);
    }
    if (!RgNormalState(r.bitmap)) return;            // the glow uses its focus / disabled colour: the setter would not show
    float cur[4], want[4];
    if (!RgReadColour(r.bitmap, cur)) return;
    if (!g_rgAuto || !RgWanted(r.bitmap, want)) { RgPutBack(r.bitmap, g_rgAuto ? "main game / not in the centre" : "off"); return; }
    if (!g_rgSavedOk && !(g_rgMine && ClSameFloats(cur, g_rgMineVal))) {
        memcpy(g_rgSaved, cur, sizeof(g_rgSaved));
        g_rgSavedOk = true;
    }
    if (g_rgMine && ClSameFloats(cur, want)) return;
    if (!RgSet(r.bitmap, want)) return;
    const bool again = g_rgMine;
    g_rgMine = true;
    memcpy(g_rgMineVal, want, sizeof(g_rgMineVal));
    Log(again ? 2 : 1, "[Ring] glow 0x324 -> %.3f %.3f %.3f %.3f (DLC %d; was %.3f %.3f %.3f %.3f%s)", want[0], want[1], want[2],
        want[3], g_as3Shown, cur[0], cur[1], cur[2], cur[3], again ? ", the game had reset it" : "");
}

// ---- commands (probe stage 1 + switches) ----
const DWORD kRgProbeMembers[] = {0x324, 0x6d8, 0x6c0, 0x8e8};
// ring.info: the chain, per member the bitmap, the active / normal property and the floats now (read only, any thread)
void ValRingInfo(char *o, size_t n) {
    char why[96];
    RgRef r;
    const bool ok = RgResolve(&r, why, sizeof(why));
    size_t used = 0;
    int w = _snprintf_s(o, n, _TRUNCATE, "M 0x%08lx S 0x%08lx D 0x%08lx (%s), checks %s, sets %ld", r.mgr, r.screen, r.members,
                        why, g_rgWhy, g_rgSets);
    if (w < 0 || !ok) return;
    used = static_cast<size_t>(w);
    for (DWORD member : kRgProbeMembers) {
        DWORD bmp = 0, active = 0, normal = 0;
        float c[4] = {};
        ReadDword(r.members + member + 4, &bmp);
        ReadDword(bmp + 0x1f0, &active);
        ReadDword(bmp + 0x34, &normal);
        const bool rd = bmp && RgReadColour(bmp, c);
        w = _snprintf_s(o + used, n - used, _TRUNCATE, "; 0x%lx bmp 0x%08lx %s %.3f %.3f %.3f %.3f", member, bmp,
                        active == normal ? "normal" : "other-state", c[0], c[1], c[2], c[3]);
        if (w < 0 || !rd) break;
        used += static_cast<size_t>(w);
    }
}
// ring.tint <member hex> <rrggbb> [alpha 0..255] | ring.tint <member> f <r> <g> <b> [a] (game thread, clamped 0 .. 1)
bool RunRingTint(const char *arg, char *o, size_t n) {
    char why[96], f[8] = "";
    RgRef r;
    float rgba[4] = {1, 1, 1, 1};
    unsigned long member = 0, rgb = 0, alpha = 255;
    if (g_rgChk == 0) RgCheck();
    if (g_rgChk < 0) { Out(o, n, "byte checks: %s", g_rgWhy); return false; }
    if (!As3MenuNow()) { Out(o, n, "only in the top main menu"); return false; }
    if (!RgResolve(&r, why, sizeof(why))) { Out(o, n, "%s", why); return false; }
    const int got = arg ? sscanf_s(arg, "%lx %7s", &member, f, static_cast<unsigned>(sizeof(f))) : 0;
    if (got == 2 && !_stricmp(f, "f")) {
        if (sscanf_s(strstr(arg, " f ") + 3, "%f %f %f %f", &rgba[0], &rgba[1], &rgba[2], &rgba[3]) < 3) {
            Out(o, n, "ring.tint <member> f <r> <g> <b> [a]");
            return false;
        }
    } else if (!arg || sscanf_s(arg, "%lx %lx %lu", &member, &rgb, &alpha) < 2 || rgb > 0xffffff || alpha > 255) {
        Out(o, n, "ring.tint <member hex: 324 | 6d8 | 6c0 | 8e8> <rrggbb> [alpha 0..255]");
        return false;
    } else {
        ClArgbToFloats((alpha << 24) | rgb, rgba);
    }
    DWORD bmp = 0;
    if (!ReadDword(r.members + member + 4, &bmp) || !bmp || !RgIs(bmp, kRgBitmapVt)) {
        Out(o, n, "member 0x%lx has no bitmap", member);
        return false;
    }
    if (!RgSet(bmp, rgba)) { Out(o, n, "setter call failed"); return false; }
    Log(1, "[Ring] probe tint 0x%lx -> %.3f %.3f %.3f %.3f (clamped 0 .. 1)", member, ClClamp01(rgba[0]), ClClamp01(rgba[1]),
        ClClamp01(rgba[2]), ClClamp01(rgba[3]));
    Out(o, n, "0x%lx tinted (ring.reset: back to the colour read at ring.info / the init colour)", member);
    return true;
}
// ring.reset (game thread): every probe member back to its init colour (RC1 table 2.1); the auto tint puts back itself
bool RunRingReset(const char *, char *o, size_t n) {
    static const DWORD kInit[] = {0xffc0c0c0, 0xff3273b9, 0xffc8c8c8, 0x7fc0c0c0};
    char why[96];
    RgRef r;
    int done = 0;
    if (!As3MenuNow() || !RgResolve(&r, why, sizeof(why))) { Out(o, n, "no ring now"); return false; }
    for (int k = 0; k < static_cast<int>(_countof(kRgProbeMembers)); ++k) {
        DWORD bmp = 0;
        float v[4];
        if (!ReadDword(r.members + kRgProbeMembers[k] + 4, &bmp) || !bmp || !RgIs(bmp, kRgBitmapVt)) continue;
        ClArgbToFloats(kInit[k], v);
        if (RgSet(bmp, v)) ++done;
    }
    g_rgMine = false;
    Out(o, n, "%d members back to their init colours", done);
    return done > 0;
}
void ValRingAuto(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_rgAuto)); }
bool RunRingAuto(const char *arg, char *o, size_t n) {
    const LONG v = BoolArg(arg, g_rgAuto != 0) ? 1 : 0;
    InterlockedExchange(&g_rgAuto, v);
    IniKeepInt("Saves", "ContinueRingTint", v);
    Out(o, n, "%ld", v);
    return true;
}
void ValRingCentre(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_rgCentreOnly)); }
bool RunRingCentre(const char *arg, char *o, size_t n) {
    const LONG v = BoolArg(arg, g_rgCentreOnly != 0) ? 1 : 0;
    InterlockedExchange(&g_rgCentreOnly, v);
    IniKeepInt("Saves", "ContinueRingCentreOnly", v);
    Out(o, n, "%ld", v);
    return true;
}
// colour rows: label and ring per DLC (game thread: the label immediate is written at once when that DLC is shown)
bool ClRunColour(DWORD *slot, const char *key, bool label, int part, const char *arg, char *o, size_t n) {
    DWORD v = 0;
    if (!ClParseColour(arg, *slot, &v)) {
        Out(o, n, "colour: rrggbb (hex), default / blue / gold / green / red / white / violet / orange, next, prev");
        return false;
    }
    *slot = v;
    ClIniKeepColour(key, v);
    if (label && g_as3Swapped && g_as3Shown == part && g_as3Esc) ClLabelOn(part);
    ClColourText(v, o, n);                           // the ring follows at the next RgTick by itself
    return true;
}
void ValClDlc1(char *o, size_t n) { ClColourText(g_clRgb[1], o, n); }
void ValClDlc2(char *o, size_t n) { ClColourText(g_clRgb[2], o, n); }
void ValRgDlc1(char *o, size_t n) { ClColourText(g_rgRgb[1], o, n); }
void ValRgDlc2(char *o, size_t n) { ClColourText(g_rgRgb[2], o, n); }
bool RunClDlc1(const char *a, char *o, size_t n) { return ClRunColour(&g_clRgb[1], "ContinueColorDlc1", true, 1, a, o, n); }
bool RunClDlc2(const char *a, char *o, size_t n) { return ClRunColour(&g_clRgb[2], "ContinueColorDlc2", true, 2, a, o, n); }
bool RunRgDlc1(const char *a, char *o, size_t n) { return ClRunColour(&g_rgRgb[1], "ContinueRingDlc1", false, 1, a, o, n); }
bool RunRgDlc2(const char *a, char *o, size_t n) { return ClRunColour(&g_rgRgb[2], "ContinueRingDlc2", false, 2, a, o, n); }

}  // namespace

// ---- HOOKs into the Continue code (today TruMenu.cpp 0.22.90; later TruMenu_Continue.cpp) ----
// As3LabelOn(part), after the swap:            if (g_as3Esc && g_as3Swapped) ColorsLabelOn(part);
// As3LabelOff(why), first line:                ColorsLabelOff(why);
// RunAs3Esc (ContinueLabelEsc off):            ColorsLabelOff("ContinueLabelEsc off");
void ColorsLabelOn(int part) { ClLabelOn(part); }
void ColorsLabelOff(const char *why) { ClLabelOff(why); }
// module gameTick of Continue (after As3Tick, game thread)
void ColorsGameTick() { RgTick(); }
// module shutdown of Continue (DLL unload): the immediate back; the glow only if the ring is still the one TruMenu tinted
void ColorsShutdown() {
    char why[96];
    RgRef r;
    ClLabelOff("unload");
    if (g_rgMine && As3MenuNow() && RgResolve(&r, why, sizeof(why)) && r.screen == g_rgScreen) RgPutBack(r.bitmap, "unload");
}
void ColorsReadOptions(const char *ini) {
    strncpy_s(g_clIni, ini ? ini : "", _TRUNCATE);
    g_clRgb[1] = ClIniColour(ini, "ContinueColorDlc1", "default");
    g_clRgb[2] = ClIniColour(ini, "ContinueColorDlc2", "f7c040");
    g_rgRgb[1] = ClIniColour(ini, "ContinueRingDlc1", "default");
    g_rgRgb[2] = ClIniColour(ini, "ContinueRingDlc2", "f7c040");
    InterlockedExchange(&g_rgAuto, OptInt(ini, "Saves", "ContinueRingTint") ? 1 : 0);
    InterlockedExchange(&g_rgCentreOnly, OptInt(ini, "Saves", "ContinueRingCentreOnly") ? 1 : 0);
}
// itemWhy of Continue: the Colors rows are greyed with the reason of their own checks
bool ColorsItemWhy(const char *id, char *why, size_t n) {
    const bool label = !strncmp(id, "save.contcol", 12);
    const bool ring = !strncmp(id, "ring.", 5) || !strncmp(id, "save.contring", 13) || !strncmp(id, "save.ringcol", 12);
    if (label && g_clChk < 0) { Out(why, n, "label colour: %s", g_clWhy); return true; }
    if (ring && g_rgChk < 0) { Out(why, n, "ring colour: %s", g_rgWhy); return true; }
    return false;
}
void ColorsState(char *o, size_t n) {
    Out(o, n, "Colors: label %s, ring %s (tint %ld, centre only %ld, instance 0x%08lx, TruMenu's colour %s)",
        g_clChk > 0 ? "ok" : g_clWhy, g_rgChk > 0 ? "ok" : g_rgWhy, static_cast<LONG>(g_rgAuto),
        static_cast<LONG>(g_rgCentreOnly), g_rgScreen, g_rgMine ? "shown" : "not shown");
}

// ---- table rows for the Continue module (they go into its four TRUMENU_MODULE_TABLE(Continue, ...) tables) ----
// OPTS
const OptDef kColorsOpts[] = {
    {"Saves", "ContinueColorDlc1", "default", "Colors (save.contcol1): colour of \"DLC 1\" in the Continue label, RGB hex or a "
                                              "name; default = the game's light blue 63d1f7"},
    {"Saves", "ContinueColorDlc2", "f7c040", "Colors (save.contcol2): colour of \"DLC 2\", RGB hex or a name (f7c040 gold)"},
    {"Saves", "ContinueRingTint", "0", "Colors (save.contring): 1 = the pulsing glow in the ring centre takes the colour of the "
                                       "Continue target"},
    {"Saves", "ContinueRingCentreOnly", "1", "Colors (save.ringcentre): 1 = only while the glow stands in the centre (it is the "
                                             "focus glow and moves with the focus)"},
    {"Saves", "ContinueRingDlc1", "default", "Colors (save.ringcol1): glow colour for DLC 1; default = the game's"},
    {"Saves", "ContinueRingDlc2", "f7c040", "Colors (save.ringcol2): glow colour for DLC 2 - gold shows only with the white "
                                            "texture 11 (data step); with the blue texture it gives a dark olive"},
};
// ITEMS (id, type, label, gameThread, value, run)
const Item kColorsItems[] = {
    {"save.contcol1", "value", "Colors <rrggbb|name|default|next|prev>: colour of DLC 1 in the Continue label", true, ValClDlc1,
     RunClDlc1},
    {"save.contcol2", "value", "Colors <rrggbb|name|default|next|prev>: colour of DLC 2 in the Continue label", true, ValClDlc2,
     RunClDlc2},
    {"save.contring", "bool", "Colors: the ring-centre glow follows the Continue target", true, ValRingAuto, RunRingAuto},
    {"save.ringcentre", "bool", "Colors: glow colour only while the glow is in the centre", true, ValRingCentre, RunRingCentre},
    {"save.ringcol1", "value", "Colors <rrggbb|name|default|next|prev>: glow colour for DLC 1", true, ValRgDlc1, RunRgDlc1},
    {"save.ringcol2", "value", "Colors <rrggbb|name|default|next|prev>: glow colour for DLC 2", true, ValRgDlc2, RunRgDlc2},
    {"ring.info", "info", "Colors: ring chain [[[0xa13f58]+4]+0xc], bitmaps and colour floats of 0x324 / 0x6d8 / 0x6c0 / 0x8e8",
     false, ValRingInfo, nullptr},
    {"ring.tint", "action", "Colors <member> <rrggbb> [alpha] | <member> f <r> <g> <b> [a]: tint one ring member (probe)", true,
     ValRingInfo, RunRingTint},
    {"ring.reset", "action", "Colors: the probe members back to their init colours", true, ValRingInfo, RunRingReset},
};
// ROWS - page Saves, group Autosaves, below "Continue: choose autosave" (menu path Saves -> Autosaves -> <row>)
const QbRow kColorsRows[] = {
    {"Fortsetzen: DLC-Ziel farbig", "Continue: DLC target coloured", "save.contesc", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Fortsetzen: Farbe DLC 1", "Continue: colour DLC 1", "save.contcol1", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Fortsetzen: Farbe DLC 2", "Continue: colour DLC 2", "save.contcol2", "", kQbValue, -1, kQcNone, kQvToast, kQbWhite, 0},
    {"Fortsetzen: Ring-Schein f\303\244rben", "Continue: tint ring glow", "save.contring", "", kQbBool, -1, kQcNone, 0, kQbWhite, 0},
    {"Fortsetzen: Ring nur in der Mitte", "Continue: ring only in the centre", "save.ringcentre", "", kQbBool, -1, kQcNone, 0,
     kQbWhite, 0},
    {"Fortsetzen: Ring-Farbe DLC 1", "Continue: ring colour DLC 1", "save.ringcol1", "", kQbValue, -1, kQcNone, kQvToast,
     kQbWhite, 0},
    {"Fortsetzen: Ring-Farbe DLC 2", "Continue: ring colour DLC 2", "save.ringcol2", "", kQbValue, -1, kQcNone, kQvToast,
     kQbWhite, 0},
};
// HELP
const QbHelp kColorsHelp[] = {
    {"save.contesc", "*", "\"DLC n\" in der Ring-Mitte farbig|\"DLC n\" in the ring centre coloured"},
    {"save.contcol1", "*", "Farbe f\303\274r DLC 1 (default = Spiel-Hellblau)|Colour for DLC 1 (default = the game's light blue)"},
    {"save.contcol2", "*", "Farbe f\303\274r DLC 2|Colour for DLC 2"},
    {"save.contring", "*", "Der pulsierende Schein in der Mitte nimmt die Farbe des DLC-Ziels an|The pulsing glow in the centre "
                           "takes the colour of the DLC target"},
    {"save.ringcentre", "*", "Nur f\303\244rben, solange der Schein in der Mitte steht|Tint only while the glow is in the centre"},
    {"save.ringcol2", "*", "Gold wirkt erst mit der wei\303\237en Textur 11|Gold shows only with the white texture 11"},
};

}  // namespace trumenu
