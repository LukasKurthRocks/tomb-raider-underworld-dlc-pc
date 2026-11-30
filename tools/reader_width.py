"""Reader width of a data structure in a 32-bit PE (tru.exe): every memory access through a register (or stack slot)
that holds the structure base, collected per offset with its width and instruction (read-only; D8, 2026-11-29).

Why: a converted DTP word must keep the Xbox byte order when the engine reads it as single bytes (u8 flags, RGB) and
be swapped as u16 / u32 when it reads words. The base game often has no informative sample (zeros, same bytes in all
four places); the code that reads the record decides. Hand-made precedents: U4 light records (0x5c6530 reads +0x50 ..
+0xb7 / +0xd4 as bytes), uber joint type 7 +0x5c (0x4d24c0 / 0x4d2550 movzx byte), workspace docs
Befund-Audit2-2911.md section 2.4.

Analysis: recursive descent from FUNC (both arms of every jcc, direct jmp, switch tables `jmp [idx*4 + table]`), one
abstract state per path: which registers hold `base + k` (B) or a stack address (S, relative to the entry esp),
which stack slots hold `base + k` (push / pop, [esp + d], [ebp + d] after `mov ebp, esp`). mov / lea / add / sub /
push / pop / xchg move the base; any other write drops the register; a call drops eax / ecx / edx (esp after a call:
callee pop from its first `ret n`, indirect call -> esp unknown). With --follow N direct callees are analysed too,
with the B registers and B stack arguments of the call site (thiscall ecx, eax / esi / edi passing, stack args).
Every memory operand whose base register is B gives one access {offset = k + disp, width = operand size, mnemonic,
read / write, address, call path}; an index register gives an indexed access (array inside the record).

Field type per 4-byte word (classify): `u8` = only byte accesses, `u16` = only word accesses, `u32` = only dword
(integer), `f32` = only x87 / SSE float, `f64`, `mixed` (several widths: report, never a rule by itself).

Usage (from the repository root):
  ../bin/pyt -t 600 tools/reader_width.py EXE scan FUNC BASE[,BASE..] [--to VA] [--follow N] [--tsv OUT.tsv]
        [--expect OFF:W[,OFF:W..]] [--words]
      BASE = REG (REG holds offset 0), REG@K (REG holds base + K, hex), arg1 / arg2 .. (stack argument n at entry)
      --expect: exit 1 when an expected (offset, width) access is missing
  ../bin/pyt -t 600 tools/reader_width.py EXE known [NAME]      the registry KNOWN below (structure readers)
  ../bin/pyt -t 600 tools/reader_width.py EXE selftest           calibration: every hand-proven field must come back
Exit code: 0 = ok, 1 = an expected access missing (scan --expect / selftest), 2 = usage error.
"""
import sys, os, struct, collections
import capstone
from capstone import x86
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pe_callers as PE

FULL = {}
for _full, _parts in (('eax', 'al ah ax'), ('ebx', 'bl bh bx'), ('ecx', 'cl ch cx'), ('edx', 'dl dh dx'),
                      ('esi', 'si sil'), ('edi', 'di dil'), ('ebp', 'bp bpl'), ('esp', 'sp spl')):
    FULL[_full] = _full
    for _p in _parts.split(): FULL[_p] = _full
GPR = ('eax', 'ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp')
FLOAT_MN = ('fld', 'fst', 'fstp', 'fcom', 'fcomp', 'fadd', 'fsub', 'fsubr', 'fmul', 'fdiv', 'fdivr', 'movss',
            'comiss', 'ucomiss', 'addss', 'subss', 'mulss', 'divss', 'cvtss2sd', 'maxss', 'minss', 'movsd', 'comisd',
            'ucomisd')
INT_FLOAT_MN = ('fild', 'fist', 'fistp', 'fiadd', 'fimul', 'ficom', 'ficomp', 'fisub', 'fidiv')

