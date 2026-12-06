"""PC exe: places that read a signed byte at +4 and compare it with a small bound (read-only, GS5 2026-12-06).

The weapon kind is the s8 at +4 of the weapon tuning record (ENGINE "Golden shotgun as a port"). On the Xbox the
users were found by register flow (work/gs5_0612/wkind_flow.py); on PC this lists every
`movsx/movzx r32, byte ptr [base+4]` followed within --win instructions by `cmp <that reg>, N` (N in --imm) and
says whether a jump table (`jmp dword ptr [reg*4+table]`) follows. Candidates only: many records have a byte at +4.

Usage (repo root): ../bin/pyt -t 300 work/gs5_0612/pe_kind_cmp.py EXE --out OUT.txt [--imm 3,4,5] [--win 6]
"""
import sys, os
import capstone
from capstone import x86
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import pe_callers as PE


def main(argv):
    def opt(n, dflt):
        if n in argv:
            k = argv.index(n); v = argv[k + 1]; del argv[k:k + 2]; return v
        return dflt
    out = opt('--out', None); imms = {int(x, 0) for x in opt('--imm', '3,4,5').split(',')}; win = int(opt('--win', '6'))
    exe = open(argv[0], 'rb').read()
    base, secs = PE.sections(exe)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    L = []
    for name, va, raw_off, size, chars in secs:
        if not chars & 0x20000000: continue
        code = exe[raw_off:raw_off + size]
        off = 0
        pend = []                                   # [(addr, reg, words left, hits)]
        while off < len(code):
            got = False
            for i in md.disasm(code[off:], va + off):
                off = i.address - va + i.size
                got = True
                keep = []
                for p in pend:
                    a, reg, left, hits = p
                    if i.mnemonic == 'cmp' and len(i.operands) == 2 and i.operands[0].type == x86.X86_OP_REG \
                            and i.operands[0].reg == reg and i.operands[1].type == x86.X86_OP_IMM \
                            and i.operands[1].imm in imms:
                        hits.append('%08x cmp %d' % (i.address, i.operands[1].imm))
                    if i.mnemonic == 'jmp' and i.operands and i.operands[0].type == x86.X86_OP_MEM \
                            and i.operands[0].mem.index == reg and i.operands[0].mem.scale == 4:
                        hits.append('%08x jmp table 0x%x' % (i.address, i.operands[0].mem.disp & 0xffffffff))
                    if left > 1:
                        keep.append((a, reg, left - 1, hits))
                    elif hits:
                        L.append('%08x  %s' % (a, ' | '.join(hits)))
                pend = keep
                if i.mnemonic in ('movsx', 'movzx') and len(i.operands) == 2 and i.operands[1].type == x86.X86_OP_MEM \
                        and i.operands[1].size == 1 and i.operands[1].mem.disp == 4 and i.operands[1].mem.index == 0:
                    pend.append((i.address, i.operands[0].reg, win, []))
            if not got: off += 1
    text = '%d place(s)\n' % len(L) + '\n'.join(L) + '\n'
    if out: open(out, 'w', encoding='utf-8').write(text)
    print('%d place(s)' % len(L))
    for line in L:
        if 'jmp table' in line or 'cmp 5' in line: print(line)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
