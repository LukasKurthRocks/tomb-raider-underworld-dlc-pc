// TruMenu module "Restart" (0.23.55, RS3; from the static draft work/rs2_0712/TruMenu_Restart.cpp, finding RS2).
// Module format: TruMenu_Module.h. Owner idea: next to the switches that only take effect at the next game start, a row
// that restarts the game. Only on a press by the owner, never automatic: not over TruLink / cmd.run, not in a shortcut,
// not in the ring (the core refuses restart.now there as it refuses game.quit's paths).
//
// Sub-module Direct (the only one so far; RS2's sub-module Pending - "n switches wait for a restart" - is not built, it
// needs the start values of every restart row in the core):
//   restart.now arms itself (10 s); a second press 0.3 .. 10 s later
//     0. refuses while the save system writes or a level change / level start / save.load runs (ExitBusyWhy, the guards
//        of game.quit over TruLink) - the arming stays, press again when it is done,
//     1. copies every save into TruMenu.saves (save.backup before_restart, [Restart] BackupSaves = 1),
//     2. asks the guards again (the copy takes time), then starts tru.exe again SUSPENDED: same exe (GetModuleFileNameW),
//        same command line (GetCommandLineW - keeps launch options such as /affinity), the exe's folder as working
//        folder, the inherited environment plus the marker TRUMENU_RESTART_WAIT = "<old pid> <old creation time hex>
//        <wait ms>",
//     3. flushes TruMenu's files as game.quit does (ExitFlush), resumes the new main thread, TerminateProcess(self,
//        0x5253).
// The new process: TruMenu.asi loads before WinMain (ENGINE "Start-up order / ASI load": the ASI loader loads the
// plugins at the first GetStartupInfoA call); a static object of this file waits there until the old process is gone,
// so WinMain's single-instance test (CreateMutexW 0x479e47; ERROR_ALREADY_EXISTS -> WinMain returns 1, ENGINE "tru.exe's
// own exits") meets no old instance. A wait that runs out leaves the decision to that test: the new process ends itself.
// tru.exe imports no Steam API (tools/pe_imports.py on the installed exe, 2026-12-07) - a direct start needs no Steam.
// Lost by a restart: in a level the progress since the last autosave / checkpoint; game settings changed only in the
// game's own menu (the game writes them on its normal exit only, as with game.quit).
#include "TruMenu_Module.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

