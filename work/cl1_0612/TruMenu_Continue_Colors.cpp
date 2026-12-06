// TruMenu_Continue_Colors.cpp - DRAFT (CL1, 2026-12-06, phase 1: not built, not part of Build-TruAsi.ps1 Sources).
// Sub-module "Colors" of the proposed module "Continue" (TruMenu_Continue.cpp: autosave per game part, Continue picks
// the file, LB / RB choice, colours). Written against commit 68304ec (TruMenu 0.22.99); it uses the 0.22.90 section
// "continue choice" (As3*) and the core helpers of that commit (ReadDword, ReadByte, ReadFloats, WriteDword, HexBytesAt,
// DvChecks, Log, Out, IniKeep, IniKeepInt, BoolArg, ShotSource). Integration points are marked "HOOK".
// As its own translation unit it needs a small module header (proposal TruMenu_Continue.h) with the Continue state it
// reads: g_as3Esc, g_as3Swapped, g_as3Shown, As3MenuNow(); and the core header for the helpers above.
//
// Part A7 - the label colour per DLC target (statically proven, see ENGINE "Continue label colour per target"):
//   The font flush 0x477360 paints the part between two ESC (0x1b) in ONE colour: 0x47760a `shl eax, 0x18` +
//   0x47760d `or eax, 0x63d1f7` (immediate at 0x47760e, the only 0x63d1f7 in the exe), alpha from the text entry.
//   [Saves] ContinueLabelEsc (save.contesc) becomes the normal switch "DLC target coloured", default 1.
//   While the label names DLC n, the immediate holds [Saves] ContinueColorDlc<n> (RGB); it goes back to 0x63d1f7 when
//   the label goes back, the switch goes off or TruMenu unloads - only while the immediate still holds TruMenu's value.
//   Side effect (by design of the flush): every ESC part drawn while the immediate is changed takes the colour - the
//   locals tables hold no ESC (0 of 5292 strings, en / de); ESC comes only from UIText 0x5a7c20 around button NAMES
//   (keyboard words such as "LEER" in the prompt line; a pad glyph inside ESC is drawn white, ENGINE "Button glyphs").
//
// Part A8 - the pulsing glow in the ring centre (script 7 member 0x324, texture 11):
//   ring.find  : worker thread, VirtualQuery over private RW memory for the uibitmap handle vtable 0x8477f4 at A, A+0xc,
//                A+0x18 (members 0x6c0 / 0x6cc / 0x6d8) -> inst = A - 0x6c0, then RingCheck (below).
//   ring.tint  : game thread, the bitmap's own colour setter = UIBitmap vtable 0x85211c slot 14 = 0x5a1180 (thiscall,
//                4 floats, ret 0x10) -> property [bmp+0x34] (= bmp+0x160, vtable 0x851e2c) vf+0x1c 0x59ca00 stores the
//                vector at property +0x10..+0x1c and calls vf+0x10. The handle's slot 8 (0x4b2ec0) is NOT used: it
//                allocates a bitmap when the handle has none.
//   ring.reset : the floats read before the first tint (else the init colour of the member).
//   Texture 11 is flat blue 24/86/143: a multiplying tint in 0 .. 1 gives only darker / blue-green results. Values above
//   1.0 are unproven (the probe P3 in the workspace finding tests them); a white copy of texture 11 is the data way.

// ---------------------------------------------------------------------------------------------------------------------
// A7: label colour
// ---------------------------------------------------------------------------------------------------------------------
const DvCheck kClChecks[] = {
    {0x0047760a, "c1e018 0d"},                       // shl eax, 0x18; or eax, imm32 - the immediate is checked apart
    {0x00477612, "d96c2418 03f9 89442454"},          // fldcw; add edi, ecx; mov [esp+0x54], eax (the glyph colour)
    {0x004775b3, "83fb1b 0f8582000000 8074241b01"},  // cmp ebx, 0x1b; jne; xor byte [esp+0x1b], 1 (ESC toggles)
};
const DWORD kClImm = 0x0047760e, kClOrig = 0x0063d1f7;
DWORD g_clRgb[3] = {kClOrig, 0x0063d1f7, 0x00f7c040};   // [Saves] -, ContinueColorDlc1, ContinueColorDlc2 (0x00RRGGBB)
int g_clChk = 0;                                    // 0 = not checked, 1 = ok, -1 = failed / foreign value
DWORD g_clMine = 0;                                 // the value TruMenu wrote (0 = the original is there)
char g_clWhy[96] = "not checked yet";

