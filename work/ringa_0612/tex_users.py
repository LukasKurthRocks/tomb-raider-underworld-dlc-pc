"""RING-A (2026-12-07, read-only): which sections of a DRM refer to a texture (type 5) by an id relocation - used to
check whether generalbank texture 11 (the blue soft disc of the ring-centre glow, script 7 members 0x324 / 0x8e8) is
used outside script 7 (open point of RC1 2.3 / CL1 6: needed before a data change of that texture).

Usage (repo root): ../bin/pyt -t 110 work/ringa_0612/tex_users.py FILE.drm TEXTURE_ID[,ID..]
Output: the PCD9 header of each wanted texture (format, size, mips, data size), then one line per reference: section
type / id, offset of the word, texture id; then a count per section.
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW
import drm_reloc as R
import tex_convert as T


def show_headers(D, want):
    for s in D.sections:
        if s.type != 5 or s.id not in want:
            continue
        h = T.parse_pc(bytes(s.data))
        print('texture %d: %s fmt %s (%s) %dx%d mips %d data %d B flags 0x%x' % (
            s.id, h['magic'], h['fmt'], T.pc_kind(h['fmt']), h['w'], h['h'], h['mips'], h['size'], h['flags']))


def main(argv):
    D = DW.read(open(argv[0], 'rb').read(), 'le')
    want = {int(x, 0) for x in argv[1].split(',')}
    show_headers(D, want)
    per = {}
    for s in D.sections:
        if not s.reloc:
            continue
        try:
            ids = R.parse(s.reloc, 'le').id_offsets()
        except Exception as e:                          # a section kind without the usual relocation table
            continue
        for off, ty in sorted(ids.items()):
            if ty != 5 or off + 4 > len(s.data):
                continue
            v = struct.unpack_from('<I', s.data, off)[0]
            if v not in want:
                continue
            print('section type %d id %d  +0x%05x -> texture %d' % (s.type, s.id, off, v))
            per[(s.type, s.id)] = per.get((s.type, s.id), 0) + 1
    print('%d reference(s) in %d section(s): %s' % (sum(per.values()), len(per),
                                                     ', '.join('%d:%d x%d' % (t, i, n) for (t, i), n in sorted(per.items()))))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
