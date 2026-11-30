"""Byte-order audit 2 (2911, read-only): the generic audit of tools/byte_audit.py (labels L1 - L3, profile,
pairing - imported unchanged) plus STRUCTURED keys (level L0), a code rule (level C) and the SoundPlex Indirect id
check (level IND). Closes the gaps of the 2811 audit (5 of 58 known words found before the repair).

Level L0 = structure walkers on the Xbox file (offsets map 1:1 to the PC file of the same size):
  ('U4',)                 unit DTP (Level +0x74) +4 list: records of 0xe0 B (count at unit +0, records at unit +8)
  ('M2',)                 markup2 items (tools/markup2_item_fix.items_of), 0xb0 B
  ('U', st, key)          uber records (walk as work/dragon_2811/base_rules.py): J joint 0x74 (key = type byte),
                          L limit 0x20, G range 0x10, T transition 0x38 (key = condition +0x18), H uber DTP head 0xe0
  ('H', kind)             model DTP points / HInfo elements (tools/model_point_fix.elements, HB / HC 16-byte stride)
  ('S', walker label)     script words (tools/script_conv.Walk labels)
  ('A', part)             anim sections (type 2), parse of tools/convert_generic.conv_anim: head (f = offset),
                          mask bytes, segment headers by kind, float data f0 / f1 / f2, u8 time deltas d2
  f = word offset inside the record (0 for script labels, the label is complete)
  First walker wins when two label the same word (order as above).
A L0 rule is firm at n >= 10 informative base samples from >= 3 base section pairs, 0 counter-examples; firm L0
decides first, otherwise the code rule, otherwise the generic levels L1 - L3 exactly as in byte_audit.py.
Level C (code rule, no informative base sample): uber J record of type 7 +0x5c is a u8 mask (tru.exe 0x4d24c0 /
0x4d2550 movzx byte [rec+0x5c]) - bytes kept, only when the Xbox word holds one byte (R4 of uber_record_order_fix).
Level IND: SoundPlex Indirect node data +0 (tools/soundplex_indirect_fix.plan): verdict WRONG = finding.

Moved from the work package audit2_2911 to tools/ (C4, 2026-11-30), code unchanged apart from the import path.

Usage (from the repository root):
  ../bin/pyt -t 7200 tools/byte_audit2.py profile OUT_DIR [--limit N]
        learns L0 + IND on all base pairs -> OUT_DIR/profile0.npz, labels0.pkl, ind_base.json, run log
  ../bin/pyt -t 7200 tools/byte_audit2.py check GENERIC_PROFILE_DIR L0_PROFILE_DIR PC_TREE OUT_DIR
        [--tag NAME] [--known SRC=FIX[,SRC=FIX]]   (relative paths or Windows paths with forward slashes - Git
        Bash converts only the first /c/... path of a comma list)
        --known: every word that differs between SRC and FIX (decoded DRMs, same name) is a known word; the decision
        for each one goes to check_<tag>_known.tsv and the summary says how many were flagged
        [--watch WATCH.tsv]: words (file, xbox sec, offset, group) whose decision goes to check_<tag>_watch.tsv
Exit code: 0 = done / no finding, 1 = findings (check), 2 = usage.
"""
import sys, os, struct, collections, pickle, time, json, types
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import byte_audit as BA          # tools/byte_audit.py, same folder
import numpy as np
import drm_write as DW, drm_reloc as R
import model_point_fix as MPF
import script_conv as SC
import markup2_item_fix as M2
import soundplex_indirect_fix as SIF
from uber_record_order_fix import UBER_MAGIC
from archive import Archive
from names import crc
from drm import cdrm_decode

NMIN0, FMIN0 = 10, 3
UB_SIZE = {'J': 0x74, 'L': 0x20, 'G': 0x10, 'T': 0x38, 'H': 0xe0}
CODE_LABEL = ('U', 'J', 7)
CODE_F = 0x5c
SAME = 1


