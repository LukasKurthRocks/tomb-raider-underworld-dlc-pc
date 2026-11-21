"""Read-only: decoded comparison of two PC DRMs (CDRM or raw): header, section list, every section's relocation and
data; prints each differing 4-byte word (repaired copy vs installed file, 2026-11-21).

Usage (from the repository root):
  ../bin/pyt -t 600 work/dlc2_2111/drm_diff.py A.drm B.drm
Exit code 0 = only data words differ (listed), 1 = structure differs, 2 = usage error.
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW


def main(argv):
    if len(argv) != 2:
        print(__doc__); return 2
    A = DW.read(open(argv[0], 'rb').read(), 'le'); B = DW.read(open(argv[1], 'rb').read(), 'le')
    if len(A.sections) != len(B.sections) or A.names != B.names or A.pad != B.pad:
        print('structure differs: %d / %d sections' % (len(A.sections), len(B.sections))); return 1
    words = 0; same = 0
    for k, (a, b) in enumerate(zip(A.sections, B.sections)):
        if (a.type, a.id, a.flags, a.ver, a.spec, a.reloc) != (b.type, b.id, b.flags, b.ver, b.spec, b.reloc) \
                or len(a.data) != len(b.data):
            print('section %d (type %d id %d): header / relocation / size differs' % (k, a.type, a.id)); return 1
        if a.data == b.data:
            same += 1; continue
        for o in range(0, len(a.data), 4):
            if a.data[o:o + 4] != b.data[o:o + 4]:
                words += 1
                print('section %d type %d id %d +0x%06x: %s -> %s' % (k, a.type, a.id, o, a.data[o:o + 4].hex(),
                                                                    b.data[o:o + 4].hex()))
    print('sections %d, identical %d, differing words %d' % (len(A.sections), same, words))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
