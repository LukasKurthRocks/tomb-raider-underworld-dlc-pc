"""Coverage gate for the byte order of converted DLC DRMs (D9, 2026-11-29; workspace docs Befund-Werkzeuge-D5-D9-2911.md).
Read-only. Two parts:

coverage  per DRM the share of the informative words (not a pointer / id word, not palindromic: some byte order of
          the Xbox word differs from another) whose byte order is decided by a STRUCTURE WALKER WITH A FIRM RULE
          (level L0 of the byte audit 2: U4 light records, markup2 items, anim, uber records, model points / HInfo,
          scripts - firm = n >= 10 informative base samples from >= 3 base section pairs, 0 counter-examples); the
          rest split into "L0 label, rule not firm", "generic rule only" (L1 - L3 of the 2811 audit: path keys, no
          structure knowledge) and "no rule". The words outside the firm L0 rules are grouped by section type and
          region label (L2 key of the 2811 audit = root kind + last 3 pointer-path steps; for DTPs the "DTP kind") and
          listed by word count: the work list for further walkers.
regress   the counter-check of the 478 words known today (the repairs of 28./29.11.: source tree = fixed tree, every
          differing word must be flagged by the audit): backup tree_20261128_reparatur / repair_2811 src ->
          repair_2811 fixed (58 + 58), backup tree_20261129_audit -> audit_2811 fixed (420). Exit 1 when one word is
          no longer flagged (or a tree is missing) - run it after every change of a walker, profile or audit rule.
          --with-audit2 adds the 98 words of Audit 2 (backup tree_20261129_audit2 -> audit2_2911 fixed).

The audit code itself is tools/byte_audit2.py (+ tools/byte_audit.py, imported unchanged) with
the profiles local_results/audit_2811/profile (generic) and local_results/audit2_2911/profile0 (L0); paths below are
relative to the workspace folder above the repository (defaults) and can be given explicitly.

Usage (from the repository root):
  ../bin/pyt -t 3600 tools/coverage_gate.py coverage TREE OUT_DIR [--gen DIR] [--l0 DIR] [--tag NAME] [--min PCT]
        OUT_DIR/coverage_<tag>_files.tsv (per DRM), coverage_<tag>_uncovered.tsv (work list), summary on stdout;
        --min PCT: exit 1 when the share of the whole tree is below PCT (default: no limit, exit 0)
  ../bin/pyt -t 3600 tools/coverage_gate.py regress OUT_DIR [--gen DIR] [--l0 DIR] [--with-audit2]
Exit code: 0 = ok, 1 = coverage below --min / a known word not flagged / a tree missing, 2 = usage.
"""
import sys, os, collections, time, io, contextlib, re
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..')
WS = os.path.join(ROOT, '..')
sys.path.insert(0, HERE)
GEN = os.path.join(WS, 'local_results', 'audit_2811', 'profile')
L0 = os.path.join(WS, 'local_results', 'audit2_2911', 'profile0')
REGRESS = [
    ('reparatur', os.path.join(WS, 'backup', 'tree_20261128_reparatur'), os.path.join(WS, 'local_results', 'repair_2811', 'fixed'), 58),
    ('repairsrc', os.path.join(WS, 'local_results', 'repair_2811', 'src'), os.path.join(WS, 'local_results', 'repair_2811', 'fixed'), 58),
    ('audit', os.path.join(WS, 'backup', 'tree_20261129_audit'), os.path.join(WS, 'local_results', 'audit_2811', 'fixed'), 420),
]
REGRESS2 = [('audit2', os.path.join(WS, 'backup', 'tree_20261129_audit2'),
             os.path.join(WS, 'local_results', 'audit2_2911', 'fixed'), 98)]
CATS = ('L0 firm', 'L0 not firm', 'generic only', 'no rule')


def _load(gdir, pdir0):
    import numpy as np, pickle
    import byte_audit2 as B2
    BA = B2.BA
    tabs, intern = BA.load_profile(gdir)
    z = np.load(os.path.join(pdir0, 'profile0.npz')); tab0 = tuple(z[c] for c in 'knicf')
    intern0 = B2.Intern0(pickle.load(open(os.path.join(pdir0, 'labels0.pkl'), 'rb')))
    return B2, BA, np, tabs, intern, tab0, intern0


