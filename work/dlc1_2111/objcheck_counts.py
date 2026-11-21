"""DLC1 2111 helper (read-only, 2026-11-21): the count word (+4) of every object-check record (transition condition 9,
argument pointer; engine 0x4d1360: {+4 count, +8 entries of 12 B}) - in the BASE game PC against Xbox (which byte
order the base conversion used), and in a converted DLC tree against the Xbox original (dlc_drms.pkl).

Usage (from the repository root):
  ../bin/pyt -t 3600 work/dlc1_2111/objcheck_counts.py base
  ../bin/pyt -t 3600 work/dlc1_2111/objcheck_counts.py dlc MODS_DIR
Exit code: 0 = every PC count readable as the Xbox count, 1 = some not, 2 = usage.
"""
import sys, os, struct, pickle, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
sys.path.insert(0, HERE)
import puzzle_switch_scan as PS
import joint_records as JR

GEN = os.path.join(HERE, '..', 'generic')


def counts(secs, e):
    """[(link, node, transition index, record offset, count bytes)]"""
    r = JR.uber_dtp(secs, e)
    if not r: return []
    s, d, it, u = r
    U = it[0xc8]; nd = u(U + 8) or 0; D0 = it.get(U + 0xc)
    out = []
    if D0 is None: return out
    for m in range(min(nd, 64)):
        D = D0 + 0x54 * m; nb0 = it.get(D + 8)
        if nb0 is None: continue
        for q in range(min(u(D + 4) or 0, 64)):
            nb = nb0 + 28 * q; ta = it.get(nb + 0x10)
            for j in range(min(u(nb + 0xc) or 0, 64)):
                tt = it.get(ta + 4 * j) if ta is not None else None
                if tt is None or u(tt + 0x18) != 9: continue
                rec = it.get(tt + 0x1c)
                if rec is None or rec + 8 > len(d): continue
                out.append((m, q, j, rec, d[rec + 4:rec + 8]))
    return out


def compare(name, pc, xb, cnt, lines):
    A = counts(pc, 'le'); B = counts(xb, 'be')
    if len(A) != len(B):
        cnt['pair count differs'] += 1; return
    for a, b in zip(A, B):
        xv = struct.unpack('>I', b[4])[0]
        if a[4] == b[4][::-1]: c = 'swapped (PC reads %d)' % xv
        elif a[4] == b[4]: c = 'kept (PC reads %d)' % struct.unpack('<I', a[4])[0]
        else: c = 'other'
        key = 'swapped' if c.startswith('swapped') else ('kept' if c.startswith('kept') else 'other')
        if b[4] == b[4][::-1]: key = 'undecidable'
        cnt[key] += 1
        if key != 'swapped' and key != 'undecidable' or len(lines) < 10:
            lines.append('%s link %d node %d trans %d record @%#06x: PC %s Xbox %s -> %s' % (
                name, a[0], a[1], a[2], a[3], a[4].hex(), b[4].hex(), c))


def main(argv):
    if not argv or argv[0] not in ('base', 'dlc') or (argv[0] == 'dlc' and len(argv) != 2):
        print(__doc__); return 2
    cnt = collections.Counter(); lines = []
    if argv[0] == 'base':
        pc = PS.Source('pc', None); xb = PS.Source('xbox', None)
        names = sorted(set(v for v in pc.names.values() if v)) if isinstance(pc.names, dict) else sorted(set(pc.names))
        for name in names:
            a = pc.drm(name)
            if not a or not JR.uber_dtp(a, 'le'): continue
            b = xb.drm(name)
            if b: compare(name, a, b, cnt, lines)
    else:
        S = PS.Source('dlc', argv[1])
        C = pickle.load(open(os.path.join(GEN, 'dlc_drms.pkl'), 'rb'))
        base = lambda n: os.path.splitext(n.replace('\\', '/').split('/')[-1])[0].lower()
        done = set()
        for key, v in C.items():
            if key[0] not in ('ack10.000', 'ack11.000'): continue
            name = base(key[1])
            if name in done or not os.path.isfile(os.path.join(argv[1], name + '.drm')): continue
            done.add(name)
            if not JR.uber_dtp(v[1], 'be'): continue
            a = S.drm(name)
            if a: compare(name, a, v[1], cnt, lines)
    print('object-check record counts: %s' % dict(cnt))
    for ln in lines: print('  ' + ln)
    return 1 if cnt['kept'] or cnt['other'] else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
