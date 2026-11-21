"""DLC1 2111 helper (read-only, 2026-11-21): the first 0x40 bytes of one intro record of a PC unit DRM as floats and
words (position +0x10, the rotation fields after it), plus the live position (data - Level+0x80). For projecting an
object's part (e.g. a grapple ring inside a multi-part object) onto a logged camera.

Usage (from the repository root):
  ../bin/pyt -t 300 work/dlc1_2111/intro_record.py UNIT.drm INTRO_ID[,INTRO_ID...]
Exit code: 0 = found, 1 = not found / not readable.
"""
import sys, os, struct
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
sys.path.insert(0, os.path.join(HERE, '..', 'endb270_0811'))
import drm
import unit_dtp as UD


def main(argv):
    if len(argv) != 2:
        print(__doc__); return 1
    raw = open(argv[0], 'rb').read()
    S = drm.sections_with_data(drm.cdrm_decode(raw, 'le'), 'le')[1]
    org = struct.unpack_from('<3f', S[0]['data'], 0x80)
    _, u, ptr = UD.unit(raw, 'le')
    want = set(int(t) for t in argv[1].split(','))
    hit = 0
    for x in UD.intros(u, ptr, 'le'):
        if x['uid'] not in want: continue
        hit += 1
        d = u['data']; o = x['o']
        fl = struct.unpack_from('<16f', d, o)
        ws = struct.unpack_from('<16I', d, o)
        pos = fl[4:7]
        print('intro %d obj %d record @%#x' % (x['uid'], x['obj'], o))
        print('  live pos %.1f / %.1f / %.1f (Level+0x80 %.1f / %.1f / %.1f)' % (
            tuple(pos[i] - org[i] for i in range(3)) + org))
        for k in range(16):
            print('  +%#04x %08x %.6g' % (4 * k, ws[k], fl[k]))
    return 0 if hit else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
