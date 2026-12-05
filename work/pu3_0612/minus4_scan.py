"""PU3 (2026-12-06), read-only: every instruction in a code range of a 32-bit PE that reads the word in front of a
pointer (`[reg - 4]`, the count word of a serialized array), with the instructions before it - to see which arrays
of a script the engine counts at run time (question: does anything read the count word in front of a function's
code array, function entry +0x18?).

Usage (repo root): ../bin/pyt -t 110 work/pu3_0612/minus4_scan.py EXE FROM TO [--ctx N] --out OUT.txt
"""
import sys, os
import capstone
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import pe_callers as PE


def main(argv):
    ctx = 6
    if '--ctx' in argv:
        k = argv.index('--ctx'); ctx = int(argv[k + 1]); del argv[k:k + 2]
    k = argv.index('--out'); out = argv[k + 1]; del argv[k:k + 2]
    exe = open(argv[0], 'rb').read()
    lo, hi = int(argv[1], 16), int(argv[2], 16)
    base, secs = PE.sections(exe)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.skipdata = True
    L = []
    hits = 0
    for name, sva, rptr, size, ch in secs:
        if not (ch & 0x20000000) or hi <= sva or lo >= sva + size:
            continue
        a = max(lo, sva)
        ins = list(md.disasm(exe[rptr + a - sva:rptr + min(hi, sva + size) - sva], a))
        for i, x in enumerate(ins):
            if '- 4]' not in x.op_str:
                continue
            if 'esp' in x.op_str or 'ebp - 4]' in x.op_str:
                continue
            hits += 1
            L.append('-- hit %d' % hits)
            for y in ins[max(0, i - ctx):i + 3]:
                L.append('%s %08x  %s %s' % ('>' if y is x else ' ', y.address, y.mnemonic, y.op_str))
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(L) + '\n')
    print('%d instructions with [reg - 4] in %#x .. %#x -> %s' % (hits, lo, hi, os.path.basename(out)))


if __name__ == '__main__':
    main(sys.argv[1:])
