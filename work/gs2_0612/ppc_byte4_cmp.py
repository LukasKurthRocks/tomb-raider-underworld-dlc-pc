"""Places that read a byte at +4 of some record and compare it with a given number soon after (read-only, GS2
2026-12-06). The weapon type is the byte at +4 of the weapon component (query 0x36), so a new weapon type shows up as
additional compares of this shape in the title update.

Usage (repo root): ../bin/pyt -t 100 work/gs2_0612/ppc_byte4_cmp.py IMAGE.bin IMM[,IMM..] --out OUT.txt [--within 8]
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import ppc_xrefs as X


def main(argv):
    out = None; within = 8
    if '--out' in argv: k = argv.index('--out'); out = argv[k + 1]; del argv[k:k + 2]
    if '--within' in argv: k = argv.index('--within'); within = int(argv[k + 1]); del argv[k:k + 2]
    imms = [int(x, 0) for x in argv[1].split(',')]
    d, secs = X.load(argv[0]); funcs = X.pdata(d, secs)
    L = []; cnt = dict((i, 0) for i in imms); fset = dict((i, set()) for i in imms)
    for cs, ce in X.code_ranges(secs):
        blob = d[cs - X.BASE:ce - X.BASE]
        ws = struct.unpack('>%dI' % (len(blob) // 4), blob[:len(blob) // 4 * 4])
        for n, w in enumerate(ws):
            if w >> 26 != 34 or (w & 0xffff) != 4: continue
            for k in range(1, within + 1):
                if n + k >= len(ws): break
                v = ws[n + k]
                if v == 0x4e800020: break
                if v >> 26 in (10, 11) and (v & 0xffff) in cnt:
                    a = cs + 4 * n; f = X.func_of(funcs, a); imm = v & 0xffff
                    cnt[imm] += 1; fset[imm].add(f[0] if f else 0)
                    L.append('imm %d  read 0x%08x  cmp 0x%08x  func %s' % (
                        imm, a, a + 4 * k, ('0x%08x' % f[0]) if f else 'leaf/unknown'))
    S = ['imm %d: %d places in %d functions' % (i, cnt[i], len(fset[i])) for i in imms]
    text = '\n'.join(L + S) + '\n'
    if out: open(out, 'w', encoding='utf-8').write(text); print('\n'.join(S) + '\n-> ' + out)
    else: sys.stdout.write(text)


if __name__ == '__main__':
    main(sys.argv[1:])
