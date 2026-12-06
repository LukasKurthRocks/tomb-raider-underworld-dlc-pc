"""RR1 (2026-12-06): component block of a reward object (object data DTP +0xc8, run-time [inst+0x50]) and the first
words of the block, read-only, for the relic / treasure comparison (workspace docs Befund-RR1-0612.md).

Usage (from the repository root):
  ../bin/pyt -t 110 work/rr1_0612/rr1_comp.py --out FILE OBJ.drm [OBJ.drm ...]
Exit code: 0 = done, 2 = usage error.
"""
import sys, os, struct
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
import drm_reloc as R
from drm import cdrm_decode, sections_with_data
import holder_scan as H


def block_words(secs, lines):
    """component block words of every type-7 section that has one"""
    for s in secs:
        if s['type'] != 7 or not s['data']:
            continue
        d = bytes(s['data'])
        it = dict(R.parse(bytes(s['reloc']), 'le').internal)
        u = it.get(0xc8)
        if u is None or u + 8 > len(d):
            continue
        if struct.unpack_from('<H', d, u + 4)[0] != 0xb00b:
            continue
        cls = struct.unpack_from('<H', d, u + 2)[0]
        lines.append('  dtp 7:%d block +0x%x class 0x%x, DTP words +0 %08x +4 %08x +8 %08x' % (
            s['id'], u, cls, *struct.unpack_from('<III', d, 0)))
        for row in range(0, 0x80, 0x10):
            o = u + row
            if o + 0x10 > len(d):
                break
            words = struct.unpack_from('<IIII', d, o)
            marks = ''.join('*' if (o + 4 * k) in it else ' ' for k in range(4))
            lines.append('    +0x%02x %08x %08x %08x %08x  reloc %s' % (row, *words, marks))


def main(argv):
    if len(argv) < 3 or argv[0] != '--out':
        sys.exit(__doc__)
    out, files = argv[1], argv[2:]
    lines = []
    for f in files:
        secs = sections_with_data(cdrm_decode(open(f, 'rb').read(), 'le'), 'le')[1]
        c = H.Comp(secs, 'le')
        lines.append('%s: class %s dtp %s entries %d' % (os.path.basename(f), c.cls if c.cls is None else hex(c.cls),
                                                         c.dtp, len(c.entries)))
        for en in c.entries:
            lines.append('  entry %s' % (en,))
        block_words(secs, lines)
    with open(out, 'w', encoding='utf-8', newline='\n') as h:
        h.write('\n'.join(lines) + '\n')
    print('%s: %d lines' % (out, len(lines)))


if __name__ == '__main__':
    main(sys.argv[1:])
