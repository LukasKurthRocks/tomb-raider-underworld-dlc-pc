"""Weapon type byte users in an Xbox 360 image (read-only, GS2 2026-12-06).

Every place that asks an instance for query 0x36 (li r4,54 followed by an indirect or direct call within a few
words) and then reads the byte at +4 of the answer (the weapon type). For each place: the function (.pdata), the
byte read and every compare-immediate in the words after it. Raw list to --out, summary to the console.

Usage (repo root): ../bin/pyt -t 100 work/gs2_0612/ppc_wtype_sites.py IMAGE.bin --out OUT.txt [--after 14]
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import ppc_xrefs as X


def word(d, a):
    return struct.unpack_from('>I', d, a - X.BASE)[0]


def main(argv):
    out = None; after = 14
    if '--out' in argv: k = argv.index('--out'); out = argv[k + 1]; del argv[k:k + 2]
    if '--after' in argv: k = argv.index('--after'); after = int(argv[k + 1]); del argv[k:k + 2]
    d, secs = X.load(argv[0]); funcs = X.pdata(d, secs)
    L = []; nq = 0; nb = 0; consts = {}
    for cs, ce in X.code_ranges(secs):
        for a in range(cs, ce - 4 * (after + 8), 4):
            if word(d, a) != 0x38800036: continue
            call = None
            for k in range(1, 5):
                w = word(d, a + 4 * k)
                if w == 0x4e800421 or (w >> 26 == 18 and w & 1): call = a + 4 * k; break
            if call is None: continue
            nq += 1
            rd = None
            for k in range(1, 9):
                w = word(d, call + 4 * k)
                if w >> 26 == 34 and (w & 0xffff) == 4: rd = call + 4 * k; break
                if w == 0x4e800020 or w == 0x38800036: break
            if rd is None: continue
            nb += 1
            f = X.func_of(funcs, a)
            cm = []
            for k in range(1, after + 1):
                w = word(d, rd + 4 * k)
                if w >> 26 in (10, 11):
                    imm = w & 0xffff
                    cm.append('%s %d @0x%08x' % ('cmplwi' if w >> 26 == 10 else 'cmpwi', imm, rd + 4 * k))
                if w == 0x4e800020: break
            key = ','.join(c.split(' @')[0] for c in cm)
            consts[key] = consts.get(key, 0) + 1
            L.append('query 0x%08x  byte read 0x%08x  func %s  %s' % (
                a, rd, ('0x%08x' % f[0]) if f else 'leaf/unknown', '; '.join(cm) or 'no compare'))
    L.append('%d query-0x36 call places, %d read the byte at +4' % (nq, nb))
    for key in sorted(consts): L.append('  compares [%s]: %d places' % (key, consts[key]))
    text = '\n'.join(L) + '\n'
    if out:
        open(out, 'w', encoding='utf-8').write(text)
        print('\n'.join(L[-1 - len(consts):]) + '\n-> ' + out)
    else: sys.stdout.write(text)


if __name__ == '__main__':
    main(sys.argv[1:])
