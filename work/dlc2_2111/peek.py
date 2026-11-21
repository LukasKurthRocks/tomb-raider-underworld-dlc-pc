"""Read-only: print the bytes of one DTP (type-7 section id) at given offsets in a PC DRM and an Xbox DRM
(upstream B272 / B273 / B275 check, 2026-11-21).

Usage (from the repository root):
  ../bin/pyt -t 600 work/dlc2_2111/peek.py PC.drm XBOX.drm SID LEN_HEX OFF_HEX[,OFF_HEX..]
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW


def sec(path, e, sid):
    D = DW.read(open(path, 'rb').read(), e)
    for s in D.sections:
        if s.type == 7 and s.id == sid:
            return s
    return None


def main(argv):
    pc, xb, sid, ln = argv[0], argv[1], int(argv[2]), int(argv[3], 16)
    a = sec(pc, 'le', sid); b = sec(xb, 'be', sid)
    print('PC  DTP %d: %s' % (sid, 'size 0x%x' % len(a.data) if a else 'missing'))
    print('Xbox DTP %d: %s' % (sid, 'size 0x%x' % len(b.data) if b else 'missing'))
    if a is None or b is None:
        return 1
    for o in argv[4].split(','):
        o = int(o, 16)
        print('+0x%06x PC %s  Xbox %s' % (o, a.data[o:o + ln].hex(), b.data[o:o + ln].hex()))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