void ClCheck() {
    DWORD at = 0, imm = 0;
    const bool code = DvChecks(kClChecks, sizeof(kClChecks) / sizeof(kClChecks[0]), &at);
    const bool orig = ReadDword(kClImm, &imm) && imm == kClOrig;
    g_clChk = code && orig ? 1 : -1;
    if (!code) Out(g_clWhy, sizeof(g_clWhy), "font flush differs at 0x%08lx", at);
    else if (!orig) Out(g_clWhy, sizeof(g_clWhy), "immediate 0x47760e = 0x%08lx, not 0x63d1f7 (another patch?)", imm);
    else Out(g_clWhy, sizeof(g_clWhy), "ok");
    Log(g_clChk > 0 ? 1 : 0, "[Saves] continue colours: %d byte checks %s (ESC colour 0x47760e); DLC 1 %06lx, DLC 2 %06lx",
        static_cast<int>(sizeof(kClChecks) / sizeof(kClChecks[0])) + 1, g_clWhy, g_clRgb[1], g_clRgb[2]);
}
// the immediate holds the original or TruMenu's own value (anything else: leave it, log once)
bool ClImmOurs(DWORD *cur) {
    if (!ReadDword(kClImm, cur)) return false;
    return *cur == kClOrig || (g_clMine && *cur == g_clMine);
}
// game thread; want = 0x00RRGGBB (kClOrig = back to the game's colour)
void ClWrite(DWORD want, const char *why) {
    DWORD cur = 0;
    if (g_clChk == 0) ClCheck();
    if (g_clChk <= 0) return;
    want &= 0x00ffffff;                             // the top byte is ORed into the alpha: always 0
    if (!ClImmOurs(&cur)) {
        g_clChk = -1;
        Out(g_clWhy, sizeof(g_clWhy), "immediate changed by someone else (0x%08lx)", cur);
        Log(0, "[Saves] continue colour: 0x47760e holds 0x%08lx (not 0x63d1f7, not TruMenu's) - left alone, colours off", cur);
        return;
    }
    if (cur == want) return;
    if (!WriteDword(kClImm, want)) {
        Log(0, "[Saves] continue colour: 0x47760e not writable - stays 0x%08lx", cur);
        return;
    }
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(kClImm), 4);
    g_clMine = want == kClOrig ? 0 : want;
    Log(want == kClOrig ? 2 : 1, "[Saves] continue colour (%s): ESC colour 0x%06lx -> 0x%06lx", why, cur & 0xffffff, want);
}
// HOOK As3LabelOn(part), after the swap: if (g_as3Esc && g_as3Swapped) ClLabelOn(part);
void ClLabelOn(int part) {
    if (part < 1 || part > 2) return;
    ClWrite(g_clRgb[part], part == 1 ? "DLC 1" : "DLC 2");
}
// HOOK As3LabelOff(why) (first line, also when nothing was swapped), As3Shutdown, RunAs3Esc: back to the game's colour
void ClLabelOff(const char *why) {
    if (!g_clMine) return;
    ClWrite(kClOrig, why);
}

