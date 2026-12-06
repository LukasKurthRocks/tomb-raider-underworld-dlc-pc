"""GS4 (2026-12-06): check of the test-weapon text rule (read-only, prints no game text).

For the six tables locals.bin_001 / 002 / 004 / 008 / 016 / 032 of PRODUCED and REFERENCE: in PRODUCED the heading
PC 5174 equals the weapon name PC 5172 (non-empty); in REFERENCE it did not; PC 5172 is the same in both. Exit 0 only
when all six files pass.

Usage (from trudlcport):
  ../bin/pyt -t 110 work/gs4_0612/gs4_text_check.py PRODUCED_DIR REFERENCE_DIR
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import locals as L

SUFFIXES = ('001', '002', '004', '008', '016', '032')
HEADING, NAME = 5174, 5172


def strings(folder, sfx):
    return L.parse(open(os.path.join(folder, 'locals.bin_' + sfx), 'rb').read(), 'le')[1]


def check(prod, ref, sfx):
    p, r = strings(prod, sfx), strings(ref, sfx)
    named = bool(p[NAME]) and p[HEADING] == p[NAME]
    was_other = r[HEADING] != r[NAME]
    name_kept = p[NAME] == r[NAME]
    print('locals.bin_%s heading = name %s, before different %s, name unchanged %s, name length %d' % (
        sfx, named, was_other, name_kept, len(p[NAME])))
    return named and was_other and name_kept


def main(argv):
    if len(argv) != 2:
        print(__doc__)
        return 2
    ok = all([check(argv[0], argv[1], sfx) for sfx in SUFFIXES])
    print('test weapon text: %s' % ('ok' if ok else 'FAIL'))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
