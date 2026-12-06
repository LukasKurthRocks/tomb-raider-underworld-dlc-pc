"""GS3 (2026-12-06): find text ids (or any 32-bit value) in the script sections of DRM files, read-only.

Localised text ids sit in script member init blocks as `id << 16` (workspace finding UL1; e.g. TU 1285 / 1288 / 1292 in
the loading screen 8:6). This scans every aligned 32-bit word of every type-8 section (or of every section with
--all-types) and prints file, section type / id, offset and the matching value. Read-only.

Usage (from trudlcport):
  ../bin/pyt -t 110 work/gs3_0612/gs3_word_scan.py VALUES FILE.drm [FILE.drm ...] [--be] [--all-types] [--shift16]
  VALUES      comma list, decimal or 0x hex
  --shift16   scan for value << 16 (text ids in init blocks) instead of the plain value
  --be        Xbox (big-endian) files
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW


def flag(argv, name):
    if name in argv:
        argv.remove(name)
        return True
    return False


def scan_file(path, wanted, endian, all_types):
    fmt = '>I' if endian == 'be' else '<I'
    D = DW.read(open(path, 'rb').read(), endian)
    hits = 0
    for s in D.sections:
        if not all_types and s.type != 8:
            continue
        d = bytes(s.data)
        for off in range(0, len(d) - 3, 4):
            v = struct.unpack_from(fmt, d, off)[0]
            if v not in wanted:
                continue
            print('%-34s type %2d id %6d +0x%05x  %08x = %s' % (
                os.path.basename(path), s.type, s.id, off, v, wanted[v]))
            hits += 1
    return hits


def main(argv):
    be = flag(argv, '--be')
    all_types = flag(argv, '--all-types')
    shift = flag(argv, '--shift16')
    if len(argv) < 2:
        print(__doc__)
        return 2
    wanted = {}
    for x in argv[0].split(','):
        n = int(x, 0)
        wanted[(n << 16) if shift else n] = ('%d<<16' % n) if shift else str(n)
    total = 0
    for path in argv[1:]:
        total += scan_file(path, wanted, 'be' if be else 'le', all_types)
    print('%d hits' % total)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
