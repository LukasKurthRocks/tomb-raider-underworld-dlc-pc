// TruMenu module GoldenStyle - sub-module "Unlock screen style" of the golden shotgun (UX1-A draft, 2026-12-07 night).
// NOT BUILT. Draft for src\asi\TruMenu\TruMenu_Golden_Style.cpp; workspace docs\Befund-UX1-0612.md (layout data,
// variants, open questions). Owner 2026-12-06 20:16 - 20:18: the unlock message in three looks, switched live:
//   [Golden] UnlockStyle 0 = screen 23339 corrected: the heading (m1, weapon name) ABOVE the sentence (m2), both centred
//                         1 = like the DLC 2 hint: the game's hint popup (generalbank 8:9) in its modal form (box in the
//                             top middle, "Press A to continue", stops the game unless [Hints] NoFreeze)
//                         2 = like the main-game hint: the same popup in its top-right form (no stop, gone after
//                             [Golden] UnlockHintSec)
//                         3 = screen 23339 exactly as 0.23.1 shows it (heading under the sentence; for photo comparison)
// A switch takes effect at the next unlock message / golden.screen (every open builds a new instance; nothing is moved
// in an open screen).
//
// Data (Befund-UX1 section 2 / 3): an UI element's init block B (the word after the member's beebbeeb pointer) holds
// position B+0x18 / +0x1c / +0x20 (x, y, z; 1 unit = 54 px at 1080p, centre 0, y down), box B+0x34 / +0x38, colour
// B+0x4c, text id / string B+0x5c, size B+0x68, wrap B+0x6c, horizontal B+0x70 (2 centre, 1 right), vertical B+0x74
// (8 centre, 0 top). 23339 m1 sits at (0.5, 0.5): 27 px right of the middle and below the sentence m2, which starts at
// y -2 and grows downwards. The popup 8:9 picks its form in f2: +0x434 jumps to the DLC 2 unit-name stub (test 37b),
// +0x444 `op06 1` pushes the result, `op64 4` -> f8 (modal) or the top-right path.
//
// Interfaces (declarations to add to TruMenu_Module.h, section "module to module"):
//   Golden (work/gs8a_0612/TruMenu_Golden.cpp) calls:
//     bool GsStyleOpen(const char *why);      // in UsOpen, game thread, level ready: true = style 1 / 2 handled it
//     void GsStyleApply23339(DWORD bytes);    // in UsOpenTry right after UsSentenceApply (before UsCreate)
//     bool GsStyleBusy();                     // in UsBusy (SaveAfterUnlock waits for the popup too)
//   Golden provides (two getters; its switches live in its unnamed namespace):
//     bool GoldenScreenOn();                  // [Golden] Screen (0 = toast: the styles do nothing)
//     bool GoldenSentenceOn();                // [Golden] ScreenSentence (the sentence in every style)
//   UiScreens (work/hn2_0612/TruMenu_Hints.cpp) may call:
//     bool GsStyleOwnsScreen(DWORD screen);   // our popup: HnSkipScreen applies [Hints] UnlockScreen to it (like 23339)
//   from the core: ReadString, As3GameText (game text by id, 0x49a7a0 form) - both already in TruMenu.cpp.
// Core rows: kTmKnown {"GoldenStyle", "golden.style", "TruMenu_Golden_Style.cpp"} after "Golden"; marker rows
// TRUMENU_MODULE_OPTS / _ITEMS / _HELP("GoldenStyle") after Golden's, TRUMENU_MODULE_ROWS("GoldenStyle") on page Level
// data right after TRUMENU_MODULE_ROWS("Golden").
#include "TruMenu_Module.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