// colour arguments: rrggbb hex, a name, "default", or next / prev (the bar's step row)
struct ClNamed { const char *name; DWORD rgb; const char *de; };
const ClNamed kClNamed[] = {
    {"blue", 0x0063d1f7, "hellblau"}, {"gold", 0x00f7c040, "gold"}, {"green", 0x0060e060, "gr\303\274n"},
    {"red", 0x00f05050, "rot"}, {"white", 0x00ffffff, "wei\303\237"}, {"violet", 0x00c080ff, "violett"},
    {"orange", 0x00ff9030, "orange"},
};
const int kClNamedCount = static_cast<int>(sizeof(kClNamed) / sizeof(kClNamed[0]));
int ClNamedIndex(DWORD rgb) {
    for (int k = 0; k < kClNamedCount; ++k) {
        if (kClNamed[k].rgb == rgb) return k;
    }
    return -1;
}
// false = not a colour; cur = the value now (for next / prev); def = the INI default
bool ClParseColour(const char *arg, DWORD cur, DWORD def, DWORD *out) {
    if (!arg || !arg[0]) return false;
    if (!_stricmp(arg, "default")) { *out = def; return true; }
    if (!_stricmp(arg, "next") || !_stricmp(arg, "prev")) {
        const int at = ClNamedIndex(cur), step = !_stricmp(arg, "next") ? 1 : kClNamedCount - 1;
        *out = kClNamed[at < 0 ? 0 : (at + step) % kClNamedCount].rgb;
        return true;
    }
    for (const ClNamed &c : kClNamed) {
        if (!_stricmp(arg, c.name)) { *out = c.rgb; return true; }
    }
    char *end = nullptr;
    const unsigned long v = strtoul(arg[0] == '#' ? arg + 1 : arg, &end, 16);
    if (!end || *end || v > 0xffffff) return false;
    *out = static_cast<DWORD>(v);
    return true;
}
void ClValColour(int part, char *o, size_t n) {
    const int at = ClNamedIndex(g_clRgb[part]);
    Out(o, n, "%06lx%s%s", g_clRgb[part], at >= 0 ? " " : "", at >= 0 ? kClNamed[at].name : "");
}
// game thread (the label may be live): the INI key at once, the immediate at the next poll through As3Tick
bool ClRunColour(int part, const char *arg, char *o, size_t n) {
    DWORD v = 0;
    const DWORD def = part == 1 ? 0x0063d1f7 : 0x00f7c040;
    if (!ClParseColour(arg, g_clRgb[part], def, &v)) {
        Out(o, n, "colour: rrggbb (hex), blue / gold / green / red / white / violet / orange, default, next, prev");
        return false;
    }
    char hex[8];
    g_clRgb[part] = v;
    Out(hex, sizeof(hex), "%06lx", v);
    IniKeep("Saves", part == 1 ? "ContinueColorDlc1" : "ContinueColorDlc2", hex);
    if (g_as3Swapped && g_as3Shown == part && g_as3Esc) ClLabelOn(part);   // the picked DLC: at once
    ClValColour(part, o, n);
    return true;
}
void ValClDlc1(char *o, size_t n) { ClValColour(1, o, n); }
void ValClDlc2(char *o, size_t n) { ClValColour(2, o, n); }
bool RunClDlc1(const char *arg, char *o, size_t n) { return ClRunColour(1, arg, o, n); }
bool RunClDlc2(const char *arg, char *o, size_t n) { return ClRunColour(2, arg, o, n); }
// INI: hex RGB without prefix, invalid -> the default
DWORD ClIniColour(const char *ini, const char *key) {
    char text[16];
    DWORD v = 0;
    OptString(ini, "Saves", key, text, sizeof(text));
    const DWORD def = strtoul(OptDefault("Saves", key), nullptr, 16);
    return ClParseColour(text, def, def, &v) ? v : def;
}

// ---------------------------------------------------------------------------------------------------------------------
// A8: the ring centre's pulsing glow (member 0x324)
// ---------------------------------------------------------------------------------------------------------------------
const DWORD kRgHandleVt = 0x008477f4, kRgTextHandleVt = 0x00847a0c, kRgBitmapVt = 0x0085211c, kRgTextVt = 0x008533ac;
const DWORD kRgSetColour = 0x005a1180;              // UIBitmap vtable slot 14 (0x852154)
const DvCheck kRgChecks[] = {
    {0x00852154, "80115a00"},                        // slot 14 = 0x5a1180
    {0x005a1180, "558bec83e4f083ec1c"},              // its prologue
    {0x005a11a7, "8b4e34 8b01 8b401c"},              // property [this+0x34] vf+0x1c
    {0x0059ca3f, "8b02 894110 8b4204 894114"},       // the setter stores the vector at property +0x10 ..
};
struct RgMember { DWORD off; DWORD initArgb; const char *name; };
const RgMember kRgMembers[] = {                      // generalbank script 7 (RC1 table 2.1)
    {0x324, 0xffc0c0c0, "glow (pulsing, texture 11)"}, {0x6d8, 0xff3273b9, "symbol (white texture 18)"},
    {0x6c0, 0xffc8c8c8, "disc (texture 15)"}, {0x8e8, 0x7fc0c0c0, "second glow (texture 11)"},
};
typedef void(__fastcall *RgSetColourFn)(void *bitmap, void *edx, float r, float g, float b, float a);   // thiscall, ret 0x10
volatile LONG g_rgInst = 0;                          // the script-7 instance found (0 = none)
volatile LONG g_rgBusy = 0;                          // 1 = a find runs on its worker
LONG g_rgFinds = 0, g_rgCands = 0;
DWORD g_rgFindMs = 0;
int g_rgChk = 0;
bool g_rgSavedOk[4] = {};
float g_rgSaved[4][4] = {};                          // per kRgMembers row: the floats before the first tint

