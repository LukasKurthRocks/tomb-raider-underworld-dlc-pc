"""Weapon kind users by register flow in an Xbox 360 image (read-only, GS5 2026-12-06).

GS2's ppc_wtype_sites.py only looked at the words right after a query-0x36 call. This pass follows the answer
(the weapon tuning record T) through the rest of the function: register copies (or rA,rS,rS), stack spills
(stw to r1 / lwz back) and non-volatile registers across calls. Every `lbz rK,4(rT)` with rT holding T is a
read of the weapon kind (T+4). The kind register is then followed for --follow words and each use is listed:
compare immediates, shifts / multiplies (index scaling), indexed loads / stores (table access), adds, calls
(kind passed on as an argument), return (kind is the function result -> getter).

Also lists where T itself escapes into memory other than the stack (stw rT,d(rX), X != r1): reads of the kind
through such a stored pointer are not covered by this pass.

Linear scan, branches ignored (both paths merged) - an over-approximation, good enough to find candidates.

Usage (repo root): ../bin/pyt -t 110 work/gs5_0612/wkind_flow.py IMAGE.bin --out OUT.txt [--follow 24] [--query 0x36]
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import ppc_xrefs as X

VOLATILE = set(range(0, 13))


def word(d, a):
    return struct.unpack_from('>I', d, a - X.BASE)[0]


def fields(w):
    op = w >> 26
    rd, ra, rb = (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31
    imm = w & 0xffff
    simm = imm - 0x10000 if imm & 0x8000 else imm
    xo = (w >> 1) & 0x3ff
    return op, rd, ra, rb, imm, simm, xo


def is_call(w):
    return w == 0x4e800421 or (w >> 26 == 18 and (w & 1) == 1)


def dest(w):
    """register written by the instruction (None if none / unknown)"""
    op, rd, ra, rb, imm, simm, xo = fields(w)
    if op in (7, 8, 12, 13, 14, 15) or op in (32, 33, 34, 35, 40, 41, 42, 43):
        return rd
    if op in (20, 21, 23, 24, 25, 26, 27, 28, 29):
        return ra
    if op == 31:
        if xo in (444, 28, 60, 124, 284, 316, 412, 476, 954, 922, 24, 536, 792, 824, 26):
            return ra
        if xo in (23, 87, 279, 343, 55, 119, 311, 375, 266, 40, 8, 10, 136, 138, 104, 235, 491, 459, 75, 11, 339, 19):
            return rd
    return None


IDX_LOADS = {23: 'lwzx', 87: 'lbzx', 279: 'lhzx', 343: 'lhax', 535: 'lfsx', 599: 'lfdx', 151: 'stwx', 215: 'stbx',
             407: 'sthx', 663: 'stfsx'}


def kind_uses(d, a0, fe, kreg, follow):
    regs = {kreg}
    uses = []
    a = a0 + 4
    end = min(fe, a0 + 4 * (follow + 1))
    while a < end and regs:
        w = word(d, a)
        op, rd, ra, rb, imm, simm, xo = fields(w)
        txt = X.decode(d, a)
        if op in (10, 11) and ra in regs:
            uses.append('0x%08x cmp%s %d' % (a, 'lwi' if op == 10 else 'wi', imm if op == 10 else simm))
        elif op == 31 and xo in (0, 32) and (ra in regs or rb in regs):
            uses.append('0x%08x cmp reg' % a)
        elif op == 21 and rd in regs:
            sh = (w >> 11) & 31
            uses.append('0x%08x rlwinm sh=%d mb=%d me=%d' % (a, sh, (w >> 6) & 31, (w >> 1) & 31))
            regs.add(ra)
            a += 4; continue
        elif op == 7 and ra in regs:
            uses.append('0x%08x mulli %d' % (a, simm)); regs.add(rd); a += 4; continue
        elif op == 31 and xo in IDX_LOADS and (ra in regs or rb in regs):
            uses.append('0x%08x %s (TABLE)' % (a, IDX_LOADS[xo]))
        elif op == 31 and xo == 266 and (ra in regs or rb in regs):
            uses.append('0x%08x add' % a); regs.add(rd); a += 4; continue
        elif op == 31 and xo in (954, 922) and rd in regs:
            regs.add(ra); a += 4; continue
        elif op == 31 and xo == 444 and rd in regs and rd == rb:
            regs.add(ra); a += 4; continue
        elif op == 14 and ra in regs:
            uses.append('0x%08x addi %d' % (a, simm)); regs.add(rd); a += 4; continue
        elif op in (38, 39) and rd in regs:
            uses.append('0x%08x stb %d(r%d)' % (a, simm, ra))
        elif op in (36, 37) and rd in regs:
            uses.append('0x%08x stw %d(r%d)' % (a, simm, ra))
        elif op in (44, 45) and rd in regs:
            uses.append('0x%08x sth %d(r%d)' % (a, simm, ra))
        elif is_call(w):
            if regs & {3, 4, 5, 6, 7, 8, 9, 10}:
                uses.append('0x%08x call with kind in %s (%s)' % (a, sorted(regs & {3, 4, 5, 6, 7, 8, 9, 10}), txt))
            regs -= VOLATILE
            continue_a = a + 4
            a = continue_a; continue
        elif w == 0x4e800020:
            if 3 in regs:
                uses.append('0x%08x blr with kind in r3 (GETTER)' % a)
            break
        elif w == 0x4e800420:
            uses.append('0x%08x bctr (switch)' % a)
        dr = dest(w)
        if dr is not None and dr in regs:
            regs.discard(dr)
        a += 4
    return uses


def field_reads(d, secs, funcs, offs, follow):
    """--field mode: `lwz rT,OFF(rB)` (OFF = where a function stored T) followed within 4 words by `lbz rK,4(rT)`"""
    L = []
    for cs, ce in X.code_ranges(secs):
        for a in range(cs, ce - 32, 4):
            op, rd, ra, rb, imm, simm, xo = fields(word(d, a))
            if op != 32 or simm not in offs or ra == 1: continue
            for k in range(1, 5):
                w = word(d, a + 4 * k)
                o2, d2, a2, b2, i2, s2, x2 = fields(w)
                if o2 == 34 and a2 == rd and s2 == 4:
                    f = X.func_of(funcs, a)
                    fe = f[1] if f else a + 0x200
                    L.append('lwz 0x%08x off %d -> kind read 0x%08x func %s: %s' % (
                        a, simm, a + 4 * k, ('0x%08x' % f[0]) if f else '?',
                        '; '.join(kind_uses(d, a + 4 * k, fe, d2, follow)) or 'no use found'))
                    break
                if dest(w) == rd: break
    return L


def main(argv):
    def opt(n, dflt):
        if n in argv:
            k = argv.index(n); v = argv[k + 1]; del argv[k:k + 2]; return v
        return dflt
    out = opt('--out', None); follow = int(opt('--follow', '24')); q = int(opt('--query', '0x36'), 0)
    fld = opt('--field', None)
    d, secs = X.load(argv[0]); funcs = X.pdata(d, secs)
    if fld:
        L = field_reads(d, secs, funcs, {int(x, 0) for x in fld.split(',')}, follow)
        text = '%d place(s) read +4 through a stored pointer at %s\n' % (len(L), fld) + '\n'.join(L) + '\n'
        if out: open(out, 'w', encoding='utf-8').write(text)
        print(text, end='')
        return 0
    L = []; nsite = 0; nread = 0; nesc = 0; getters = []
    for cs, ce in X.code_ranges(secs):
        for a in range(cs, ce - 64, 4):
            if word(d, a) != (0x38800000 | q): continue
            call = None
            for k in range(1, 5):
                if is_call(word(d, a + 4 * k)): call = a + 4 * k; break
            if call is None: continue
            f = X.func_of(funcs, a)
            fe = f[1] if f else call + 0x400
            nsite += 1
            regs = {3}; slots = set(); reads = []; esc = []
            b = call + 4
            while b < fe:
                w = word(d, b)
                op, rd, ra, rb, imm, simm, xo = fields(w)
                if w == 0x38800000 | q and b != a:
                    nxt = [k for k in range(1, 5) if is_call(word(d, b + 4 * k))]
                    if nxt: break                      # next query 0x36 in the same function: new site
                if op == 34 and ra in regs and simm == 4:
                    reads.append((b, kind_uses(d, b, fe, rd, follow)))
                if op == 31 and xo == 444 and rd in regs and rd == rb:
                    regs.add(ra); b += 4; continue
                if op == 36 and rd in regs:
                    if ra == 1: slots.add(simm)
                    else: esc.append('0x%08x stw r%d,%d(r%d)' % (b, rd, simm, ra))
                if op == 32 and ra == 1 and simm in slots:
                    regs.add(rd); b += 4; continue
                if is_call(w):
                    regs -= VOLATILE; b += 4; continue
                if w == 0x4e800020: break
                dr = dest(w)
                if dr is not None and dr in regs and not (op == 31 and xo == 444 and rd in regs):
                    regs.discard(dr)
                b += 4
            if reads: nread += 1
            if esc: nesc += 1
            L.append('== query 0x%08x  call 0x%08x  func %s' % (a, call, ('0x%08x' % f[0]) if f else '?'))
            for rb_, us in reads:
                L.append('   kind read 0x%08x' % rb_)
                for u in us:
                    L.append('      ' + u)
                    if 'GETTER' in u: getters.append(f[0] if f else rb_)
            for e in esc:
                L.append('   escape ' + e)
    head = ['%d query-0x%x call places, %d read the kind (T+4) somewhere after the call, %d store T outside the stack'
            % (nsite, q, nread, nesc)]
    if getters: head.append('getters (kind returned in r3): ' + ', '.join('0x%08x' % g for g in getters))
    text = '\n'.join(head + L) + '\n'
    if out:
        open(out, 'w', encoding='utf-8').write(text)
    print('\n'.join(head))
    print('sites with kind uses:')
    for line in L:
        if line.startswith('   kind read'): print(line)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
