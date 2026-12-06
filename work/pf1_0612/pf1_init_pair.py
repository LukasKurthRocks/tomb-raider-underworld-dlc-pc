"""PF1 (2026-12-06): the init tree of one data member side by side - a PC (little-endian) script and an Xbox
(big-endian) script - word by word (path, PC word, Xbox word, Xbox as float, which byte order turns Xbox into PC),
read-only. Used for the uidebugtext (8:91) init blocks: PC generalbank 9 m1 against Xbox retail generalbank 10 m1 (the
PC's own layout) and the converted dlc_dungeon 23339 m2 against the Xbox file.

Usage (from the repository root):
  ../bin/pyt -t 110 work/pf1_0612/pf1_init_pair.py PC.drm PC_SID XBOX.drm XBOX_SID MEMBER_INDEX [MEMBER_INDEX_XBOX]
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW, drm_reloc as R, script_conv as SC
import script_init_from_pc as SI


def walk(path, sid, e):
    D = DW.read(open(path, 'rb').read(), e)
    s = next(x for x in D.sections if x.type == 8 and x.id == sid)
    r = R.parse(s.reloc, e); w = SC.Walk(s.data, r, e); w.run()
    return s.data, w, dict(r.internal)


def member_init(d, w, it, e, k):
    E = '>' if e == 'be' else '<'
    for nm, t, n, sz in w.arrays:
        if nm != 'members' or sz != 20: continue
        a = t + 20 * k
        tag, ut = struct.unpack_from(E + 'IH', d, a); name = struct.unpack_from(E + 'H', d, a + 14)[0]
        return name, ut, it.get(a + 16)
    return None, None, None


def order(x, p):
    return [q for q in SI.PERMS if SI.perm(x, q) == p]


def main(argv):
    pd, pw, pit = walk(argv[0], int(argv[1]), 'le')
    xd, xw, xit = walk(argv[2], int(argv[3]), 'be')
    kp = int(argv[4]); kx = int(argv[5]) if len(argv) > 5 else kp
    pn, put, pia = member_init(pd, pw, pit, 'le', kp)
    xn, xut, xia = member_init(xd, xw, xit, 'be', kx)
    print('PC m%d name %s ut %s init %s | Xbox m%d name %s ut %s init %s' % (
        kp, pn, put, hex(pia) if pia else None, kx, xn, xut, hex(xia) if xia else None))
    lp, lx = list(SI.leaves(pw, pit, pia)), list(SI.leaves(xw, xit, xia))
    if [p for p, _ in lp] != [p for p, _ in lx]: print('paths differ: %d / %d leaves' % (len(lp), len(lx)))
    xs = dict(lx); bad = 0
    for path, op in lp:
        ox = xs.get(path)
        if ox is None: print('  %-12s PC +%#06x %08x  (no Xbox leaf)' % (path, op, struct.unpack_from('<I', pd, op)[0])); continue
        p, x = bytes(pd[op:op + 4]), bytes(xd[ox:ox + 4])
        orders = order(x, p); fx = struct.unpack('>f', x)[0]
        raw = 'raw' in orders or 's32' in orders and x == p[::-1]
        if not orders: bad += 1
        print('  %-12s PC +%#06x %08x | Xbox +%#06x %08x (f %-10.4g) | %s%s' % (
            str(path), op, struct.unpack('<I', p)[0], ox, struct.unpack('>I', x)[0], fx,
            ','.join(orders) or 'NO byte order (value changed)', '' if 's32' in orders or not orders else '  <- not u32'))
    print('%d leaves, %d with a value change beyond byte order' % (len(lp), bad))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
