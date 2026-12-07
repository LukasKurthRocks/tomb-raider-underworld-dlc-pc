"""Tuning sets T / T2 and projectile sets P / P2 of every weapon of the base game, read-only (WV-A 2026-12-07: the
weapon reference with all weapons, plan A22). The tables come from work/wd1_0612/weapon_values.py; this wrapper finds
each base-game file in the Xbox originals (title update first, then layer1 / layer2, the order the game mounts them)
and adds the PC copies that exist in the workspace for the PC = Xbox check.

usage (from the repository root):
  weapon_values_all.py XBOXDIR [NAME=PCFILE.drm ...] --out-tune FILE --out-shot FILE
XBOXDIR holds TitleUpdate.000, layer1.000 (.001), layer2.000 (.001). NAME=PCFILE adds a PC column (name ending in
'_pc' for the tables: wp_* goes to the tuning table, pr_* to the projectile table).
Weapon data sections are recognised by their header (u16 class 39 at +2, 0xb00b at +4 - the check TruMenu 0.23.0 uses
on [object+0x5c]); without it the plausibility check of weapon_values.py is used.
"""
import sys, os, struct
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'wd1_0612'))
import weapon_values as WV          # also puts tools/ on the path
import drm_write as DW
from archive import Archive
from names import crc

WEAPONS = ['wp_handgun', 'wp_uzi', 'wp_shotgun', 'wp_assault_rifle', 'wp_akrifle', 'wp_tranq', 'wp_speargun',
           'wp_thorhammer', 'wp_natla_fireball', 'wp_natla_fireball_adren']
SHOTS = ['pr_handgunbullet', 'pr_handgunbullet_concentrated', 'pr_uzibullet', 'pr_uzibullet_concentrated',
         'pr_shotgunbullet', 'pr_shotgunbullet_concentrated', 'pr_akriflebullet', 'pr_akriflebullet_concentrated',
         'pr_tranquilizerdart', 'pr_spear', 'pr_spear_concentrated', 'pr_thorbolt', 'pr_natla_fireball',
         'pr_natla_fireball_adren', 'pr_grenade', 'pr_grapplinghook']
ORDER = ('TitleUpdate.000', 'layer1.000', 'layer2.000')
FOUND = {}       # name -> (archive file name, bytes)
ORIG_LOAD = WV.load
ORIG_TUNE_OK = WV.tune_ok


def header(d, base, e):
    f = '>' if e == 'be' else '<'
    if base + 6 > len(d):
        return None, None
    return struct.unpack_from(f + 'H', d, base + 2)[0], struct.unpack_from(f + 'H', d, base + 4)[0]


def tune_ok(d, base, e):
    if base + 0xe0 + 0xdc + 0x8c > len(d):
        return False
    cls, magic = header(d, base, e)
    return (cls == 39 and magic == 0xb00b) or ORIG_TUNE_OK(d, base, e)


def load(src):
    if not src.startswith('xb:'):
        return ORIG_LOAD(src)
    sid = None
    name = src[3:]
    if '@' in name:
        name, s = name.rsplit('@', 1)
        sid = int(s)
    return DW.read(FOUND[name][1], 'be'), 'be', sid


def locate(xdir, names, out):
    archives = []
    for fn in ORDER:
        p = os.path.join(xdir, fn)
        if os.path.exists(p):
            archives.append((fn, Archive(p, 'be')))
        else:
            out.append('missing archive: %s' % fn)
    for nm in names:
        for fn, a in archives:
            r = [x for x in a.find(crc('xenon-w\\' + nm + '.drm')) if x['spec'] == 0xffffffff]
            if r:
                FOUND[nm] = (fn, a.read(r[0]))
                out.append('%s.drm: %s (%d bytes)' % (nm, fn, len(FOUND[nm][1])))
                break
        else:
            out.append('%s.drm: not in %s' % (nm, ', '.join(fn for fn, _ in archives)))


def headers(specs, mode, out):
    """the class word of the data section that weapon_values.py picks (one line per column)"""
    for spec in specs:
        name, src = spec.split('=', 1)
        D, e, sid = WV.load(src)
        ptr, ok = (0xc8, WV.tune_ok) if mode == 'tune' else (0x50, WV.shot_ok)
        hit = next(WV.candidates(D, e, sid, ptr, ok), None)
        if hit is None:
            out.append('  %s: no record' % name)
            continue
        secid, d, base = hit
        cls, magic = header(d, base, e)
        out.append('  %s: section %d, objdata +0x%x, class %s, magic 0x%04x' % (name, secid, base, cls, magic or 0))


def run(mode, specs, path):
    out = ['mode %s, %d columns requested' % (mode, len(specs)), 'data headers:']
    headers(specs, mode, out)
    out.append('')
    WV.table(mode, specs, out)
    open(path, 'w', encoding='utf-8').write('\n'.join(out) + '\n')
    print('%s: %d lines' % (path, len(out)))


def main(argv):
    if len(argv) < 1 or '--out-tune' not in argv or '--out-shot' not in argv:
        print(__doc__)
        return 2
    k = argv.index('--out-tune'); out_tune = argv[k + 1]; del argv[k:k + 2]
    k = argv.index('--out-shot'); out_shot = argv[k + 1]; del argv[k:k + 2]
    xdir, pcs = argv[0], argv[1:]
    WV.load = load
    WV.tune_ok = tune_ok
    log = []
    locate(xdir, WEAPONS + SHOTS, log)
    print('\n'.join(log))
    tune = ['%s=xb:%s' % (n, n) for n in WEAPONS if n in FOUND] + [p for p in pcs if p.startswith('wp_')]
    shot = ['%s=xb:%s' % (n, n) for n in SHOTS if n in FOUND] + [p for p in pcs if p.startswith('pr_')]
    for path in (out_tune, out_shot):
        os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    run('tune', tune, out_tune)
    run('shot', shot, out_shot)
    open(os.path.join(os.path.dirname(os.path.abspath(out_tune)), 'xbox_sources.txt'), 'w',
         encoding='utf-8').write('\n'.join(log) + '\n')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
