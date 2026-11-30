"""tsearch_3011 (read-only proposal, nothing is written): PC markup tuning getter 0x5d5930 with the TU branch for the
DLC 2 vein types (TU 0x8229ed50: type 21 -> [P+0x5c0], 22 -> [P+0x5c0]+0xa0, 23 -> [P+0x5c0]+0x140, P = [[gt+0xc]+0x50];
a null base falls back to the flag switch, PC 0x5d57a0 = TU 0x8229eb78). Prints the retail bytes from the exe, the
proposed bytes and both disassemblies; checks that the patch ends before the next function 0x5d5970.

Usage (from the repository root):  ../bin/pyt -t 60 work/tsearch_3011/patch_getter.py EXE
Exit 0 = exe holds the expected retail bytes and the proposal fits; 1 otherwise.
"""
import sys
import struct
import capstone

VA = 0x5d5930
NEXT = 0x5d5970
OLD = bytes.fromhex('56578b7c240c8bcf33f6e8018afeff83f815750ea194f0e7008b48508bb1c005000085f67508e845feffff5f5ec35f8bc65ec3')
NEW = bytes.fromhex(
    '56'              # push esi
    '57'              # push edi
    '8b7c240c'        # mov edi, [esp+0xc]          box
    '8bcf'            # mov ecx, edi
    '33f6'            # xor esi, esi
    'e8018afeff'      # call 0x5be340               markup type
    '83e815'          # sub eax, 0x15               type - 21
    '83f802'          # cmp eax, 2
    '7720'            # ja 0x5d5967                 not 21..23 -> flag switch
    '8b0d94f0e700'    # mov ecx, [0xe7f094]         gt+0xc (player)
    '8b4950'          # mov ecx, [ecx+0x50]         P
    '8bb1c0050000'    # mov esi, [ecx+0x5c0]        type block base
    '85f6'            # test esi, esi
    '740d'            # je 0x5d5967                 no base -> flag switch
    '69c0a0000000'    # imul eax, eax, 0xa0         0 / 0xa0 / 0x140
    '03f0'            # add esi, eax
    '8bc6'            # mov eax, esi
    '5f'              # pop edi
    '5e'              # pop esi
    'c3'              # ret
    'e834feffff'      # call 0x5d57a0               flag switch (box in edi, as before)
    '5f'              # pop edi
    '5e'              # pop esi
    'c3')             # ret


def sections(pe):
    off = struct.unpack_from('<I', pe, 0x3c)[0]
    nsec = struct.unpack_from('<H', pe, off + 6)[0]
    osz = struct.unpack_from('<H', pe, off + 20)[0]
    base = struct.unpack_from('<I', pe, off + 52)[0]
    out = []
    for i in range(nsec):
        s = off + 24 + osz + 40 * i
        vs, va, raw, rp = struct.unpack_from('<IIII', pe, s + 8)
        out.append((base + va, rp, max(vs, raw)))
    return out


def file_off(pe, a):
    for va, rp, sz in sections(pe):
        if va <= a < va + sz:
            return rp + a - va
    return -1


def dis(code, title):
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    print('== %s (%d bytes)' % (title, len(code)))
    for ins in md.disasm(code, VA):
        print('  %08x  %-16s %s %s' % (ins.address, ins.bytes.hex(), ins.mnemonic, ins.op_str))


def main(argv):
    pe = open(argv[0], 'rb').read()
    o = file_off(pe, VA)
    cur = pe[o:o + len(OLD)]
    ok = True
    print('exe %s: file offset 0x%x, bytes at 0x%x %s retail' % (argv[0], o, VA, '==' if cur == OLD else '!='))
    ok &= cur == OLD
    pad = pe[o + len(OLD):o + (NEXT - VA)]
    print('padding 0x%x..0x%x: %s' % (VA + len(OLD), NEXT, pad.hex()))
    ok &= set(pad) <= {0xcc}
    ok &= VA + len(NEW) <= NEXT
    print('proposal ends at 0x%x (next function 0x%x): %s' % (VA + len(NEW), NEXT, 'fits' if VA + len(NEW) <= NEXT else 'TOO LONG'))
    dis(OLD, 'retail 0x5d5930')
    dis(NEW, 'proposal 0x5d5930 (TU 0x8229ed50 logic)')
    print('old bytes: %s' % OLD.hex())
    print('new bytes: %s%s' % (NEW.hex(), 'cc' * (len(OLD) - len(NEW)) if len(NEW) < len(OLD) else ''))
    print('result: %s' % ('ok' if ok else 'NOT ok'))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