# Structure readers (D8 registry). base = entry state; expect = hand-proven (offset, width) that must come back.
KNOWN = [
    {'name': 'U4 light record build', 'func': 0x5c6530, 'base': ['eax'], 'follow': 0,
     'struct': 'U4 unit light record (0xe0 B; Level +0x74 -> unit DTP +4 list)',
     'expect': [(0x51, 1), (0x52, 1), (0x53, 1), (0x54, 1), (0x88, 1), (0xa8, 1), (0xd4, 1)],
     'proof': 'workspace docs Befund-Audit2-2911.md 2.4 (0x5c6560 movzx +0x51..+0x53, 0x5c65f8 +0x88, 0x5c6788 +0xa8, '
              '0x5c6653 +0xd4)'},
    {'name': 'Uber joint type 7 limits', 'func': 0x4d24c0, 'base': ['esi@10'], 'follow': 0,
     'struct': 'uber joint record type 7 (esi = record + 0x10)',
     'expect': [(0x5c, 1)], 'proof': 'tools/uber_record_order_fix.py R4 (0x4d24c0 movzx byte [rec+0x5c] -> 0x4d9f50)'},
    {'name': 'Uber joint type 7 motors', 'func': 0x4d2550, 'base': ['esi@10'], 'follow': 0,
     'struct': 'uber joint record type 7 (esi = record + 0x10)',
     'expect': [(0x5c, 1)], 'proof': 'tools/uber_record_order_fix.py R4 (0x4d2550 -> 0x4da0c0)'},
    {'name': 'Uber joint build', 'func': 0x4d8000, 'base': ['arg1'], 'follow': 2,
     'struct': 'uber joint record (argument 1 of action 9; 0x4d8209 lea [rec+0x10] -> 0x4d4690 -> per runtime type)',
     'expect': [(0x0, 1), (0xc, 1), (0xd, 1), (0x5c, 1)],
     'proof': 'R1 (+0xc / +0xd movzx in 0x4d8000), R4 (+0x5c via 0x4d4690 case type 10 -> 0x4d24c0), '
              'workspace docs Befund-Drachen-Platten-2811.md 3'},
    {'name': 'Uber transition start', 'func': 0x4d4a00, 'base': ['arg1'], 'follow': 1,
     'struct': 'uber node transition (0x38 B; thiscall uber, arg1 = transition)',
     'expect': [(0x2a, 2), (0x34, 1)],
     'proof': 'docs/ENGINE.md section 9 "Start transition" / "TRANS +0x34" (flag byte, anim u16 +0x2a), R6'},
]


class Exe:
    def __init__(self, path):
        self.raw = open(path, 'rb').read()
        self.base, self.secs = PE.sections(self.raw)
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.md.detail = True
        self._ins = {}
        self._pop = {}

    def off(self, va):
        for _, sva, rptr, size, ch in self.secs:
            if sva <= va < sva + size: return rptr + va - sva
        return -1

    def is_code(self, va):
        for _, sva, rptr, size, ch in self.secs:
            if sva <= va < sva + size: return bool(ch & 0x20000000)
        return False

    def dword(self, va):
        o = self.off(va)
        return struct.unpack_from('<I', self.raw, o)[0] if o >= 0 else None

    def ins(self, va):
        if va not in self._ins:
            o = self.off(va); r = None
            if o >= 0:
                for i in self.md.disasm(self.raw[o:o + 16], va, 1): r = i
            self._ins[va] = r
        return self._ins[va]

    def callee_pop(self, va):
        """bytes the callee pops (imm of its first ret within 0x3000 B of linear sweep), None = unknown"""
        if va not in self._pop:
            r = None; o = self.off(va)
            if o >= 0:
                md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
                for i in md.disasm(self.raw[o:o + 0x3000], va):
                    if i.mnemonic == 'ret':
                        r = int(i.op_str, 16) if i.op_str else 0; break
                    if i.mnemonic == 'int3': break
            self._pop[va] = r
        return self._pop[va]


DEREF = set()      # owner offsets: `mov R, [owner + D]` with D in DEREF loads the structure base (spec REG>D)


