"""PU3 (2026-12-06), read-only: the external call sites of one script (default generalbank 8:6 'uiloading') per
function, in three sources - the PC base game, the Xbox title update and a ported PC file - and the difference
PC <-> port per function as multisets of (target script, target function index). Answers: which program calls does
the PC script make that the ported title-update script does not make, and the other way round.

The port keeps the title-update code with the PC's function indices, so PC and port compare directly. The TU column
is printed for reference (Xbox indices; target ids as stored in the TU).

Usage (repo root):
  ../bin/pyt -t 110 work/pu3_0612/calls6.py PORT.drm --out OUT.txt [--sid 6]
Raw lists go to OUT.txt (outside the repo); stdout carries the per-function summary.
"""
import sys, os, struct, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
sys.path.insert(0, os.path.join(HERE, '..', 'ul1_0512'))
import measure6 as M

LINES = []


def out(s=''):
    LINES.append(s)


def both(s=''):
    LINES.append(s)
    print(s)


def callee_name(s, tid, do):
    """name Symbol of the callee's prototype (function entry +0 -> prototype, prototype +8 u16), or None"""
    tg = next((q for q in s.S if q[0] == 8 and q[1] == tid and q[2]), None)
    if tg is None:
        return None
    d, rl = tg[2], tg[3]
    it = dict(M.R.parse(rl, s.e).internal)
    p = it.get(do)
    if p is None or p + 10 > len(d):
        return None
    return struct.unpack_from(s.E + 'H', d, p + 8)[0]


def sites(s):
    """{function index: [(site offset, op, target id, native name, target function index or None, dst offset,
    callee name Symbol)]}"""
    res = collections.OrderedDict()
    names = {}
    for ao, op, k, (ty, tid, do, fi) in s.call_sites():
        if ty != 8:
            continue
        if tid not in names:
            names[tid] = s.info(tid)[1]
        nm = callee_name(s, tid, do) if fi is not None else None
        res.setdefault(k, []).append((ao, op, tid, names[tid], fi, do, nm))
    return res


def key(c):
    ao, op, tid, nat, fi, do, nm = c
    return (tid, nat or '-', fi if fi is not None else 'ptr+%#x' % do)


def fmt(k):
    tid, nat, fi = k
    return '%s(8:%d) f%s' % (nat, tid, fi) if not isinstance(fi, str) else '%s(8:%d) %s' % (nat, tid, fi)


def main(argv):
    sid = 6
    if '--sid' in argv:
        i = argv.index('--sid'); sid = int(argv[i + 1]); del argv[i:i + 2]
    i = argv.index('--out'); outp = argv[i + 1]; del argv[i:i + 2]
    port = M.Script('port', argv[0], sid)
    pc = M.Script('pc', 'pc:generalbank.drm', sid)
    tu = M.Script('tu', 'xtu:generalbank.drm', sid)
    sp, sc, st = sites(port), sites(pc), sites(tu)
    fp, fc, ft = port.funcs(), pc.funcs(), tu.funcs()
    both('script %d: functions port %d, PC %d, TU %d' % (sid, len(fp), len(fc), len(ft)))
    both('call sites into scripts: port %d, PC %d, TU %d' % (
        sum(len(v) for v in sp.values()), sum(len(v) for v in sc.values()), sum(len(v) for v in st.values())))
    tot_pc_only = collections.Counter(); tot_port_only = collections.Counter()
    for k in range(len(fp)):
        a = collections.Counter(key(c) for c in sc.get(k, []))
        b = collections.Counter(key(c) for c in sp.get(k, []))
        pc_only = a - b; port_only = b - a
        cn_p, cn_c, cn_t = fp[k][3], fc[k][3], ft[k][3]
        line = 'f%-2d code words port %5s PC %5s TU %5s | calls port %3d PC %3d TU %3d | PC-only %2d port-only %2d' % (
            k, cn_p, cn_c, cn_t, len(sp.get(k, [])), len(sc.get(k, [])), len(st.get(k, [])),
            sum(pc_only.values()), sum(port_only.values()))
        both(line)
        for kk, n in sorted(pc_only.items(), key=lambda x: str(x)):
            out('    PC only   x%d  %s' % (n, fmt(kk))); tot_pc_only[kk] += n
        for kk, n in sorted(port_only.items(), key=lambda x: str(x)):
            out('    port only x%d  %s' % (n, fmt(kk))); tot_port_only[kk] += n
    both('')
    both('PC-only calls over all functions: %d sites, %d different targets' % (
        sum(tot_pc_only.values()), len(tot_pc_only)))
    for kk, n in sorted(tot_pc_only.items(), key=lambda x: str(x)):
        both('  x%d  %s' % (n, fmt(kk)))
    both('port-only calls over all functions: %d sites, %d different targets' % (
        sum(tot_port_only.values()), len(tot_port_only)))
    for kk, n in sorted(tot_port_only.items(), key=lambda x: str(x)):
        both('  x%d  %s' % (n, fmt(kk)))
    out('')
    out('== raw sites: source function site-offset op target native findex callee-name-Symbol')
    for lab, s in (('port', sp), ('pc', sc), ('tu', st)):
        for k, v in s.items():
            for ao, op, tid, nat, fi, do, nm in v:
                out('%s f%d +%#x op%02x (8:%d) %s f%s +%#x sym %s' % (lab, k, ao, op, tid, nat, fi, do, nm))
    os.makedirs(os.path.dirname(os.path.abspath(outp)), exist_ok=True)
    with open(outp, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(LINES) + '\n')


if __name__ == '__main__':
    main(sys.argv[1:])
