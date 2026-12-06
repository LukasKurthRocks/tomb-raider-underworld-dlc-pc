"""PD1 (2026-12-06): find u16 Symbol values (e.g. function / member names) inside one script section, read-only.

Prints every aligned 32-bit word of the section whose low or high u16 half is one of the wanted values, with the
neighbouring words (context), so path words {u16 member, u16 function} in init data can be read.

Usage (from trudlcport):
  ../bin/pyt -t 110 work/pd1_0612/u16_find.py FILE.drm SCRIPT_ID VALUES [--context N] [--be]
  VALUES  comma list, decimal or 0x hex (u16)
"""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW


def take_flag(argv, name):
    if name not in argv:
        return False
    argv.remove(name)
    return True


def take_value(argv, name, default):
    if name not in argv:
        return default
    index = argv.index(name)
    value = int(argv[index + 1])
    del argv[index:index + 2]
    return value


def section_data(path, script_id, endian):
    drm = DW.read(open(path, 'rb').read(), endian)
    for section in drm.sections:
        if section.type == 8 and section.id == script_id and section.data:
            return bytes(section.data)
    return None


def main(argv):
    big = take_flag(argv, '--be')
    context = take_value(argv, '--context', 2)
    if len(argv) != 3:
        print(__doc__)
        return 2
    path, script_id = argv[0], int(argv[1])
    wanted = set(int(v, 0) for v in argv[2].split(','))
    endian = 'be' if big else 'le'
    fmt = '>I' if big else '<I'
    half = '>HH' if big else '<HH'
    data = section_data(path, script_id, endian)
    if data is None:
        print('script %d not found in %s' % (script_id, path))
        return 1
    hits = 0
    for offset in range(0, len(data) - 3, 4):
        first, second = struct.unpack_from(half, data, offset)
        if first not in wanted and second not in wanted:
            continue
        hits += 1
        start = max(0, offset - 4 * context)
        end = min(len(data) - 3, offset + 4 * (context + 1))
        words = ' '.join(('[%08x]' if pos == offset else '%08x') % struct.unpack_from(fmt, data, pos)[0]
                         for pos in range(start, end, 4))
        print('+0x%05x  u16 %5d %5d   %s' % (offset, first, second, words))
    print('%d hit(s) in script %d (%d bytes)' % (hits, script_id, len(data)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
