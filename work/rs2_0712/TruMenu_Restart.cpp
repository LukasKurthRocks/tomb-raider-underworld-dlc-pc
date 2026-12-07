// TruMenu module "Restart" - RS2 draft (2026-12-07), NOT BUILT, not part of src/asi/TruMenu yet.
//
// Owner idea: next to / below the switches that only take effect at the next game start, a row that restarts the game.
// Only on a press by the owner, never automatic (not over TruLink, not in a shortcut, not in the ring).
//
// How (finding RS2, workspace docs): the row arms itself (10 s), a second press 0.3 .. 10 s later
//   1. copies every save into TruMenu.saves (save.backup before_restart, [Restart] BackupSaves = 1),
//   2. starts tru.exe again SUSPENDED: same exe (GetModuleFileNameW), same command line (GetCommandLineW - keeps launch
//      options such as /affinity), the exe's folder as working folder, the inherited environment plus the marker
//      TRUMENU_RESTART_WAIT = "<old pid> <old creation time hex> <wait ms>",
//   3. flushes TruMenu's files as game.quit does (ExitFlush), resumes the new main thread, TerminateProcess(self, 0x5253).
// The new process: TruMenu.asi loads before WinMain (ENGINE "Start-up order / ASI load": the ASI loader loads the
// plugins at the first GetStartupInfoA call); a static object of this file waits there until the old process is gone,
// so WinMain's single-instance test (CreateMutexW 0x479e47; ERROR_ALREADY_EXISTS -> WinMain returns 1, ENGINE "tru.exe's
// own exits") meets no old instance. A wait that runs out leaves the decision to that test: the new process ends itself.
// tru.exe imports no Steam API (tools/pe_imports.py on the installed exe, 2026-12-07) - a direct start needs no Steam.
//
// Core additions this draft needs (proposed for TruMenu_Module.h / TruMenu.cpp, see the finding):
//   ExitFlush, RestartPendingList, CoreItemValue, CoreItemRun (declared below), the owner-only list (InvokeCore over
//   TruLink, shortcuts, ring, toggle path refuse "restart.now" as they refuse "game.quit"), one kTmKnown row
//   {"Restart", "restart.", "TruMenu_Restart.cpp"}, marker rows TRUMENU_MODULE_OPTS / _ITEMS / _HELP("Restart") and
//   TRUMENU_MODULE_ROWS("Restart") at the places of the finding, the special page Fixes and the long menu section Fixes
//   (core rows, they have no row table).
#include "TruMenu_Module.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

