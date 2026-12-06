"""Weapon tuning records T (component query 0x36) of several weapon DRMs side by side, read-only (WT1 2026-12-06:
golden shotgun against shotgun and pistol, which T fields differ and by how much).

T is found as tools/weapon_tune_scan.py `props FILE 0x36` finds it: every relocated pointer whose preceding u32 is
0x36, target in a type-7 section. Per file the first such target is used (the weapon's own record); --at overrides
it with SECID:OFF. Printed per field offset 0x00..0x8c: the bytes, s8 / s16 / u32 and the f32 value, one column per
file, and a mark where the files differ. Known fields (tru.exe readers, docs/ENGINE.md row "Weapon tuning timers
... (WT1)") are named.

Usage (from the repository root):
  ../bin/pyt -t 110 work/wt1_0612/tune_record_table.py NAME=FILE.drm[@SECID:OFF] [NAME=FILE.drm ..] [--out FILE]
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import weapon_tune_scan as W

NAMES = {
    0x04: 's8 weapon kind (HUD, 0x77bd80)',
    0x05: 's8 shots per trigger pull (0x6c9ed7)',
    0x0a: 's8 ammo type (0xff none)',
    0x0b: 's8 clip size',
    0x14: 's16 projectile record (0x6adbd0)',
    0x68: 'f32 timer kind 1 (state 1503 record)',
    0x6c: 'f32 timer kind 2 (state 1504 record, fire)',
    0x70: 'f32 timer kind 3 (state 1515 record)',
    0x74: 'f32 +/- random added to kind 2',
    0x78: 'f32 timer kind 4',
    0x7c: 'f32 timer kind 5 (state 1509 record)',
    0x80: 'f32 timer kind 6',
    0x88: 'u8 flags (0x80 infinite, 0x20, 0x02)',
}


def find_t(path, at):
    D, secs = W.load(path)
    if at:
        sid, off = at.split(':')
        sid, off = int(sid), int(off, 16)
        for si, s, d, intern, ext in secs:
            if s.type == 7 and s.id == sid:
                return d, 'sec id %d +0x%x' % (sid, off), off
        return None, 'no section %d' % sid, 0
    for si, s, d, intern, ext in secs:
        for o, t in sorted(intern.items()):
            if o >= 4 and struct.unpack_from('<I', d, o - 4)[0] == 0x36 and s.type == 7:
                return d, 'sec id %d +0x%x' % (s.id, t), t
        for xi, o, t in ext:
            if o >= 4 and struct.unpack_from('<I', d, o - 4)[0] == 0x36 and secs[xi][1].type == 7:
                return secs[xi][2], 'sec id %d +0x%x' % (secs[xi][1].id, t), t
    return None, 'no 0x36 pointer', 0


def cell(d, p, off):
    if p + off + 4 > len(d): return '-'
    raw = d[p + off:p + off + 4]
    f = struct.unpack('<f', raw)[0]
    fs = ('%.4g' % f) if raw != b'\0\0\0\0' and abs(f) < 1e7 and (abs(f) > 1e-6) else '-'
    return '%s s8 %d,%d,%d,%d f %s' % (raw.hex(), *struct.unpack('<4b', raw), fs)


def main(argv):
    outp = None
    if '--out' in argv:
        k = argv.index('--out')
        outp = argv[k + 1]
        del argv[k:k + 2]
    if not argv:
        print(__doc__)
        return 2
    cols = []
    for a in argv:
        name, rest = a.split('=', 1)
        path, at = (rest.split('@', 1) + [None])[:2]
        d, where, p = find_t(path, at)
        cols.append((name, d, where, p))
    lines = ['T records: ' + '; '.join('%s = %s' % (n, w) for n, _, w, _ in cols), '']
    for off in range(0, 0x90, 4):
        vals = [cell(d, p, off) if d is not None else '-' for _, d, _, p in cols]
        mark = '*' if len(set(v.split(' ')[0] for v in vals)) > 1 else ' '
        names = '; '.join(NAMES[o] for o in range(off, off + 4) if o in NAMES)
        lines.append('%s +0x%02x  %s   %s' % (mark, off, '  |  '.join(vals), names))
    text = '\n'.join(lines) + '\n'
    if outp:
        open(outp, 'w', encoding='utf-8', newline='\n').write(text)
        print('%s: %d lines' % (outp, len(lines)))
    else:
        print(text)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
