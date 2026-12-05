"""PU3 (2026-12-06), read-only: which script sections of ONE DRM refer to given function entries of a native type
script (external relocations into (8:SID) at the given offsets), with the words in front of each site (the pushed
arguments). Used for the PC-only `uiscreen` functions the PC loading-screen script calls: who else calls them and
with which values.

Usage (repo root):
  ../bin/pyt -t 110 work/pu3_0612/refs_in_drm.py SOURCE SID OFF[,OFF..] --out OUT.txt [--words N]
  SOURCE as tools/script_func_list.sections (a PC DRM file, pc:NAME.drm, xtu:NAME.drm ...)
The list goes to OUT.txt (raw data, outside the repository); stdout carries the counts per offset and caller.
"""
import sys, os, struct, collections
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_reloc as R
import script_func_list as FL


def main(argv):
    nw = 10
    if '--words' in argv:
        i = argv.index('--words'); nw = int(argv[i + 1]); del argv[i:i + 2]
    i = argv.index('--out'); outp = argv[i + 1]; del argv[i:i + 2]
    src, sid = argv[0], int(argv[1])
    offs = set(int(x, 16) for x in argv[2].split(','))
    S, e = FL.sections(src)
    E = '>' if e == 'be' else '<'
    L = []
    cnt = collections.Counter()
    for ty, cid, d, rl in S:
        if ty != 8 or not d:
            continue
        rel = R.parse(rl, e)
        for si, so, do in rel.external:
            if S[si][0] != 8 or S[si][1] != sid or do not in offs:
                continue
            cnt[(do, cid)] += 1
            ws = [struct.unpack_from(E + 'I', d, o)[0] for o in range(max(0, so - 4 * nw), so, 4)]
            L.append('target +%#x caller 8:%d site +%#x  before: %s' % (do, cid, so, ' '.join('%08x' % w for w in ws)))
    for (do, cid), n in sorted(cnt.items()):
        print('target +%#x: caller script %d x%d' % (do, cid, n))
    print('%d sites' % len(L))
    os.makedirs(os.path.dirname(os.path.abspath(outp)), exist_ok=True)
    with open(outp, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(L) + '\n')


if __name__ == '__main__':
    main(sys.argv[1:])
