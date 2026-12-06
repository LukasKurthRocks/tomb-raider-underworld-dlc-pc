"""HP1 2026-12-06: which scripts of PC DRM files hold a text init block for given PC text ids? Read only.

A text local / member init block (native userType 223 / 301 ...) is [internal pointer to the next word, text id]
on PC (little-endian). The tool scans every script section (type 8) of the given files for that shape and also for
the bare id word (bare hits are only candidates: op00 line markers and other numbers collide).

Usage (from trudlcport):
  ../bin/pyt -t 110 work/hp1_0612/text_init_refs.py --out FILE PC_ID[,PC_ID-PC_ID] DRM [DRM ...]
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))


def parse_ids(text):
    ids = set()
    for part in text.split(','):
        if '-' in part:
            low, high = (int(v) for v in part.split('-'))
            ids.update(range(low, high + 1))
            continue
        ids.add(int(part))
    return ids


def expand(paths):
    """a folder stands for its *.drm files"""
    files = []
    for path in paths:
        if not os.path.isdir(path):
            files.append(path)
            continue
        names = sorted(n for n in os.listdir(path) if n.lower().endswith('.drm'))
        files.extend(os.path.join(path, n) for n in names)
    return files


def hits_in(data, internal, wanted):
    """'init' only when the word before is an internal pointer to the hit (the init block shape [->+4, id]);
    0xbeebbeeb alone is just the placeholder of any relocated word (an op65 call operand looks the same)"""
    for offset in range(4, len(data) - 3, 4):
        word = struct.unpack_from('<I', data, offset)[0]
        if word not in wanted:
            continue
        yield offset, word, 'init' if internal.get(offset - 4) == offset else 'bare'


def main(argv):
    if len(argv) < 4 or argv[0] != '--out':
        print(__doc__)
        return 2
    import drm_write as DW
    import drm_reloc as R
    out_path, wanted, files = argv[1], parse_ids(argv[2]), expand(argv[3:])
    rows = []
    for path in files:
        drm = DW.read(open(path, 'rb').read(), 'le')
        for section in drm.sections:
            if section.type != 8 or not section.data:
                continue
            internal = dict(R.parse(section.reloc, 'le').internal)
            for offset, word, kind in hits_in(bytes(section.data), internal, wanted):
                rows.append('%s\t8:%d\t0x%05x\t%d\t%s' % (os.path.basename(path), section.id, offset, word, kind))
    with open(out_path, 'w', encoding='utf-8', newline='\n') as handle:
        handle.write('file\tsection\toffset\tid\tkind\n' + '\n'.join(rows) + '\n')
    inits = sum(1 for r in rows if r.endswith('init'))
    print('%d file(s), %d hit(s), %d init block(s), written %s' % (len(files), len(rows), inits, out_path))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