namespace trumenu {

// ---- core additions (proposed; not in TruMenu_Module.h yet) ----
void ExitFlush(const char *why);              // the flush part of QuitNow: flow line, TO TEST, history, log (no lock waits)
int RestartPendingList(char *o, size_t n);    // count + names of start-read values changed since this start
bool CoreItemValue(const char *id, char *o, size_t n);                  // an item's value (save.parts, ...)
bool CoreItemRun(const char *id, const char *arg, char *o, size_t n);   // a non game-thread item as an owner action

namespace {

const UINT kRsExitCode = 0x5253;              // "RS" (21075); game.quit is 0x544D - a test runner can tell them apart
const DWORD kRsWindowMs = 10000, kRsMinGapMs = 300;
const DWORD kRsWaitDefaultMs = 30000, kRsWaitMaxMs = 120000;
const wchar_t kRsEnv[] = L"TRUMENU_RESTART_WAIT";
volatile LONG g_rsArmedAt = 0;               // GetTickCount of the first press, 0 = not armed
volatile LONG g_rsBackup = 1;                // [Restart] BackupSaves
volatile LONG g_rsWaitMs = static_cast<LONG>(kRsWaitDefaultMs);   // [Restart] WaitMs (passed to the new process)
char g_rsLast[240] = "not used in this session";

// ---- the new process: the early wait (static constructor, before DllMain's Start and before WinMain) ----
struct RsMarker { DWORD pid; ULONGLONG created; DWORD waitMs; };
struct RsWait { bool seen; DWORD pid, result, ms, error; };   // logged later by RsStart (the log is not ready yet)
RsWait g_rsWait = {};

bool RsReadMarker(RsMarker *m) {
    wchar_t text[96] = L"";
    const DWORD len = GetEnvironmentVariableW(kRsEnv, text, static_cast<DWORD>(_countof(text)));
    if (!len || len >= _countof(text)) return false;
    wchar_t *next = nullptr;
    m->pid = static_cast<DWORD>(wcstoul(text, &next, 10));
    m->created = _wcstoui64(next, &next, 16);
    m->waitMs = static_cast<DWORD>(wcstoul(next, nullptr, 10));
    if (!m->pid) return false;
    if (!m->waitMs || m->waitMs > kRsWaitMaxMs) m->waitMs = kRsWaitDefaultMs;
    return true;
}
ULONGLONG RsCreationTime(HANDLE process) {
    FILETIME created, exited, kernel, user;
    if (!GetProcessTimes(process, &created, &exited, &kernel, &user)) return 0;
    return (static_cast<ULONGLONG>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
}
void RsWaitForOld() {
    RsMarker m = {};
    if (!RsReadMarker(&m)) return;
    SetEnvironmentVariableW(kRsEnv, nullptr);    // not inherited by a later restart or a child process
    g_rsWait.seen = true;
    g_rsWait.pid = m.pid;
    HANDLE old = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, m.pid);
    if (!old) { g_rsWait.error = GetLastError(); return; }   // gone already (no such process): nothing to wait for
    if (RsCreationTime(old) != m.created) {      // the pid belongs to another process now: the old one is gone
        g_rsWait.error = ERROR_INVALID_DATA;
        CloseHandle(old);
        return;
    }
    const DWORD at = GetTickCount();
    g_rsWait.result = WaitForSingleObject(old, m.waitMs);
    g_rsWait.ms = GetTickCount() - at;
    CloseHandle(old);
}
struct RsEarly { RsEarly() { RsWaitForOld(); } };
RsEarly g_rsEarly;                            // after g_rsWait (same file: initialised in the order of definition)

// ---- the old process: start the new one, end this one ----
bool RsExeFolder(const wchar_t *exe, wchar_t *dir, size_t n) {
    if (wcscpy_s(dir, n, exe)) return false;
    wchar_t *slash = wcsrchr(dir, L'\\');
    if (!slash) return false;
    *slash = 0;
    return true;
}
bool RsSetMarker() {
    HANDLE self = GetCurrentProcess();
    wchar_t text[96];
    if (swprintf_s(text, _countof(text), L"%lu %llx %lu", GetCurrentProcessId(), RsCreationTime(self),
                   static_cast<DWORD>(g_rsWaitMs)) < 0) return false;
    return SetEnvironmentVariableW(kRsEnv, text) != 0;
}
// CreateProcessW suspended; true = *pi holds the new process (main thread not running yet)
bool RsStartSuspended(PROCESS_INFORMATION *pi, char *o, size_t n) {
    wchar_t exe[MAX_PATH] = L"", dir[MAX_PATH] = L"";
    const DWORD exeLen = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (!exeLen || exeLen >= MAX_PATH) { Out(o, n, "exe path not readable (%lu)", GetLastError()); return false; }
    if (!RsExeFolder(exe, dir, MAX_PATH)) { Out(o, n, "exe folder not found"); return false; }
    const wchar_t *line = GetCommandLineW();
    const size_t lineLen = wcslen(line);
    wchar_t *cmd = static_cast<wchar_t *>(calloc(lineLen + 1, sizeof(wchar_t)));   // CreateProcessW may write into it
    if (!cmd) { Out(o, n, "no memory for the command line"); return false; }
    wcscpy_s(cmd, lineLen + 1, line);
    if (!RsSetMarker()) { free(cmd); Out(o, n, "environment marker not set (%lu)", GetLastError()); return false; }
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    const BOOL ok = CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, dir, &si, pi);
    const DWORD error = GetLastError();
    SetEnvironmentVariableW(kRsEnv, nullptr);    // only the child inherits it
    free(cmd);
    if (!ok) { Out(o, n, "CreateProcessW failed (%lu) - the game keeps running", error); return false; }
    Log(1, "[Restart] new tru.exe pid %lu started suspended: exe '%ls', working folder '%ls', command line %u characters "
        "(same as this start), marker %ls", pi->dwProcessId, exe, dir, static_cast<unsigned>(lineLen), kRsEnv);
    return true;
}
void RsBackupSaves() {
    if (!g_rsBackup) { Log(1, "[Restart] no save backup ([Restart] BackupSaves=0)"); return; }
    char answer[200] = "";
    const bool ok = CoreItemRun("save.backup", "before_restart", answer, sizeof(answer));
    Log(ok ? 1 : 0, "[Restart] save.backup before_restart: %s%s", ok ? "" : "err ", answer);
}
// the second press: backup, new process, flush, resume it, end this one; returns only when something failed
void RsRestartNow(const char *by, char *o, size_t n) {
    InterlockedExchange(&g_rsArmedAt, 0);
    Log(0, "[Restart] confirmed by the owner (%s) - %s", by, InLevel() ? "in a level: progress since the last save is "
        "lost" : "not in a level");
    RsBackupSaves();
    PROCESS_INFORMATION pi = {};
    if (!RsStartSuspended(&pi, o, n)) {
        Log(0, "[Restart] refused: %s", o);
        Out(g_rsLast, sizeof(g_rsLast), "refused: %s", o);
        return;
    }
    Log(0, "[Restart] this process (pid %lu) ends now - TerminateProcess exit code 0x%x after the flush; the new one "
        "(pid %lu) waits for it before WinMain", GetCurrentProcessId(), kRsExitCode, pi.dwProcessId);
    ExitFlush("restart");
    if (ResumeThread(pi.hThread) == static_cast<DWORD>(-1)) {
        const DWORD error = GetLastError();
        TerminateProcess(pi.hProcess, kRsExitCode);   // never leave a suspended second tru.exe behind
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        Out(o, n, "ResumeThread failed (%lu) - the new process was ended, the game keeps running", error);
        Log(0, "[Restart] %s", o);
        Out(g_rsLast, sizeof(g_rsLast), "%s", o);
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    TerminateProcess(GetCurrentProcess(), kRsExitCode);   // does not return on success
    const DWORD error = GetLastError();
    Out(o, n, "TerminateProcess failed (%lu) - the new process waits up to %ld s, then the game's single-instance test "
        "ends it", error, static_cast<LONG>(g_rsWaitMs) / 1000);
    Log(0, "[Restart] %s", o);
    Out(g_rsLast, sizeof(g_rsLast), "%s", o);
}

// ---- items ----
bool RsArmed(DWORD *leftMs) {
    const DWORD at = static_cast<DWORD>(g_rsArmedAt), age = GetTickCount() - at;
    const bool armed = at != 0 && age <= kRsWindowMs;
    if (leftMs) *leftMs = armed ? kRsWindowMs - age : 0;
    return armed;
}
// what a restart costs now: the main menu loses nothing, a level loses the progress since the last save
void RsLossText(char *o, size_t n) {
    if (!InLevel()) { Out(o, n, g_qbLang == 0 ? "kein Level: nichts geht verloren" : "no level: nothing is lost"); return; }
    char parts[200] = "";
    if (!CoreItemValue("save.parts", parts, sizeof(parts))) parts[0] = 0;
    Out(o, n, g_qbLang == 0 ? "im Level: Stand seit dem letzten Speichern geht verloren (%s)"
                            : "in a level: progress since the last save is lost (%s)", parts[0] ? parts : "save.parts -");
}
void ValRestartNow(char *o, size_t n) {
    const bool de = g_qbLang == 0;
    DWORD left = 0;
    if (RsArmed(&left)) {
        Out(o, n, de ? "SCHARF - noch %lu s: nochmal = Neustart" : "ARMED - %lu s left: again = restart", (left + 999) / 1000);
        return;
    }
    char pending[160] = "";
    const int count = RestartPendingList(pending, sizeof(pending));
    if (count > 0) { Out(o, n, de ? "%d warten auf Neustart: %s" : "%d wait for a restart: %s", count, pending); return; }
    Out(o, n, de ? "nichts wartet auf einen Neustart" : "nothing waits for a restart");
}
bool RunRestartNow(const char *, char *o, size_t n) {
    const DWORD now = GetTickCount(), at = static_cast<DWORD>(g_rsArmedAt), age = now - at;
    if (!at || age > kRsWindowMs) {
        InterlockedExchange(&g_rsArmedAt, static_cast<LONG>(now ? now : 1));
        char loss[240];
        RsLossText(loss, sizeof(loss));
        Log(1, "[Restart] armed by the owner - again within 10 s restarts the game (%s)", loss);
        Out(o, n, g_qbLang == 0 ? "scharf - innerhalb 10 s nochmal = Neustart; %s" : "armed - again within 10 s = restart; %s",
            loss);
        return true;
    }
    if (age < kRsMinGapMs) {
        Log(1, "[Restart] second press too fast (%lu ms) - still armed", age);
        Out(o, n, "armed - second press too fast (%lu ms), press again", age);
        return true;
    }
    RsRestartNow("second press", o, n);       // returns only when the restart failed (the game keeps running)
    return false;
}
void ValRestartState(char *o, size_t n) {
    char wait[160];
    if (!g_rsWait.seen) Out(wait, sizeof(wait), "normal start (no restart marker)");
    else if (g_rsWait.error) Out(wait, sizeof(wait), "restart: old pid %lu already gone (%lu)", g_rsWait.pid, g_rsWait.error);
    else Out(wait, sizeof(wait), "restart: waited %lu ms for old pid %lu (%s)", g_rsWait.ms, g_rsWait.pid,
             g_rsWait.result == WAIT_OBJECT_0 ? "ended" : "TIMEOUT - the single-instance test decides");
    Out(o, n, "%s; backup %s, wait %ld ms; last: %s", wait, g_rsBackup ? "on" : "off", static_cast<LONG>(g_rsWaitMs),
        g_rsLast);
}
void ValRestartBackup(char *o, size_t n) { Out(o, n, "%d", g_rsBackup ? 1 : 0); }
bool RunRestartBackup(const char *arg, char *o, size_t n) {
    const bool on = BoolArg(arg, g_rsBackup != 0);
    InterlockedExchange(&g_rsBackup, on ? 1 : 0);
    IniKeepInt("Restart", "BackupSaves", on ? 1 : 0);
    Out(o, n, "restart.backup %d ([Restart] BackupSaves written)", on ? 1 : 0);
    return true;
}

// ---- module callbacks ----
void RsReadOptions(const char *ini) {
    InterlockedExchange(&g_rsBackup, OptInt(ini, "Restart", "BackupSaves") != 0 ? 1 : 0);
    LONG wait = OptInt(ini, "Restart", "WaitMs");
    if (wait < 1000 || wait > static_cast<LONG>(kRsWaitMaxMs)) wait = static_cast<LONG>(kRsWaitDefaultMs);
    InterlockedExchange(&g_rsWaitMs, wait);
}
void RsStart() {
    if (!g_rsWait.seen) return;
    if (g_rsWait.error) {
        Log(1, "[Restart] started by a TruMenu restart: old pid %lu was already gone (%lu)", g_rsWait.pid, g_rsWait.error);
        return;
    }
    Log(g_rsWait.result == WAIT_OBJECT_0 ? 1 : 0, "[Restart] started by a TruMenu restart: waited %lu ms for old pid %lu - "
        "%s", g_rsWait.ms, g_rsWait.pid, g_rsWait.result == WAIT_OBJECT_0 ? "it ended before WinMain"
        : "TIMEOUT: if it still runs, WinMain's single-instance test ends this process");
}
bool RsItemWhy(const char *, char *, size_t) { return false; }   // no byte checks: Win32 calls only
void RsModuleState(char *o, size_t n) { ValRestartState(o, n); }

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kRestartOpts[] = {   TRUMENU_MODULE_TABLE(Restart, OPTS)
    {"Restart", "BackupSaves", "1", "RS2 (restart.backup): 1 = before a restart TruMenu copies every save into "
                                    "TruMenu.saves\\<time>_before_restart (save.backup);\n0 = no copy"},
    {"Restart", "WaitMs", "30000", "RS2: how long the new tru.exe waits for the old one before WinMain (1000 .. 120000 ms; "
                                   "passed with the restart,\nso the old process's value counts); runs it out, the "
                                   "game's single-instance test ends the new one"},
};
const Item kRestartItems[] = {   TRUMENU_MODULE_TABLE(Restart, ITEMS)
    {"restart.now", "action", "RS2: restart the game - run twice within 10 s (owner only, never over TruLink, a shortcut "
                              "or the ring): save.backup, tru.exe again with the same command line, this process ends "
                              "(exit code 0x5253)", false, ValRestartNow, RunRestartNow},
    {"restart.state", "info", "RS2: how this process started (normal / after a restart, the wait), backup, wait, the "
                              "last restart attempt", false, ValRestartState, nullptr},
    {"restart.backup", "bool", "RS2 [Restart] BackupSaves: 1 = save.backup before every restart", false, ValRestartBackup,
     RunRestartBackup},
};
const QbRow kRestartRows[] = {   TRUMENU_MODULE_TABLE(Restart, ROWS)
    {"Spiel jetzt neu starten (2x)", "Restart game now (2x)", "restart.now", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kRestartHelp[] = {   TRUMENU_MODULE_TABLE(Restart, HELP)
    {"restart.now", "", "2x: Neustart; Stand seit dem Speichern geht verloren|Twice: restart; progress since the last save "
                        "is lost"},
    {"restart.backup", "", "Vor dem Neustart alle Spielst\303\244nde sichern|Back up every save before a restart"},
};
const TmSub kRestartSubs[] = {
    {"Direct", "Direkt: tru.exe neu, wartet auf den alten Prozess", "Direct: tru.exe again, waits for the old process"},
    {"Pending", "Hinweis: was auf einen Neustart wartet", "Hint: what waits for a restart"},
};
const TmModule kRestartModule = {
    "Restart", "Spiel neu starten", "Restart the game",
    kRestartSubs, static_cast<int>(_countof(kRestartSubs)),
    kRestartOpts, static_cast<int>(_countof(kRestartOpts)),
    kRestartItems, static_cast<int>(_countof(kRestartItems)),
    kRestartRows, static_cast<int>(_countof(kRestartRows)),
    kRestartHelp, static_cast<int>(_countof(kRestartHelp)),
    RsReadOptions, RsStart, nullptr, nullptr, nullptr, RsItemWhy, RsModuleState,
};
TmRegistrar g_restartRegistrar(kRestartModule);

}  // namespace trumenu
