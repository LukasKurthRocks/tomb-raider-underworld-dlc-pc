"""Motorcycle in the base game (read-only analysis, 2026-11-21): where the bike is placed, who references it.

Modes (from the repository root):
  ../bin/pyt -t 600 work/motorrad_2111/bike_scan.py extract OUTDIR NAME [NAME ...]
      raw PC DRMs (patch first, then bigfile) of the given names -> OUTDIR/NAME.drm (game data: local folder only)
  ../bin/pyt -t 900 work/motorrad_2111/bike_scan.py intros UNIT [UNIT ...] [--match REGEX]
      every intro whose object name matches REGEX (default: motorcycle|bike|vehicle) in the given units, with the
      intros (of all given units) whose scripts hold an instanceref to it, plus each unit's checkpoints
  ../bin/pyt -t 600 work/motorrad_2111/bike_scan.py strings NAME [NAME ...] [--min N]
      per section (type, id, size) the readable strings of a PC DRM
Output holds game names / ids / positions: run with the output redirected to ../local_results, never into the repo.
Exit code: 0 = done, 1 = nothing found / not readable, 2 = usage error.
"""
import sys, os, re, struct
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
import puzzle_switch_scan as PS
from names import crc


def raw_of(S, name):
    h = crc(S.pre + '\\' + name + '.drm')
    for a in S.arch:
        r = [x for x in a.find(h) if x['spec'] == 0xffffffff]
        if r:
            return a.read(r[0])
    return None


def cmd_extract(S, outdir, names):
    os.makedirs(outdir, exist_ok=True)
    bad = 0
    for n in names:
        raw = raw_of(S, n)
        if raw is None:
            print('%s: not found' % n); bad += 1; continue
        with open(os.path.join(outdir, n + '.drm'), 'wb') as fh:
            fh.write(raw)
        print('%s: %d bytes' % (n, len(raw)))
    return 1 if bad == len(names) else 0


def cmd_intros(S, units, rx):
    pool = PS.Pool(S)
    data = []
    for u in units:
        secs = S.drm(u)
        its = PS.intros_of(secs, S.e, S.names) if secs else None
        if its is None:
            print('%s: no unit / no intro list' % u); continue
        pool.add_drm(secs)
        data.append((u, secs, its))
    back = {}
    for u, secs, its in data:
        U = PS.Unit(u, None, secs, its)
        for q in its:
            if not q['script']: continue
            for off, (t, sc) in PS.refs_of(pool, U, q).items():
                back.setdefault(t, []).append((u, q['uid'], q['name'], off, sc.id))
    found = 0
    for u, secs, its in data:
        print('== %s: %d intros' % (u, len(its)))
        for q in its:
            if q['name'].lower() in ('checkpoint', 'invis_checkpoint'):
                print('  checkpoint intro %d idx %d at %.1f %.1f %.1f' % ((q['uid'], q['idx']) + q['pos']))
        for q in its:
            if not rx.search(q['name']): continue
            found += 1
            chain = pool.chain(q['script'], secs) if q['script'] else []
            print('  MATCH intro %d idx %d %s at %.1f %.1f %.1f script %s chain %s' % (
                (q['uid'], q['idx'], q['name']) + q['pos'] + (q['script'], ' > '.join(
                    '%d%s' % (c.id, ('(' + c.native + ')') if c.native else '') for c in chain) or '-')))
            for ru, ruid, rname, off, sid in back.get(q['uid'], []):
                print('      referenced by %s intro %d %s (member +0x%x of script %d)' % (ru, ruid, rname, off, sid))
    return 0 if found else 1


def cmd_strings(S, names, mn):
    rxs = re.compile(rb'[\x20-\x7e]{%d,}' % mn)
    bad = 0
    for n in names:
        secs = S.drm(n)
        if not secs:
            print('%s: not readable' % n); bad += 1; continue
        print('== %s: %d sections' % (n, len(secs)))
        for k, s in enumerate(secs):
            d = bytes(s['data'] or b'')
            st = [m.group().decode('ascii') for m in rxs.finditer(d)]
            print('  [%d] type %d id %d size %d%s' % (k, s['type'], s['id'], len(d), (': ' + ' | '.join(st)) if st else ''))
    return 1 if bad == len(names) else 0


def main(argv):
    a = list(argv)
    if len(a) < 2:
        print(__doc__); return 2
    S = PS.Source('pc', None)
    mode = a.pop(0)
    if mode == 'extract' and len(a) >= 2:
        return cmd_extract(S, a[0], a[1:])
    if mode == 'intros':
        rx = re.compile(r'motorcycle|bike|vehicle', re.I)
        if '--match' in a:
            i = a.index('--match'); rx = re.compile(a[i + 1], re.I); del a[i:i + 2]
        return cmd_intros(S, [x.lower() for x in a], rx)
    if mode == 'strings':
        mn = 5
        if '--min' in a:
            i = a.index('--min'); mn = int(a[i + 1]); del a[i:i + 2]
        return cmd_strings(S, a, mn)
    print(__doc__); return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