def coverage(tree, out, gdir, pdir0, tag, minpct):
    B2, BA, np, tabs, intern, tab0, intern0 = _load(gdir, pdir0)
    inv0 = {v: k for k, v in intern0.t.items()}
    pcs = {}
    for root, dirs, files in os.walk(tree):
        dirs[:] = [d for d in dirs if 'truguard' not in d.lower()]
        for f in files:
            if f.lower().endswith('.drm') and 'truguard' not in f.lower(): pcs.setdefault(f.lower()[:-4], []).append(os.path.join(root, f))
    xb = BA.xbox_dlc_index(set(pcs))
    tot = collections.Counter(); per_file = []; unc = {}
    bytype = collections.defaultdict(collections.Counter); l0kind = collections.Counter()
    t0 = time.time()
    for stem in sorted(pcs):
        for path in pcs[stem]:
            rel = os.path.relpath(path, tree)
            cands = xb.get(stem, [])
            if not cands: per_file.append((rel, None)); tot['no xbox original'] += 1; continue
            ps = B2.sections(open(path, 'rb').read(), 'le')
            best = max(((BA.match_score(B2.sections(c[0], 'be'), ps), i) for i, c in enumerate(cands)))
            xs = B2.sections(cands[best[1]][0], 'be')
            lbs = BA.labels(xs, 'be'); SL = B2.struct_labels(xs)
            fc = collections.Counter()
            for a, b in BA.pair_sections(xs, ps):
                if a['type'] in BA.MEDIA: fc['media sections'] += 1; continue
                if a['size'] != b['size']: fc['size differs'] += 1; continue
                if a['size'] < 4: continue
                w, m, keys, keep, nptr, nid, rk = BA.word_table(a, b, lbs[a['i']], intern, add=False)
                k0 = B2.keys0(a, SL.get(a['i']), intern0, add=False)
                inf = keep & (m != BA.ALL)
                n = len(w)
                K, N, I, C, F = tab0
                l0firm = np.zeros(n, bool)
                if len(K):
                    pos = np.minimum(np.searchsorted(K, k0), len(K) - 1)
                    l0firm = (k0 >= 0) & (K[pos] == k0) & (N[pos] >= B2.NMIN0) & (F[pos] >= B2.FMIN0) & (I[pos] != 0)
                labelled = k0 >= 0
                gen = np.zeros(n, bool)
                for lv in range(BA.LEVELS):
                    K, N, I, C, F = tabs[lv]; kk = keys[lv]
                    pos = np.minimum(np.searchsorted(K, kk), len(K) - 1)
                    gen |= (kk >= 0) & (K[pos] == kk) & (N[pos] >= BA.NMIN_L[lv]) & (F[pos] >= BA.FMIN_L[lv]) & (I[pos] != 0)
                c_l0 = inf & l0firm; c_nf = inf & labelled & ~l0firm; c_gen = inf & ~labelled & gen
                c_no = inf & ~labelled & ~gen
                fc['informative'] += int(inf.sum()); fc['L0 firm'] += int(c_l0.sum()); fc['L0 not firm'] += int(c_nf.sum())
                fc['generic only'] += int(c_gen.sum()); fc['no rule'] += int(c_no.sum())
                fc['words'] += n; fc['ptr/id'] += nptr + nid
                bt = bytype[a['type']]
                for cat, arr in zip(CATS, (c_l0, c_nf, c_gen, c_no)): bt[cat] += int(arr.sum())
                for x in np.nonzero(c_l0)[0]:
                    l0kind[inv0[int(k0[x]) >> 32][0]] += 1
                starts, labs, strides = lbs[a['i']]
                for cat, arr in (('L0 not firm', c_nf), ('generic only', c_gen), ('no rule', c_no)):
                    for x in np.nonzero(arr)[0]:
                        if cat == 'L0 not firm':
                            key = (a['type'], 'L0 ' + repr(inv0[int(k0[x]) >> 32]))
                        else:
                            key = (a['type'], repr(BA.level_keys(labs[int(rk[x])], a['type'])[1]))
                        g = unc.get(key)
                        if g is None:
                            g = unc[key] = {'words': 0, 'cat': collections.Counter(), 'files': set(),
                                            'ex': (rel, a['id'], int(w[x]))}
                        g['words'] += 1; g['cat'][cat] += 1; g['files'].add(rel)
            tot.update(fc); tot['files'] += 1
            per_file.append((rel, fc))
    os.makedirs(out, exist_ok=True)
    pct = lambda a, b: 100.0 * a / b if b else 0.0
    with open(os.path.join(out, 'coverage_%s_files.tsv' % tag), 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('file\tinformative\tL0_firm\tL0_firm_pct\tL0_not_firm\tgeneric_only\tno_rule\tptr_id\tsize_differs\n')
        for rel, fc in per_file:
            if fc is None: fh.write('%s\tno xbox original\n' % rel); continue
            fh.write('%s\t%d\t%d\t%.2f\t%d\t%d\t%d\t%d\t%d\n' % (rel, fc['informative'], fc['L0 firm'],
                     pct(fc['L0 firm'], fc['informative']), fc['L0 not firm'], fc['generic only'], fc['no rule'],
                     fc['ptr/id'], fc['size differs']))
    rows = sorted(unc.items(), key=lambda kv: -kv[1]['words'])
    with open(os.path.join(out, 'coverage_%s_uncovered.tsv' % tag), 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('rank\tsec_type\tlabel\twords\tfiles\tL0_not_firm\tgeneric_only\tno_rule\texample\n')
        for r, ((t, lab), g) in enumerate(rows, 1):
            fh.write('%d\t%d\t%s\t%d\t%d\t%d\t%d\t%d\t%s sec id %d +0x%x\n' % (
                r, t, lab, g['words'], len(g['files']), g['cat']['L0 not firm'], g['cat']['generic only'],
                g['cat']['no rule'], g['ex'][0], g['ex'][1], g['ex'][2]))
    share = pct(tot['L0 firm'], tot['informative'])
    print('coverage %s: %d DRMs with an Xbox original (%d without), %.0f s' % (tree, tot['files'], tot['no xbox original'], time.time() - t0))
    print('  informative words %d: L0 firm %d (%.2f %%), L0 not firm %d (%.2f %%), generic only %d (%.2f %%), no rule %d (%.2f %%)' % (
        tot['informative'], tot['L0 firm'], share, tot['L0 not firm'], pct(tot['L0 not firm'], tot['informative']),
        tot['generic only'], pct(tot['generic only'], tot['informative']), tot['no rule'], pct(tot['no rule'], tot['informative'])))
    print('  L0 firm by walker: ' + ', '.join('%s %d' % kv for kv in l0kind.most_common()))
    TN = BA.TNAME
    for t in sorted(bytype):
        c = bytype[t]; s = sum(c.values())
        print('  type %2d %-14s informative %10d  L0 firm %6.2f %%  not firm %9d  generic only %9d  no rule %9d' % (
            t, TN.get(t, '?'), s, pct(c['L0 firm'], s), c['L0 not firm'], c['generic only'], c['no rule']))
    print('  uncovered groups: %d (top 15 by words; full list coverage_%s_uncovered.tsv)' % (len(rows), tag))
    for (t, lab), g in rows[:15]:
        print('    %8d words %4d files  type %2d  %s' % (g['words'], len(g['files']), t, lab[:150]))
    if minpct is not None and share < minpct:
        print('coverage gate: FAIL (%.2f %% < %.2f %%)' % (share, minpct)); return 1
    print('coverage gate: ok (%.2f %%%s)' % (share, (' >= %.2f %%' % minpct) if minpct is not None else ', no limit'))
    return 0


def regress(out, gdir, pdir0, with2):
    import byte_audit2 as B2
    pairs = REGRESS + (REGRESS2 if with2 else [])
    os.makedirs(out, exist_ok=True)
    bad = 0; tot_known = tot_flag = 0
    for tag, src, fix, pin in pairs:
        if not (os.path.isdir(src) and os.path.isdir(fix)):
            print('regress %s: tree missing (%s / %s) - FAIL' % (tag, src, fix)); bad += 1; continue
        known = B2.known_words([src + '=' + fix])
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            B2.check(gdir, pdir0, src, out, tag, known)
        rows = [l.rstrip('\n').split('\t') for l in open(os.path.join(out, 'check_%s_known.tsv' % tag), encoding='utf-8')]
        H = {h: i for i, h in enumerate(rows[0])}
        flagged = sum(1 for r in rows[1:] if r[H['flagged']] == 'yes')
        miss = [r for r in rows[1:] if r[H['flagged']] != 'yes']
        unreached = len(known) - (len(rows) - 1)
        ok = flagged == len(known) and len(known) == pin
        tot_known += len(known); tot_flag += flagged
        print('regress %-9s known %d (pinned %d), flagged %d, not flagged %d, not reached %d -> %s' % (
            tag, len(known), pin, flagged, len(miss), unreached, 'ok' if ok else 'FAIL'))
        for r in miss[:20]: print('    not flagged: %s' % ' '.join(r[:9]))
        if not ok: bad += 1
    print('regress: %d / %d known words flagged -> %s' % (tot_flag, tot_known, 'ok' if not bad else 'FAIL'))
    return 1 if bad else 0


def main(argv):
    opt = {}
    for k in ('--gen', '--l0', '--tag', '--min'):
        if k in argv: j = argv.index(k); opt[k] = argv[j + 1]; del argv[j:j + 2]
    with2 = '--with-audit2' in argv; argv = [a for a in argv if a != '--with-audit2']
    gdir = opt.get('--gen', GEN); pdir0 = opt.get('--l0', L0)
    if len(argv) == 3 and argv[0] == 'coverage':
        return coverage(argv[1], argv[2], gdir, pdir0, opt.get('--tag', 'tree'),
                        float(opt['--min']) if '--min' in opt else None)
    if len(argv) == 2 and argv[0] == 'regress':
        return regress(argv[1], gdir, pdir0, with2)
    print(__doc__); return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
