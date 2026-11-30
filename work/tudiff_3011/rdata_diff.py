"""tudiff_3011 (read-only): word diff of the read-only data (.rdata) of the Xbox retail image against the TU image.

tools/tu_func_classify.py finds constant changes the code reaches through a paired instruction (B274: TU 0x824201d8
loads -616.2975 where retail loads -628.9395). This pass looks at the whole .rdata instead: both sections are cut
into big-endian words, words that look like image pointers (0x82000000..0x83300000) become one token (the relink
moves them), and the two word lists are aligned (difflib). Every non-equal run is a candidate data change:
  replace  same-length runs = values changed in place (tables, literals)
  insert / delete           = literals only in one image (a changed pool literal often shows as delete + insert)
For each run the functions that build an address inside it (lis + addi / ori / load, tools/ppc_xrefs) are named,
on both sides, with the float / int reading of every changed word; only when no function builds an address inside
the run, the users of a table base up to 0x40 bytes before it are named instead (marked '~').

Usage (from the repository root):
  ../bin/pyt -t 900 work/tudiff_3011/rdata_diff.py RETAIL.bin TU.bin OUT.tsv
Output: OUT.tsv (one row per run: kind, retail range, TU range, words, retail values, TU values, referencing
functions retail / TU) and a count summary on stdout. Exit 0.
"""
import sys
import os
import struct
import difflib
import bisect

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import ppc_xrefs as P

BASE = 0x82000000


def rdata(path):
    d, secs = P.load(path)
    s = [x for x in secs if x[0] == '.rdata'][0]
    n = s[2] // 4
    words = list(struct.unpack_from('>%dI' % n, d, s[1] - BASE))
    return d, s[1], words


def token(w):
    return 'P' if 0x82000000 <= w < 0x83300000 else w


def refmap(path):
    funcs, res = P.cached(path)
    targets = {}
    for fs, items in res.items():
        for a, k, v in items:
            if k == 'addr':
                targets.setdefault(v, set()).add(fs)
    keys = sorted(targets)
    return keys, targets


def refs_in(keys, targets, lo, hi, back=0x40):
    """functions building an address inside [lo, hi); only when none does, a table base up to `back` bytes before
    (marked '~' by the caller)"""
    for b in (0, back):
        i = bisect.bisect_left(keys, lo - b)
        out = set()
        while i < len(keys) and keys[i] < hi:
            out |= targets[keys[i]]
            i += 1
        if out:
            return sorted(out), b != 0
    return [], False


def fmt_refs(r):
    funcs, near = r
    return ('~' if near else '') + ','.join('0x%08x' % x for x in funcs[:12])


def show(w):
    f = struct.unpack('>f', struct.pack('>I', w))[0]
    if w and 1e-6 < abs(f) < 1e7:
        return '%08x(%gf)' % (w, f)
    return '%08x' % w


def main(argv):
    ret, tu, out = argv[0], argv[1], argv[2]
    rd, rbase, rw = rdata(ret)
    td, tbase, tw = rdata(tu)
    rk, rt = refmap(ret)
    tk, tt = refmap(tu)
    sm = difflib.SequenceMatcher(None, [token(w) for w in rw], [token(w) for w in tw], autojunk=False)
    rows, cnt = [], {}
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag == 'equal':
            cnt['equal_words'] = cnt.get('equal_words', 0) + (i2 - i1)
            continue
        cnt[tag] = cnt.get(tag, 0) + 1
        ra, rb = rbase + 4 * i1, rbase + 4 * i2
        ta, tb = tbase + 4 * j1, tbase + 4 * j2
        rv = ' '.join(show(w) for w in rw[i1:min(i2, i1 + 8)]) + (' ...' if i2 - i1 > 8 else '')
        tv = ' '.join(show(w) for w in tw[j1:min(j2, j1 + 8)]) + (' ...' if j2 - j1 > 8 else '')
        rf = refs_in(rk, rt, ra, rb) if i2 > i1 else ([], False)
        tf = refs_in(tk, tt, ta, tb) if j2 > j1 else ([], False)
        rows.append((tag, '0x%08x..0x%08x' % (ra, rb), '0x%08x..0x%08x' % (ta, tb), '%d/%d' % (i2 - i1, j2 - j1),
                     rv, tv, fmt_refs(rf), fmt_refs(tf)))
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('kind\tretail\ttu\twords_r/t\tretail_values\ttu_values\tretail_refs\ttu_refs\n')
        for r in rows:
            f.write('\t'.join(r) + '\n')
    print('rdata retail %d words, TU %d words; equal %d words; runs: %s; rows %d -> %s' % (
        len(rw), len(tw), cnt.get('equal_words', 0),
        {k: v for k, v in cnt.items() if k != 'equal_words'}, len(rows), out))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