def parse_base(spec):
    """'esi' / 'esi@10' / 'arg1' -> (kind, key, ('B', k)); 'ecx>80' / 'arg1>80' -> the register / argument holds an
    owner object whose dword +0x80 is the structure base -> (kind, key, ('O', 0))"""
    val = ('B', 0)
    if '>' in spec:
        spec, d = spec.split('>'); DEREF.add(int(d, 16)); val = ('O', 0)
    elif '@' in spec:
        spec, kk = spec.split('@'); val = ('B', int(kk, 16))
    if spec.startswith('arg'): return ('slot', 4 * int(spec[3:]), val)
    return ('reg', spec, val)


class State:
    __slots__ = ('regs', 'slots')

    def __init__(self, regs=None, slots=None):
        self.regs = dict(regs or {})      # reg -> ('B', k) | ('S', frame offset)
        self.slots = dict(slots or {})    # frame offset -> ('B', k)

    def key(self):
        return (tuple(sorted(self.regs.items())), tuple(sorted(self.slots.items())))

    def copy(self):
        return State(self.regs, self.slots)


def mem_addr(st, m, md):
    """value of base + disp of a memory operand when the base is known (no index): ('B'|'S', value) or None"""
    if m.base == 0 or m.index != 0: return None
    v = st.regs.get(FULL.get(md.reg_name(m.base), ''))
    if v is None: return None
    return (v[0], v[1] + m.disp)


def array_seeds(E, d1, lo, hi, window=6, direct=False):
    """element loads of pointer arrays held at +d1: `mov RA, [X + d1]` and within `window` instructions
    `mov RB, [RA + idx*4]` (RA not rewritten in between) -> [(address after the load, RB)];
    direct: every `mov RA, [X + d1]` itself (a pointer field at +d1, e.g. the running transition uber +0x80)"""
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32); md.detail = True; md.skipdata = True
    out = []
    for _, sva, rptr, size, ch in E.secs:
        if not (ch & 0x20000000): continue
        a0, a1 = max(sva, lo), min(sva + size, hi)
        if a0 >= a1: continue
        ins = list(md.disasm(E.raw[rptr + a0 - sva: rptr + a1 - sva], a0))
        for n, i in enumerate(ins):
            if i.mnemonic != 'mov' or i.id == 0: continue
            try: ops = i.operands
            except capstone.CsError: continue
            if len(ops) != 2 or ops[0].type != x86.X86_OP_REG or ops[1].type != x86.X86_OP_MEM: continue
            m = ops[1].mem
            if m.base == 0 or m.index != 0 or m.disp != d1 or ops[1].size != 4: continue
            ra = FULL.get(md.reg_name(ops[0].reg))
            if direct:
                out.append((i.address + i.size, ra)); continue
            for j in ins[n + 1:n + 1 + window]:
                try: jo = j.operands
                except capstone.CsError: break
                if j.mnemonic == 'mov' and len(jo) == 2 and jo[0].type == x86.X86_OP_REG and \
                        jo[1].type == x86.X86_OP_MEM and jo[1].mem.index != 0 and jo[1].mem.scale == 4 and \
                        jo[1].mem.disp == 0 and FULL.get(md.reg_name(jo[1].mem.base)) == ra and jo[1].size == 4:
                    out.append((j.address + j.size, FULL.get(md.reg_name(jo[0].reg)))); break
                try: _, wr = j.regs_access()
                except capstone.CsError: wr = []
                if ra in [FULL.get(md.reg_name(r)) for r in wr] or j.mnemonic in ('call', 'ret', 'jmp'): break
    return out