bool RgIs(DWORD at, DWORD want) { DWORD v = 0; return ReadDword(at, &v) && v == want; }
// the text id of a uitext member (0xffffffff = no object yet / not readable)
DWORD RgTextId(DWORD inst, DWORD member) {
    DWORD w = 0, p = 0, id = 0xffffffff;
    if (!RgIs(inst + member, kRgTextHandleVt) || !ReadDword(inst + member + 4, &w) || !w) return 0xffffffff;
    if (!RgIs(w, kRgTextVt) || !ReadDword(w + 0x210, &p) || !p || !ReadDword(p + 4, &id)) return 0xffffffff;
    return id;
}
// the instance still looks like script 7 of the ring: 9 handles + the two centre texts 122 / 123 (if built)
bool RgCheckInst(DWORD inst) {
    static const DWORD kHandles[] = {0x324, 0x6c0, 0x6cc, 0x6d8, 0x8ac, 0x8b8, 0x8c4, 0x8d0, 0x8e8};
    for (DWORD off : kHandles) {
        if (!RgIs(inst + off, kRgHandleVt)) return false;
    }
    const DWORD t1 = RgTextId(inst, 0x330), t2 = RgTextId(inst, 0x33c);
    if (!RgIs(inst + 0x330, kRgTextHandleVt) || !RgIs(inst + 0x33c, kRgTextHandleVt)) return false;
    return (t1 == 0xffffffff || t1 == 122) && (t2 == 0xffffffff || t2 == 123);
}
// the bitmap object of a member (0 = not built yet: then nothing is tinted, nothing is allocated)
DWORD RgBitmap(DWORD inst, DWORD member) {
    DWORD bmp = 0;
    if (!RgIs(inst + member, kRgHandleVt) || !ReadDword(inst + member + 4, &bmp) || !bmp) return 0;
    return RgIs(bmp, kRgBitmapVt) ? bmp : 0;
}
bool RgReadColour(DWORD bmp, float *rgba) {
    DWORD prop = 0;
    return ReadDword(bmp + 0x34, &prop) && prop && ReadFloats(prop + 0x10, rgba, 4);
}
// one private RW region: every 4-aligned 0x8477f4 with the same at +0xc and +0x18 (worker thread, guarded)
DWORD RgScanRegion(DWORD base, DWORD size, LONG *cands) {
    __try {
        const DWORD *p = reinterpret_cast<const DWORD *>(base);
        const DWORD count = size / 4;
        for (DWORD k = 0; k + 6 < count; ++k) {
            if (p[k] != kRgHandleVt || p[k + 3] != kRgHandleVt || p[k + 6] != kRgHandleVt) continue;
            ++*cands;
            const DWORD inst = base + k * 4 - 0x6c0;
            if (RgCheckInst(inst)) return inst;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return 0;
}
DWORD WINAPI RgFindThread(void *) {
    const DWORD t0 = GetTickCount();
    LONG cands = 0;
    DWORD found = 0;
    MEMORY_BASIC_INFORMATION mbi;
    for (DWORD at = 0x10000; at < 0x7fff0000 && !found; at += static_cast<DWORD>(mbi.RegionSize)) {
        if (!VirtualQuery(reinterpret_cast<LPCVOID>(static_cast<UINT_PTR>(at)), &mbi, sizeof(mbi))) break;
        const bool rw = mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && mbi.Protect == PAGE_READWRITE;
        if (!rw) continue;
        found = RgScanRegion(static_cast<DWORD>(reinterpret_cast<UINT_PTR>(mbi.BaseAddress)),
                             static_cast<DWORD>(mbi.RegionSize), &cands);
    }
    g_rgFindMs = GetTickCount() - t0;
    g_rgCands = cands;
    InterlockedExchange(&g_rgInst, static_cast<LONG>(found));
    InterlockedIncrement(&g_rgFinds);
    Log(1, "[Ring] find: %s0x%08lx (%ld triple candidates, %lu ms)", found ? "script 7 instance " : "nothing ", found, cands,
        g_rgFindMs);
    InterlockedExchange(&g_rgBusy, 0);
    return 0;
}
// HOOK As3EnterMenu (when [Saves] ContinueRingTint 1) and ring.find: one worker per request, never the game thread
bool RgFindStart() {
    if (InterlockedCompareExchange(&g_rgBusy, 1, 0) != 0) return false;
    for (int k = 0; k < 4; ++k) g_rgSavedOk[k] = false;
    InterlockedExchange(&g_rgInst, 0);
    HANDLE h = CreateThread(nullptr, 0, RgFindThread, nullptr, 0, nullptr);
    if (!h) { InterlockedExchange(&g_rgBusy, 0); return false; }
    CloseHandle(h);
    return true;
}
int RgMemberRow(DWORD member) {
    for (int k = 0; k < 4; ++k) {
        if (kRgMembers[k].off == member) return k;
    }
    return -1;
}
// game thread only: the game's own setter (0x5a1180), after the instance check
bool RgSetColour(DWORD member, const float *rgba, char *why, size_t n) {
    DWORD at = 0;
    if (g_rgChk == 0) g_rgChk = DvChecks(kRgChecks, sizeof(kRgChecks) / sizeof(kRgChecks[0]), &at) ? 1 : -1;
    if (g_rgChk < 0) { Out(why, n, "colour setter code differs"); return false; }
    if (!As3MenuNow()) { Out(why, n, "only in the top main menu (the instance may be freed elsewhere)"); return false; }
    const DWORD inst = static_cast<DWORD>(g_rgInst);
    if (!inst || !RgCheckInst(inst)) { Out(why, n, "no ring instance (ring.find in the main menu)"); return false; }
    const DWORD bmp = RgBitmap(inst, member);
    const int row = RgMemberRow(member);
    if (!bmp || row < 0) { Out(why, n, "member 0x%lx has no bitmap", member); return false; }
    if (!g_rgSavedOk[row]) g_rgSavedOk[row] = RgReadColour(bmp, g_rgSaved[row]);
    reinterpret_cast<RgSetColourFn>(kRgSetColour)(reinterpret_cast<void *>(bmp), nullptr, rgba[0], rgba[1], rgba[2], rgba[3]);
    return true;
}
void RgArgbToFloats(DWORD argb, float *rgba) {
    rgba[0] = ((argb >> 16) & 0xff) / 255.0f;       // order r, g, b, a = the script's f18 arguments (0x79f300)
    rgba[1] = ((argb >> 8) & 0xff) / 255.0f;
    rgba[2] = (argb & 0xff) / 255.0f;
    rgba[3] = ((argb >> 24) & 0xff) / 255.0f;
}
// ring.tint <member hex> <rrggbb> [alpha 0..255] | ring.tint <member> f <r> <g> <b> [a]  (game thread)
bool RunRingTint(const char *arg, char *o, size_t n) {
    char why[96];
    float rgba[4] = {1, 1, 1, 1};
    char f[8] = "";
    unsigned long member = 0, rgb = 0, alpha = 255;
    const int got = arg ? sscanf_s(arg, "%lx %7s", &member, f, static_cast<unsigned>(sizeof(f))) : 0;
    if (got == 2 && !_stricmp(f, "f")) {
        const char *rest = strstr(arg, " f ") + 3;
        const int k = sscanf_s(rest, "%f %f %f %f", &rgba[0], &rgba[1], &rgba[2], &rgba[3]);
        if (k < 3) { Out(o, n, "ring.tint <member> f <r> <g> <b> [a]"); return false; }
    } else {
        if (!arg || sscanf_s(arg, "%lx %lx %lu", &member, &rgb, &alpha) < 2 || rgb > 0xffffff || alpha > 255) {
            Out(o, n, "ring.tint <member hex: 324 | 6d8 | 6c0 | 8e8> <rrggbb> [alpha 0..255]");
            return false;
        }
        RgArgbToFloats((alpha << 24) | rgb, rgba);
    }
    if (!RgSetColour(member, rgba, why, sizeof(why))) { Out(o, n, "%s", why); return false; }
    Log(1, "[Ring] tint 0x%lx -> %.3f %.3f %.3f %.3f (src=%s)", member, rgba[0], rgba[1], rgba[2], rgba[3],
        ShotSource("ring.tint"));
    Out(o, n, "0x%lx tinted %.3f %.3f %.3f %.3f", member, rgba[0], rgba[1], rgba[2], rgba[3]);
    return true;
}
// ring.reset (game thread): every member tinted before -> the floats read then, else its init colour
bool RunRingReset(const char *, char *o, size_t n) {
    int done = 0;
    for (int k = 0; k < 4; ++k) {
        char why[96];
        float init[4];
        RgArgbToFloats(kRgMembers[k].initArgb, init);
        if (RgSetColour(kRgMembers[k].off, g_rgSavedOk[k] ? g_rgSaved[k] : init, why, sizeof(why))) ++done;
    }
    Out(o, n, "%d members back", done);
    return done > 0;
}
bool RunRingFind(const char *, char *o, size_t n) {
    const bool started = RgFindStart();
    Out(o, n, started ? "find started on a worker - ring.info in a second" : "a find is still running");
    return started;
}
// ring.info: instance, per member bitmap + the four floats now (read only, any thread)
void ValRingInfo(char *o, size_t n) {
    const DWORD inst = static_cast<DWORD>(g_rgInst);
    size_t used = 0;
    used += static_cast<size_t>(_snprintf_s(o, n, _TRUNCATE, "inst 0x%08lx %s, finds %ld, %ld candidates, %lu ms%s", inst,
                                            inst && RgCheckInst(inst) ? "ok" : "not valid", g_rgFinds, g_rgCands, g_rgFindMs,
                                            g_rgBusy ? ", running" : ""));
    for (int k = 0; k < 4 && inst && used < n; ++k) {
        float c[4] = {};
        const DWORD bmp = RgBitmap(inst, kRgMembers[k].off);
        const bool ok = bmp && RgReadColour(bmp, c);
        const int w = _snprintf_s(o + used, n - used, _TRUNCATE, "; 0x%lx bmp 0x%08lx %.3f %.3f %.3f %.3f%s", kRgMembers[k].off,
                                  bmp, c[0], c[1], c[2], c[3], ok ? "" : " (not readable)");
        if (w < 0) break;
        used += static_cast<size_t>(w);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Stage 2 (after the probe): ring tint per Continue target - [Saves] ContinueRingTint (default 0), ContinueRingDlc1 / 2
// ---------------------------------------------------------------------------------------------------------------------
volatile LONG g_rgAuto = 0;                          // [Saves] ContinueRingTint (save.contring)
DWORD g_rgRgb[3] = {0x00c0c0c0, 0x00c0c0c0, 0x0040ff40};   // [Saves] -, ContinueRingDlc1, ContinueRingDlc2 (RGB)
int g_rgShown = -1;
// HOOK As3Tick, at the edge "top main menu left": forget the instance WITHOUT any call - it may be freed (no
// use-after-free: the game rebuilds the ring from its init block anyway); the next entry finds it again
void RgForget() {
    InterlockedExchange(&g_rgInst, 0);
    g_rgShown = -1;
    for (int k = 0; k < 4; ++k) g_rgSavedOk[k] = false;
}
// HOOK As3LabelOn(part) / As3LabelOff while still in the menu (part 0) - game thread
void RgFollowTarget(int part) {
    char why[96];
    if (!g_rgAuto || part == g_rgShown) return;
    float rgba[4];
    const int row = RgMemberRow(0x324);
    if (part == 0 && g_rgSavedOk[row]) memcpy(rgba, g_rgSaved[row], sizeof(rgba));
    else RgArgbToFloats(0xff000000 | g_rgRgb[part < 0 || part > 2 ? 0 : part], rgba);
    if (RgSetColour(0x324, rgba, why, sizeof(why))) g_rgShown = part;
    else Log(2, "[Ring] follow target %d: %s", part, why);
}

// ---------------------------------------------------------------------------------------------------------------------
// Registration (PROPOSAL for MOD1 - the names of the core API are placeholders until MOD1 fixes them)
// ---------------------------------------------------------------------------------------------------------------------
#if defined(TRUMENU_MODULE_API)
// INI keys ([Saves]; the core writes them into the generated TruMenu.ini and checks them with trumenu_ini_check.py)
static const OptDef kClOpts[] = {
    {"Saves", "ContinueColorDlc1", "63d1f7", "CL1 (save.contcol1): colour of \"DLC 1\" in the Continue label, RGB hex; "
                                             "63d1f7 = the game's own light blue"},
    {"Saves", "ContinueColorDlc2", "f7c040", "CL1 (save.contcol2): colour of \"DLC 2\", RGB hex (f7c040 gold)"},
    {"Saves", "ContinueRingTint", "0", "CL1 (save.contring): 1 = the pulsing glow in the ring centre follows the target"},
    {"Saves", "ContinueRingDlc1", "c0c0c0", "CL1: glow tint for DLC 1, RGB hex (c0c0c0 = the game's)"},
    {"Saves", "ContinueRingDlc2", "40ff40", "CL1: glow tint for DLC 2, RGB hex - multiplies the blue texture"},
};
// TruLink / bar items (id, type, label, gameThread, value, run)
static const Item kClItems[] = {
    {"save.contcol1", "value", "CL1 <rrggbb|name|default|next|prev>: colour of DLC 1 in the Continue label", true, ValClDlc1,
     RunClDlc1},
    {"save.contcol2", "value", "CL1 <rrggbb|name|default|next|prev>: colour of DLC 2 in the Continue label", true, ValClDlc2,
     RunClDlc2},
    {"ring.find", "action", "CL1: find the ring script instance (worker thread, main menu)", false, ValRingInfo, RunRingFind},
    {"ring.info", "info", "CL1: ring instance, bitmaps and colour floats of 0x324 / 0x6d8 / 0x6c0 / 0x8e8", false,
     ValRingInfo, nullptr},
    {"ring.tint", "action", "CL1 <member> <rrggbb> [alpha] | <member> f <r> <g> <b> [a]: tint one ring member", true,
     ValRingInfo, RunRingTint},
    {"ring.reset", "action", "CL1: the tinted ring members back", true, ValRingInfo, RunRingReset},
};
// bar rows, page Saves group Autosaves, below "Continue: choose autosave" (save.contesc gets its row too)
static const QbRow kClRows[] = {
    {"Fortsetzen: DLC-Ziel farbig", "Continue: DLC target coloured", "save.contesc", "", kQbBool, -1, kQcNone, 0,
     kQbPlayer, 0},
    {"Fortsetzen: Farbe DLC 1", "Continue: colour DLC 1", "save.contcol1", "", kQbValue, -1, kQcNone, kQvToast, kQbPlayer, 0},
    {"Fortsetzen: Farbe DLC 2", "Continue: colour DLC 2", "save.contcol2", "", kQbValue, -1, kQcNone, kQvToast, kQbPlayer, 0},
};
static const QbHelp kClHelp[] = {
    {"save.contesc", "*", "\"DLC n\" in der Ring-Mitte farbig|\"DLC n\" in the ring centre coloured"},
    {"save.contcol1", "*", "Farbe f\303\274r DLC 1 (hellblau = Spiel)|Colour for DLC 1 (light blue = the game's)"},
    {"save.contcol2", "*", "Farbe f\303\274r DLC 2|Colour for DLC 2"},
};
void ClReadOptions(const char *ini) {
    g_clRgb[1] = ClIniColour(ini, "ContinueColorDlc1");
    g_clRgb[2] = ClIniColour(ini, "ContinueColorDlc2");
}
void ClShutdown() { ClLabelOff("unload"); }
TRUMENU_SUBMODULE(Continue, Colors, kClOpts, kClItems, kClRows, kClHelp, ClReadOptions, nullptr /*tick*/,
                  nullptr /*pad*/, ClShutdown);
#endif
