// DRAFT (night package KLK-A, 2026-12-07) - quick command line: every answer wraps, the list is limited by LINES
// instead of entries (plan 5.1b A6, handover 5.1 point 3). CORE CHANGE, not a module (the command line is core:
// TruMenu-Module.md "Kern"). NOT BUILT, NOT IN src\asi\TruMenu\. Written against TruMenu 0.23.1. Nothing decided.
//
// Today (TruMenu.cpp 0.23.1, section "0.21.6 quick command line"):
//   57684  const int kQcOutMax = 4;                                     <- at most 4 answers
//   57690  struct QcAnswer { char line[kCmdLine], answer[400]; };      <- 400 chars kept per answer
//   57777 - 57803  QcRun: CmdRunLine, newest into g_qcOut[0], the others shift down
//   57880 - 58001  DrawQuickCmd: window 0.42 x screen width, AlwaysAutoResize (height follows the content)
//     57964 - 57965  the newest answer is refreshed from g_cmdResult (queued game-thread items answer later)
//     57968  qcWrap = 0.42 x width - 2 x WindowPadding
//     57969 - 57982  loop: i > 0 -> TextColored("> %.60s  %.130s") = ONE line, cut at 130 chars and at the window edge;
//                    i == 0 -> PushTextWrapPos(qcWrap) + Text = wrapped (0.22.96, M0412-3)
//     57994 - 57997  the key hint line (TextDisabled) is not wrapped either - cut on the right in the photo
// Proven (photo local_results\t0612\live\shots\shot_144309_step1_t0612_31.png, 2026-12-06 14:43): the newest answer
// (get toast.status) wraps over 6 lines and ends in "iconshape" = cut at the 400 chars of QcAnswer.answer; the older
// "> cheat.flight 1  ok cheat.flight 1 (cheatMode 0x00e7f144, message 12 to 0x0" is cut at the window edge; the hint
// line ends in "Esc /".
// Point 3 of handover 5.1 ("answer line wraps like the bar footer"): done for the newest answer since 0.22.96; the bar
// footer itself uses QbWrapText (58119 - 58137) at 0.45 of the screen width.
// The long menu's command bar (51305 - 51324) already wraps (TextWrapped, a 6-line child window over 240 chars) - no change.
//
// ---- the change ----
// 57684:
const int kQcOutMax = 8;                     // KLK-A: 8 kept (was 4); how many are SHOWN depends on [Cmd] OutLines
// 57690: answer[400] -> answer[1024]? (variant, owner decides: toast.status alone is longer than 400; g_cmdResult's size
//        is the upper bound - sizeof(g_cmdResult), see 57959)
// kOpts [Cmd] (new key):
//   {"Cmd", "OutLines", "12", "quick command line: at most this many wrapped lines of answers under the input (the newest\n"
//                             "answer is always shown whole; older ones as long as they fit; 4 .. 40)"},
// ReadOptions: g_qcOutLines = ClampInt(OptInt(ini, "Cmd", "OutLines"), 4, 40);
//
// 57966 - 57982 replaced by (render thread, inside the ImGui window, after the newest answer refresh):
//
//   const float qcWrap = vp->WorkSize.x * 0.42f - 2.0f * ImGui::GetStyle().WindowPadding.x;
//   QcDrawAnswers(qcWrap);
//
// and the hint line 57994 - 57997 wrapped as well:
//   ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + qcWrap); ImGui::TextDisabled(...); ImGui::PopTextWrapPos();

#include "imgui.h"
#include <stdio.h>
#include <string.h>
// (core context: QcAnswer g_qcOut[kQcOutMax], int g_qcOutN, int g_qcOutLines)
struct QcAnswerDraft { char line[256], answer[400]; };
extern QcAnswerDraft g_qcOut[];
extern int g_qcOutN;
extern volatile long g_qcOutLines;

// one entry as it is drawn: "> <line>  <answer>" (line cut at 60 chars as today)
void QcEntryText(int i, char *o, size_t n) {
    _snprintf_s(o, n, _TRUNCATE, "> %.60s  %s", g_qcOut[i].line, g_qcOut[i].answer);
}
// wrapped height of a text in lines (ImGui's own wrap, the same width the draw uses)
int QcLines(const char *text, float wrap) {
    const float h = ImGui::CalcTextSize(text, nullptr, false, wrap).y, lh = ImGui::GetTextLineHeight();
    return lh > 0.0f ? static_cast<int>(h / lh + 0.5f) : 1;
}
// newest first; the newest always whole, then older ones while the line budget lasts; a cut is said in one grey line
void QcDrawAnswers(float wrap) {
    int budget = static_cast<int>(g_qcOutLines), hidden = 0;
    for (int i = 0; i < g_qcOutN; ++i) {
        char text[700];
        QcEntryText(i, text, sizeof(text));
        const int lines = QcLines(text, wrap);
        if (i > 0 && lines > budget) { hidden = g_qcOutN - i; break; }
        budget -= lines;
        const bool ok = !strncmp(g_qcOut[i].answer, "ok", 2);
        const ImVec4 col = i ? ImVec4(0.7f, 0.7f, 0.7f, 1.0f) : ok ? ImVec4(0.55f, 0.9f, 0.6f, 1.0f)
                                                               : ImVec4(1.0f, 0.55f, 0.45f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
        ImGui::TextUnformatted(text);        // no printf: an answer may hold '%'
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    if (hidden) ImGui::TextDisabled("(+%d %s)", hidden, hidden == 1 ? "older answer - up = history" : "older answers - up = history");
}
// Notes
// * Today the newest answer is drawn with ImGui::Text("> %.60s  %s", ...) - the answer goes in as an argument, so '%'
//   is safe there too; TextUnformatted keeps it so with the prebuilt text.
// * Bilingual hint (the bar's language g_qbLang): "(+n aeltere Antwort(en) - hoch = Verlauf)" / "(+n older answer(s) -
//   up = history)" - in the build with the DE text in \303 escapes as the rest of the file.
// * Log: nothing new needed (CmdRunLine logs every line); optional level-3 line "quick: answers shown n of m, lines k".
// * Variant (owner): keep kQcOutMax 4 and only wrap (smallest change); or the line budget as above (recommendation, it is
//   what "Hoehe der Liste nach Zeilen statt nach Eintraegen" asks).
//
// Test steps (after a build, with the owner):
//   1. L3 -> command line; "get toast.status" (long), then "cheat.flight 1", then "help".
//      Expected: all three answers wrapped inside the window, nothing cut on the right; the oldest drops out (grey
//      "(+1 older answer ...)") as soon as the 12 lines are used up.
//   2. INI [Cmd] OutLines=4: only the newest (whole) + what fits in 4 lines.
//   3. Key hint line at the bottom wraps (ends in "Esc / B / L3: close").
//   4. Photo of the window (shot.save) for the record.