def sections(raw, e):
    D = DW.read(raw, e)
    return [{'i': i, 'type': s.type, 'id': s.id, 'data': bytes(s.data), 'size': len(s.data),
             'rel': R.parse(bytes(s.reloc), e), 'rraw': bytes(s.reloc)} for i, s in enumerate(D.sections)]


# ------------------------------------------------------------------ structure walkers (Xbox data, big endian)
def _u(d):
    return lambda o: struct.unpack_from('>I', d, o)[0] if 0 <= o <= len(d) - 4 else None


def uber_walk(d, it):
    """{(st, record offset)} of one uber DTP (work/dragon_2811/base_rules.walk)"""
    u = _u(d)
    U = it.get(0xc8)
    if U is None or u(U + 4) not in UBER_MAGIC: return set()
    out = {('H', 0)}
    nd = u(U + 8) or 0; D0 = it.get(U + 0xc)
    if D0 is None: return out
    for m in range(min(nd, 64)):
        D = D0 + 0x54 * m; nb0 = it.get(D + 8)
        if nb0 is None: continue
        for q in range(min(u(D + 4) or 0, 64)):
            nb = nb0 + 28 * q
            ac = it.get(nb + 0x18)
            if ac is not None:
                for j in range(min(u(nb + 0x14) or 0, 64)):
                    a = ac + 0x10 * j; kind = u(a)
                    for w in range(1, 4):
                        t = it.get(a + 4 * w)
                        if t is None: continue
                        if (kind in (9, 12, 13) and w == 1) or (kind == 20 and w == 2): out.add(('J', t))
                        elif kind in (12, 13) and w == 2: out.add(('L', t))
                        elif kind == 20 and w == 3: out.add(('G', t))
            ta = it.get(nb + 0x10)
            if ta is not None:
                for j in range(min(u(nb + 0xc) or 0, 64)):
                    tt = it.get(ta + 4 * j)
                    if tt is not None: out.add(('T', tt))
    return out


def anim_labels(x):
    """{word offset: (label, f)} of one Xbox anim section (type 2), the parse of tools/convert_generic.conv_anim:
    header 0x00 .. 0x47 (f = offset), channel mask bytes [0x48, 0x44 + L), then segments {u16 kind, u16 n}: kind 0
    keyCount floats, kind 1 one float, kind 2 (n - 1) u8 time deltas padded to 4 + n floats, kind >= 0x8000 an extra
    channel header. Empty when the parse does not end exactly at the section end."""
    n = len(x); out = {}
    if n < 0x48: return out
    for f in range(0, 0x48, 4): out[f] = (('A', 'head'), f)
    kc, = struct.unpack_from('>H', x, 0x32); ml, = struct.unpack_from('>I', x, 0x44)
    pos = min(0x44 + ml, n)
    for o in range(0x48, pos - pos % 4, 4): out[o] = (('A', 'mask'), 0)
    if pos % 4: return {}
    while pos + 4 <= n:
        t, c = struct.unpack_from('>HH', x, pos)
        out[pos] = (('A', 'seg', min(t, 3) if t < 0x8000 else 'x'), 0)
        pos += 4
        if t == 0:
            for k in range(kc): out[pos + 4 * k] = (('A', 'f0'), 0)
            pos += 4 * kc
        elif t == 1:
            out[pos] = (('A', 'f1'), 0); pos += 4
        elif t == 2:
            nb = max(c - 1, 0); pb = (nb + 3) // 4 * 4
            for k in range(0, pb, 4): out[pos + k] = (('A', 'd2'), 0)
            pos += pb
            for k in range(c): out[pos + 4 * k] = (('A', 'f2'), 0)
            pos += 4 * c
        elif t >= 0x8000: pass
        else: return {}
    if pos != n: return {}
    return out


