"""GS3 (2026-12-06): read-only intro survey around the golden-shotgun relic (intro 9475 of `dlc_dungeon`).

Two modes, both on unit DRMs (tools/manor_gate_scan.UnitScan, object names from work/generic/lists/pc_objectlist.txt):
  idx  LO HI UNIT.drm [...]      every intro whose intro data word +0x30 lies in LO..HI, whatever its object name
                                 (reward indices of placed rewards and of reward containers)
  near UID RADIUS UNIT.drm       every intro of the unit within RADIUS units of intro UID, nearest first, with object
                                 name, instance script and the data word +0x30

Usage (from trudlcport):
  ../bin/pyt -t 110 work/gs3_0612/gs3_intro_near.py idx 200 260 UNIT.drm [...]
  ../bin/pyt -t 110 work/gs3_0612/gs3_intro_near.py near 9475 3000 UNIT.drm
"""
import sys, os, math
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import manor_gate_scan as MG

NAMES = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'generic', 'merged', 'tr8', 'pc-w',
                     'objectlist.txt')   # merged PC list with the DLC objects (ids >= 822)


def data_word(it, off):
    w = it['data'][2] if it['data'] else ()
    return w[off // 4] if len(w) > off // 4 else None


def fmt(v):
    return '-' if v is None else '%d' % v


def mode_idx(lo, hi, paths, names):
    count = 0
    for path in paths:
        us = MG.UnitScan(path, names)
        for it in us.intros:
            v = data_word(it, 0x30)
            if v is None or v < lo or v > hi:
                continue
            p = us.live(it['pos'])
            print('%-20s %6d obj %4d %-26s (%9.1f %9.1f %9.1f) script %5d d30 %s' % (
                us.name, it['uid'], it['obj'], it['name'], p[0], p[1], p[2], it['script'] or 0, fmt(v)))
            count += 1
    print('%d intros with d30 in %d..%d' % (count, lo, hi))


def mode_near(uid, radius, path, names):
    us = MG.UnitScan(path, names)
    ref = next((it for it in us.intros if it['uid'] == uid), None)
    if ref is None:
        print('intro %d not in %s' % (uid, path))
        return 1
    rp = us.live(ref['pos'])
    rows = []
    for it in us.intros:
        p = us.live(it['pos'])
        dist = math.sqrt(sum((p[k] - rp[k]) ** 2 for k in range(3)))
        if dist > radius:
            continue
        rows.append((dist, it, p))
    rows.sort(key=lambda r: r[0])
    print('unit %s intro %d %s at (%.1f %.1f %.1f), %d intros within %d' % (
        us.name, uid, ref['name'], rp[0], rp[1], rp[2], len(rows), radius))
    for dist, it, p in rows:
        print('  %7.1f %6d obj %4d %-34s (%9.1f %9.1f %9.1f) script %5d d30 %s' % (
            dist, it['uid'], it['obj'], it['name'], p[0], p[1], p[2], it['script'] or 0, fmt(data_word(it, 0x30))))
    return 0


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    names = MG.load_names(NAMES)
    if argv[0] == 'idx':
        mode_idx(int(argv[1]), int(argv[2]), argv[3:], names)
        return 0
    if argv[0] == 'near':
        return mode_near(int(argv[1]), float(argv[2]), argv[3], names)
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