namespace trumenu {

bool ReadString(DWORD address, char *out, size_t size);                 // core (to be declared in the header)
bool As3GameText(DWORD id, char *o, size_t n, DWORD *slot, DWORD *table);   // core (to be declared in the header)
bool GoldenScreenOn();                                                  // module Golden
bool GoldenSentenceOn();                                                // module Golden

namespace {

struct GsCheck { DWORD at; const char *hex; };
struct GsWord { DWORD off, original; };

// ---- style 0 / 3: init words of dlc_dungeon 23339 (written in memory right before an open, like ScreenSentence) ----
const DWORD kGsTitleX = 0x44c, kGsTitleY = 0x450, kGsSentenceY = 0x560;
const DWORD kGsHalf = 0x3f000000, kGsMinus2 = 0xc0000000;   // 0.5f, -2.0f (the file's values, PC = Xbox)
// context words that must hold before anything is written (snapshot_2911 = PFX file, local_results\gs7_0612)
const GsWord kGsContext23339[] = {
    {0x454, 0x41b80000},   // m1 z 23
    {0x468, 0x3dcccccd},   // m1 box 0.1
    {0x490, 0x00001436},   // m1 text 5174
    {0x4a8, 0x00000008},   // m1 vertical: centre
    {0x55c, 0x00000000},   // m2 x 0
    {0x564, 0x41b80000},   // m2 z 23
};

// ---- style 1 / 2: the hint popup generalbank 8:9 through the popup manager (uipopupmgr f0 path) ----
const DWORD kGsGlobalInfo = 0x00e7ee50;      // +0xec = the popup class (9)
const DWORD kGsPopupAdd = 0x004cdee0;        // stdcall (text, name, float seconds): 0x4ccdb0 on [0xa13f5c], frees both
const DWORD kGsStrCopy = 0x004a2a90;         // thiscall (slot, const char *): game-heap copy (0x574940)
const DWORD kGsPopupMgr = 0x00a13f5c;        // manager: +0 list head; node +0x10 time, +0x14 name, +0x18 screen object
const DWORD kGsModeAt = 0x444;               // 8:9 f2: push of the "DLC 2" flag
const DWORD kGsModeOriginal = 0x06000001;    // op06 1 (local 1 = stub result)
const DWORD kGsModeModal = 0x04000001, kGsModeTopRight = 0x04000000;   // op04 1 / op04 0 (test 36 used op04 1 live)
const GsWord kGsContext9[] = {
    {0x434, 0x6300049a},   // op63 -> the DLC 2 unit-name stub (test 37b)
    {0x448, 0x64000004},   // op64 4
    {0x450, 0x68000000},   // op68 -> f8 (modal)
    {0x864, 0x0f000050},   // f8: op0f 80 (the flag member +0x50) ...
    {0x868, 0x04000001},   //     op04 1
    {0x86c, 0x2e000000},   //     op2e = flag 1 once f8 ran
};
const GsCheck kGsChecks[] = {
    {0x004cdee0, "d944240c 56 8b742408 57 8b7c2410 51 8b0d5c3fa100 d91c24 57 56 e8b1eeffff"},   // add, call 0x4ccdb0
    {0x004cdeff, "85f6 7409 56 e8078c0c00"},                                                   // frees text (0x596b10)
    {0x004a2a90, "53 57 8b7c240c 85ff 8bd9 7438 8bc7"},                                        // string copy
    {0x004a2ab1, "e88a1e0d00"},                                                                // its alloc 0x574940
};
const char kGsPopupName[] = "golden_unlock";
const char kGsSentenceText[] = "YOU'VE UNLOCKED THE GOLDEN SHOTGUN!  DAMN YOU'RE GOOD!!";   // 23339 m2 (+0x940)
const DWORD kGsSentenceAt = 0x940;
const DWORD kGsTitleTextId = 5172;           // GOLDEN SHOTGUN in six languages (5174 = the same since GS4 only)
const float kGsUntilAccept = -1.0f;          // as hall02 23101 passes it (modal: waits for accept / AutoHideMs)

volatile LONG g_gsStyle = 0, g_gsTitleY10 = -16, g_gsSentenceY10 = -10, g_gsHintSec = 8, g_gsHintMark = 1;
int g_gsChecked = 0;                         // 0 = not yet, 1 = ok, -1 = failed
struct GsState {
    DWORD section9;                          // 8:9 bytes whose mode word TruMenu wrote (0 = none)
    DWORD wroteAt;                           // tick of that write
    DWORD node, screen;                      // our popup node / its screen object (0 = not seen yet)
    DWORD since;                             // tick of the add
    int style;                               // the style of the popup that is up (1 / 2), 0 = none
    bool flagSeen;                           // modal: f8 set +0x50
};
GsState g_gs = {};
DWORD g_gs23339Logged = 0;                   // section whose style-0 / 3 write was logged last
LONG g_gs23339Style = -1;

bool GsWordsHold(DWORD bytes, const GsWord *w, int n) {
    for (int i = 0; i < n; ++i) {
        DWORD v = 0;
        if (!ReadDword(bytes + w[i].off, &v) || v != w[i].original) return false;
    }
    return true;
}
bool GsChecksOk() {
    if (g_gsChecked) return g_gsChecked > 0;
    int bad = 0;
    for (const GsCheck &k : kGsChecks) {
        if (HexBytesAt(k.at, k.hex)) continue;
        ++bad;
        Log(0, "[Golden] unlock style: 0x%08lx does not match - styles 1 / 2 fall back to screen 23339", k.at);
    }
    g_gsChecked = bad ? -1 : 1;
    if (!bad) Log(1, "[Golden] unlock style: %d byte checks ok (popup add 0x4cdee0 -> 0x4ccdb0, string copy 0x4a2a90)",
                  static_cast<int>(_countof(kGsChecks)));
    return !bad;
}
float GsTenth(LONG v) { return static_cast<float>(v) / 10.0f; }
bool GsWriteFloat(DWORD at, float f) { return WriteBytes(at, &f, 4); }
bool GsWriteDword(DWORD at, DWORD v) { return WriteBytes(at, &v, 4); }

// ---- style 0 / 3 ----
void GsLog23339(DWORD bytes, LONG style, const char *what) {
    if (bytes == g_gs23339Logged && style == g_gs23339Style) return;
    g_gs23339Logged = bytes;
    g_gs23339Style = style;
    Log(1, "[Golden] unlock style %ld: screen 23339 (section 0x%08lx) %s", style, bytes, what);
}
}  // namespace

void GsStyleApply23339(DWORD bytes) {
    const LONG style = g_gsStyle;
    if (style != 0 && style != 3) return;
    if (!GsWordsHold(bytes, kGsContext23339, static_cast<int>(_countof(kGsContext23339)))) {
        GsLog23339(bytes, style, "NOT changed - the context words (m1 z / box / text 5174 / centre, m2 x / z) differ");
        return;
    }
    if (style == 3) {
        GsWriteDword(bytes + kGsTitleX, kGsHalf);
        GsWriteDword(bytes + kGsTitleY, kGsHalf);
        GsWriteDword(bytes + kGsSentenceY, kGsMinus2);
        GsLog23339(bytes, style, "as 0.23.1: heading (0.5, 0.5) under the sentence (y -2)");
        return;
    }
    // without the sentence the heading takes the middle of the panel
    const float titleY = GoldenSentenceOn() ? GsTenth(g_gsTitleY10) : 0.0f;
    const float sentenceY = GsTenth(g_gsSentenceY10);
    GsWriteFloat(bytes + kGsTitleX, 0.0f);
    GsWriteFloat(bytes + kGsTitleY, titleY);
    GsWriteFloat(bytes + kGsSentenceY, sentenceY);
    char what[160];
    Out(what, sizeof(what), "corrected: heading (0, %.1f) centred above the sentence (0, %.1f); memory only, the file "
        "stays (+0x44c / +0x450 / +0x560)", static_cast<double>(titleY), static_cast<double>(sentenceY));
    GsLog23339(bytes, style, what);
}

namespace {
// ---- style 1 / 2 ----
DWORD GsPopupSection(char *err, size_t n) {
    DWORD gi = 0, cls = 0, res = 0, bytes = 0;
    if (!ReadDword(kGsGlobalInfo, &gi) || !gi || !ReadDword(gi + 0xec, &cls) || !cls) {
        Out(err, n, "popup class [[0xe7ee50]+0xec] not readable");
        return 0;
    }
    res = S5ScriptObject(cls);
    if (!res || !ReadDword(res + 8, &bytes) || !bytes) { Out(err, n, "popup script %lu not resident", cls); return 0; }
    if (!GsWordsHold(bytes, kGsContext9, static_cast<int>(_countof(kGsContext9)))) {
        Out(err, n, "popup script %lu: words at +0x434 .. +0x86c are not the test 37b form", cls);
        return 0;
    }
    return bytes;
}
void GsComposeText(char *o, size_t n) {
    char title[96] = "";
    if (!As3GameText(kGsTitleTextId, title, sizeof(title), nullptr, nullptr) || !title[0])
        strncpy_s(title, sizeof(title), "GOLDEN SHOTGUN", _TRUNCATE);
    const char *mark = g_gsHintMark ? "\033" : "";   // ESC ... ESC: light blue like "BACK" in the main-game hints (unverified)
    if (!GoldenSentenceOn()) { Out(o, n, "%s%s%s", mark, title, mark); return; }
    char sentence[96] = "";
    const DWORD res = S5ScriptObject(kUsScript);
    DWORD bytes = 0;
    if (!res || !ReadDword(res + 8, &bytes) || !bytes || !ReadString(bytes + kGsSentenceAt, sentence, sizeof(sentence)) ||
        strncmp(sentence, "YOU'VE", 6))
        strncpy_s(sentence, sizeof(sentence), kGsSentenceText, _TRUNCATE);
    Out(o, n, "%s%s%s\n%s", mark, title, mark, sentence);
}
typedef void(__thiscall *GsStrCopyFn)(DWORD *slot, const char *src);
typedef void(__stdcall *GsPopupAddFn)(DWORD text, DWORD name, float seconds);
bool GsPopupAdd(const char *text, float seconds, char *err, size_t n) {
    DWORD textSlot = 0, nameSlot = 0;
    __try {
        reinterpret_cast<GsStrCopyFn>(kGsStrCopy)(&textSlot, text);
        reinterpret_cast<GsStrCopyFn>(kGsStrCopy)(&nameSlot, kGsPopupName);
        reinterpret_cast<GsPopupAddFn>(kGsPopupAdd)(textSlot, nameSlot, seconds);   // frees both strings
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&g_ownExceptions);
        Out(err, n, "exception in 0x4a2a90 / 0x4cdee0");
        return false;
    }
    return true;
}
void GsModeRestore(const char *why) {
    if (!g_gs.section9) return;
    DWORD v = 0;
    const bool ours = ReadDword(g_gs.section9 + kGsModeAt, &v) && (v == kGsModeModal || v == kGsModeTopRight);
    if (ours) GsWriteDword(g_gs.section9 + kGsModeAt, kGsModeOriginal);
    Log(1, "[Golden] unlock style %d: popup form word 8:9 +0x444 %s (%s, %lu ms after the add)", g_gs.style,
        ours ? "back to op06 1 (the DLC 2 unit-name check decides again)" : "not ours any more - left", why,
        GetTickCount() - g_gs.wroteAt);
    g_gs.section9 = 0;
}
// our node in the manager's list (name "golden_unlock"), 0 = none
DWORD GsFindNode(DWORD *screen) {
    DWORD mgr = 0, head = 0, node = 0;
    if (!ReadDword(kGsPopupMgr, &mgr) || !mgr || !ReadDword(mgr, &head) || !head || !ReadDword(head, &node)) return 0;
    for (int i = 0; node && node != head && i < 32; ++i) {
        DWORD next = 0, name = 0;
        char text[24] = "";
        if (!ReadDword(node, &next)) return 0;
        if (ReadDword(node + 0x14, &name) && name && ReadString(name, text, sizeof(text)) && !strcmp(text, kGsPopupName)) {
            ReadDword(node + 0x18, screen);
            return node;
        }
        node = next;
    }
    return 0;
}
// modal: f8 wrote the flag member (instance data +0x50) = 1
bool GsModalRan(DWORD screenObj) {
    DWORD data = 0;
    BYTE flag = 0;
    return screenObj && ReadDword(screenObj + 0xc, &data) && data && ReadByte(data + 0x50, &flag) && flag == 1;
}
}  // namespace

