"""CS1 (2026-12-06): array index of the player intro in each unit DRM (read-only).

The player placement 0x5d40c0 walks the unit's intro array [[[entry+8]+0x74]+0x10] (0x90 B records, count at +0xc)
and, once it has picked the player intro, rewrites its object +0x50 to the costume [0xe7f1c8] and its id +0x58 to -1
(0x5d41c4..0x5d41d8). After that the intro can only be found by its array index, so a live read needs the index:
record address = array + 0x90 * index. Prints, per unit: intro count, and for every intro whose object is 'player'
or a 'lara*' object: index, intro id, object id, name.

Usage (from trudlcport):
  ../bin/pyt -t 110 work/cs1_0612/cs1_player_intro_index.py --out OUT.txt UNIT.drm [UNIT.drm ...]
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


def unit_line(path, names):
    us = MG.UnitScan(path, names)
    order = [us.U.u(si, o + 0x58) for si, o in us.U.L['intros']]
    rows = []
    for idx, uid in enumerate(order):
        it = us.by_uid.get(uid)
        if not it or not is_player(it['name']):
            continue
        rows.append('index %d (offset 0x%x) intro %d obj %d %s' % (idx, idx * 0x90, uid, it['obj'], it['name']))
    return '%s: %d intros; %s' % (us.name, len(order), '; '.join(rows) or 'NO player intro'), bool(rows)


def main(argv):
    a = list(argv)
    out = take_opt(a, '--out')
    if not out or not a:
        print(__doc__)
        return 2
    names = MG.load_names(NAMES)
    lines, missing = [], 0
    for path in a:
        line, ok = unit_line(path, names)
        lines.append(line)
        missing += 0 if ok else 1
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    print('%d unit(s), %d without a player intro, written %s' % (len(a), missing, out))
    return 1 if missing else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
