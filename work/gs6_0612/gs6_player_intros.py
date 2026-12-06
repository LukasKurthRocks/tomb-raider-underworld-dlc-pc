"""GS6 (2026-12-06): which player intros a unit has, for the placement rule of 0x5d40c0 (read-only).

The player placement takes the first intro whose object is [0xe7f1c4] (36 'player'), else [0xe7f1c8] (the costume
object), else one from the u16 list [[0xe7ee50]+4] (ENGINE "Player placement 0x5d40c0"). For every unit DRM given:
every intro whose object is 'player' or a 'lara*' object, with object id and intro id, plus the ids of the objects
named in --objects (e.g. the costume objects). Exit 1 when a unit has no player intro at all.

Usage (from trudlcport):
  ../bin/pyt -t 110 work/gs6_0612/gs6_player_intros.py --out OUT.txt [--objects a,b,...] UNIT.drm [UNIT.drm ...]
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import manor_gate_scan as MG

NAMES = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'generic', 'merged', 'tr8', 'pc-w',
                     'objectlist.txt')


def is_player(name):
    n = name.lower()
    return n == 'player' or n.startswith('lara')


def take_opt(argv, key):
    if key not in argv:
        return None
    i = argv.index(key)
    value = argv[i + 1]
    del argv[i:i + 2]
    return value


def object_lines(names, wanted):
    out = []
    for want in wanted:
        ids = [oid for oid, nm in names.items() if nm.lower() == want.lower()]
        out.append('object %s: id %s' % (want, ' '.join(str(x) for x in ids) or 'not in the list'))
    return out


def unit_lines(path, names):
    us = MG.UnitScan(path, names)
    rows = [it for it in us.intros if is_player(it['name'])]
    text = ' '.join('%d:%s(obj %d)' % (it['uid'], it['name'], it['obj']) for it in rows) or 'NONE'
    return '%s: %d intros, player intros %s' % (us.name, len(us.intros), text), bool(rows)


def main(argv):
    a = list(argv)
    out = take_opt(a, '--out')
    objs = take_opt(a, '--objects')
    if not out or not a:
        print(__doc__)
        return 2
    names = MG.load_names(NAMES)
    lines = object_lines(names, objs.split(',') if objs else [])
    missing = 0
    for path in a:
        line, ok = unit_lines(path, names)
        lines.append(line)
        missing += 0 if ok else 1
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    print('%d unit(s), %d without a player intro, written %s' % (len(a), missing, out))
    return 1 if missing else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
