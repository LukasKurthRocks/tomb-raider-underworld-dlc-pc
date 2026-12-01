"""exe_0112: disassemble the upstream B270 code behind selected hooks next to the Steamless original, for the
comparison with our in-place TU translations (K13a getter 0x5d5930, K13b 0x759a90, segment step 0x6fe790).
Output: a text file (--out, local results only: holds game code listings).

Usage (from the repository root):
  ../bin/pyt -t 120 work/exe_0112/cmp_upstream.py STEAMLESS_EXE B270_EXE --out OUT.txt
"""
import argparse
import os
import sys

import capstone

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO, 'tools'))
import exe_patches as X  # noqa: E402

# (title, va, length) listed in both exes; then the upstream targets (va, length) listed in B270 only
SPOTS = [
    ('K13a getter 0x5d5930', 0x5d5930, 0x40, [(0x123f520, 0x50)]),
    ('K13b tuning 0x759a90 tail', 0x759b00, 0xa0, [(0x123f74f, 0x40)]),
    ('segment step 0x6fe790', 0x6fe790, 0x50, [(0x123f586, 0x40)]),
]


def listing(pe, va, length, out):
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    code = pe.read(va, length)
    if code is None:
        out.append('    (not mapped)')
        return
    for ins in md.disasm(code, va):
        out.append('    %08x  %-22s %s %s' % (ins.address, ins.bytes.hex(), ins.mnemonic, ins.op_str))


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument('steamless')
    ap.add_argument('b270')
    ap.add_argument('--out', required=True)
    a = ap.parse_args(argv)
    old, new = X.Pe(open(a.steamless, 'rb').read()), X.Pe(open(a.b270, 'rb').read())
    out = []
    for title, va, length, targets in SPOTS:
        out.append('== %s' % title)
        out.append('  Steamless:')
        listing(old, va, length, out)
        out.append('  B270:')
        listing(new, va, length, out)
        for tva, tlen in targets:
            out.append('  B270 target 0x%x:' % tva)
            listing(new, tva, tlen, out)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out, 'w', encoding='utf-8', newline='\n') as handle:
        handle.write('\n'.join(out) + '\n')
    print('%d spots listed -> %s' % (len(SPOTS), a.out))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
