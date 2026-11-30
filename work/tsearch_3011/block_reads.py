"""tsearch_3011 (read-only): which fields of the markup tuning block every caller of PC 0x5d5930 reads.
For each call site, follows the returned pointer (eax, and registers it is copied into by a plain mov) for up to
N instructions and prints every memory operand [reg + off] on those registers, plus spills to the stack.

Usage (from the repository root):
  ../bin/pyt -t 300 work/tsearch_3011/block_reads.py EXE [N]
"""
import sys, os, re, struct
import capstone
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import pe_callers as PE

GETTER = 0x5d5930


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


def off_of(secs, a):
    for va, rp, sz in secs:
        if va <= a < va + sz: return rp + a - va
    return -1


def call_sites(pe, secs):
    text = [s for s in secs if s[0] <= GETTER < s[0] + s[2]]
    va, rp, sz = text[0]
    for i in range(rp, min(rp + sz, len(pe)) - 5):
        if pe[i] != 0xe8: continue
        rel = struct.unpack_from('<i', pe, i + 1)[0]
        a = va + (i - rp)
        if a + 5 + rel == GETTER: yield a


def main(argv):
    pe = open(argv[0], 'rb').read()
    n = int(argv[1]) if len(argv) > 1 else 40
    secs = sections(pe)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    total = 0
    for site in call_sites(pe, secs):
        o = off_of(secs, site)
        regs = {'eax'}
        hits = []
        for k, ins in enumerate(md.disasm(pe[o:o + 400], site)):
            if k == 0: continue
            if k > n: break
            ops = ins.op_str
            m = re.match(r'^(e[a-ds][xip]|e[sd]i|ebp), (e[a-ds][xip]|e[sd]i)$', ops)
            if ins.mnemonic == 'mov' and m and m.group(2) in regs:
                regs.add(m.group(1))
                continue
            for r in list(regs):
                for mm in re.finditer(r'\[' + r + r' \+ (0x[0-9a-f]+)\]', ops):
                    hits.append('%s %s %s' % (hex(ins.address), ins.mnemonic, ops))
            if ins.mnemonic in ('call', 'ret') and k > 1 and 'eax' in regs and len(regs) == 1:
                break
            if ins.mnemonic == 'mov' and ops.split(',')[0] in regs and not ops.startswith('dword ptr'):
                regs.discard(ops.split(',')[0])
        total += 1
        print('site %s: %s' % (hex(site), ' | '.join(hits) if hits else '(no direct field read)'))
    print('call sites: %d' % total)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
