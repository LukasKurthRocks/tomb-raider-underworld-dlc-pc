"""Every read of a weapon tuning record field T+X after a component query 0x36 in a 32-bit PE (tru.exe), read-only
(WT1 2026-12-06: who reads T+0x6c, the value that is 60.0 on the golden shotgun and 30.0 on the shotgun).

For each `call QUERY` whose argument list holds `push 0x36` (within the 4 instructions before the call), the scan
walks forward in a straight line (branches not taken, jmp read through, stop at ret / int3 or after --max
instructions) and
tracks where the returned pointer T lives: registers (mov r2, r1) and esp-relative stack slots (esp offset kept
through push / pop / add / sub esp). It prints every memory operand [Treg + X] with the instruction, every store of
T into a non-stack field (T cached in a struct) and every `push Treg` before a call (T passed on).

This is a linear approximation: a register that is reloaded on another path can be missed, and code after a
branch target is read as if the branch fell through. Each hit is meant to be checked with tools/pe_dis.py.

Usage (from the repository root):
  ../bin/pyt -t 110 work/wt1_0612/tune_field_reads.py EXE [--query 5b36f0] [--id 36] [--field 6c[,X..]]
      [--max 400] [--out FILE] [--func ADDR:ARGNO[,..]]
    --func  instead of the query calls: start at function ADDR with T in stack argument ARGNO (1 = first, cdecl /
            stdcall; frame-ebp functions are followed through `mov ebp, esp`)
"""
import sys, os
import capstone
from capstone import x86
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import pe_callers as PE

FULL = {x86.X86_REG_EAX: 'eax', x86.X86_REG_EBX: 'ebx', x86.X86_REG_ECX: 'ecx', x86.X86_REG_EDX: 'edx',
        x86.X86_REG_ESI: 'esi', x86.X86_REG_EDI: 'edi', x86.X86_REG_EBP: 'ebp'}
SUB = {x86.X86_REG_AX: x86.X86_REG_EAX, x86.X86_REG_AL: x86.X86_REG_EAX, x86.X86_REG_AH: x86.X86_REG_EAX,
       x86.X86_REG_BX: x86.X86_REG_EBX, x86.X86_REG_BL: x86.X86_REG_EBX, x86.X86_REG_BH: x86.X86_REG_EBX,
       x86.X86_REG_CX: x86.X86_REG_ECX, x86.X86_REG_CL: x86.X86_REG_ECX, x86.X86_REG_CH: x86.X86_REG_ECX,
       x86.X86_REG_DX: x86.X86_REG_EDX, x86.X86_REG_DL: x86.X86_REG_EDX, x86.X86_REG_DH: x86.X86_REG_EDX,
       x86.X86_REG_SI: x86.X86_REG_ESI, x86.X86_REG_DI: x86.X86_REG_EDI, x86.X86_REG_BP: x86.X86_REG_EBP}


def full(r):
    return SUB.get(r, r)


def disasm_all(exe, secs):
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    ins = []
    for name, va, raw_off, size, chars in secs:
        if not chars & 0x20000000: continue
        code = exe[raw_off:raw_off + size]
        off = 0
        while off < len(code):
            got = False
            for i in md.disasm(code[off:], va + off):
                ins.append(i)
                off = i.address - va + i.size
                got = True
            if not got: off += 1
    return ins


def is_query_call(ins, n, query, qid):
    i = ins[n]
    if i.mnemonic != 'call' or i.operands[0].type != x86.X86_OP_IMM or i.operands[0].imm != query: return False
    for k in range(max(0, n - 4), n):
        p = ins[k]
        if p.mnemonic == 'push' and p.operands[0].type == x86.X86_OP_IMM and p.operands[0].imm == qid: return True
    return False


def written_regs(i):
    try:
        _, wr = i.regs_access()
    except capstone.CsError:
        return set()
    return {full(r) for r in wr}


def slot_key(m, esp, ebp_esp):
    """Stack cell key of a memory operand (esp- or frame-ebp-relative), None if it is not a stack cell."""
    if m.mem.index != 0: return None
    if m.mem.base == x86.X86_REG_ESP: return m.mem.disp - esp
    if m.mem.base == x86.X86_REG_EBP and ebp_esp is not None: return m.mem.disp - ebp_esp
    return None


