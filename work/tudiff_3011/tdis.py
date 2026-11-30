"""tudiff_3011 (read-only): disassemble a range of an Xbox image (PowerPC, big-endian) or of the PC exe (x86).

Usage (from the repository root):
  ../bin/pyt -t 120 work/tudiff_3011/tdis.py ppc IMAGE.bin START END        e.g. 0x822ac0c8 0x822ac2a0
  ../bin/pyt -t 120 work/tudiff_3011/tdis.py x86 EXE START END
  ../bin/pyt -t 120 work/tudiff_3011/tdis.py f32 EXE ADDR [N]              N little-endian floats at a PC address
Output on stdout only (the caller writes it to local_results when it is kept). Exit 0.
"""
import sys
import struct
import capstone

BASE = 0x82000000


def pe_off(d, va):
    pe = struct.unpack_from('<I', d, 0x3c)[0]
    ns = struct.unpack_from('<H', d, pe + 6)[0]
    osz = struct.unpack_from('<H', d, pe + 0x14)[0]
    ib = struct.unpack_from('<I', d, pe + 0x34)[0]
    sh = pe + 0x18 + osz
    for i in range(ns):
        vs, va0, rs, rp = struct.unpack_from('<IIII', d, sh + 40 * i + 8)
        if va0 <= va - ib < va0 + max(vs, rs):
            return rp + va - ib - va0
    return -1


def main(argv):
    kind, path, a = argv[0], argv[1], int(argv[2], 16)
    d = open(path, 'rb').read()
    if kind == 'f32':
        n = int(argv[3]) if len(argv) > 3 else 1
        o = pe_off(d, a)
        for k in range(n):
            raw = d[o + 4 * k:o + 4 * k + 4]
            print('0x%x %s %g' % (a + 4 * k, raw.hex(), struct.unpack('<f', raw)[0]))
        return 0
    b = int(argv[3], 16)
    if kind == 'ppc':
        md = capstone.Cs(capstone.CS_ARCH_PPC, capstone.CS_MODE_32 | capstone.CS_MODE_BIG_ENDIAN)
        code = d[a - BASE:b - BASE]
    else:
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        o = pe_off(d, a)
        code = d[o:o + (b - a)]
    for ins in md.disasm(code, a):
        print('%08x  %-20s %s %s' % (ins.address, ins.bytes.hex(), ins.mnemonic, ins.op_str))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