def struct_labels(secs):
    """{sec index: {word offset: (label, f)}} for one Xbox DRM"""
    out = collections.defaultdict(dict)
    its = {}

    def it_of(i):
        if i not in its: its[i] = dict(secs[i]['rel'].internal)
        return its[i]

    def put(i, o, lab, f):
        if o % 4 or o < 0 or o + 4 > secs[i]['size']: return
        d = out[i]
        if o not in d: d[o] = (lab, f)
    # U4: Level +0x74 -> unit DTP {+0 count, +4 pointer list, +8 records of 0xe0 B}
    if secs and secs[0]['size'] >= 0x78:
        ext = {o: (xi, t) for xi, o, t in secs[0]['rel'].external}
        t = ext.get(0x74)
        if t is None and 0x74 in it_of(0): t = (0, it_of(0)[0x74])
        if t is not None and t[0] < len(secs):
            si, d0 = t; s = secs[si]; it = it_of(si); u = _u(s['data'])
            n = u(d0); L = it.get(d0 + 4); first = it.get(d0 + 8)
            if n and n <= 20000 and L is not None and first is not None:
                recs = [it.get(L + 4 * k) for k in range(n)]
                if all(r == first + 0xe0 * k for k, r in enumerate(recs)) and first + 0xe0 * n <= s['size']:
                    for r in recs:
                        for f in range(0, 0xe0, 4): put(si, r + f, ('U4',), f)
    # markup2 items
    try:
        ns = types.SimpleNamespace(sections=[types.SimpleNamespace(data=s['data'], reloc=s['rraw']) for s in secs])
        items = M2.items_of(ns, 'be') or []
    except Exception:
        items = []
    for k, si, o in items:
        for f in range(0, 0xb0, 4): put(si, o + f, ('M2',), f)
    for s in secs:
        i = s['i']; d = s['data']
        if s['type'] == 2:
            for o, (l, f) in anim_labels(d).items(): put(i, o, l, f)
        if s['type'] == 7 and s['size'] > 0xd0:
            it = it_of(i)
            if 0xc8 in it:
                u = _u(d)
                for st, rec in sorted(uber_walk(d, it), key=lambda t: (t[1], t[0])):
                    if st == 'T': key = u(rec + 0x18)
                    elif st == 'H': key = 0
                    else: key = d[rec] if rec + 4 <= len(d) and d[rec + 1:rec + 4] == b'\0\0\0' else 'u'
                    for f in range(0, UB_SIZE[st], 4): put(i, rec + f, ('U', st, key), f)
        if s['type'] == 7 and d[:4] == MPF.MAGIC:
            try:
                for kind, e0, es in MPF.elements(d, s['rel']):
                    for f in range(0, es, 4): put(i, e0 + f, ('H', kind), f)
            except Exception:
                pass
        if s['type'] == 8 and s['size'] >= 0x54:
            try:
                W = SC.walk(d, s['rel'], 'be')
            except Exception:
                continue
            for o, lab in W.lab.items(): put(i, o, ('S',) + tuple(lab), 0)
    return out


class Intern0:
    def __init__(self, t=None):
        self.t = t if t is not None else {}

    def get(self, key, add=True):
        v = self.t.get(key)
        if v is None:
            if not add: return -1
            v = self.t[key] = len(self.t)
        return v


