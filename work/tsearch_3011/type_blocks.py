"""tsearch_3011 (read-only): the markup-type tuning blocks of the player data block P, PC file against the Xbox
original. The target search reads the block through PC 0x5d5930 / TU 0x8229ed50 (P = [[gt+0xc]+0x50]):
  TU: type 21 -> [P+0x5c0], type 22 -> [P+0x5c0]+0xa0, type 23 -> [P+0x5c0]+0x140, else flag switch [P+0x584..0x5bc]
  PC: type 21 -> [P+0x5c0], every other type -> flag switch 0x5d57a0 ([P+0x584] default, [P+0x590..0x5bc] by flag)
Prints the pointer slots P+0x580..0x5c4 and the words of every block they point to (Xbox BE / PC LE side by side).

Usage (from the repository root):
  ../bin/pyt -t 300 work/tsearch_3011/type_blocks.py PC.drm XBOX_NAME_OR_FILE [BLOCK_LEN_HEX]
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import player_block_fix as PB
import drm_write as DW
import drm_reloc as R
from drm import cdrm_decode

ORDER = ('tu', 'pack11', 'pack10', 'xbase2', 'xbase', 'pack1', 'pack2', 'pack20')
SLOTS = list(range(0x580, 0x5c8, 4))


def raw_drm(data, e):
    try:
        return cdrm_decode(data, e)
    except Exception:
        return data


def load_xbox(spec):
    if os.path.isfile(spec):
        return DW.read(raw_drm(open(spec, 'rb').read(), 'be'), 'be'), spec
    import locals as LC
    from archive import Archive
    from names import crc
    n = spec if spec.endswith('.drm') else spec + '.drm'
    for src in ORDER:
        path, e, pre = LC.SRC[src]
        if e != 'be' or not os.path.exists(path): continue
        A = Archive(path, e)
        r = [x for x in A.find(crc(pre + chr(92) + n)) if x['spec'] == 0xffffffff]
        if r: return DW.read(raw_drm(A.read(r[0]), 'be'), 'be'), src
    raise SystemExit('not in the Xbox archives: ' + n)


def side(D, e):
    b = PB.block(D, e)
    if b is None: raise SystemExit('no player block')
    k, t, _ = b
    s = D.sections[k]
    return bytes(s.data), dict(R.parse(bytes(s.reloc), e).internal), t, k, s.id


def fmt(raw, f):
    v = struct.unpack(f + 'f', raw)[0]
    u = struct.unpack(f + 'I', raw)[0]
    return ('%.6g' % v) if 1e-4 < abs(v) < 1e7 else '0x%x' % u


def main(argv):
    pc_path, xname = argv[0], argv[1]
    ln = int(argv[2], 16) if len(argv) > 2 else 0x1e0
    P = DW.read(raw_drm(open(pc_path, 'rb').read(), 'le'), 'le')
    X, src = load_xbox(xname)
    pd, pit, pt, pk, pid = side(P, 'le')
    xd, xit, xt, xk, xid = side(X, 'be')
    print('PC  section %d (DTP %d) P at +0x%x | Xbox (%s) section %d (DTP %d) P at +0x%x' % (pk, pid, pt, src, xk, xid, xt))
    bad = 0
    targets = []
    for o in SLOTS:
        pp, xp = pit.get(pt + o), xit.get(xt + o)
        print('  P+0x%03x  PC -> %s  Xbox -> %s' % (o, hex(pp - pt) if pp is not None else '-',
                                                  hex(xp - xt) if xp is not None else '-'))
        if pp is not None and xp is not None: targets.append((o, pp, xp))
    seen = set()
    for o, pp, xp in targets:
        if (pp, xp) in seen: continue
        seen.add((pp, xp))
        print('== block of P+0x%03x: PC P+0x%x / Xbox P+0x%x' % (o, pp - pt, xp - xt))
        for q in range(0, ln, 4):
            if pp + q + 4 > len(pd) or xp + q + 4 > len(xd): break
            pw, xw = pd[pp + q:pp + q + 4], xd[xp + q:xp + q + 4]
            ok = (pw == xw[::-1]) or ((pp + q) in pit and (xp + q) in xit)
            pair = (not ok) and (pw == xw[1::-1] + xw[:1:-1] or pw == xw)  # two u16 (TU lhz, +0x80) / bytes (+0x8c)
            tag = '' if ok else ('   (u16 pair / bytes)' if pair else '   <-- DIFF')
            if not ok and not pair: bad += 1
            print('  +0x%03x  Xbox %-12s PC %-12s%s' % (q, fmt(xw, '>'), fmt(pw, '<'), tag))
    # probe list of 0x728650 (only with byte +0x8c != 0 and jump record X+0x2c & 0x40): +0x90 -> entries of 0x14 B,
    # count +0x94; the vein blocks [P+0x5c0]+0xa0 / +0x140 of the TU path carry +0x8c = 0
    for o, pp, xp in targets:
        if pd[pp + 0x8c] == 0: continue
        lp, lx = pit.get(pp + 0x90), xit.get(xp + 0x90)
        cnt = struct.unpack_from('<i', pd, pp + 0x94)[0]
        print('== probe list of P+0x%03x block (+0x8c %d, count %d): PC P+%s / Xbox P+%s' % (
            o, pd[pp + 0x8c], cnt, hex(lp - pt) if lp else '-', hex(lx - xt) if lx else '-'))
        if lp is None or lx is None: continue
        for j in range(min(cnt, 32)):
            pw = [pd[lp + 0x14 * j + q:lp + 0x14 * j + q + 4] for q in range(0, 0x14, 4)]
            xw = [xd[lx + 0x14 * j + q:lx + 0x14 * j + q + 4] for q in range(0, 0x14, 4)]
            diff = sum(1 for a, b in zip(pw, xw) if a != b[::-1] and a != b[1::-1] + b[:1:-1] and a != b)
            bad += diff
            print('  #%2d  PC %s | Xbox %s%s' % (j, ' '.join(fmt(w, '<') for w in pw), ' '.join(fmt(w, '>') for w in xw),
                                                '   <-- DIFF' if diff else ''))
        break
    print('words different: %d' % bad)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
