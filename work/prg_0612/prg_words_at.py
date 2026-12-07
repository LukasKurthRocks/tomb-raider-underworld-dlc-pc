"""PR-G (2026-12-07): read u32 words (PC order) of one script section in several DRMs and compare with a wrong / right
pair per offset - read-only. Used to see whether upstream's B281 tree carries the uidebugtext init fault.

Usage (from trudlcport):
  ../bin/pyt -t 110 work/prg_0612/prg_words_at.py SCRIPT_ID OFF=WRONG:RIGHT[,OFF=WRONG:RIGHT..] NAME=DRM [NAME=DRM ..]
  hex values as the u32 the PC reads (little-endian file order already undone).
Prints per DRM: section size and per offset the word and whether it is the wrong or the right value. Exit 0.
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW


def main(argv):
    sid = int(argv[0], 0)
    spec = []
    for item in argv[1].split(','):
        off, pair = item.split('='); wrong, right = pair.split(':')
        spec.append((int(off, 16), int(wrong, 16), int(right, 16)))
    for arg in argv[2:]:
        name, path = arg.split('=', 1)
        D = DW.read(open(path, 'rb').read(), 'le')
        sec = [s for s in D.sections if s.type == 8 and s.id == sid]
        if not sec: print('%-10s no script %d' % (name, sid)); continue
        d = sec[0].data
        tally = {'wrong': 0, 'right': 0, 'other': 0}
        cells = []
        for off, wrong, right in spec:
            w = struct.unpack_from('<I', d, off)[0] if off + 4 <= len(d) else None
            kind = 'wrong' if w == wrong else 'right' if w == right else 'other'
            tally[kind] += 1
            cells.append('+%#x %s %s' % (off, '%08x' % w if w is not None else '-', kind))
        print('%-10s 8:%d size %d: %s' % (name, sid, len(d), tally))
        for c in cells: print('    ' + c)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
