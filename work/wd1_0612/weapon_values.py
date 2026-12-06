"""Weapon and projectile values side by side, PC and Xbox, read-only (WD1 2026-12-06: weapon reference page and the
planned TruMenu page "weapon values").

Where the records sit (tru.exe, static; docs/ENGINE.md row "Weapon values: fields of T and of the projectile record"):
  weapon  query 0x36 (0x6c1cf0 case 0x36) = objdata + 0xe0 = T on land, objdata + 0x1bc = T2 under water (weapon
          byte W+0x131, set by 0x69c690 = weapon below the surface of a water volume). objdata = [inst+0x50]; in the
          weapon's data section it is the target of the relocated pointer at +0xc8, so T = that target + 0xe0 and
          T2 = T + 0xdc.
  bullet  query 0x3a (0x6b6d10) = objdata + 0x1c = record P on land, objdata + 0x88 = P2 under water (projectile
          W+0x54 bit 4, set at birth 0x6c8f4f when the projectile is below the water height 0x6acfd0). objdata is the
          target of the relocated pointer at +0x50 of the projectile's data section.

Modes (from the repository root):
  tune  NAME=SRC [NAME=SRC ..] [--out FILE]     T and T2 of every weapon, one column per weapon and record
  shot  NAME=SRC [NAME=SRC ..] [--out FILE]     P and P2 of every projectile
SRC = FILE.drm[@SECID]            little-endian PC DRM; SECID = the data section (type 7), default: the first type-7
                                  section that has the relocated pointer the mode needs and a plausible record
      xbox:PACK.000:NAME.drm[@SECID]   the Xbox original of NAME inside a DLC pack (big-endian, read via the pack
                                  index, nothing written)
      be:FILE.drm[@SECID]         a big-endian Xbox DRM file
"""
import sys, os, struct
HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, '..', '..', 'tools')
sys.path.insert(0, TOOLS)
import drm_write as DW, drm_reloc as R

TUNE = [  # offset, type, name
    (0x04, 's8', 'kind (HUD name / ammo HUD)'), (0x05, 's8', 'shots per trigger pull'),
    (0x06, 's16', 'projectile object A'), (0x08, 's16', 'projectile object B'),
    (0x0a, 's8', 'ammo type (-1 none)'), (0x0b, 's8', 'clip size'), (0x14, 's16', 'record 0x38 index'),
    (0x18, 'f32', 'ray length / damage fall-off distance'), (0x1c, 'f32', 'arm aim value a (0x6e6a30 +4)'),
    (0x20, 'f32', 'target range (criterion 12)'), (0x24, 'f32', '+0x24 (0x70d9ad)'),
    (0x28, 'f32', 'profile 0 b'), (0x2c, 'f32', 'profile 0 c / arm aim value b'), (0x30, 'f32', 'profile 0 d'),
    (0x34, 'f32', 'profile 0 a'), (0x38, 'f32', 'profile 1 b'), (0x3c, 'f32', 'profile 1 c'),
    (0x40, 'f32', 'profile 1 d'), (0x44, 'f32', 'profile 1 a'), (0x48, 'f32', 'profile 2 b'),
    (0x4c, 'f32', 'profile 2 c'), (0x50, 'f32', 'profile 2 d'), (0x54, 'f32', 'profile 2 a'),
    (0x58, 'f32', 'profile 3 b'), (0x5c, 'f32', 'profile 3 c'), (0x60, 'f32', 'profile 3 d'),
    (0x64, 'f32', 'profile 3 a'), (0x68, 'f32', 'timer kind 1 (ticks 1/30 s)'),
    (0x6c, 'f32', 'timer kind 2 = shot pause'), (0x70, 'f32', 'timer kind 3'), (0x74, 'f32', 'random +/- on kind 2'),
    (0x78, 'f32', 'timer kind 4'), (0x7c, 'f32', 'timer kind 5'), (0x80, 'f32', 'timer kind 6'),
    (0x84, 's8', 'noise level (event 0xbf)'),
    (0x88, 'x32', 'flags (u32; PC code tests its low byte: 0x80 inf / 0x20 akimbo / 0x02)'),
]
SHOT = [
    (0x00, 'u32', '+0x00'), (0x04, 'u32', '+0x04'), (0x08, 'u32', '+0x08'), (0x0c, 'f32', '+0x0c (reader not found)'),
    (0x10, 'u32', '+0x10'), (0x14, 'u32', '+0x14'),
    (0x18, 'f32', 'damage max'), (0x1c, 'f32', 'damage min (with fall-off)'), (0x20, 'u8', 'fall-off on'),
    (0x24, 'u32', 'damage type'), (0x28, 'u32', '+0x28'), (0x2c, 'u32', '+0x2c'), (0x30, 'f32', '+0x30'),
    (0x48, 'f32', 'launch speed (0x6a7510)'), (0x4c, 'f32', '+0x4c'), (0x50, 'u8', '+0x50'), (0x54, 'u32', '+0x54'),
    (0x58, 'u32', '+0x58'), (0x5c, 'u32', 'on hit (2 / 3)'), (0x60, 'u32', '+0x60'),
    (0x64, 'u32', 'int +0x64 (0x6c8f61)'),
]


