"""Pair the call sites of two tools/pe_vslot_calls.py result files: every site of FIRST that is followed by a site of
SECOND within GAP bytes (read-only helper of package PU1, 2026-12-06: where does the PC stop a script object through
vtable slot +0x14 and start it again through slot +0x10).

Usage (from the repository root):
  ../bin/pyt -t 60 work/pu1_0612/pair_sites.py FIRST SECOND [GAP_HEX]      GAP default 0x60
"""
import sys, re

SITE = re.compile(r'^== site \d+: 0x([0-9a-f]+)')


def sites(path):
    out = []
    with open(path, encoding='utf-8', errors='replace') as handle:
        for line in handle:
            match = SITE.match(line)
            if match:
                out.append(int(match.group(1), 16))
    return sorted(out)


def main(argv):
    if len(argv) < 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    first, second = sites(argv[0]), sites(argv[1])
    gap = int(argv[2], 16) if len(argv) > 2 else 0x60
    pairs = 0
    for address in first:
        near = [other for other in second if address < other <= address + gap]
        if not near:
            continue
        pairs += 1
        print('0x%08x -> %s' % (address, ' '.join('0x%08x' % other for other in near)))
    print('%d of %d first sites have a second site within 0x%x bytes (%d second sites)' % (pairs, len(first), gap,
                                                                                         len(second)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