def analyse(E, func, init, to=None, follow=0, path=(), memo=None, out=None, calls=None, budget=None, lo=None):
    """recursive descent from func with State init; appends accesses to out, call notes to calls"""
    if memo is None: memo = set()
    if out is None: out = []
    if calls is None: calls = []
    if budget is None: budget = [200000]
    md = E.md
    seen = set()
    work = [(func, init)]
    lo_lim = func if lo is None else lo; hi_lim = to if to else func + 0x4000
    while work and budget[0] > 0:
        va, st = work.pop()
        while budget[0] > 0:
            budget[0] -= 1
            sk = (va, st.key())
            if sk in seen: break
            seen.add(sk)
            if not (lo_lim <= va < hi_lim) or not E.is_code(va): break
            i = E.ins(va)
            if i is None: break
            nxt = va + i.size
            mn = i.mnemonic
            try:
                ops = list(i.operands)
            except capstone.CsError:
                ops = []
            # 1) record accesses through the base
            for op in ops:
                if op.type != x86.X86_OP_MEM or mn in ('lea', 'nop'): continue
                m = op.mem
                if m.base == 0: continue
                v = st.regs.get(FULL.get(md.reg_name(m.base), ''))
                if v is None or v[0] != 'B': continue
                acc = ('r' if op.access & capstone.CS_AC_READ else '') + ('w' if op.access & capstone.CS_AC_WRITE else '')
                if mn.startswith('cmp') or mn.startswith('test') or mn.startswith('fcom') or mn.startswith('fucom') or \
                        mn.startswith('ficom') or mn in ('comiss', 'ucomiss', 'comisd', 'ucomisd'):
                    acc = 'r'
                out.append({'off': v[1] + m.disp, 'w': op.size, 'mn': mn, 'acc': acc or 'r', 'va': va,
                            'idx': md.reg_name(m.index) if m.index else '', 'scale': m.scale if m.index else 0,
                            'path': path, 'text': '%s %s' % (mn, i.op_str)})
            # 2) control flow
            if mn == 'ret':
                break
            if mn == 'jmp':
                if ops and ops[0].type == x86.X86_OP_IMM:
                    t = ops[0].imm & 0xffffffff
                    if lo_lim <= t < hi_lim: va = t; continue
                    if follow > 0 and E.is_code(t):         # tail call: the callee runs with this state
                        tail_call(E, i, t, st, path, follow, memo, out, calls, budget)
                    break
                if ops and ops[0].type == x86.X86_OP_MEM and ops[0].mem.base == 0 and ops[0].mem.index != 0 \
                        and ops[0].mem.scale == 4:
                    tab = ops[0].mem.disp & 0xffffffff
                    for n in range(256):
                        t = E.dword(tab + 4 * n)
                        if t is None or not (lo_lim <= t < hi_lim) or not E.is_code(t): break
                        work.append((t, st.copy()))
                break
            if mn.startswith('j') or mn in ('loop', 'loope', 'loopne', 'jecxz'):
                if ops and ops[0].type == x86.X86_OP_IMM:
                    t = ops[0].imm & 0xffffffff
                    if lo_lim <= t < hi_lim: work.append((t, st.copy()))
                va = nxt; continue
            # 3) state transfer
            st = step(E, i, mn, ops, st, path, follow, memo, out, calls, budget)
            if st is None: break
            va = nxt
    return out, calls


def enter_callee(E, i, t, st, ret_slot, path, follow, memo, out, calls, budget):
    """note a call (ret_slot 4) / tail jump (ret_slot 0) that receives the base; with follow > 0 analyse the callee
    with the B registers and the B stack arguments (callee slot +4n = caller [esp + 4n - ret_slot])"""
    esp = st.regs.get('esp')
    passed = {r: v for r, v in st.regs.items() if r in GPR and r != 'ebp' and v[0] in 'BO'}
    sargs = {}
    if esp is not None and esp[0] == 'S':
        for n in range(1, 9):
            v = st.slots.get(esp[1] + 4 * n - ret_slot)
            if v is not None: sargs[4 * n] = v
    volatile = any(r in passed for r in ('eax', 'ecx', 'edx'))
    if volatile or sargs or (t is not None and passed):
        calls.append({'va': i.address, 'target': t, 'regs': passed, 'args': sargs, 'path': path,
                      'text': '%s %s' % (i.mnemonic, i.op_str)})
    if follow > 0 and t is not None and E.is_code(t) and (passed or sargs):
        init = State(dict(passed), dict(sargs))
        init.regs['esp'] = ('S', 0)
        mk = (t, init.key())
        if mk not in memo:
            memo.add(mk)
            analyse(E, t, init, None, follow - 1, path + (i.address,), memo, out, calls, budget)


def tail_call(E, i, t, st, path, follow, memo, out, calls, budget):
    enter_callee(E, i, t, st, 0, path, follow, memo, out, calls, budget)


