"""GS4 (2026-12-06): the reward list of DLC 1 / DLC 2 for TruMenu reward.goto (read-only).

For every intro of the given unit DRMs whose object is a placed reward ('_rw_') or a reward container ('_pt_' + 'reward')
and whose intro data word +0x30 (reward index, TruMenu CoRewardIndex) is > 0: part, unit, intro id, reward index,
object. Proves that no index appears twice inside one part and prints the C++ rows of kRewardSpots (TruMenu.cpp) to
--out. The part comes from the unit name (dlc_level1 units = 'DLC 1', dlc2_* / dlc_level2_start / dlc_yggdrasil_* =
'DLC 2'). Exit 1 when an index is doubled or a file has no reward.

Usage (from trudlcport):
  ../bin/pyt -t 110 work/gs4_0612/gs4_reward_rows.py --out OUT.txt UNIT.drm [UNIT.drm ...]
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import manor_gate_scan as MG

NAMES = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'generic', 'merged', 'tr8', 'pc-w',
                     'objectlist.txt')   # merged PC list with the DLC objects (ids >= 822)
DLC2_PREFIX = ('dlc2_', 'dlc_level2_start', 'dlc_yggdrasil_')


def part_of(unit):
    return 'DLC 2' if unit.startswith(DLC2_PREFIX) else 'DLC 1'


def is_reward(name):
    n = name.lower()
    return '_rw_' in n or ('_pt_' in n and 'reward' in n)


def data_word(it, off):
    w = it['data'][2] if it['data'] else ()
    return w[off // 4] if len(w) > off // 4 else None


def scan(paths, names):
    rows = []
    for path in paths:
        us = MG.UnitScan(path, names)
        for it in us.intros:
            ri = data_word(it, 0x30)
            if not is_reward(it['name']) or not ri:
                continue
            rows.append((part_of(us.name), us.name, it['uid'], ri, it['name']))
    return rows


def doubles(rows):
    seen, bad = {}, []
    for part, unit, uid, ri, name in rows:
        key = (part, ri)
        if key in seen:
            bad.append('index %d twice in %s: %s %d and %s %d' % (ri, part, seen[key][0], seen[key][1], unit, uid))
            continue
        seen[key] = (unit, uid)
    return bad


def main(argv):
    if '--out' not in argv:
        print(__doc__)
        return 2
    i = argv.index('--out')
    out = argv[i + 1]
    paths = argv[:i] + argv[i + 2:]
    rows = sorted(scan(paths, MG.load_names(NAMES)), key=lambda r: (r[0], r[3]))
    bad = doubles(rows)
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        for part, unit, uid, ri, name in rows:
            f.write('    {"%s", "%s", %d, %d, "%s"},\n' % (part, unit, uid, ri, name))
        for part in ('DLC 1', 'DLC 2'):
            idx = sorted(r[3] for r in rows if r[0] == part)
            f.write('// %s: %d rewards, indices %s\n' % (part, len(idx), ' '.join(str(x) for x in idx)))
        for line in bad:
            f.write('// DOUBLE %s\n' % line)
    print('%d rows, %d doubled, written %s' % (len(rows), len(bad), out))
    return 1 if bad or not rows else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
