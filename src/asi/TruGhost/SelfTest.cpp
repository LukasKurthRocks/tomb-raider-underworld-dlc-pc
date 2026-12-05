// SelfTest.exe - offline self test of TruGhost.asi (no game, no network): loads the built plugin from the given path
// (with the TruGhost.ini next to it at Enabled=0 its DllMain starts nothing), runs TruGhostSelfTest (protocol,
// receiver rules, interpolation) and, with a second argument, feeds every packet of the vector file written by
// `tools/ghost_net.py vectors --out FILE` to TruGhostValidate and compares the verdict with the Python reference.
// With the third argument "net" it also runs TruGhostNetSelfTest: the plugin's real socket thread on a free port of
// 127.0.0.1 against a peer socket and a stranger socket of this process (about one second, loopback only).
// Build (x86): cl /nologo /O2 /MT /W4 SelfTest.cpp /Fe<out>\SelfTest.exe
// Run: SelfTest.exe <out>\TruGhost.asi [vectors file] [net]
// Exit code: 0 all passed, 1 failures, 2 load / export / file error.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int(__cdecl *SelfTestFn)(char *report, int size, int *checks);
typedef int(__cdecl *ValidateFn)(const unsigned char *data, int length, unsigned long room);

int main(int argc, char **argv) {
    if (argc < 2) {
        printf("usage: SelfTest.exe <path to TruGhost.asi> [vectors file]\n");
        return 2;
    }
    HMODULE plugin = LoadLibraryA(argv[1]);
    if (!plugin) {
        printf("LoadLibrary %s failed (%lu)\n", argv[1], GetLastError());
        return 2;
    }
    SelfTestFn test = reinterpret_cast<SelfTestFn>(GetProcAddress(plugin, "TruGhostSelfTest"));
    ValidateFn validate = reinterpret_cast<ValidateFn>(GetProcAddress(plugin, "TruGhostValidate"));
    if (!test || !validate) {
        printf("export TruGhostSelfTest / TruGhostValidate not found\n");
        return 2;
    }
    static char report[8192];
    int checks = 0;
    int failed = test(report, sizeof(report), &checks);
    fputs(report, stdout);
    printf("plugin self test: %d checks, %d failed\n", checks, failed);
    int vectors = 0, wrong = 0;
    if (argc >= 3) {
        FILE *f = nullptr;
        if (fopen_s(&f, argv[2], "r") != 0 || !f) {
            printf("cannot read %s\n", argv[2]);
            return 2;
        }
        static char line[8192];
        while (fgets(line, sizeof(line), f)) {
            if (line[0] == '#' || line[0] == '\n') continue;
            int expected = 0;
            unsigned long room = 0;
            char name[64], hex[6000];
            if (sscanf_s(line, "%d %63s %lx %5999s", &expected, name, static_cast<unsigned>(sizeof(name)), &room, hex,
                         static_cast<unsigned>(sizeof(hex))) != 4) {
                printf("bad vector line: %s", line);
                ++wrong;
                continue;
            }
            static unsigned char data[3000];
            int length = 0;
            if (strcmp(hex, "-") != 0) {
                for (const char *p = hex; p[0] && p[1] && length < static_cast<int>(sizeof(data)); p += 2) {
                    const char pair[3] = {p[0], p[1], 0};
                    data[length++] = static_cast<unsigned char>(strtoul(pair, nullptr, 16));
                }
            }
            const int got = validate(data, length, room);
            ++vectors;
            if (got != expected) {
                ++wrong;
                printf("FAIL vector %s: expected %d, plugin says %d\n", name, expected, got);
            }
        }
        fclose(f);
        printf("vectors: %d packets, %d verdicts differ from tools/ghost_net.py\n", vectors, wrong);
        if (!vectors) wrong = 1;
    }
    if (argc >= 4 && strcmp(argv[3], "net") == 0) {   // the real socket code, 127.0.0.1 only, about one second
        SelfTestFn net = reinterpret_cast<SelfTestFn>(GetProcAddress(plugin, "TruGhostNetSelfTest"));
        if (!net) {
            printf("export TruGhostNetSelfTest not found\n");
            return 2;
        }
        int netChecks = 0;
        const int netFailed = net(report, sizeof(report), &netChecks);
        fputs(report, stdout);
        printf("socket test on 127.0.0.1: %d checks, %d failed\n", netChecks, netFailed);
        if (netFailed || !netChecks) wrong = 1;
    }
    return failed == 0 && wrong == 0 ? 0 : 1;
}