def load(src):
    sid = None
    if '@' in src:
        src, s = src.rsplit('@', 1)
        sid = int(s)
    if src.startswith('xbox:'):
        _, pack, name = src.split(':', 2)
        from archive import Archive
        from names import crc
        a = Archive(pack, 'be')
        r = [x for x in a.find(crc('xenon-w\\' + name)) if x['spec'] == 0xffffffff]
        if not r:
            raise SystemExit('%s: not in %s' % (name, pack))
        return DW.read(a.read(r[0]), 'be'), 'be', sid
    if src.startswith('be:'):
        return DW.read(open(src[3:], 'rb').read(), 'be'), 'be', sid
    return DW.read(open(src, 'rb').read(), 'le'), 'le', sid


def value(d, off, typ, e):
    f = '>' if e == 'be' else '<'
    if off + 4 > len(d) and typ in ('f32', 'u32'):
        return None
    if typ == 's8': return struct.unpack_from('b', d, off)[0]
    if typ == 'u8': return '0x%02x' % d[off]
    if typ == 's16': return struct.unpack_from(f + 'h', d, off)[0]
    if typ == 'u32': return struct.unpack_from(f + 'I', d, off)[0]
    if typ == 'x32': return '0x%08x' % struct.unpack_from(f + 'I', d, off)[0]
    v = struct.unpack_from(f + 'f', d, off)[0]
    return ('%.4g' % v) if abs(v) < 1e9 else ('%.3e' % v)


def candidates(D, e, sid, ptr_at, plausible):
    for s in D.sections:
        if s.type != 7 or (sid is not None and s.id != sid):
            continue
        intern = dict(R.parse(bytes(s.reloc), e).internal)
        if ptr_at in intern and plausible(bytes(s.data), intern[ptr_at], e):
            yield s.id, bytes(s.data), intern[ptr_at]


def tune_ok(d, base, e):
    t = base + 0xe0
    return t + 0xdc + 0x8c <= len(d) and 0 < d[t + 0xb] < 120 and -2 <= struct.unpack_from('b', d, t + 4)[0] <= 8


def shot_ok(d, base, e):
    return base + 0x88 + 0x68 <= len(d)


def table(mode, specs, out):
    fields = TUNE if mode == 'tune' else SHOT
    cols, heads = [], []
    for spec in specs:
        name, src = spec.split('=', 1)
        D, e, sid = load(src)
        if mode == 'tune':
            hit = next(candidates(D, e, sid, 0xc8, tune_ok), None)
            recs = (('T', 0xe0), ('T2', 0x1bc))
        else:
            hit = next(candidates(D, e, sid, 0x50, shot_ok), None)
            recs = (('P', 0x1c), ('P2', 0x88))
        if hit is None:
            out.append('%s: no record found in %s' % (name, src))
            continue
        secid, d, base = hit
        for tag, add in recs:
            cols.append((d, base + add, e))
            heads.append('%s %s (%s sec %d +0x%x)' % (name, tag, e, secid, base + add))
    out.append('columns:')
    for k, h in enumerate(heads):
        out.append('  c%d = %s' % (k, h))
    out.append('')
    out.append('| field | meaning | ' + ' | '.join('c%d' % k for k in range(len(heads))) + ' |')
    out.append('|---|---|' + '---|' * len(heads))
    for off, typ, nm in fields:
        vals = [value(d, p + off, typ, e) for d, p, e in cols]
        out.append('| +0x%02x %s | %s | %s |' % (off, typ, nm, ' | '.join(str(v) for v in vals)))
    out.append('')
    out.append('%d column(s)' % len(heads))


def main(argv):
    if len(argv) < 2 or argv[0] not in ('tune', 'shot'):
        print(__doc__)
        return 2
    outf = None
    if '--out' in argv:
        k = argv.index('--out'); outf = argv[k + 1]; del argv[k:k + 2]
    out = []
    table(argv[0], argv[1:], out)
    text = '\n'.join(out) + '\n'
    if outf:
        os.makedirs(os.path.dirname(os.path.abspath(outf)), exist_ok=True)
        open(outf, 'w', encoding='utf-8').write(text)
        print('%s: %d lines' % (outf, len(out)))
    else:
        sys.stdout.write(text)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
