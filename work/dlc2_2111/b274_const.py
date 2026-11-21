"""Read-only: upstream B274 (ledge floor threshold) - print the float at a PC exe address and search the Xbox retail
and TU memory images (base 0x82000000, big-endian) for that float and for a second value (2026-11-21).

Usage (from the repository root):
  ../bin/pyt -t 600 work/dlc2_2111/b274_const.py EXE PC_ADDR_HEX OTHER_FLOAT RETAIL.bin TU.bin
"""
import sys, struct
BASE = 0x82000000


def pe_read(exe, va, n):
    d = open(exe, 'rb').read()
    pe = struct.unpack_from('<I', d, 0x3c)[0]
    ns = struct.unpack_from('<H', d, pe + 6)[0]; osz = struct.unpack_from('<H', d, pe + 0x14)[0]
    ib = struct.unpack_from('<I', d, pe + 0x34)[0]
    sh = pe + 0x18 + osz
    for i in range(ns):
        vs, va0, rs, rp = struct.unpack_from('<IIII', d, sh + 40 * i + 8)
        if va0 <= va - ib < va0 + max(vs, rs):
            o = rp + va - ib - va0
            return d[o:o + n]
    return None


def main(argv):
    exe, va, other, ret, tu = argv[0], int(argv[1], 16), float(argv[2]), argv[3], argv[4]
    raw = pe_read(exe, va, 4)
    pcv = struct.unpack('<f', raw)[0]
    print('PC 0x%x: bytes %s = %.4f (bits 0x%08x)' % (va, raw.hex(), pcv, struct.unpack('<I', raw)[0]))
    want = {'PC value': struct.pack('>f', pcv), 'other %.4f' % other: struct.pack('>f', other)}
    for k, v in want.items():
        print('  %s big-endian bits %s' % (k, v.hex()))
    for name, path in (('retail', ret), ('TU', tu)):
        img = open(path, 'rb').read()
        for k, v in want.items():
            hits = []; p = img.find(v)
            while p >= 0 and len(hits) < 20:
                if p % 4 == 0: hits.append(BASE + p)
                p = img.find(v, p + 1)
            print('%s %s: %s' % (name, k, ' '.join('0x%08x' % h for h in hits) or 'none'))


if __name__ == '__main__':
    main(sys.argv[1:])
