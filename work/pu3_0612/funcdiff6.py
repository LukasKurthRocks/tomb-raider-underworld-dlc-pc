"""PU3 (2026-12-06), read-only: compare the functions of one script (default generalbank 8:6 'uiloading') between
two sources of the SAME platform numbering (Xbox disc vs title update, or PC base vs a ported PC file) as token
streams that do not depend on line numbers or member offsets:
  line markers (op00) are dropped; member ops (op0c .. op10) carry the member's name Symbol instead of its offset;
  calls with an external pointer carry (target script id, name Symbol of the callee's prototype); string pushes carry
  the text; every other op carries only its opcode (jump distances and local offsets are ignored).
Per function: equal or not, and for the differences the tokens that exist on one side only (calls, strings, members).

Usage (repo root):
  ../bin/pyt -t 110 work/pu3_0612/funcdiff6.py A B --out OUT.txt [--sid 6]
  A / B as tools/script_func_list.sections (xdisc:generalbank.drm, xtu:generalbank.drm, pc:generalbank.drm, a file)
The token lists go to OUT.txt (raw data, outside the repository); stdout carries one line per function.
"""
import sys, os, struct, difflib, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
sys.path.insert(0, os.path.join(HERE, '..', 'ul1_0512'))
import measure6 as M
import script_conv as SC
import menu_dlc_probe as P

MEMBER_OPS = (0x0c, 0x0d, 0x0e, 0x0f, 0x10)


def member_names(s):
    """{instance offset: name Symbol}"""
    res = {}
    for name, t, n, sz in s.W.arrays:
        if name == 'members':
            for k in range(n):
                a = t + k * sz
                off, sym = struct.unpack_from(s.E + 'HH', s.d, a + 0xc)
                res[off] = sym
    return res


def callee_sym(s, cache, tid, do):
    if tid not in cache:
        tg = next((q for q in s.S if q[0] == 8 and q[1] == tid and q[2]), None)
        cache[tid] = (tg[2], dict(M.R.parse(tg[3], s.e).internal)) if tg else None
    c = cache[tid]
    if c is None:
        return None
    p = c[1].get(do)
    if p is None or p + 10 > len(c[0]):
        return None
    return struct.unpack_from(s.E + 'H', c[0], p + 8)[0]


def tokens(s, ct, cn, mem, cache):
    res = []
    j = 0
    while j < cn:
        o = ct + 4 * j
        w = s.u32(o); op = w >> 24; arg = w & 0xffffff
        extra = SC.Walk.EXTRA.get(op, 1 if op == P.PUSHF else 0)
        if op == 0:
            j += 1
            continue
        tok = 'op%02x' % op
        if op in MEMBER_OPS:
            tok += ' member %s' % mem.get(arg, 'off%d' % arg)
        for q in range(1, extra + 1):
            ao = o + 4 * q
            if ao in s.ext:
                ty, tid, do = s.ext[ao]
                fi = s.entries(tid).get(do) if ty == 8 else None
                if fi is not None:
                    tok += ' call (8:%d) sym %s' % (tid, callee_sym(s, cache, tid, do))
                else:
                    tok += ' ptr (%d:%d)+%#x' % (ty, tid, do)
            elif ao in s.it:
                txt = P.cstr(s.d, s.it[ao])
                if txt and len(txt) > 2 and all(32 <= ord(c) < 127 for c in txt):
                    tok += ' str %r' % txt[:70]
                else:
                    tok += ' int'
            elif op == P.PUSHF:
                tok += ' %g' % struct.unpack(s.E + 'f', struct.pack(s.E + 'I', s.u32(ao)))[0]
        res.append(tok)
        j += 1 + extra
    return res


def main(argv):
    sid = 6
    if '--sid' in argv:
        i = argv.index('--sid'); sid = int(argv[i + 1]); del argv[i:i + 2]
    i = argv.index('--out'); outp = argv[i + 1]; del argv[i:i + 2]
    a = M.Script('a', argv[0], sid); b = M.Script('b', argv[1], sid)
    ma, mb = member_names(a), member_names(b)
    ca, cb = {}, {}
    L = ['A = %s, B = %s, script %d' % (argv[0], argv[1], sid)]
    ndiff = 0
    for (k, ea, cta, cna, pra, pxa), (k2, eb, ctb, cnb, prb, pxb) in zip(a.funcs(), b.funcs()):
        ta = tokens(a, cta, cna, ma, ca); tb = tokens(b, ctb, cnb, mb, cb)
        if ta == tb:
            line = 'f%-2d equal (%d ops without line markers)' % (k, len(ta))
            print(line); L.append(line)
            continue
        ndiff += 1
        sm = difflib.SequenceMatcher(None, ta, tb, autojunk=False)
        only_a = collections.Counter(); only_b = collections.Counter(); blocks = 0
        for tag, i1, i2, j1, j2 in sm.get_opcodes():
            if tag == 'equal':
                continue
            blocks += 1
            for t in ta[i1:i2]:
                only_a[t] += 1
            for t in tb[j1:j2]:
                only_b[t] += 1
        da = only_a - only_b; db = only_b - only_a
        line = 'f%-2d DIFF ops A %d B %d, %d changed blocks, tokens only in A %d, only in B %d' % (
            k, len(ta), len(tb), blocks, sum(da.values()), sum(db.values()))
        print(line); L.append(line)
        for t, n in sorted(da.items()):
            if ' ' in t:
                L.append('    A only x%d  %s' % (n, t))
        for t, n in sorted(db.items()):
            if ' ' in t:
                L.append('    B only x%d  %s' % (n, t))
    print('%d of %d functions differ' % (ndiff, len(a.funcs())))
    L.append('%d functions differ' % ndiff)
    os.makedirs(os.path.dirname(os.path.abspath(outp)), exist_ok=True)
    with open(outp, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(L) + '\n')


if __name__ == '__main__':
    main(sys.argv[1:])