def walk(ins, first, maxn, regs, slots):
    regs, slots = set(regs), set(slots)
    esp = 0
    ebp_esp = None
    out = []
    for k in range(first, min(len(ins), first + maxn)):
        i = ins[k]
        if i.mnemonic in ('ret', 'int3'): break
        if not regs and not slots: break
        ops = i.operands
        if i.mnemonic == 'mov' and len(ops) == 2 and ops[0].type == x86.X86_OP_REG and ops[0].reg == x86.X86_REG_EBP \
                and ops[1].type == x86.X86_OP_REG and ops[1].reg == x86.X86_REG_ESP:
            ebp_esp = esp
            continue
        # memory operands that use a T register as base
        for o in ops:
            if o.type == x86.X86_OP_MEM and o.mem.base in regs and o.mem.index == 0 and i.mnemonic != 'lea':
                out.append(('read' if o.access & capstone.CS_AC_READ or o is not ops[0] else 'write',
                            o.mem.disp, i, FULL.get(o.mem.base, i.reg_name(o.mem.base))))
        # T passed on
        if i.mnemonic == 'push' and ops[0].type == x86.X86_OP_REG and ops[0].reg in regs:
            out.append(('push', None, i, i.reg_name(ops[0].reg)))
        # moves of T
        if i.mnemonic == 'mov' and len(ops) == 2:
            d, s = ops
            if d.type == x86.X86_OP_MEM and s.type == x86.X86_OP_REG and s.reg in regs:
                key = slot_key(d, esp, ebp_esp)
                if key is not None:
                    slots.add(key)
                else:
                    out.append(('store', d.mem.disp, i, i.reg_name(d.mem.base) if d.mem.base else '-'))
            if d.type == x86.X86_OP_REG and s.type == x86.X86_OP_REG and s.reg in regs:
                regs.add(full(d.reg))
                continue
            if d.type == x86.X86_OP_REG and s.type == x86.X86_OP_MEM and slot_key(s, esp, ebp_esp) in slots:
                regs.add(full(d.reg))
                continue
        # esp bookkeeping
        if i.mnemonic == 'push': esp += 4
        elif i.mnemonic == 'pop': esp -= 4
        elif i.mnemonic in ('add', 'sub') and ops[0].type == x86.X86_OP_REG and ops[0].reg == x86.X86_REG_ESP \
                and ops[1].type == x86.X86_OP_IMM:
            # positive esp delta = more stack in use; slots are keyed by offset from the start esp
            esp += -ops[1].imm if i.mnemonic == 'add' else ops[1].imm
        if i.mnemonic == 'call':
            regs -= {x86.X86_REG_EAX, x86.X86_REG_ECX, x86.X86_REG_EDX}
            continue
        for r in written_regs(i):
            regs.discard(r)
    # slot key = disp - (bytes pushed since the call): the same stack cell gives the same key
    return out


def main(argv):
    query, qid, fields, maxn, outp, funcs = 0x5b36f0, 0x36, None, 400, None, None
    for flag in ('--query', '--id', '--field', '--max', '--out', '--func'):
        if flag in argv:
            k = argv.index(flag)
            v = argv[k + 1]
            del argv[k:k + 2]
            if flag == '--query': query = int(v, 16)
            elif flag == '--id': qid = int(v, 16)
            elif flag == '--field': fields = {int(x, 16) for x in v.split(',')}
            elif flag == '--max': maxn = int(v)
            elif flag == '--func': funcs = [(int(a, 16), int(b)) for a, b in (x.split(':') for x in v.split(','))]
            else: outp = v
    if not argv:
        print(__doc__)
        return 2
    exe = open(argv[0], 'rb').read()
    base, secs = PE.sections(exe)
    ins = disasm_all(exe, secs)
    lines = []
    nsites = 0
    perfield = {}
    starts = []
    if funcs:
        where = {i.address: n for n, i in enumerate(ins)}
        for addr, argno in funcs:
            if addr not in where:
                lines.append('== function 0x%08x: not an instruction start in the linear sweep' % addr)
                continue
            starts.append((where[addr], set(), {4 * argno}, 'function 0x%08x, T = stack argument %d' % (addr, argno)))
    else:
        for n in range(len(ins)):
            if is_query_call(ins, n, query, qid):
                starts.append((n + 1, {x86.X86_REG_EAX}, set(), 'query call 0x%08x' % ins[n].address))
    for first, regs, slots, title in starts:
        nsites += 1
        hits = walk(ins, first, maxn, regs, slots)
        shown = [h for h in hits if fields is None or h[1] in fields or h[0] in ('push', 'store')]
        if fields is not None and not any(h[1] in fields and h[0] in ('read', 'write') for h in hits): continue
        lines.append('== ' + title)
        for kind, disp, i, reg in shown:
            d = '' if disp is None else '+0x%x' % disp
            lines.append('   %-5s %-6s %08x  %s %s   (T in %s)' % (kind, d, i.address, i.mnemonic, i.op_str, reg))
            if kind in ('read', 'write'): perfield.setdefault(disp, set()).add(first)
    lines.append('')
    lines.append('%d start(s) (query-0x%x calls or --func); fields read after them (field: number of starts):'
                 % (nsites, qid))
    for d in sorted(perfield):
        lines.append('   +0x%x: %d' % (d, len(perfield[d])))
    text = '\n'.join(lines) + '\n'
    if outp:
        open(outp, 'w', encoding='utf-8', newline='\n').write(text)
        print('%s: %d lines' % (outp, len(lines)))
    else:
        print(text)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
