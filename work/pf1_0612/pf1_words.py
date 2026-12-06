"""PF1 (2026-12-06): list every differing 32-bit word of one script section (type 8) between two PC DRM files, read-only.
Optional --expect OFF=OLD:NEW[,...] (hex): exit 1 unless the differing words are exactly these.

Usage (from the repository root):
  ../bin/pyt -t 110 work/pf1_0612/pf1_words.py A.drm B.drm SCRIPT_ID [--expect 10cfc=016b4021:016b4201,...]
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW


def script(path, sid):
    D = DW.read(open(path, 'rb').read(), 'le')
    return next(s for s in D.sections if s.type == 8 and s.id == sid)


def main(argv):
    expect = None
    if '--expect' in argv:
        k = argv.index('--expect'); expect = {}
        for item in argv[k + 1].split(','):
            off, vals = item.split('='); old, new = (int(v, 16) for v in vals.split(':')); expect[int(off, 16)] = (old, new)
        del argv[k:k + 2]
    a, b, sid = script(argv[0], int(argv[2])), script(argv[1], int(argv[2])), int(argv[2])
    print('script %d: %d / %d bytes, relocations %s' % (sid, len(a.data), len(b.data), 'equal' if a.reloc == b.reloc else 'DIFF'))
    got = {}
    for o in range(0, min(len(a.data), len(b.data)) - 3, 4):
        x, y = struct.unpack_from('<I', a.data, o)[0], struct.unpack_from('<I', b.data, o)[0]
        if x == y: continue
        got[o] = (x, y)
        print('  +%#07x  %08x -> %08x   u16 %d %d -> %d %d' % (o, x, y, x & 0xffff, x >> 16, y & 0xffff, y >> 16))
    print('%d words differ' % len(got))
    if expect is None: return 0
    ok = got == expect and len(a.data) == len(b.data) and a.reloc == b.reloc
    print('expected words: %s' % ('exactly these' if ok else 'MISMATCH (expected %s)' % ', '.join(
        '+%#x %08x -> %08x' % (o, v[0], v[1]) for o, v in sorted(expect.items()))))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
