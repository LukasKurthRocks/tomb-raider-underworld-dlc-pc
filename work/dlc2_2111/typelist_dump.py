"""Read-only: every u8 markup-type list of the jump-mode filters of one player DTP (walk of
tools/typelist_mask_order_fix.typelists) with the types the PC reads, the Xbox types and every referencing mode
(upstream B272 / B273, 2026-11-21).

Usage (from the repository root):
  ../bin/pyt -t 600 work/dlc2_2111/typelist_dump.py PC.drm XBOX.drm SID
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW
import typelist_mask_order_fix as T


def sec(path, e, sid):
    D = DW.read(open(path, 'rb').read(), e)
    return next(s for s in D.sections if s.type == 7 and s.id == sid)


def flags(s, e):
    """{ref text: flag dword hex} - F+8 for the profile list, E+0x14 for an entry list (raw 4 bytes)"""
    import struct
    import drm_reloc as R
    E = '>' if e == 'be' else '<'
    d = bytes(s.data); it = dict(R.parse(bytes(s.reloc), e).internal)
    u = lambda o: struct.unpack_from(E + 'I', d, o)[0]
    t = it[0xc8]; n = u(t + 0xde4); arr = it[t + 0xde8]; out = {}
    for j in range(n):
        rid = u(arr + 8 * j); X = it.get(arr + 8 * j + 4)
        if X is None: continue
        for fo in (0x94, 0x9c):
            F = it.get(X + fo)
            if F is None: continue
            out['mode %d X+0x%x F+0x10' % (rid, fo)] = d[F + 8:F + 12].hex()
            ea = it.get(F + 0x18)
            if ea is None: continue
            for i in range(u(F + 0x14)):
                Ei = it.get(ea + 4 * i)
                if Ei is None: continue
                for lo in (0x1c, 0x24):
                    out['mode %d X+0x%x entry %d +0x%x' % (rid, fo, i, lo)] = d[Ei + 0x14:Ei + 0x18].hex()
    return out


def main(argv):
    sid = int(argv[2])
    a = sec(argv[0], 'le', sid); b = sec(argv[1], 'be', sid)
    fa = flags(a, 'le'); fb = flags(b, 'be')
    A = T.typelists(a.data, a.reloc, 'le'); B = T.typelists(b.data, b.reloc, 'be')
    print('lists PC %d, Xbox %d' % (len(A), len(B)))
    bad = 0
    for (p, c, refs), (q, cx, _) in zip(A, B):
        tp = list(a.data[p:p + c]); tx = list(b.data[q:q + cx])
        flag = 'ok' if tp == tx else 'WRONG'
        bad += flag != 'ok'
        miss = sorted(set(tx) - set(tp))
        print('+0x%05x n=%-2d %-5s PC %s | Xbox %s%s' % (p, c, flag, tp, tx, ' | PC lacks %s' % miss if miss else ''))
        for r in refs:
            print('      %s  flags PC %s Xbox %s' % (r, fa.get(r), fb.get(r)))
    print('wrong lists: %d' % bad)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
