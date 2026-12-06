"""Short disassembly windows around given addresses of an Xbox 360 image (read-only, GS2 2026-12-06).

Usage (repo root): ../bin/pyt -t 100 work/gs2_0612/ppc_win.py IMAGE.bin ADDR[,ADDR..] [--before 5] [--after 4] [--out OUT.txt]
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import ppc_xrefs as X


def text(d, a):
    w = struct.unpack_from('>I', d, a - X.BASE)[0]
    t = X.decode(d, a)
    if w >> 26 == 10: t = 'cmplwi cr%d,r%d,%d' % ((w >> 23) & 7, (w >> 16) & 31, w & 0xffff)
    if w == 0x4e800421: t = 'bctrl'
    if w == 0x4e800420: t = 'bctr'
    return '0x%08x  %08x  %s' % (a, w, t)


def main(argv):
    def opt(n, dflt):
        if n in argv:
            k = argv.index(n); v = argv[k + 1]; del argv[k:k + 2]; return v
        return dflt
    before = int(opt('--before', '5')); after = int(opt('--after', '4')); out = opt('--out', None)
    d, secs = X.load(argv[0]); funcs = X.pdata(d, secs)
    L = []
    for s in argv[1].split(','):
        a = int(s, 16); f = X.func_of(funcs, a)
        L.append('== 0x%08x  func %s' % (a, ('0x%08x..0x%08x' % f) if f else 'leaf/unknown'))
        for k in range(-before, after + 1):
            L.append(('-> ' if k == 0 else '   ') + text(d, a + 4 * k))
    t = '\n'.join(L) + '\n'
    if out: open(out, 'w', encoding='utf-8').write(t); print('%d windows -> %s' % (len(argv[1].split(',')), out))
    else: sys.stdout.write(t)


if __name__ == '__main__':
    main(sys.argv[1:])
