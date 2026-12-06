"""Compare the words of one script section (default dlc_dungeon 8:23339) between the PC (little-endian) and the Xbox
(big-endian) DRM: every 32-bit word whose value differs, with both u16 halves and as float (read only; GI1 2026-12-06).

Usage (from the repository root):
  ../bin/pyt -t 110 work/gi1_0612/cmp_23339.py PC.drm XBOX.drm [--id 23339] [--type 8] [--from 0x540] [--to 0x650]
      [--out FILE]
"""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_reloc as R  # noqa: E402
import drm_write as DW  # noqa: E402


def option(argv, name, default):
    if name not in argv:
        return default
    return argv[argv.index(name) + 1]


def section(path, endian, sid, typ):
    drm = DW.read(open(path, 'rb').read(), endian)
    for s in drm.sections:
        if s.id == sid and s.type == typ:
            return bytes(s.data), dict(R.parse(bytes(s.reloc), endian).internal)
    return None, None


def describe(word, fmt):
    lo, hi = struct.unpack(fmt + 'HH', struct.pack(fmt + 'I', word))
    fl = struct.unpack(fmt + 'f', struct.pack(fmt + 'I', word))[0]
    return '%08x (u16 %5d %5d, f %.6g)' % (word, lo, hi, fl)


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    sid, typ = int(option(argv, '--id', '23339')), int(option(argv, '--type', '8'))
    lo_off, hi_off = int(option(argv, '--from', '0'), 16), int(option(argv, '--to', '0'), 16)
    pc, pc_rel = section(argv[0], 'le', sid, typ)
    xb, xb_rel = section(argv[1], 'be', sid, typ)
    if pc is None or xb is None:
        print('section %d:%d missing (pc %s, xbox %s)' % (typ, sid, pc is not None, xb is not None))
        return 1
    end = min(len(pc), len(xb)) if not hi_off else min(hi_off, len(pc), len(xb))
    lines = ['section %d:%d pc 0x%x B, xbox 0x%x B, range 0x%x .. 0x%x' % (typ, sid, len(pc), len(xb), lo_off, end)]
    diffs = 0
    for off in range(lo_off & ~3, end - 3, 4):
        if off in pc_rel or off in xb_rel:
            continue
        p = struct.unpack_from('<I', pc, off)[0]
        x = struct.unpack_from('>I', xb, off)[0]
        if p == x:
            continue
        diffs += 1
        lines.append('+0x%04x pc %s | xbox %s' % (off, describe(p, '<'), describe(x, '>')))
    lines.append('%d words differ' % diffs)
    text = '\n'.join(lines) + '\n'
    out = option(argv, '--out', '')
    if out:
        open(out, 'w', encoding='utf-8', newline='\n').write(text)
        print('%s: %d words differ' % (out, diffs))
    else:
        sys.stdout.write(text)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