def step(E, i, mn, ops, st, path, follow, memo, out, calls, budget):
    md = E.md
    st = st.copy()
    R = st.regs
    regname = lambda op: FULL.get(md.reg_name(op.reg), md.reg_name(op.reg))
    esp = R.get('esp')

    def drop_written():
        try:
            _, wr = i.regs_access()
        except capstone.CsError:
            wr = []
        for r in wr:
            f = FULL.get(md.reg_name(r))
            if f: R.pop(f, None)

    if mn == 'push':
        val = None
        if ops and ops[0].type == x86.X86_OP_REG: val = R.get(regname(ops[0]))
        if esp is not None and esp[0] == 'S':
            ne = esp[1] - 4; R['esp'] = ('S', ne)
            if val is not None and val[0] in 'BO': st.slots[ne] = val
            else: st.slots.pop(ne, None)
        return st
    if mn == 'pop':
        if ops and ops[0].type == x86.X86_OP_REG:
            r = regname(ops[0]); v = st.slots.get(esp[1]) if esp is not None and esp[0] == 'S' else None
            if r == 'esp': R.pop('esp', None); return st
            if v is not None: R[r] = v
            else: R.pop(r, None)
        if esp is not None and esp[0] == 'S': R['esp'] = ('S', esp[1] + 4)
        return st
    if mn == 'call':
        t = ops[0].imm & 0xffffffff if ops and ops[0].type == x86.X86_OP_IMM else None
        enter_callee(E, i, t, st, 4, path, follow, memo, out, calls, budget)
        for r in ('eax', 'ecx', 'edx'): R.pop(r, None)
        if esp is not None and esp[0] == 'S':
            p = E.callee_pop(t) if t is not None else None
            if p is None: R.pop('esp', None)
            else: R['esp'] = ('S', esp[1] + p)
        return st
    if mn in ('mov', 'movzx', 'movsx') and len(ops) == 2 and ops[0].type == x86.X86_OP_REG:
        d = regname(ops[0]); s = ops[1]
        if mn == 'mov' and s.type == x86.X86_OP_REG and s.size == 4:
            v = R.get(regname(s))
            if v is not None: R[d] = v
            else: R.pop(d, None)
            return st
        if mn == 'mov' and s.type == x86.X86_OP_MEM and s.size == 4:
            a = mem_addr(st, s.mem, md)
            v = st.slots.get(a[1]) if a is not None and a[0] == 'S' else None
            if a is not None and a[0] == 'O' and a[1] in DEREF: v = ('B', 0)     # owner + D = structure pointer
            if v is not None: R[d] = v
            else: R.pop(d, None)
            return st
        R.pop(d, None)
        return st
    if mn == 'mov' and len(ops) == 2 and ops[0].type == x86.X86_OP_MEM:
        a = mem_addr(st, ops[0].mem, md)
        if a is not None and a[0] == 'S':
            v = R.get(regname(ops[1])) if ops[1].type == x86.X86_OP_REG else None
            if v is not None and v[0] in 'BO' and ops[0].size == 4: st.slots[a[1]] = v
            else: st.slots.pop(a[1], None)
        return st
    if mn == 'lea' and len(ops) == 2 and ops[0].type == x86.X86_OP_REG:
        d = regname(ops[0]); a = mem_addr(st, ops[1].mem, md)
        if a is not None: R[d] = a
        else: R.pop(d, None)
        return st
    if mn in ('add', 'sub') and len(ops) == 2 and ops[0].type == x86.X86_OP_REG and ops[1].type == x86.X86_OP_IMM:
        d = regname(ops[0]); v = R.get(d)
        if v is not None and ops[0].size == 4:
            k = ops[1].imm if mn == 'add' else -ops[1].imm
            R[d] = (v[0], v[1] + k)
        else: R.pop(d, None)
        return st
    if mn == 'and' and len(ops) == 2 and ops[0].type == x86.X86_OP_REG and regname(ops[0]) == 'esp':
        R['esp'] = ('S', -0x100000)                         # aligned frame: a separate area of stack slots
        return st
    if mn == 'xchg' and len(ops) == 2 and ops[0].type == x86.X86_OP_REG and ops[1].type == x86.X86_OP_REG:
        a, b = regname(ops[0]), regname(ops[1]); va_, vb = R.get(a), R.get(b)
        R.pop(a, None); R.pop(b, None)
        if vb is not None: R[a] = vb
        if va_ is not None: R[b] = va_
        return st
    if (mn in ('cmp', 'test') or mn.startswith('f')) and mn not in ('fnstsw', 'fstsw'):
        return st                                           # no general-purpose register written
    drop_written()
    # writes into stack slots (any other instruction) forget the slot
    for op in ops:
        if op.type == x86.X86_OP_MEM and op.access & capstone.CS_AC_WRITE:
            a = mem_addr(st, op.mem, md)
            if a is not None and a[0] == 'S': st.slots.pop(a[1], None)
    return st


