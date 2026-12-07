// DRAFT (night package KLK-A, 2026-12-07) - [Frame] slow-frame limit 33.4 ms -> 50 ms as an INI value (plan 5.1b A4).
// NOT BUILT, NOT IN src\asi\TruMenu\. Written against TruMenu 0.23.1. Nothing decided (workspace Befund-KLK-0612.md 2).
//
// Today (TruMenu.cpp 0.23.1, section "0.22.96 frame time" 78097 - 78165, render thread, Present hook):
//   78102  struct FtWin { LONG frames, over33, over100, pauses; double sumMs, maxMs; };
//   78124  if (ms > 33.4) ++g_ftNow.over33;                       <- the fixed limit
//   78144  Log "[Frame] 60 s: ... %ld over 33.4 ms, %ld over 100 ms, ..."
//   78159 / 78162  frame.now answer "... over 33.4 ms ..."
//   49048  item frame.now label "... frames over 33.4 / 100 ms"
// Why 50: 33.4 ms is one frame of the 30 fps clock. Proven in the 2026-12-06 log (TruMenu_1325.log 590177 - 593916): steady
// 1798 / 1799 frames a minute, mean 33.4 ms (30 fps), yet 747 - 830 frames "over 33.4 ms" each minute = 42 - 46 % of all
// frames - the counter mostly counts timer jitter around the 30 fps step, not stutter.
// No tool parses the line (repository search "over 33.4" / "[Frame]": only TruMenu.cpp, its README and CHANGELOG).
//
// Variant A (recommendation): small core change - the frame code stays in the core. Reason: it runs in the render
// thread (Render -> FtFrame, 78168) and TmModule has no render / Present callback (TruMenu_Module.h: readOptions, start,
// gameTick, shutdown, weaponNote); a module would first need a new core hook for ~70 lines.
// Variant B: module "Graphics & performance" (TruMenu-Module.md) sub-module Frame, after the core gets
//   void (*presentTick)();   // render thread, once per Present (module on)
// in TmModule; then this whole section moves (78097 - 78165 + item 49048 + the Render call 78168).
//
// ---- Variant A as code (replacements in the core) ----
// kOpts, section [Frame] (new):
//   {"Frame", "SlowMs", "50", "frame time: a frame longer than this many ms counts as slow in the [Frame] line and\n"
//                             "frame.now (20 .. 1000; 33.4 = the 30 fps step itself, counts timer jitter)"},
// ReadOptions:
//   g_ftSlowMs = ClampInt(OptInt(ini, "Frame", "SlowMs"), 20, 1000);
//
// 78102 - 78104:
struct FtWin { LONG frames, overSlow, over100, pauses; double sumMs, maxMs; };
volatile LONG g_ftSlowMs = 50;               // [Frame] SlowMs (0.23.x KLK-A; was the constant 33.4)
//
// 78124:
//   if (ms > static_cast<double>(g_ftSlowMs)) ++g_ftNow.overSlow;
//
// 78144 - 78146 (the number goes into the line, so old and new logs stay readable side by side):
//   Log(1, "[Frame] 60 s: %ld frame(s), mean %.1f ms (%.0f fps), longest %.1f ms, %ld over %ld ms, %ld over 100 ms, "
//          "%ld pause(s) of 1 s or more, unit '%s'", done.frames, mean, mean > 0.0 ? 1000.0 / mean : 0.0, done.maxMs,
//       done.overSlow, static_cast<LONG>(g_ftSlowMs), done.over100, done.pauses, g_ftLastUnit);
//
// 78159 - 78163: the same "%ld over %ld ms" with g_ftSlowMs in both Out lines (last minute / this minute).
// 49048: label "... frames over [Frame] SlowMs (50) / 100 ms ...".
// src/asi/TruMenu/TruMenu.ini: new section [Frame] SlowMs=50 with the comment above; README 0.23.x line; CHANGELOG row.
// Checker: tools/trumenu_ini_check.py knows the key count (Q02244 list) - one key more.
//
// Optional (not asked, ⬜ owner): a value row on page Debug / display next to frame.now - "Bildzeit-Grenze" /
// "Frame time limit" 33 / 50 / 67 / 100 ms (kQbValue, IniKeepInt on change).
//
// Log lines affected: only "[Frame] 60 s: ..." (one a minute) and the frame.now answer. Example after the change at a
// steady 30 fps: "1799 frame(s), mean 33.4 ms (30 fps), longest 81.6 ms, <few> over 50 ms, 0 over 100 ms" (expected,
// not measured).
//
// Seen on the way (not part of A4, ⬜): the 13:12 - 13:21 lines say unit '' while 16:29 says 'dlc_dungeon'
// (CurrentUnit read in the render thread at the minute roll) - open whether that was the front end or a read miss.
