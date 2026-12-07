"""Every candidate projectile record P of a base-game projectile, read-only (WV-A 2026-12-07). weapon_values.py takes
the first type-7 section with a relocated pointer at +0x50; for the non-bullet projectiles (spear, dart, bolt,
fireball, grenade, grapple) that pick holds text. This lists every type-7 section with a pointer at +0x50 and the
words P+0x08 .. P+0x24 at target + 0x1c, so the real record can be chosen by eye (bullets: +0x08 = 1, +0x14 = 1,
+0x18 / +0x1c = damage max / min).

usage (from the repository root): shot_candidates.py XBOXDIR NAME [NAME ...] --out FILE
"""
import sys, os, struct
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'wd1_0612'))
import weapon_values as WV          # also puts tools/ on the path
import drm_write as DW, drm_reloc as R
from archive import Archive
from names import crc

ORDER = ('TitleUpdate.000', 'layer1.000', 'layer2.000')


def fetch(archives, nm):
    for fn, a in archives:
        r = [x for x in a.find(crc('xenon-w\\' + nm + '.drm')) if x['spec'] == 0xffffffff]
        if r:
            return fn, a.read(r[0])
    return None, None


def fmt(d, off):
    if off + 4 > len(d):
        return '-'
    u = struct.unpack_from('>I', d, off)[0]
    f = struct.unpack_from('>f', d, off)[0]
    return '%d' % u if u < 0x10000 else ('%.4g' % f if abs(f) < 1e7 and abs(f) > 1e-6 else '0x%08x' % u)


def dump(out, sid, d, base):
    """the words from the pointer target to the end of the section (at most 0x200 bytes), 8 per line"""
    out.append('section %d, words from +0x%x (relative offsets):' % (sid, base))
    end = min(len(d), base + 0x200)
    for row in range(base, end, 0x20):
        out.append('  +0x%03x: %s' % (row - base, ' '.join(fmt(d, o) for o in range(row, min(row + 0x20, end), 4))))
    out.append('')


def main(argv):
    if '--out' not in argv or len(argv) < 4:
        print(__doc__)
        return 2
    k = argv.index('--out'); outf = argv[k + 1]; del argv[k:k + 2]
    xdir, names = argv[0], argv[1:]
    archives = [(fn, Archive(os.path.join(xdir, fn), 'be')) for fn in ORDER if os.path.exists(os.path.join(xdir, fn))]
    out, dumps = [], []
    for nm in names:
        fn, raw = fetch(archives, nm)
        if raw is None:
            out.append('%s: not found' % nm)
            continue
        D = DW.read(raw, 'be')
        out.append('## %s (%s, %d sections)' % (nm, fn, len(D.sections)))
        out.append('| section | size | objdata | P+0x08 | +0x0c | +0x10 | +0x14 | +0x18 | +0x1c | +0x20 | +0x24 | +0x2c |')
        out.append('|---|---|---|---|---|---|---|---|---|---|---|---|')
        for s in D.sections:
            if s.type != 7:
                continue
            intern = dict(R.parse(bytes(s.reloc), 'be').internal)
            if 0x50 not in intern:
                continue
            d, base = bytes(s.data), intern[0x50]
            p = base + 0x1c
            out.append('| %d | %d | +0x%x | %s |' % (s.id, len(d), base, ' | '.join(
                fmt(d, p + o) for o in (0x08, 0x0c, 0x10, 0x14, 0x18, 0x1c, 0x20, 0x24, 0x2c))))
            dumps.append((s.id, d, base))
        out.append('')
        for sid, d, base in dumps:
            dump(out, sid, d, base)
        dumps.clear()
    os.makedirs(os.path.dirname(os.path.abspath(outf)), exist_ok=True)
    open(outf, 'w', encoding='utf-8').write('\n'.join(out) + '\n')
    print('%s: %d lines' % (outf, len(out)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
