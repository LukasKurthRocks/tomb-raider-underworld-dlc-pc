"""DP1 (2026-12-06), helper: decode an MSVC two-level switch of tru.exe (`movzx eax, byte [eax + BYTES]; jmp [eax*4 +
TABLE]`) and print which case values reach each target (read-only). Example: PlayerSM::DefaultMessageHandler
0x71f1d0 (`sub eax, 4; cmp eax, 0xfa` -> BIAS 4, COUNT 0xfb, BYTES 0x71fd20, TABLE 0x71fcc4).
Finding: workspace docs/Befund-DP1-0612.md.

Usage (repo root): ../bin/pyt -t 110 work/dp1_0612/switch_cases.py EXE TABLE BYTES BIAS COUNT [--target VA[,VA..]]
"""
import sys, os, struct, collections
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import pe_callers as PE


def off_of(secs, a):
    for _, sva, rptr, size, _ in secs:
        if sva <= a < sva + size: return rptr + a - sva
    return -1


def main(argv):
    targets = None
    if '--target' in argv:
        k = argv.index('--target'); targets = set(int(x, 16) for x in argv[k + 1].split(',')); del argv[k:k + 2]
    exe = open(argv[0], 'rb').read()
    base, secs = PE.sections(exe)
    table, bytes_va, bias, count = int(argv[1], 16), int(argv[2], 16), int(argv[3], 0), int(argv[4], 0)
    idx = exe[off_of(secs, bytes_va):off_of(secs, bytes_va) + count]
    n = max(idx) + 1
    tgt = struct.unpack_from('<%dI' % n, exe, off_of(secs, table))
    per = collections.defaultdict(list)
    for k, b in enumerate(idx): per[tgt[b]].append(k + bias)
    for t in sorted(per):
        if targets and t not in targets: continue
        print('0x%08x  cases %s' % (t, ' '.join('0x%x' % v for v in per[t])))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
