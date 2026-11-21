"""Read-only: for every TerrainGroup of a unit DRM pair (PC / Xbox) print the group's own +0x2c / +0x2e words and the
words +0x20 / +0x24 / +0x28 of the data block its +0x30 points at (upstream B275, machine_room terrain group mask,
2026-11-21). PC words are printed as little-endian values, Xbox words as big-endian values; 'raw' marks a PC word
whose bytes equal the Xbox bytes (copied, not swapped).

Usage (from the repository root):
  ../bin/pyt -t 600 work/dlc2_2111/tgroup_words.py PC.drm XBOX.drm
"""
import sys, os, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tgroup as TG
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW


def groups(path, e):
    f = '>' if e == 'be' else '<'
    D = DW.read(open(path, 'rb').read(), e)
    p0 = TG.ptrs(D, e, 0)
    tk, T = p0[0]
    pt = TG.ptrs(D, e, tk); d = bytes(D.sections[tk].data)
    n = struct.unpack_from(f + 'I', d, T + 8)[0]
    gk, G = pt[T + 0xc]
    pg = TG.ptrs(D, e, gk); dg = bytes(D.sections[gk].data)
    out = []
    for g in range(n):
        a = G + 0x50 * g
        if a + 0x30 not in pg:
            out.append((g, None, None, None)); continue
        k, t = pg[a + 0x30]
        dd = bytes(D.sections[k].data)
        out.append((g, dg[a + 0x2c:a + 0x30], t, [dd[t + o:t + o + 4] for o in (0x20, 0x24, 0x28)]))
    return out


def main(argv):
    A = groups(argv[0], 'le'); B = groups(argv[1], 'be')
    for (g, ga, ta, wa), (_, gb, tb, wb) in zip(A, B):
        if wa is None or wb is None:
            print('group %2d: no data block' % g); continue
        row = []
        for o, x, y in zip((0x20, 0x24, 0x28), wa, wb):
            vx = struct.unpack('<I', x)[0]; vy = struct.unpack('>I', y)[0]
            tag = 'ok' if vx == vy else ('raw' if x == y and vx != vy else 'DIFF')
            row.append('+0x%02x PC %08x X %08x %s' % (o, vx, vy, tag))
        print('group %2d block PC +0x%05x X +0x%05x | %s' % (g, ta, tb, ' | '.join(row)))


if __name__ == '__main__':
    main(sys.argv[1:])