def keys0(a, lab, intern, add=True):
    """L0 key per word of section a (-1 = no structure label)"""
    n = a['size'] // 4
    k = np.full(n, -1, np.int64)
    if not lab: return k
    cache = {}
    for o, (l, f) in lab.items():
        if o // 4 >= n: continue
        lid = cache.get(l)
        if lid is None: lid = cache[l] = intern.get(l, add)
        if lid >= 0: k[o // 4] = (lid << 32) | f
    return k


# ------------------------------------------------------------------ profile (L0 + IND)
def profile(out, limit=None):
    log = BA.Log(os.path.join(out, 'profile0_run_%s.log' % time.strftime('%Y%m%d_%H%M%S')))
    XA = [Archive(p, 'be') for p in BA.XB_BASE]; PA = [Archive(p, 'le') for p in BA.PC_BASE]

    def get(arcs, prefix, name, e):
        for a in arcs:
            r = [x for x in a.find(crc(prefix + BA.BS + name)) if x['spec'] == 0xffffffff]
            if r: return cdrm_decode(a.read(r[0]), e)
        return None
    names = BA.base_names()
    if limit: names = names[:limit]
    log('base names (xenon-w, .drm): %d' % len(names))
    intern = Intern0(); acc = BA.Acc()
    st = collections.Counter(); ind = collections.Counter(); bykind = collections.Counter()
    t0 = time.time()
    for ni, nm in enumerate(names):
        xr = get(XA, 'xenon-w', nm, 'be')
        if xr is None: st['no xbox file'] += 1; continue
        pr = get(PA, 'pc-w', nm, 'le')
        if pr is None: st['no pc file'] += 1; continue
        try:
            xs = sections(xr, 'be'); ps = sections(pr, 'le')
        except Exception as ex:
            st['unreadable'] += 1; log('  cannot read %s: %s' % (nm, ex)); continue
        st['file pairs'] += 1
        try:
            for r in SIF.plan(xs, ps): ind[r[8]] += 1
        except Exception as ex:
            st['ind plan failed'] += 1; log('  IND plan failed %s: %s' % (nm, ex))
        SL = struct_labels(xs)
        bx = collections.defaultdict(list); bp = collections.defaultdict(list)
        for s in xs: bx[s['type']].append(s)
        for s in ps: bp[s['type']].append(s)
        for t in bx:
            if t in BA.MEDIA: continue
            if len(bx[t]) != len(bp.get(t, [])): continue
            for a, b in zip(bx[t], bp[t]):
                if a['size'] != b['size'] or a['size'] < 4: continue
                lab = SL.get(a['i'])
                if not lab: continue
                k = keys0(a, lab, intern)
                m = BA.masks(a['data'], b['data'])
                pa, ia = BA.skip_offsets(a['rel']); pb, ib = BA.skip_offsets(b['rel'])
                keep = np.ones(len(k), bool)
                sk = [o // 4 for o in (pa | pb | ia | ib) if o // 4 < len(k)]
                if sk: keep[np.array(sorted(sk), np.int64)] = False
                sel = keep & (k >= 0)
                inf = sel & (m != BA.ALL)
                st['L0 words'] += int(sel.sum()); st['L0 informative'] += int(inf.sum())
                for o, (l, f) in lab.items():
                    bykind[l[0]] += 1
                acc.add(k[inf], m[inf])
        if (ni + 1) % 50 == 0:
            log('  %d / %d names, %d pairs, %.0f s' % (ni + 1, len(names), st['file pairs'], time.time() - t0))
    acc.merge()
    np.savez(os.path.join(out, 'profile0.npz'), **{c: acc.tab[ci] for ci, c in enumerate('knicf')})
    pickle.dump(intern.t, open(os.path.join(out, 'labels0.pkl'), 'wb'))
    json.dump({'ind': dict(ind), 'stats': dict(st)}, open(os.path.join(out, 'ind_base.json'), 'w'), indent=1)
    log('stats: ' + ', '.join('%s %d' % kv for kv in sorted(st.items())))
    log('labelled words by walker (all, incl. pointers): ' + ', '.join('%s %d' % kv for kv in sorted(bykind.items())))
    log('IND base: ' + ', '.join('%s %d' % kv for kv in sorted(ind.items())))
    k, n, i, c, f = acc.tab
    q = (n >= NMIN0) & (f >= FMIN0); firm = q & (i != 0)
    log('L0 keys %d, qualified %d, firm %d, not firm %d' % (len(k), int(q.sum()), int(firm.sum()), int((q & (i == 0)).sum())))
    inv = {v: kk for kk, v in intern.t.items()}
    byw = collections.Counter(); byw_f = collections.Counter()
    for x, ok in zip(k, firm):
        w = inv[int(x) >> 32][0]; byw[w] += 1; byw_f[w] += int(ok)
    log('L0 keys by walker (keys / firm): ' + ', '.join('%s %d / %d' % (w, byw[w], byw_f[w]) for w in sorted(byw)))
    log('time %.0f s' % (time.time() - t0))
    return 0


# ------------------------------------------------------------------ check
def known_words(specs):
    """{(file name lower, pc section index, offset): tag}"""
    out = {}
    for spec in specs:
        src, fix = spec.split('=', 1)
        tag = os.path.basename(os.path.normpath(src))
        for f in sorted(os.listdir(fix)):
            if not f.lower().endswith('.drm') or not os.path.isfile(os.path.join(src, f)): continue
            A = DW.read(open(os.path.join(src, f), 'rb').read(), 'le')
            B = DW.read(open(os.path.join(fix, f), 'rb').read(), 'le')
            for i, (a, b) in enumerate(zip(A.sections, B.sections)):
                for o in range(0, min(len(a.data), len(b.data)) - 3, 4):
                    if a.data[o:o + 4] != b.data[o:o + 4]: out[(f.lower(), i, o)] = tag
    return out


def read_watch(path):
    """{(file name lower, xbox section index, offset): group}: TSV with a header, columns file, sec, offset, group"""
    rows = [l.rstrip('\n').split('\t') for l in open(path, encoding='utf-8')]
    H = {h: i for i, h in enumerate(rows[0])}
    return {(os.path.basename(r[H['file']]).lower(), int(r[H['sec']]), int(r[H['offset']], 16)): r[H['group']] for r in rows[1:]}


def check(gdir, pdir0, tree, out, tag, known, watch=None):
    log = BA.Log(os.path.join(out, 'check_%s_run_%s.log' % (tag, time.strftime('%Y%m%d_%H%M%S'))))
    tabs, intern = BA.load_profile(gdir)
    z = np.load(os.path.join(pdir0, 'profile0.npz')); tab0 = tuple(z[c] for c in 'knicf')
    intern0 = Intern0(pickle.load(open(os.path.join(pdir0, 'labels0.pkl'), 'rb')))
    inv0 = {v: kk for kk, v in intern0.t.items()}
    indb = json.load(open(os.path.join(pdir0, 'ind_base.json')))['ind']
    code_lid = intern0.get(CODE_LABEL, add=False)
    log('profiles: generic %s, L0 %s (%d labels), IND base %s' % (gdir, pdir0, len(intern0.t), indb))
    pcs = {}
    for root, dirs, files in os.walk(tree):
        dirs[:] = [d for d in dirs if 'truguard' not in d.lower()]
        for f in files:
            if f.lower().endswith('.drm') and 'truguard' not in f.lower():
                pcs.setdefault(f.lower()[:-4], []).append(os.path.join(root, f))
    log('PC DRMs in %s: %d names, %d files' % (tree, len(pcs), sum(len(v) for v in pcs.values())))
    xb = BA.xbox_dlc_index(set(pcs))
    st = collections.Counter(); per_file = []
    fh = open(os.path.join(out, 'check_%s_findings.tsv' % tag), 'w', encoding='utf-8')
    fh.write('file\tsec\tpc_sec\ttype\tsec_id\toffset\tregion_off\tlabel\tf\tlevel\trule\tn\tfiles\trule_counts\txbox\tpc\tpc_fits\tkind\n')
    kh = None
    if known is not None:
        kh = open(os.path.join(out, 'check_%s_known.tsv' % tag), 'w', encoding='utf-8')
        kh.write('file\tpc_sec\toffset\tsource\tflagged\tlevel\tlabel\tf\trule\tn\tfiles\txbox\tpc\tpc_fits\n')
    wh = None
    if watch is not None:
        wh = open(os.path.join(out, 'check_%s_watch.tsv' % tag), 'w', encoding='utf-8')
        wh.write('file\tsec\tpc_sec\toffset\tgroup\tflagged\tlevel\tlabel\tf\trule\tn\tfiles\trule_counts\txbox\tpc\tpc_fits\n')
    known_hit = set(); known_seen = set()
    nviol = 0
    LV = ('L1', 'L2', 'L3')
    for stem in sorted(pcs):
        for path in pcs[stem]:
            rel = os.path.relpath(path, tree)
            fname = os.path.basename(path).lower()
            cands = xb.get(stem, [])
            if not cands: st['no xbox original'] += 1; per_file.append((rel, 'no xbox original')); continue
            try:
                ps = sections(open(path, 'rb').read(), 'le')
            except Exception as ex:
                st['pc unreadable'] += 1; per_file.append((rel, 'unreadable %s' % ex)); continue
            best = None
            for c in cands:
                xs = sections(c[0], 'be'); sc = BA.match_score(xs, ps)
                if best is None or sc > best[0]: best = (sc, xs, c)
            sc, xs, c = best
            st['files'] += 1
            lbs = BA.labels(xs, 'be')
            SL = struct_labels(xs)
            fc = collections.Counter()
            pairs = BA.pair_sections(xs, ps)
            p2x = {b['i']: a['i'] for a, b in pairs}
            kw = {(s_, o_): t_ for (fn, s_, o_), t_ in (known or {}).items() if fn == fname}
            ww = collections.defaultdict(dict)
            for (fn, xs_, o_), g_ in (watch or {}).items():
                if fn == fname: ww[xs_][(xs_, o_)] = g_
            # IND
            try:
                rows = SIF.plan(xs, ps)
            except Exception as ex:
                rows = []; fc['ind plan failed'] += 1
            indrow = {}
            for r in rows:
                fc['IND ' + r[8]] += 1
                indrow[(r[0], r[2])] = r
                if r[8] == 'WRONG':
                    xw = struct.pack('>I', r[3]); pw = struct.pack('<I', r[4])
                    m = int(BA.masks(xw, pw)[0])
                    fh.write('\t'.join(str(v) for v in (
                        rel, p2x.get(r[0], -1), r[0], 7, r[1], '0x%x' % r[2], '', "('IND', form %s, want %d)" % (r[6], r[5]),
                        '0x0', 'IND', 'dtp-id', indb.get('ok', 0), '', 'base ok %d wrong %d' % (indb.get('ok', 0), indb.get('WRONG', 0)),
                        xw.hex(), pw.hex(), BA.mname(m), 'perm' if m else 'value')) + '\n')
                    nviol += 1
            for a, b in pairs:
                if a['type'] in BA.MEDIA: fc['media sections'] += 1; continue
                if a['size'] != b['size']: fc['size differs'] += 1; continue
                if a['size'] < 4: continue
                fc['sections'] += 1
                w, m, keys, keep, nptr, nid, rk = BA.word_table(a, b, lbs[a['i']], intern, add=False)
                lab0 = SL.get(a['i'])
                k0 = keys0(a, lab0, intern0, add=False)
                fc['words'] += len(w); fc['ptr'] += nptr; fc['id'] += nid
                inf = keep & (m != BA.ALL)
                fc['informative'] += int(inf.sum()); fc['L0 labelled informative'] += int((inf & (k0 >= 0)).sum())
                n = len(w)
                lvl = np.full(n, -1, np.int64); inter = np.zeros(n, np.uint8)
                nn = np.zeros(n, np.int64); ff = np.zeros(n, np.int64); row = np.full(n, -1, np.int64)
                undecided = inf.copy()
                # L0 (firm only)
                K, N, I, C, F = tab0
                if len(K):
                    pos = np.minimum(np.searchsorted(K, k0), len(K) - 1)
                    hit = undecided & (k0 >= 0) & (K[pos] == k0) & (N[pos] >= NMIN0) & (F[pos] >= FMIN0) & (I[pos] != 0)
                    lvl[hit] = 10; inter[hit] = I[pos[hit]]; nn[hit] = N[pos[hit]]; ff[hit] = F[pos[hit]]; row[hit] = pos[hit]
                    undecided &= ~hit
                # code rule
                if code_lid >= 0:
                    cw = undecided & (k0 == ((code_lid << 32) | CODE_F))
                    for x in np.nonzero(cw)[0]:
                        o = int(w[x])
                        if a['data'][o + 1:o + 4] == b'\0\0\0' and a['data'][o] != 0:
                            lvl[x] = 20; inter[x] = SAME; undecided[x] = False
                # generic L1 - L3
                for lv in range(BA.LEVELS):
                    K, N, I, C, F = tabs[lv]
                    kk = keys[lv]
                    pos = np.minimum(np.searchsorted(K, kk), len(K) - 1)
                    hit = undecided & (kk >= 0) & (K[pos] == kk) & (N[pos] >= BA.NMIN_L[lv]) & (F[pos] >= BA.FMIN_L[lv])
                    lvl[hit] = lv; inter[hit] = I[pos[hit]]; nn[hit] = N[pos[hit]]; ff[hit] = F[pos[hit]]; row[hit] = pos[hit]
                    undecided &= ~hit
                firm = (lvl >= 0) & (inter != 0)
                fc['no rule'] += int((inf & (lvl < 0)).sum())
                fc['rule not firm'] += int(((lvl >= 0) & (inter == 0)).sum())
                fc['firm checked'] += int(firm.sum())
                fc['firm L0'] += int((firm & (lvl == 10)).sum()); fc['firm C'] += int((lvl == 20).sum())
                for lv in range(BA.LEVELS): fc['firm L%d' % (lv + 1)] += int((firm & (lvl == lv)).sum())
                bad = firm & ((m & inter) == 0)
                fc['ok'] += int((firm & ((m & inter) != 0)).sum())
                fc['violations perm'] += int((bad & (m != 0)).sum()); fc['violations value'] += int((bad & (m == 0)).sum())
                fc['violations L0'] += int((bad & (lvl == 10)).sum()); fc['violations C'] += int((bad & (lvl == 20)).sum())
                starts, labs, strides = lbs[a['i']]

                def describe(x):
                    o = int(w[x]); lv = int(lvl[x]); r = int(row[x]); reg = int(rk[x])
                    if lv == 10:
                        lab = repr(inv0[int(k0[x]) >> 32]); fo = int(k0[x]) & 0xffffffff; ln = 'L0'
                        cnt = tab0[3][r]
                    elif lv == 20:
                        lab = repr(CODE_LABEL) + ' code 0x4d24c0/0x4d2550'; fo = CODE_F; ln = 'C'; cnt = None
                    elif lv >= 0:
                        lab = repr(labs[reg]); fo = int(keys[lv][x]) & 0xffffffff; ln = LV[lv]; cnt = tabs[lv][3][r]
                    else:
                        lab = repr(inv0[int(k0[x]) >> 32]) if k0[x] >= 0 else repr(labs[reg]); fo = -1; ln = '-'; cnt = None
                    cs = 'code' if lv == 20 else ('' if cnt is None else
                         ' '.join('%s:%d' % (BA.CNAME[b2], cnt[b2]) for b2 in range(5) if cnt[b2]) + (' other:%d' % cnt[5] if cnt[5] else ''))
                    return o, reg, lab, fo, ln, cs
                for x in np.nonzero(bad)[0]:
                    o, reg, lab, fo, ln, cs = describe(x)
                    fh.write('\t'.join(str(v) for v in (
                        rel, a['i'], b['i'], a['type'], a['id'], '0x%x' % o, '0x%x' % int(starts[reg]), lab,
                        '0x%x' % fo, ln, BA.mname(int(inter[x])), int(nn[x]), int(ff[x]), cs,
                        a['data'][o:o + 4].hex(), b['data'][o:o + 4].hex(), BA.mname(int(m[x])),
                        'perm' if m[x] else 'value')) + '\n')
                    nviol += 1
                    if (b['i'], o) in kw: known_hit.add((fname, b['i'], o))
                if wh is not None:
                    for (xi, o), gid in ww.get(a['i'], {}).items():
                        if o // 4 >= n: continue
                        x = o // 4
                        oo, reg, lab, fo, ln, cs = describe(x)
                        why = '' if inf[x] else ('ptr/id' if not keep[x] else 'symmetric')
                        wh.write('\t'.join(str(v) for v in (
                            rel, a['i'], b['i'], '0x%x' % o, gid, 'yes' if bad[x] else ('no ' + why).strip(), ln, lab,
                            '0x%x' % fo, BA.mname(int(inter[x])) if lvl[x] >= 0 else 'no rule', int(nn[x]), int(ff[x]),
                            cs, a['data'][o:o + 4].hex(), b['data'][o:o + 4].hex(), BA.mname(int(m[x])))) + '\n')
                if kh is not None:
                    for (si, o), src in kw.items():
                        if si != b['i'] or o // 4 >= n: continue
                        known_seen.add((fname, si, o))
                        x = o // 4
                        ir = indrow.get((si, o))
                        if ir is not None:
                            flagged = ir[8] == 'WRONG'
                            if flagged: known_hit.add((fname, si, o))
                            kh.write('\t'.join(str(v) for v in (rel, si, '0x%x' % o, src, 'yes' if flagged else 'no', 'IND',
                                     'form %s want %d' % (ir[6], ir[5]), '0x0', ir[8], '', '', '%08x' % ir[3], '%08x' % ir[4], '')) + '\n')
                            continue
                        oo, reg, lab, fo, ln, cs = describe(x)
                        why = '' if inf[x] else ('ptr/id' if not keep[x] else 'symmetric')
                        kh.write('\t'.join(str(v) for v in (
                            rel, si, '0x%x' % o, src, 'yes' if bad[x] else ('no ' + why).strip(), ln, lab, '0x%x' % fo,
                            BA.mname(int(inter[x])) if lvl[x] >= 0 else 'no rule', int(nn[x]), int(ff[x]),
                            a['data'][o:o + 4].hex(), b['data'][o:o + 4].hex(), BA.mname(int(m[x])))) + '\n')
            st.update(fc)
            per_file.append((rel, 'xbox %s spec 0x%x match %d/%d, %s' % (c[2], c[3], sc, len(ps), ', '.join(
                '%s %d' % kv for kv in sorted(fc.items())))))
    fh.close()
    with open(os.path.join(out, 'check_%s_files.txt' % tag), 'w', encoding='utf-8') as g:
        for rel, s in per_file: g.write('%-60s %s\n' % (rel, s))
    log('totals: ' + ', '.join('%s %d' % kv for kv in sorted(st.items())))
    log('findings (firm rule broken + IND WRONG): %d -> check_%s_findings.tsv' % (nviol, tag))
    if wh is not None:
        wh.close(); log('watch words: %d -> check_%s_watch.tsv' % (len(watch), tag))
    if kh is not None:
        kh.close()
        miss = sorted(k for k in known if k not in known_hit)
        unseen = sorted(k for k in known if k not in known_seen)
        bysrc = collections.Counter(known.values()); hit = collections.Counter(known[k] for k in known_hit)
        log('known words %d (%s), flagged %d (%s), NOT flagged %d, not reached (no section pair) %d' % (
            len(known), dict(bysrc), len(known_hit), dict(hit), len(miss), len(unseen)))
        for k in miss[:60]: log('  not flagged: %s sec %d +0x%x%s' % (k[0], k[1], k[2], ' (not reached)' if k in unseen else ''))
    return 1 if nviol else 0


def main(argv):
    if len(argv) >= 2 and argv[0] == 'profile':
        os.makedirs(argv[1], exist_ok=True)
        lim = int(argv[argv.index('--limit') + 1]) if '--limit' in argv else None
        return profile(argv[1], lim)
    if len(argv) >= 5 and argv[0] == 'check':
        tag = argv[argv.index('--tag') + 1] if '--tag' in argv else 'dlc'
        known = None
        if '--known' in argv:
            known = known_words(argv[argv.index('--known') + 1].split(','))
        watch = read_watch(argv[argv.index('--watch') + 1]) if '--watch' in argv else None
        os.makedirs(argv[4], exist_ok=True)
        return check(argv[1], argv[2], argv[3], argv[4], tag, known, watch)
    print(__doc__); return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