bool GsStyleBusy() { return g_gs.style != 0; }
bool GsStyleOwnsScreen(DWORD screenObj) { return g_gs.style != 0 && screenObj && screenObj == g_gs.screen; }

bool GsStyleOpen(const char *why) {
    const LONG style = g_gsStyle;
    if (style != 1 && style != 2) return false;
    char err[160] = "", text[256] = "";
    if (g_gs.style) {
        Log(1, "[Golden] unlock style %ld (%s): our popup is still up - not added twice", style, why);
        return true;
    }
    if (!GsChecksOk()) { Log(0, "[Golden] unlock style %ld (%s): byte checks failed - screen 23339", style, why); return false; }
    const DWORD bytes = GsPopupSection(err, sizeof(err));
    if (!bytes) { Log(0, "[Golden] unlock style %ld (%s): %s - screen 23339 instead", style, why, err); return false; }
    GsComposeText(text, sizeof(text));
    const DWORD mode = style == 1 ? kGsModeModal : kGsModeTopRight;
    if (!GsWriteDword(bytes + kGsModeAt, mode)) { Log(0, "[Golden] unlock style %ld: +0x444 not written", style); return false; }
    g_gs.section9 = bytes;
    g_gs.wroteAt = GetTickCount();
    g_gs.style = style;
    g_gs.node = g_gs.screen = 0;
    g_gs.flagSeen = false;
    const float seconds = style == 1 ? kGsUntilAccept : static_cast<float>(g_gsHintSec);
    if (!GsPopupAdd(text, seconds, err, sizeof(err))) {
        GsModeRestore("add failed");
        g_gs.style = 0;
        Log(0, "[Golden] unlock style %ld (%s): %s - screen 23339 instead", style, why, err);
        return false;
    }
    g_gs.since = GetTickCount();
    Log(1, "[Golden] unlock style %ld (%s): hint popup 8:9 '%s' added (0x4cdee0, %s), form word +0x444 = %s; text '%s'; "
           "world: %s", style, why, kGsPopupName, style == 1 ? "time -1 = until accept" : "time [Golden] UnlockHintSec",
        style == 1 ? "op04 1 (modal, like DLC 2)" : "op04 0 (top right, like the main game)", text,
        style == 2 ? "runs (the top-right form never stops it)"
                   : (g_hnOn ? "runs ([Hints] NoFreeze; AutoHideMs closes it)" : "stops until accept (original)"));
    return true;
}