def run(E, func, bases, to=None, follow=0):
    st = State({'esp': ('S', 0)}, {})
    for b in bases:
        kind, key, val = parse_base(b)
        if kind == 'reg': st.regs[key] = val
        else: st.slots[key] = val
    return analyse(E, func, st, to, follow)


def ftype(a):
    mn = a['mn']
    if mn in INT_FLOAT_MN: return 'i%d' % (8 * a['w'])
    if mn in FLOAT_MN or (mn.startswith('f') and mn not in ('fnstsw', 'fstsw')):
        return 'f%d' % (8 * a['w'])
    return 'i%d' % (8 * a['w'])


def by_offset(acc):
    d = collections.OrderedDict(); seen = set()
    for a in sorted(acc, key=lambda a: (a['off'], a['w'], a['va'])):
        if a['idx'] or (a['off'], a['va']) in seen: continue
        seen.add((a['off'], a['va']))
        d.setdefault(a['off'], []).append(a)
    return d


def classify_words(acc):
    """{word offset: (class, [(byte offset in word, type)])}"""
    words = collections.defaultdict(set)
    for a in acc:
        if a['idx']: continue
        o = a['off']; t = ftype(a)
        words[o - (o % 4)].add((o % 4, t))
    res = {}
    for w, s in sorted(words.items()):
        types = set(t for _, t in s)
        if types == {'i8'}: c = 'u8'
        elif types == {'i16'}: c = 'u16'
        elif types == {'i32'}: c = 'u32'
        elif types == {'f32'}: c = 'f32'
        elif types <= {'f64'}: c = 'f64'
        elif types <= {'f32', 'i32'} and all(b == 0 for b, _ in s): c = 'u32|f32'
        else: c = 'mixed'
        res[w] = (c, sorted(s))
    return res


