"""PF1 (2026-12-06): uidebugtext init blocks (Xbox userType Symbol 329 = PC 331, native type script 8:91) in the
converted DLC scripts, read-only. The right byte order per init path is taken from a real pair: the PC's own
generalbank script 9 m1 against Xbox retail generalbank script 10 m1 (both uidebugtext; every field u32 / float /
colour = s32, the string node (0, 92, *) raw, (0, 108) a byte field = raw; (0, 100) differs in value: PC 0x00010000,
Xbox 0). Every leaf of every uidebugtext member / arg / local of the DLC scripts is compared with the installed PC copy.
Second part (--wide): every init leaf of ANY member whose converter class (script_learn table) was decided at the
generic prefix ('init', 10, 1[, k]) as a Symbol class (id16a / id16ab / syma_r) - the same failure shape - counted
per (file, script, userType), with the installed word compared to s32.

Usage (from the repository root):
  ../bin/pyt -t 110 work/pf1_0612/pf1_uidebug_scan.py PC_GB.drm XBOX_RETAIL_GB_BE.drm PC_DIR NAME[,NAME...] [--wide]
  NAME = a DLC DRM name (Xbox source dlc:NAME, PC copy PC_DIR/NAME); NAME 'all' = every *.drm in PC_DIR
"""
import sys, os, struct, collections
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW, drm_reloc as R, script_conv as SC, script_learn as SL, dlc_generic as DG
import script_init_from_pc as SI
import script_func_list as FL

XUT = 329           # Xbox userType Symbol of uidebugtext (PC 331)
SYMC = ('id16a:100', 'id16ab:100', 'syma_r', 'r_symb', 'id16b:100')


def walk(d, rl, e):
    r = R.parse(rl, e); w = SC.Walk(d, r, e); w.run(); return w, dict(r.internal)


def ref_orders(pc_gb, xb_gb):
    P = DW.read(open(pc_gb, 'rb').read(), 'le'); X = DW.read(open(xb_gb, 'rb').read(), 'be')
    p = next(s for s in P.sections if s.type == 8 and s.id == 9); x = next(s for s in X.sections if s.type == 8 and s.id == 10)
    pw, pit = walk(p.data, p.reloc, 'le'); xw, xit = walk(x.data, x.reloc, 'be')
    pa = next(t for nm, t, n, sz in pw.arrays if nm == 'members' and sz == 20) + 20
    xa = next(t for nm, t, n, sz in xw.arrays if nm == 'members' and sz == 20) + 20
    lp, lx = dict(SI.leaves(pw, pit, pit[pa + 16])), dict(SI.leaves(xw, xit, xit[xa + 16]))
    rule = {}
    for path, op in lp.items():
        ox = lx.get(path)
        if ox is None: continue
        pb, xb = bytes(p.data[op:op + 4]), bytes(x.data[ox:ox + 4])
        ok = [q for q in ('s32', 'raw') if SI.perm(xb, q) == pb]
        rule[path] = ok[0] if ok else 'value'
    return rule


def entries(w, d, e):
    E = '>' if e == 'be' else '<'
    for nm, t, n, sz in w.arrays:
        if nm not in ('members', 'args', 'locals') or sz != 20: continue
        for k in range(n):
            a = t + 20 * k
            tag, ut = struct.unpack_from(E + 'IH', d, a)
            yield nm, k, a, ut, struct.unpack_from(E + 'H', d, a + 14)[0]


def scan_file(name, pc_dir, rule, wide, T, ids, tot, widec):
    pc_path = os.path.join(pc_dir, name)
    if not os.path.isfile(pc_path): return
    P = DW.read(open(pc_path, 'rb').read(), 'le')
    psec = {(s.type, s.id): s for s in P.sections if s.type == 8}
    if not psec: return
    try: xs, xe = FL.sections('dlc:' + name)
    except SystemExit: print('%s: no Xbox source' % name); return
    tot['files with scripts'] += 1
    tot['Xbox script sections'] += sum(1 for q in xs if q[0] == 8)
    for t, sid, xd, xr in xs:
        if t != 8 or (8, sid) not in psec: continue
        pd = psec[8, sid].data
        if len(pd) != len(xd): tot['scripts of another size (skipped)'] += 1; continue
        xw, xit = walk(xd, xr, 'be'); paths = SL.path_words(xd, xw)
        for nm, k, a, ut, name_sym in entries(xw, xd, 'be'):
            ia = xit.get(a + 16)
            if ia is None: continue
            for path, o in SI.leaves(xw, xit, ia):
                xb, pb = bytes(xd[o:o + 4]), bytes(pd[o:o + 4])
                if ut == XUT:
                    # the text node (0, 92, *) is a string: raw in every word (the reference's tail words are 0)
                    r = 'raw' if path[:2] == (0, 92) else rule.get(path, 's32')
                    if r == 'value': continue
                    want = SI.perm(xb, r)
                    tot['uidebugtext leaves'] += 1
                    if want != pb:
                        tot['uidebugtext leaves WRONG'] += 1
                        print('  %s 8:%d %s %d (name %d) %-10s +%#06x Xbox %08x installed %08x right %08x' % (
                            name, sid, nm, k, name_sym, path, o, struct.unpack('>I', xb)[0], struct.unpack('<I', pb)[0],
                            struct.unpack('<I', want)[0]))
                    continue
                if not wide or xb == b'\0\0\0\0' or o in paths: continue
                lab = xw.lab.get(o)
                if not lab or SL.instref(lab, xb): continue          # P4.8 marker references: own class
                full = lab + ('~' + SL._shape(xb),)
                c = T.best(full)
                if c not in SYMC: continue
                dec = next((p for p in SL.prefixes(full) if T.v.get(p) and len(T.v[p]) > 1), None)
                if dec is None or len(dec) > 4: continue           # decided with the userType = learned for this type
                if pb != SI.perm(xb, 's32'):
                    widec[(name, sid, ut)] += 1


def main(argv):
    wide = '--wide' in argv; argv = [a for a in argv if a != '--wide']
    rule = ref_orders(argv[0], argv[1])
    print('reference uidebugtext paths: %d (%s)' % (len(rule), ', '.join('%s %s' % (p, r) for p, r in sorted(rule.items()) if r != 's32')))
    pc_dir = argv[2]
    names = sorted(f for f in os.listdir(pc_dir) if f.endswith('.drm') and 'truguard' not in f.lower()) \
        if argv[3] == 'all' else argv[3].split(',')
    T = SL.table(); ids = DG.DlcIds(); tot = collections.Counter(); widec = collections.Counter()
    for name in names: scan_file(name, pc_dir, rule, wide, T, ids, tot, widec)
    print('totals: %s' % dict(tot))
    if wide:
        print('generic-prefix Symbol class on non-uidebugtext init words, installed != s32: %d words in %d (file, script, userType)' % (
            sum(widec.values()), len(widec)))
        for (n, s, u), c in sorted(widec.items(), key=lambda kv: -kv[1])[:40]: print('  %s 8:%d userType %d: %d words' % (n, s, u, c))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
