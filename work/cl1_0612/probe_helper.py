"""CL1 2026-12-06: helpers for the live probe of the Continue colours and the ring glow (read only, no game access).

Usage (from the repository root):
  ../bin/pyt -t 110 work/cl1_0612/probe_helper.py imm RRGGBB
      the 4 bytes for TruLink `write 47760e <bytes> force` (ESC colour immediate, top byte 0) and the read-back line
  ../bin/pyt -t 110 work/cl1_0612/probe_helper.py floats R G B [A]
      16 bytes (4 little-endian floats) for `write <bmp+0x170> <bytes>` (colour vector of a UIBitmap, order r g b a)
  ../bin/pyt -t 110 work/cl1_0612/probe_helper.py argb AARRGGBB
      the floats of an init colour word (+0x4c of a script-7 member) and their bytes, e.g. ffc0c0c0 for 0x324
  ../bin/pyt -t 110 work/cl1_0612/probe_helper.py cands SCANLIST.txt [SCANLIST2.txt ...]
      TruLink `scan u32 eq 0x8477f4` + `scan list 500` answers saved as text: every address A with A+0xc and A+0x18 also
      in the set = members 0x6c0 / 0x6cc / 0x6d8 of a ring instance; inst = A - 0x6c0 is listed when 0x324 and the four
      quarter rings 0x8ac .. 0x8d0 are in the set too, with the TruLink reads that check it.
  ../bin/pyt -t 110 work/cl1_0612/probe_helper.py tint R G B [--tex 24,86,143]
      what a multiplying tint gives on the flat texture 11 (24/86/143), values clamped to 0..255 and unclamped.
"""
import re
import struct
import sys

HANDLE_VT = 0x008477f4
RING_HANDLES = (0x324, 0x6c0, 0x6cc, 0x6d8, 0x8ac, 0x8b8, 0x8c4, 0x8d0, 0x8e8)


def hexbytes(data):
    return ''.join('%02x' % b for b in data)


def cmd_imm(argv):
    rgb = int(argv[0].lstrip('#'), 16)
    if rgb > 0xffffff:
        print('RRGGBB only (the top byte would be ORed into the alpha)')
        return 2
    b = struct.pack('<I', rgb)
    print('write 47760e %s force' % hexbytes(b))
    print('read 47760a 8   -> expect c1e0180d%s' % hexbytes(b))
    print('back: write 47760e f7d16300 force   -> read 47760a 8 = c1e0180df7d16300')
    return 0


def cmd_floats(argv):
    vals = [float(x) for x in argv[:4]]
    if len(vals) == 3:
        vals.append(1.0)
    print('floats r g b a = %s' % ' '.join('%.4f' % v for v in vals))
    print('bytes: %s' % hexbytes(struct.pack('<4f', *vals)))
    return 0


def cmd_argb(argv):
    w = int(argv[0], 16)
    a, r, g, b = (w >> 24) & 0xff, (w >> 16) & 0xff, (w >> 8) & 0xff, w & 0xff
    vals = [r / 255.0, g / 255.0, b / 255.0, a / 255.0]
    print('ARGB %08x -> r g b a = %s' % (w, ' '.join('%.4f' % v for v in vals)))
    print('bytes (as stored at property +0x10 if the order is r g b a): %s' % hexbytes(struct.pack('<4f', *vals)))
    return 0


def read_addresses(paths):
    found = set()
    for p in paths:
        for line in open(p, encoding='utf-8', errors='replace'):
            m = re.match(r'\s*(?:0x)?([0-9a-fA-F]{6,8})\b', line)
            if m:
                found.add(int(m.group(1), 16))
    return found


def cmd_cands(argv):
    s = read_addresses(argv)
    print('%d addresses read' % len(s))
    triples = sorted(a for a in s if a + 0xc in s and a + 0x18 in s)
    print('%d triples (A, A+0xc, A+0x18)' % len(triples))
    for a in triples:
        inst = a - 0x6c0
        have = [off for off in RING_HANDLES if inst + off in s]
        full = len(have) == len(RING_HANDLES)
        print('  A 0x%08x -> inst 0x%08x: %d of %d ring handles in the set%s' % (a, inst, len(have), len(RING_HANDLES),
                                                                         ' <- candidate' if full else ''))
        if full:
            print('    read %08x 12   (0x324 handle: f4778400 <bmp> <byte>)' % (inst + 0x324))
            print('    read %08x 12   (0x6d8 handle, the white symbol)' % (inst + 0x6d8))
            print('    read %08x 24   (texts 0x330 / 0x33c: handle vtable 0c7a8400 expected)' % (inst + 0x330))
    if len(s) >= 500:
        print('note: 500 = the scan list limit - the set may be cut; list the rest with "scan list" after narrowing '
              '(scan ... at <addr> <len>)')
    return 0


def cmd_tint(argv):
    tex = (24, 86, 143)
    rest = list(argv)
    if '--tex' in rest:
        i = rest.index('--tex')
        tex = tuple(int(x) for x in rest[i + 1].split(','))
        del rest[i:i + 2]
    t = [float(x) for x in rest[:3]]
    raw = [tex[k] * t[k] for k in range(3)]
    clamped = [min(255, round(tex[k] * min(1.0, t[k]))) for k in range(3)]
    print('texture %s x tint %s' % ('/'.join(map(str, tex)), ' '.join('%.3f' % v for v in t)))
    print('  tint clamped to 0..1 : %d/%d/%d' % tuple(clamped))
    print('  tint unclamped       : %s' % '/'.join(str(min(255, round(v))) for v in raw))
    return 0


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    cmds = {'imm': cmd_imm, 'floats': cmd_floats, 'argb': cmd_argb, 'cands': cmd_cands, 'tint': cmd_tint}
    if argv[0] not in cmds:
        print(__doc__)
        return 2
    return cmds[argv[0]](argv[1:])


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