def report(acc, calls, words=False, fh=None):
    p = lambda *x: print(*x, file=fh) if fh else print(*x)
    for off, lst in by_offset(acc).items():
        ws = sorted(set((ftype(a)) for a in lst))
        p('+0x%03x  %-10s n=%-3d %s' % (off & 0xffffffff if off >= 0 else off, ','.join(ws), len(lst),
                                        '; '.join('0x%x %s%s' % (a['va'], a['text'],
                                                                 (' (via %s)' % '>'.join('0x%x' % c for c in a['path']))
                                                                 if a['path'] else '') for a in lst[:4]) +
                                        (' ...' if len(lst) > 4 else '')))
    idx = [a for a in acc if a['idx']]
    for a in idx:
        p('+0x%03x  indexed %s*%d w=%d  0x%x %s' % (a['off'], a['idx'], a['scale'], a['w'], a['va'], a['text']))
    if words:
        p('-- field type per word --')
        for w, (c, s) in classify_words(acc).items():
            p('+0x%03x  %-8s %s' % (w, c, ' '.join('+%d:%s' % (b, t) for b, t in s)))
    if calls:
        p('-- calls that receive the base --')
        for c in calls:
            p('0x%x %-22s regs %s args %s%s' % (
                c['va'], c['text'], ','.join('%s=%s+0x%x' % (r, v[0], v[1]) for r, v in sorted(c['regs'].items())),
                ','.join('arg%d=%s+0x%x' % (so // 4, v[0], v[1]) for so, v in sorted(c['args'].items())),
                (' (via %s)' % '>'.join('0x%x' % x for x in c['path'])) if c['path'] else ''))


def check_expect(acc, expect):
    have = set((a['off'], a['w']) for a in acc if not a['idx'])
    return [(o, w) for o, w in expect if (o, w) not in have]


def write_tsv(path, acc):
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('offset\twidth\ttype\tacc\tva\tinstruction\tpath\tindex\n')
        for a in sorted(acc, key=lambda a: (a['off'], a['va'])):
            f.write('0x%x\t%d\t%s\t%s\t0x%x\t%s\t%s\t%s\n' % (
                a['off'], a['w'], ftype(a), a['acc'], a['va'], a['text'], '>'.join('0x%x' % c for c in a['path']),
                ('%s*%d' % (a['idx'], a['scale'])) if a['idx'] else ''))


def main(argv):
    if len(argv) < 2: print(__doc__); return 2
    E = Exe(argv[0]); cmd = argv[1]; rest = argv[2:]
    if cmd == 'scan':
        opt = {}
        for k in ('--to', '--follow', '--tsv', '--expect'):
            if k in rest: j = rest.index(k); opt[k] = rest[j + 1]; del rest[j:j + 2]
        words = '--words' in rest; rest = [x for x in rest if x != '--words']
        if len(rest) != 2: print(__doc__); return 2
        func = int(rest[0], 16); bases = rest[1].split(',')
        acc, calls = run(E, func, bases, int(opt['--to'], 16) if '--to' in opt else None, int(opt.get('--follow', 0)))
        report(acc, calls, words)
        if '--tsv' in opt: write_tsv(opt['--tsv'], acc)
        print('accesses: %d (offsets %d), calls with the base: %d' % (len(acc), len(by_offset(acc)), len(calls)))
        if '--expect' in opt:
            exp = [(int(x.split(':')[0], 16), int(x.split(':')[1])) for x in opt['--expect'].split(',')]
            miss = check_expect(acc, exp)
            print('expected %d, missing %d %s' % (len(exp), len(miss), ' '.join('+0x%x:%d' % m for m in miss)))
            return 1 if miss else 0
        return 0
    if cmd == 'arrays':
        opt = {}
        for k in ('--from', '--to', '--follow', '--tsv'):
            if k in rest: j = rest.index(k); opt[k] = rest[j + 1]; del rest[j:j + 2]
        words = '--words' in rest; direct = '--direct' in rest
        rest = [x for x in rest if x not in ('--words', '--direct')]
        if len(rest) != 1: print(__doc__); return 2
        d1 = int(rest[0], 16)
        lo = int(opt.get('--from', '0'), 16); hi = int(opt.get('--to', 'ffffffff'), 16)
        seeds = array_seeds(E, d1, lo, hi, direct=direct)
        acc, calls = [], []; memo = set(); budget = [2000000]
        for va, reg in seeds:
            st = State({'esp': ('S', -0x200000), reg: ('B', 0)}, {})
            analyse(E, va, st, va + 0x1000, int(opt.get('--follow', 0)), (va,), memo, acc, calls, budget, lo=va - 0x1000)
        report(acc, calls, words)
        if '--tsv' in opt: write_tsv(opt['--tsv'], acc)
        print('seeds (element loads of the array at +0x%x): %d; accesses: %d (offsets %d)' % (
            d1, len(seeds), len(acc), len(by_offset(acc))))
        return 0
    if cmd in ('known', 'selftest'):
        sel = [k for k in KNOWN if not rest or k['name'].lower().startswith(' '.join(rest).lower())]
        bad = 0
        for k in sel:
            acc, calls = run(E, k['func'], k['base'], None, k['follow'])
            miss = check_expect(acc, k['expect'])
            bad += len(miss)
            print('== %s  func 0x%x base %s  (%s)' % (k['name'], k['func'], ','.join(k['base']), k['struct']))
            if cmd == 'known': report(acc, calls, True)
            print('   expected %d, found %d, missing %d %s  [%s]' % (
                len(k['expect']), len(k['expect']) - len(miss), len(miss), ' '.join('+0x%x:%d' % m for m in miss),
                k['proof']))
        print('selftest: %d readers, %d expected fields missing' % (len(sel), bad))
        return 1 if bad else 0
    print(__doc__); return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