namespace {
// game thread, every frame: put the form word back as soon as our popup took its form; follow the popup until it is gone
void GsStyleTick() {
    if (!g_gs.style) return;
    const DWORD now = GetTickCount();
    DWORD screen = 0;
    const DWORD node = GsFindNode(&screen);
    if (node && !g_gs.node) {
        g_gs.node = node;
        g_gs.screen = screen;
        Log(1, "[Golden] unlock style %d: our popup node 0x%08lx, screen object 0x%08lx", g_gs.style, node, screen);
    }
    if (g_gs.section9) {
        // style 1: f8 sets the flag member - a proof; style 2: the top-right path leaves no mark (unverified when f2 ran),
        // so the word stays 500 ms after our node appeared; then a real hint in the same moment would get our form too
        if (g_gs.style == 1 && GsModalRan(screen)) GsModeRestore("f8 ran: modal");
        else if (g_gs.style == 2 && g_gs.node && now - g_gs.wroteAt > 500) GsModeRestore("top right, 500 ms after the add");
        else if (now - g_gs.wroteAt > 1000) GsModeRestore("timeout 1000 ms - check the photo / form");
    }
    if (node || now - g_gs.since < 2000) return;
    Log(1, "[Golden] unlock style %d: our popup is gone (%lu ms after the add)", g_gs.style, now - g_gs.since);
    GsModeRestore("popup gone");
    g_gs = GsState{};
}
void GsShutdown() { GsModeRestore("shutdown"); }

void GsReadOptions(const char *ini) {
    InterlockedExchange(&g_gsStyle, OptInt(ini, "Golden", "UnlockStyle"));
    InterlockedExchange(&g_gsTitleY10, OptInt(ini, "Golden", "UnlockTitleY10"));
    InterlockedExchange(&g_gsSentenceY10, OptInt(ini, "Golden", "UnlockSentenceY10"));
    InterlockedExchange(&g_gsHintSec, OptInt(ini, "Golden", "UnlockHintSec"));
    InterlockedExchange(&g_gsHintMark, OptInt(ini, "Golden", "UnlockHintMark") != 0 ? 1 : 0);
    if (g_gsStyle < 0 || g_gsStyle > 3) InterlockedExchange(&g_gsStyle, 0);
    if (g_gsHintSec < 2 || g_gsHintSec > 60) InterlockedExchange(&g_gsHintSec, 8);
}

const char *GsStyleName(LONG s) {
    if (s == 1) return "like the DLC 2 hint (popup, modal)";
    if (s == 2) return "like the main-game hint (popup, top right)";
    if (s == 3) return "screen 23339 as 0.23.1";
    return "screen 23339 corrected (heading above, centred)";
}
void ValGsStyle(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_gsStyle)); }
bool RunGsStyle(const char *arg, char *o, size_t n) {
    LONG v = (g_gsStyle + 1) % 4;
    if (arg && arg[0]) v = atol(arg);
    if (v < 0 || v > 3) { Out(o, n, "golden.style <0 | 1 | 2 | 3>"); return true; }
    InterlockedExchange(&g_gsStyle, v);
    IniKeepInt("Golden", "UnlockStyle", v);
    Log(1, "[Golden] unlock style -> %ld (%s); takes effect at the next unlock message / golden.screen", v, GsStyleName(v));
    Out(o, n, "golden.style %ld = %s (next golden.screen / unlock)", v, GsStyleName(v));
    return true;
}
bool RunGsInt(volatile LONG *var, const char *key, LONG lo, LONG hi, const char *arg, char *o, size_t n) {
    if (!arg || !arg[0]) { Out(o, n, "%s = %ld (%ld .. %ld)", key, static_cast<LONG>(*var), lo, hi); return true; }
    const LONG v = atol(arg);
    if (v < lo || v > hi) { Out(o, n, "%s: %ld .. %ld", key, lo, hi); return true; }
    InterlockedExchange(var, v);
    IniKeepInt("Golden", key, v);
    Out(o, n, "[Golden] %s = %ld (next golden.screen / unlock)", key, v);
    return true;
}
void ValGsTitleY(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_gsTitleY10)); }
bool RunGsTitleY(const char *a, char *o, size_t n) { return RunGsInt(&g_gsTitleY10, "UnlockTitleY10", -80, 80, a, o, n); }
void ValGsSentenceY(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_gsSentenceY10)); }
bool RunGsSentenceY(const char *a, char *o, size_t n) { return RunGsInt(&g_gsSentenceY10, "UnlockSentenceY10", -80, 80, a, o, n); }
void ValGsHintSec(char *o, size_t n) { Out(o, n, "%ld", static_cast<LONG>(g_gsHintSec)); }
bool RunGsHintSec(const char *a, char *o, size_t n) { return RunGsInt(&g_gsHintSec, "UnlockHintSec", 2, 60, a, o, n); }
void ValGsState(char *o, size_t n) {
    Out(o, n, "style %ld (%s); popup %s (node 0x%08lx, screen 0x%08lx), form word %s; checks %s", static_cast<LONG>(g_gsStyle),
        GsStyleName(g_gsStyle), g_gs.style ? "up" : "none", g_gs.node, g_gs.screen, g_gs.section9 ? "ours" : "original",
        g_gsChecked > 0 ? "ok" : (g_gsChecked < 0 ? "FAILED" : "not run yet"));
}

