"""Read-only: TerrainGroups of a unit DRM (section 0 +0 -> Terrain, Terrain+8 count, Terrain+0xc -> groups of 0x50 B)
in a PC and an Xbox DRM; for one group print the group bytes and every relocated pointer field (internal or external)
with 0x40 bytes of its target (upstream B275 check, machine_room terrain group mask, 2026-11-21).

Usage (from the repository root):
  ../bin/pyt -t 600 work/dlc2_2111/tgroup.py PC.drm XBOX.drm GROUP
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW
import drm_reloc as R


def ptrs(D, e, k):
    """{src offset: (section index, dst offset)} of section k"""
    r = R.parse(bytes(D.sections[k].reloc), e)
    out = {src: (k, dst) for src, dst in r.internal}
    for si, src, dst in r.external:
        out[src] = (si, dst)
    return out


def show(path, e, g):
    f = '>' if e == 'be' else '<'
    D = DW.read(open(path, 'rb').read(), e)
    print('== %s (%s)' % (os.path.basename(path), e))
    p0 = ptrs(D, e, 0)
    if 0 not in p0:
        print('  section 0 has no pointer at +0'); return
    tk, T = p0[0]
    pt = ptrs(D, e, tk); d = bytes(D.sections[tk].data)
    n = struct.unpack_from(f + 'I', d, T + 8)[0]
    if T + 0xc not in pt:
        print('  Terrain section %d +0x%x: no group pointer' % (tk, T)); return
    gk, G = pt[T + 0xc]
    pg = ptrs(D, e, gk); dg = bytes(D.sections[gk].data)
    print('  Terrain section %d (id %d) +0x%x, %d groups in section %d (id %d) at +0x%x' % (
        tk, D.sections[tk].id, T, n, gk, D.sections[gk].id, G))
    if g >= n: return
    a = G + 0x50 * g
    print('  group %d at +0x%x: %s' % (g, a, dg[a:a + 0x50].hex()))
    for o in range(0, 0x50, 4):
        if a + o in pg:
            k, t = pg[a + o]
            dd = bytes(D.sections[k].data)
            print('   +0x%02x -> section %d (id %d) +0x%x: %s' % (o, k, D.sections[k].id, t, dd[t:t + 0x40].hex()))


def main(argv):
    show(argv[0], 'le', int(argv[2]))
    show(argv[1], 'be', int(argv[2]))


if __name__ == '__main__':
    main(sys.argv[1:])
