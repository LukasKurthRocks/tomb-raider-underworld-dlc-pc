"""DP1 (2026-12-06), helper: disassemble a range of an Xbox image (PowerPC, big endian) word by word - unknown words
(VMX128) are printed as `.word` instead of stopping the listing (work/tudiff_3011/tdis.py stops there) - and either
print all of it or only windows around the words whose 16-bit displacement equals one of --disp (read-only).
Finding: workspace docs/Befund-DP1-0612.md.

Usage (repo root):
  ../bin/pyt -t 110 work/dp1_0612/ppc_ctx.py IMAGE.bin START END [--disp 0x1244[,..]] [--ctx 12] [--out OUT.txt]
"""
import sys, struct
import capstone

BASE = 0x82000000


def opt(argv, name, default):
    if name not in argv: return default
    k = argv.index(name); v = argv[k + 1]; del argv[k:k + 2]; return v


def one(md, word, addr):
    for ins in md.disasm(struct.pack('>I', word), addr):
        return '%s %s' % (ins.mnemonic, ins.op_str)
    return '.word 0x%08x' % word


def main(argv):
    disps = opt(argv, '--disp', None)
    ctx = int(opt(argv, '--ctx', '12'))
    out = opt(argv, '--out', None)
    d = open(argv[0], 'rb').read()
    a, b = int(argv[1], 16), int(argv[2], 16)
    md = capstone.Cs(capstone.CS_ARCH_PPC, capstone.CS_MODE_32 | capstone.CS_MODE_BIG_ENDIAN)
    rows = []
    for va in range(a, b, 4):
        w = struct.unpack_from('>I', d, va - BASE)[0]
        rows.append((va, w, one(md, w, va)))
    keep = set(range(len(rows)))
    if disps:
        ds = set(int(x, 16) for x in disps.split(','))
        hits = [k for k, r in enumerate(rows) if r[1] >> 26 in (32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45,
                                                                       46, 47, 48, 50, 52, 54) and (r[1] & 0xffff) in ds]
        keep = set()
        for k in hits: keep.update(range(max(0, k - ctx), min(len(rows), k + ctx + 1)))
    lines, last = [], None
    for k in sorted(keep):
        if last is not None and k != last + 1: lines.append('  ...')
        va, w, txt = rows[k]
        lines.append('%08x  %08x  %s' % (va, w, txt))
        last = k
    text = '\n'.join(lines) + '\n'
    if out:
        with open(out, 'w', encoding='utf-8', newline='\n') as f: f.write(text)
        print('%s: %d lines' % (out, len(lines)))
    else:
        print(text, end='')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
