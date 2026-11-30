"""tudiff_3011 (read-only): weight the TU changes by the DLC areas.

Inputs: the TU coverage list (tools/tu_coverage.py --out, one row per changed / moved / new TU function with its
changed blocks), the class list of tools/tu_func_classify.py (classes.tsv: const changes also in hash-equal pairs,
e.g. B274) and the TU image. For every changed block (open and covered) the TU instructions are scanned for
  vein   compare with the DLC 2 markup types 21 / 22 / 23 (cmpwi / cmplwi 0x15..0x17) in a function that reads the
         markup type byte (lbz +0x4d / +0x33, the inlined 0x5be340 of the PC)
  gt     the GameTracker 0x82efb458 or the player tracker pointer 0x829892b0 built in the block
  float  a float literal loaded in the block (value listed)
Score: vein 50, topic markup / navigation or player / chart 20, const pair 15, gt 5, enemy / combat / sound 5,
status ported / irrelevant / explained -40 (the change is handled or not needed), new function 3, open bytes / 64.

Usage (from the repository root):
  ../bin/pyt -t 600 work/tudiff_3011/tu_weight.py COVERAGE.tsv CLASSES.tsv TU.bin OUT.tsv
Output: OUT.tsv sorted by score (tu, retail, pc, pc_tier, status, topic, score, why, blocks) and the top 40 on
stdout. Exit 0.
"""
import sys
import os
import re
import struct

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import ppc_xrefs as P

BASE = 0x82000000
RANGE = re.compile(r'(0x[0-9a-f]{8})\.\.(0x[0-9a-f]{8}) (\w+(?: function)?)')
DLC_TOPICS = {'markup / navigation': 20, 'player / chart': 20, 'enemy / combat': 5, 'sound': 5,
              'streaming / save': 5, 'physics': 3}


def word(d, a):
    return struct.unpack_from('>I', d, a - BASE)[0]


def reads_markup_type(d, fs, fe):
    for a in range(fs, fe, 4):
        w = word(d, a)
        if (w >> 26) == 34 and (w & 0xffff) in (0x4d, 0x33):
            return True
    return False


def scan_block(d, bs, be):
    vein, gt, floats = set(), False, []
    regs = {}
    for a in range(bs, be + 4, 4):
        w = word(d, a)
        op, rd, ra, imm = w >> 26, (w >> 21) & 31, (w >> 16) & 31, w & 0xffff
        simm = imm - 0x10000 if imm & 0x8000 else imm
        if op in (10, 11) and imm in (0x15, 0x16, 0x17):
            vein.add(imm)
        if op == 15 and ra == 0:
            regs[rd] = (imm << 16) & 0xffffffff
            continue
        if ra in regs and (op == 14 or op in P.LOADSTORE):
            v = (regs[ra] + simm) & 0xffffffff
            if v in (0x82efb458, 0x829892b0) or (v & 0xffff0000) in (0x82ef0000, 0x82980000) and op == 14:
                gt = gt or v in (0x82efb458, 0x829892b0)
            if op == 48 and 0x82000600 <= v < 0x8207f000:
                f = struct.unpack('>f', struct.pack('>I', word(d, v)))[0]
                floats.append('%g' % f)
    return vein, gt, floats


def main(argv):
    cov, cls, tu, out = argv
    d = open(tu, 'rb').read()
    funcs = P.pdata(d, P.XS.sections(d, BASE))
    starts = {s: e for s, e in funcs}
    rows = []
    seen = set()
    with open(cov, encoding='utf-8') as f:
        hdr = f.readline().rstrip('\n').split('\t')
        for ln in f:
            c = dict(zip(hdr, ln.rstrip('\n').split('\t')))
            fs = int(c['tu_addr'], 16)
            fe = fs + int(c['size'])
            seen.add(fs)
            score, why, vein_all, floats_all, gt_any = 0, [], set(), [], False
            mt = reads_markup_type(d, fs, fe)
            for col in ('uncovered_blocks', 'covered_blocks'):
                for m in RANGE.finditer(c.get(col, '')):
                    bs, be, kind = int(m.group(1), 16), int(m.group(2), 16), m.group(3)
                    if kind in ('alloc', 'layout', 'reorder'):
                        continue
                    v, g, fl = scan_block(d, bs, be)
                    if mt:
                        vein_all |= v
                    gt_any = gt_any or g
                    floats_all += fl
            if vein_all:
                score += 50
                why.append('vein cmp %s' % ','.join(str(x) for x in sorted(vein_all)))
            t = c['topic']
            score += DLC_TOPICS.get(t, 0)
            if gt_any:
                score += 5
                why.append('gt')
            if floats_all:
                why.append('floats %s' % ','.join(sorted(set(floats_all))[:6]))
            if c['class'] == 'new':
                score += 3
            if c['status'] in ('ported', 'irrelevant', 'explained'):
                score -= 40
            score += int(c['bytes_open'] or 0) // 64
            rows.append((score, c['tu_addr'], c['retail'], c['pc'], c['pc_tier'], c['status'], t, c['class'],
                         '; '.join(why), (c['uncovered_blocks'] or '')[:300]))
    with open(cls, encoding='utf-8') as f:
        hdr = f.readline().rstrip('\n').split('\t')
        for ln in f:
            c = dict(zip(hdr, ln.rstrip('\n').split('\t')))
            if c['class'] != 'const':
                continue
            consts = c['consts']
            if 'val ' not in consts and 'imm ' not in consts:
                continue
            fs = int(c['tu'], 16)
            score = 15 + (20 if c['area'].lstrip('~') == 'player' else 0)
            rows.append((score, c['tu'], c['retail'], c['pc'], c['pc_tier'], 'const pair', c['area'], 'const',
                         'const ' + consts[:200], ''))
    rows.sort(key=lambda r: (-r[0], r[1]))
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('score\ttu\tretail\tpc\tpc_tier\tstatus\ttopic\tclass\twhy\topen_blocks\n')
        for r in rows:
            f.write('\t'.join(str(x) for x in r) + '\n')
    print('rows %d (coverage %d + const pairs %d) -> %s' % (len(rows), len(seen), len(rows) - len(seen), out))
    for r in rows[:40]:
        print('%4d %s r=%s pc=%s/%s %s | %s | %s' % (r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[8][:120]))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