namespace trumenu {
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
    wchar_t text[96];
    if (swprintf_s(text, _countof(text), L"%lu %llx %lu", GetCurrentProcessId(), RsCreationTime(GetCurrentProcess()),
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
    const bool ok = ItemRunNow("save.backup", "before_restart", answer, sizeof(answer));
    Log(ok ? 1 : 0, "[Restart] save.backup before_restart: %s%s", ok ? "" : "err ", answer);
}
void RsRefuse(const char *why, char *o, size_t n) {
    Out(o, n, "%s", why);
    Log(0, "[Restart] refused: %s", why);
    Out(g_rsLast, sizeof(g_rsLast), "refused: %s", why);
}
// the second press: guards, backup, guards again, new process, flush, resume it, end this one; returns only when
// something failed or the guards refused (the game keeps running)
void RsRestartNow(const char *by, char *o, size_t n) {
    char why[200] = "";
    if (ExitBusyWhy(why, sizeof(why))[0]) {      // still armed: the owner presses again once the save / load is done
        char text[240];
        Out(text, sizeof(text), "%s - still armed, press again when it is done", why);
        RsRefuse(text, o, n);
        return;
    }
    InterlockedExchange(&g_rsArmedAt, 0);
    Log(0, "[Restart] confirmed by the owner (%s) - %s", by, InLevel() ? "in a level: progress since the last save is "
        "lost" : "not in a level");
    RsBackupSaves();
    if (ExitBusyWhy(why, sizeof(why))[0]) {      // a checkpoint may have started a save during the copy
        RsRefuse(why, o, n);
        return;
    }
    PROCESS_INFORMATION pi = {};
    char err[200] = "";
    if (!RsStartSuspended(&pi, err, sizeof(err))) {
        RsRefuse(err, o, n);
        return;
    }
    Log(0, "[Restart] this process (pid %lu) ends now - TerminateProcess exit code 0x%x after the flush; the new one "
        "(pid %lu) waits for it before WinMain", GetCurrentProcessId(), kRsExitCode, pi.dwProcessId);
    ExitFlush("restart.now");
    if (ResumeThread(pi.hThread) == static_cast<DWORD>(-1)) {
        const DWORD error = GetLastError();
        TerminateProcess(pi.hProcess, kRsExitCode);   // never leave a suspended second tru.exe behind
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        Out(err, sizeof(err), "ResumeThread failed (%lu) - the new process was ended, the game keeps running", error);
        RsRefuse(err, o, n);
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    TerminateProcess(GetCurrentProcess(), kRsExitCode);   // does not return on success
    const DWORD error = GetLastError();
    Out(err, sizeof(err), "TerminateProcess failed (%lu) - the new process waits up to %ld s, then the game's "
        "single-instance test ends it", error, static_cast<LONG>(g_rsWaitMs) / 1000);
    RsRefuse(err, o, n);
}

// ---- items ----
bool RsArmed(DWORD *leftMs) {
    const DWORD at = static_cast<DWORD>(g_rsArmedAt), age = GetTickCount() - at;
    const bool armed = at != 0 && age <= kRsWindowMs;
    if (leftMs) *leftMs = armed ? kRsWindowMs - age : 0;
    return armed;
}
// what a restart costs now: the main menu loses nothing, a level loses the progress since the last save. parts = with
// the autosave files' times (save.parts reads the save folder: only on a press, never in the per-frame value column)
void RsLossText(char *o, size_t n, bool parts) {
    const bool de = g_qbLang == 0;
    if (!InLevel()) { Out(o, n, de ? "kein Level: nichts geht verloren" : "no level: nothing is lost"); return; }
    const char *text = de ? "im Level: Stand seit dem letzten Speichern geht verloren"
                          : "in a level: progress since the last save is lost";
    char saves[480] = "";
    if (!parts || !ItemValueText("save.parts", saves, sizeof(saves))) { Out(o, n, "%s", text); return; }
    Out(o, n, "%s (%s)", text, saves);
}
void ValRestartNow(char *o, size_t n) {
    const bool de = g_qbLang == 0;
    DWORD left = 0;
    if (RsArmed(&left)) {
        Out(o, n, de ? "SCHARF - noch %lu s: nochmal = Neustart" : "ARMED - %lu s left: again = restart", (left + 999) / 1000);
        return;
    }
    char why[200] = "";
    if (ExitBusyWhy(why, sizeof(why))[0]) { Out(o, n, de ? "jetzt nicht: %s" : "not now: %s", why); return; }
    RsLossText(o, n, false);
}
bool RunRestartNow(const char *, char *o, size_t n) {
    const DWORD now = GetTickCount(), at = static_cast<DWORD>(g_rsArmedAt), age = now - at;
    if (!at || age > kRsWindowMs) {
        InterlockedExchange(&g_rsArmedAt, static_cast<LONG>(now ? now : 1));
        char loss[600];
        RsLossText(loss, sizeof(loss), true);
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
    RsRestartNow("second press", o, n);       // returns only when the restart was refused or failed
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
void RsModuleState(char *o, size_t n) {
    char state[240];
    ValRestartState(state, sizeof(state));
    Out(o, n, "Direct: %s", state);
}

}  // namespace

// ---- the tables (spliced into the core's tables at the marker rows; tools/trumenu_sources.py) ----
const OptDef kRestartOpts[] = {   TRUMENU_MODULE_TABLE(Restart, OPTS)
    {"Restart", "BackupSaves", "1", "0.23.55 (RS3, restart.backup, module Restart): 1 = before a restart TruMenu copies "
                                    "every save into\nTruMenu.saves\\<time>_before_restart (save.backup); 0 = no copy"},
    {"Restart", "WaitMs", "30000", "0.23.55 (RS3, module Restart): how long the new tru.exe waits for the old one before "
                                   "WinMain (1000 .. 120000 ms;\npassed with the restart, so the old process's value "
                                   "counts); runs it out, the game's single-instance test ends the new one"},
};
const Item kRestartItems[] = {   TRUMENU_MODULE_TABLE(Restart, ITEMS)
    {"restart.now", "action", "0.23.55 (RS3): restart the game - run twice within 10 s (owner only, never over TruLink, a "
                              "shortcut or the ring; refused while a save is written or a level loads): save.backup, "
                              "tru.exe again with the same command line, this process ends (exit code 0x5253)", false,
     ValRestartNow, RunRestartNow},
    {"restart.state", "info", "0.23.55 (RS3): how this process started (normal / after a restart, the wait), backup, wait, "
                              "the last restart attempt", false, ValRestartState, nullptr},
    {"restart.backup", "bool", "0.23.55 (RS3) [Restart] BackupSaves: 1 = save.backup before every restart", false,
     ValRestartBackup, RunRestartBackup},
};
const QbRow kRestartRows[] = {   TRUMENU_MODULE_TABLE(Restart, ROWS)
    {"Spiel jetzt neu starten (2x)", "Restart game now (2x)", "restart.now", "", kQbAction, -1, kQcNone, 0, kQbWhite, 0},
};
const QbHelp kRestartHelp[] = {   TRUMENU_MODULE_TABLE(Restart, HELP)
    {"restart.now", "*", "2x: Neustart; Stand seit dem Speichern geht verloren|Twice: restart; progress since the last save "
                         "is lost"},
};
const TmSub kRestartSubs[] = {
    {"Direct", "Direkt: tru.exe neu, wartet auf den alten Prozess", "Direct: tru.exe again, waits for the old process"},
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