bool GsItemWhy(const char *id, char *why, size_t n) {
    if (!GoldenScreenOn()) { Out(why, n, "[Golden] Screen = 0: the unlock shows the toast"); return true; }
    const bool layout = !_stricmp(id, "golden.style.titley") || !_stricmp(id, "golden.style.sentencey");
    if (layout && g_gsStyle != 0) { Out(why, n, "only style 0 (screen 23339 corrected)"); return true; }
    if (!_stricmp(id, "golden.style.hintsec") && g_gsStyle != 2) { Out(why, n, "only style 2 (top right)"); return true; }
    if (g_gsChecked < 0 && (g_gsStyle == 1 || g_gsStyle == 2)) {
        Out(why, n, "popup byte checks failed (TruMenu.log [Golden] unlock style) - screen 23339 is used");
        return true;
    }
    return false;
}
void GsModuleState(char *o, size_t n) { ValGsState(o, n); }

}  // namespace

// ---- MOD1 tables ----
const OptDef kGoldenStyleOpts[] = {   TRUMENU_MODULE_TABLE(GoldenStyle, OPTS)
    {"Golden", "UnlockStyle", "0", "UX1-A (golden.style): the look of the unlock message - 0 = screen 23339 corrected "
                                   "(weapon name above the sentence, both\ncentred), 1 = like the DLC 2 hint (the game's "
                                   "hint popup, modal box, accept or [Hints] NoFreeze), 2 = like the main-game\nhint (the "
                                   "same popup top right, no stop, gone after UnlockHintSec), 3 = screen 23339 as 0.23.1"},
    {"Golden", "UnlockTitleY10", "-16", "UX1-A (golden.style.titley): style 0 - height of the weapon name in 1/10 UI unit "
                                        "(1 unit = 54 px at 1080p, 0 = middle,\nminus = up); the original is +5"},
    {"Golden", "UnlockSentenceY10", "-10", "UX1-A (golden.style.sentencey): style 0 - top of the sentence in 1/10 UI unit; "
                                           "the original is -20"},
    {"Golden", "UnlockHintSec", "8", "UX1-A (golden.style.hintsec): style 2 - seconds the top-right hint stays (2 .. 60)"},
    {"Golden", "UnlockHintMark", "1", "UX1-A: styles 1 / 2 - 1 = the weapon name in the hint's highlight colour (ESC marks), "
                                      "0 = plain white"},
};
const Item kGoldenStyleItems[] = {   TRUMENU_MODULE_TABLE(GoldenStyle, ITEMS)
    {"golden.style", "int", "UX1-A [Golden] UnlockStyle <0 | 1 | 2 | 3>: 0 = 23339 corrected, 1 = like the DLC 2 hint, 2 = "
                            "like the main-game hint, 3 = 23339 as 0.23.1 (no argument = next)", false, ValGsStyle,
     RunGsStyle},
    {"golden.style.titley", "int", "UX1-A [Golden] UnlockTitleY10 <-80 .. 80>: style 0 weapon-name height (1/10 unit)", false,
     ValGsTitleY, RunGsTitleY},
    {"golden.style.sentencey", "int", "UX1-A [Golden] UnlockSentenceY10 <-80 .. 80>: style 0 sentence top (1/10 unit)", false,
     ValGsSentenceY, RunGsSentenceY},
    {"golden.style.hintsec", "int", "UX1-A [Golden] UnlockHintSec <2 .. 60>: style 2 display time", false, ValGsHintSec,
     RunGsHintSec},
    {"golden.style.state", "info", "UX1-A: unlock style, our popup (node / screen), form word 8:9 +0x444, byte checks", false,
     ValGsState, nullptr},
};
const QbRow kGoldenStyleRows[] = {   TRUMENU_MODULE_TABLE(GoldenStyle, ROWS)
    {"Freischalt-Meldung: Stil 0 / 1 / 2 / 3", "Unlock message: style 0 / 1 / 2 / 3", "golden.style", "", kQbAction, -1,
     kQcNone, 0, kQbWhite, 0},
    {"Freischalt-Bildschirm: H\303\266he Name (1/10)", "Unlock screen: name height (1/10 unit)", "golden.style.titley", "",
     kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Freischalt-Bildschirm: H\303\266he Satz (1/10)", "Unlock screen: sentence height (1/10 unit)", "golden.style.sentencey",
     "", kQbAction, -1, kQcNone, 0, kQbWhite, kQfLine},
    {"Freischalt-Hinweis oben rechts: Sekunden", "Unlock hint top right: seconds", "golden.style.hintsec", "", kQbAction, -1,
     kQcNone, 0, kQbWhite, kQfLine},
    {"Freischalt-Meldung: Stand", "Unlock message: state", "golden.style.state", "", kQbInfo, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kGoldenStyleHelp[] = {   TRUMENU_MODULE_TABLE(GoldenStyle, HELP)
    {"golden.style", "", "0 = 23339 korrigiert, 1 = wie DLC-2-Hinweis, 2 = wie Hauptspiel-Hinweis, 3 = wie bisher|0 = 23339 "
                         "corrected, 1 = like the DLC 2 hint, 2 = like the main-game hint, 3 = as before"},
    {"golden.style.titley", "", "Nur Stil 0: H\303\266he des Waffennamens, minus = oben|Style 0 only: weapon-name height, "
                                "minus = up"},
    {"golden.style.sentencey", "", "Nur Stil 0: Oberkante des Satzes|Style 0 only: top of the sentence"},
    {"golden.style.hintsec", "", "Nur Stil 2: Anzeigedauer oben rechts|Style 2 only: display time top right"},
};
const TmSub kGoldenStyleSubs[] = {
    {"UnlockStyle", "Freischalt-Meldung: Aussehen (23339 / wie Hinweis)", "Unlock screen style (23339 / like a hint)"},
};
const TmModule kGoldenStyleModule = {
    "GoldenStyle", "Goldene: Freischalt-Meldung", "Golden shotgun: unlock message style",
    kGoldenStyleSubs, static_cast<int>(_countof(kGoldenStyleSubs)),
    kGoldenStyleOpts, static_cast<int>(_countof(kGoldenStyleOpts)),
    kGoldenStyleItems, static_cast<int>(_countof(kGoldenStyleItems)),
    kGoldenStyleRows, static_cast<int>(_countof(kGoldenStyleRows)),
    kGoldenStyleHelp, static_cast<int>(_countof(kGoldenStyleHelp)),
    GsReadOptions, nullptr, GsStyleTick, GsShutdown, nullptr, GsItemWhy, GsModuleState,
};
TmRegistrar g_goldenStyleRegistrar(kGoldenStyleModule);

}  // namespace trumenu
