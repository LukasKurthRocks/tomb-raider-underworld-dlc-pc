"""Disassemble several address ranges of the PC executable (x86) or of an Xbox 360 memory image (PowerPC) into one
text file (read-only helper of package PU1, 2026-12-06: script VM state set / start order).

The listing is game data and must stay outside the repository: --out has to point to a local results folder.

Usage (from the repository root):
  ../bin/pyt -t 110 work/pu1_0612/dis_ranges.py pe  EXE   --out FILE FROM-TO [FROM-TO ...]
  ../bin/pyt -t 110 work/pu1_0612/dis_ranges.py ppc IMAGE --out FILE FROM-TO [FROM-TO ...]
Addresses are hex; TO is exclusive. A range may carry a label: name=FROM-TO.
"""
import sys, os, struct
import capstone

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
import pe_callers as PE
import ppc_dis128 as P128

PPC_BASE = 0x82000000


def pe_offset(secs, address):
    for _, sva, rptr, size, _ in secs:
        if sva <= address < sva + size:
            return rptr + address - sva
    return -1


def pe_lines(blob, lo, hi):
    _, secs = PE.sections(blob)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.skipdata = True
    start = pe_offset(secs, lo)
    for ins in md.disasm(blob[start:start + (hi - lo)], lo):
        yield '%08x  %-20s %-7s %s' % (ins.address, ins.bytes.hex(), ins.mnemonic, ins.op_str)


def ppc_lines(blob, lo, hi):
    md = capstone.Cs(capstone.CS_ARCH_PPC, capstone.CS_MODE_32 | capstone.CS_MODE_BIG_ENDIAN)
    address = lo
    while address < hi:
        word = struct.unpack_from('>I', blob, address - PPC_BASE)[0]
        text = None
        if (word >> 26) in (5, 6) or ((word >> 26) == 4 and (word & 0x7f3) in P128.LS128):
            text = P128.vmx128(word)
        if text is None:
            ins = list(md.disasm(struct.pack('>I', word), address, 1))
            text = ('%s %s' % (ins[0].mnemonic, ins[0].op_str)) if ins else '.long 0x%08x' % word
        yield '0x%08x  %08x  %s' % (address, word, text)
        address += 4


def parse_range(text):
    label = ''
    if '=' in text:
        label, text = text.split('=', 1)
    lo, hi = text.split('-')
    return label, int(lo, 16), int(hi, 16)


def main(argv):
    if len(argv) < 5 or argv[0] not in ('pe', 'ppc') or argv[2] != '--out':
        print(__doc__.strip(), file=sys.stderr)
        return 2
    kind, image, out_path = argv[0], argv[1], argv[3]
    blob = open(image, 'rb').read()
    lines = []
    for spec in argv[4:]:
        label, lo, hi = parse_range(spec)
        lines.append('== %s 0x%08x .. 0x%08x' % (label, lo, hi))
        lines.extend(pe_lines(blob, lo, hi) if kind == 'pe' else ppc_lines(blob, lo, hi))
        lines.append('')
    with open(out_path, 'w', encoding='utf-8', newline='\n') as handle:
        handle.write('\n'.join(lines) + '\n')
    print('wrote %d lines to %s' % (len(lines), os.path.basename(out_path)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
