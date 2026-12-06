"""Float-level differences between two PC DRMs of the same build (read-only, WT1 2026-12-06: does the golden
shotgun's projectile pr_dlc_gold_shotgunbullet differ from pr_shotgunbullet, e.g. in damage).

Sections are paired by order among the sections of the same type (ids differ between the files). For each pair
of equal size every differing aligned u32 is printed as hex and as f32 / s32; pairs of different size are named.

Usage (repo root): ../bin/pyt -t 110 work/wt1_0612/drm_pair_float_diff.py A.drm B.drm [--out OUT.txt]
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW


def by_type(path):
    D = DW.read(open(path, 'rb').read(), 'le')
    out = {}
    for s in D.sections:
        out.setdefault(s.type, []).append(s)
    return out


def main(argv):
    outp = None
    if '--out' in argv:
        k = argv.index('--out')
        outp = argv[k + 1]
        del argv[k:k + 2]
    if len(argv) < 2:
        print(__doc__)
        return 2
    A, B = by_type(argv[0]), by_type(argv[1])
    lines = []
    for t in sorted(set(A) | set(B)):
        la, lb = A.get(t, []), B.get(t, [])
        lines.append('type %d: %d / %d section(s)' % (t, len(la), len(lb)))
        for sa, sb in zip(la, lb):
            da, db = bytes(sa.data), bytes(sb.data)
            if len(da) != len(db):
                lines.append('  %d / %d: sizes %d / %d differ' % (sa.id, sb.id, len(da), len(db)))
                continue
            diffs = [o for o in range(0, len(da) - 3, 4) if da[o:o + 4] != db[o:o + 4]]
            lines.append('  %d / %d: size %d, %d differing word(s)' % (sa.id, sb.id, len(da), len(diffs)))
            for o in diffs[:80]:
                fa, fb = struct.unpack_from('<f', da, o)[0], struct.unpack_from('<f', db, o)[0]
                ia, ib = struct.unpack_from('<i', da, o)[0], struct.unpack_from('<i', db, o)[0]
                lines.append('    +0x%04x  %s / %s   f %.6g / %.6g   s32 %d / %d' % (
                    o, da[o:o + 4].hex(), db[o:o + 4].hex(), fa, fb, ia, ib))
    text = '\n'.join(lines) + '\n'
    if outp:
        open(outp, 'w', encoding='utf-8', newline='\n').write(text)
        print('%s: %d lines' % (outp, len(lines)))
    else:
        print(text)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
