"""Byte-order audit 2811 (read-only): learn per structural position the byte-order class Xbox -> PC from ALL base game
pairs, then check every word of a converted DLC tree against its Xbox original. Independent of the structure tools
and of the converter's learned tables (own labels, own classes).

Position key (computed on the Xbox file only, so base and DLC use the same names):
  regions   = section offset 0, every internal reloc target, every external reloc destination
  label     = root of the section + pointer path to the region:
              root: section 0 ('R0', type), script ('S',), object ('O',), else unreferenced ('T', type, size|'big');
              child: (parent label, field offset in the parent) - fields of a pointer-list region (>= 2 pointers,
              >= 75 % of its words are pointers) are written '*', fields of a record array (count word before the
              region) mod stride;
              ('x', type, f) for a step into another section (external reloc / id reloc)
  key L1    = (root, last 6 path steps, word offset in region)      most specific
  key L2    = (root kind without size, last 3 path steps, offset)
  key L3    = (section type, last path step, offset)                 "section type + offset class"
Word class = set of byte permutations that map the Xbox word onto the PC word (bit mask):
  same 1, s32 2, s16 4 (two u16 swapped), b2s16 8 (2 bytes + u16), s16b2 16 (u16 + 2 bytes); 0 = none fits
  ('other', value changed); 31 = every permutation fits (palindromic word, no evidence).
Pointer words (internal / external relocs) and id words (id relocs) are skipped and counted.
Profile per key: n informative samples, intersection of their masks, per-class counts, number of base files.
A rule is FIRM at a key when n >= NMIN (10) from >= FMIN (3) base files and the intersection is not empty
(= 0 counter-examples). The check uses the most specific level whose key has enough evidence: L1 n >= 10 from
>= 3 files, L2 / L3 n >= 50 from >= 10 files (NMIN_L / FMIN_L). Regions without a label ('orphan') are not checked.

Moved from the work package audit_2811 to tools/ (C4, 2026-11-30), code unchanged apart from the paths.

Usage (from the repository root):
  ../bin/pyt -t 14400 tools/byte_audit.py profile OUT_DIR [--limit N]
  ../bin/pyt -t 7200  tools/byte_audit.py check PROFILE_DIR PC_TREE OUT_DIR [--tag NAME]
        PC_TREE: folder with the installed DLC *.drm (subfolders included); Xbox originals by file name from the
        Xbox DLC packs (input/xbox-dlc/*/pack*.000); the candidate with the best section match is used.
Exit code: 0 = done (profile) / no violation (check), 1 = violations found (check), 2 = usage.
"""
import sys, os, glob, struct, collections, pickle, time, hashlib
HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = HERE
sys.path.insert(0, TOOLS)
import numpy as np
import drm_write as DW, drm_reloc as R
from archive import Archive
from names import load, L, crc
from drm import cdrm_decode

BS = chr(92)
ROOT = os.path.join(HERE, '..')
DLC_PACKS = os.path.join(ROOT, '..', 'input', 'xbox-dlc', '*', 'pack*.000')
XB_BASE = [os.path.join(ROOT, '..', 'data', 'TombRaiderUnderworld_Patched', f) for f in
           ('TitleUpdate.000', 'layer1.000', 'layer2.000')]
PC_BASE = [os.path.join(ROOT, '..', 'data', 'pc', f) for f in ('patch.000', 'bigfile.000')]
MEDIA = (5, 6, 9)
PERMS = ((0, 1, 2, 3), (3, 2, 1, 0), (1, 0, 3, 2), (0, 1, 3, 2), (1, 0, 2, 3))
CNAME = ('same', 's32', 's16', 'b2s16', 's16b2')
ALL = 31
NMIN, FMIN = 10, 3
# per level (L1, L2, L3) in the check: the coarse keys merge more structures, so they need more evidence
# (first run 2811: n >= 10 / 3 files on L2 gave 57837 findings from 20-sample keys in the costume event lists)
NMIN_L, FMIN_L = (10, 50, 50), (3, 10, 10)
DEPTH = 6
LEVELS = 3
TNAME = {0: 'general', 1: 'empty', 2: 'anim', 3: 'pushbuf_wc', 4: 'pushbuf', 5: 'texture', 6: 'wave', 7: 'dtp',
         8: 'script', 9: 'shaderlib', 10: 'material', 11: 'object', 12: 'rendermesh', 13: 'collisionmesh',
         14: 'streamgrouplist'}


def mname(m):
    if m == 0: return 'other'
    if m == ALL: return 'any'
    return '|'.join(CNAME[b] for b in range(5) if m >> b & 1)


class Log:
    def __init__(self, path):
        self.fh = open(path, 'w', encoding='utf-8')

    def __call__(self, msg):
        print(msg, flush=True); self.fh.write(msg + '\n'); self.fh.flush()


# ------------------------------------------------------------------ DRM reading and labels
def sections(raw, e):
    D = DW.read(raw, e)
    out = []
    for i, s in enumerate(D.sections):
        out.append({'i': i, 'type': s.type, 'id': s.id, 'data': bytes(s.data), 'size': len(s.data),
                    'rel': R.parse(bytes(s.reloc), e)})
    return out


def labels(secs, e):
    """{sec index: (starts array, [label tuple per region], stride array)} from the Xbox file"""
    E = '>' if e == 'be' else '<'
    byid = {(s['type'], s['id']): s['i'] for s in secs}
    starts = collections.defaultdict(set); edges = collections.defaultdict(list)
    for s in secs:
        i = s['i']; starts[i].add(0); r = s['rel']
        for o, t in r.internal:
            if t < s['size']: starts[i].add(t)
            edges[i].append((o, i, t))
        for si, o, d in r.external:
            if si < len(secs):
                if d < secs[si]['size']: starts[si].add(d)
                edges[i].append((o, si, d))
        for t, o in r.idref + r.idref_a:
            if o + 4 > s['size']: continue
            j = byid.get((t, struct.unpack_from(E + 'I', s['data'], o)[0]))
            if j is not None and j != i: edges[i].append((o, j, 0))
    st = {i: np.array(sorted(v), np.int64) for i, v in starts.items()}
    stride = {}
    for i, arr in st.items():
        d = secs[i]['data']; n = secs[i]['size']; sv = np.zeros(len(arr), np.int64)
        for k, o in enumerate(arr):
            o = int(o); Ln = (int(arr[k + 1]) if k + 1 < len(arr) else n) - o
            if o >= 4 and Ln > 0:
                c = struct.unpack_from(E + 'I', d, o - 4)[0]
                if 2 <= c <= 100000:
                    for LL in (Ln, Ln - 4, Ln - 2, Ln - 1, Ln - 3):
                        if LL > 0 and LL % c == 0 and (LL // c) % 4 == 0 and LL // c <= 4096:
                            sv[k] = LL // c; break
        stride[i] = sv
    def region(i, o):
        k = int(np.searchsorted(st[i], o, 'right')) - 1
        return max(k, 0)
    # pointer-list regions: >= 2 pointer sources and >= 75 % of the region's words are pointer sources (a list of
    # item pointers, e.g. the markup2 item list); fields of such a region are written '*'. (First run 2811: any run
    # of adjacent pointer fields counted, which merged the Level root fields +0x70 / +0x74 / ... into one key.)
    srcs = {i: set(o for o, j, d in es) for i, es in edges.items()}
    plist = set()
    for i, ss in srcs.items():
        arr = st[i]; n = secs[i]['size']; cnt = collections.Counter()
        for o in ss:
            k = int(np.searchsorted(arr, o, 'right')) - 1; cnt[max(k, 0)] += 1
        for k, c in cnt.items():
            ln = ((int(arr[k + 1]) if k + 1 < len(arr) else n) - int(arr[k])) // 4
            if c >= 2 and ln and c >= 0.75 * ln: plist.add((i, k))
    lab = {}
    q = collections.deque()
    referenced = {j for i, es in edges.items() for o, j, d in es if j != i and d == 0}
    def root(s):
        if s['i'] == 0: return ('R0', s['type'])
        if s['type'] == 8: return ('S',)
        if s['type'] == 11: return ('O',)
        return ('T', s['type'], s['size'] if s['size'] < 2048 else 'big')
    for s in secs:
        if s['i'] == 0 or s['i'] not in referenced or s['type'] in (8, 11):
            lab[(s['i'], 0)] = (root(s), ()); q.append(s['i'])
    done = set()
    def visit(i):
        for o, j, d in sorted(edges.get(i, ())):
            k = region(i, o); ps = int(st[i][k])
            pl = lab.get((i, k))
            if pl is None: continue
            if d >= secs[j]['size']: continue
            kj = region(j, d)
            if int(st[j][kj]) != d or (j, kj) in lab: continue
            f = o - ps; S = int(stride[i][k])
            if S: f = f % S
            elif (i, k) in plist: f = '*'
            step = ('x', secs[j]['type'], f) if j != i else f
            lab[(j, kj)] = (pl[0], (pl[1] + (step,))[-DEPTH:])
            if j != i: done.discard(j); q.append(j)
    def drain():
        while q:
            i = q.popleft()
            if i in done: continue
            for _ in range(256):
                b = len(lab); visit(i)
                if len(lab) == b: break
            done.add(i)
    drain()
    for s in secs:
        if (s['i'], 0) not in lab:
            lab[(s['i'], 0)] = (root(s), ()); q.append(s['i']); drain()
    out = {}
    for i, arr in st.items():
        out[i] = (arr, [lab.get((i, k), (('orphan', secs[i]['type']), ())) for k in range(len(arr))], stride[i])
    return out


def level_keys(lb, sec_type):
    """the three level label tuples of one region label"""
    rt, path = lb
    return ((rt, path), (rt[:2], path[-3:]), (sec_type, path[-1:]))


class Intern:
    def __init__(self, tabs=None):
        self.t = tabs or [dict() for _ in range(LEVELS)]

    def get(self, lv, key, add=True):
        d = self.t[lv]
        v = d.get(key)
        if v is None:
            if not add: return -1
            v = d[key] = len(d)
        return v


def masks(xd, pd):
    n = len(xd) // 4
    X = np.frombuffer(xd, np.uint8, n * 4).reshape(n, 4); P = np.frombuffer(pd, np.uint8, n * 4).reshape(n, 4)
    m = np.zeros(n, np.uint8)
    for b, p in enumerate(PERMS):
        m |= (np.all(X[:, list(p)] == P, axis=1).astype(np.uint8) << b)
    return m


def skip_offsets(r):
    return set(o for o, t in r.internal) | set(s for xi, s, d in r.external), set(o for t, o in r.idref + r.idref_a)


def word_table(xs, ps, lb, intern, add=True):
    """per word of one section pair: offsets, masks, [key per level], ptr / id counts"""
    n = xs['size'] // 4
    w = np.arange(n, dtype=np.int64) * 4
    m = masks(xs['data'], ps['data'])
    pa, ia = skip_offsets(xs['rel']); pb, ib = skip_offsets(ps['rel'])
    ptr = pa | pb; ids = (ia | ib) - ptr
    keep = np.ones(n, bool)
    if ptr: keep[np.array(sorted(o // 4 for o in ptr if o // 4 < n), np.int64)] = False
    nptr = int((~keep).sum())
    if ids:
        idx = np.array(sorted(o // 4 for o in ids if o // 4 < n), np.int64)
        nid = int(keep[idx].sum()); keep[idx] = False
    else:
        nid = 0
    starts, labs, strides = lb
    k = np.searchsorted(starts, w, 'right') - 1
    f = w - starts[k]
    S = strides[k]
    f = np.where(S > 0, f % np.maximum(S, 1), f)
    keys = []
    for lv in range(LEVELS):
        ids_lv = np.array([-1 if l[0][0] == 'orphan' else intern.get(lv, level_keys(l, xs['type'])[lv], add)
                           for l in labs], np.int64)
        lid = ids_lv[k]
        keys.append(np.where(lid >= 0, (lid << 32) | f, -1))
    return w, m, keys, keep, nptr, nid, k


# ------------------------------------------------------------------ profile accumulation
def reduce_rows(K, N, I, C, F):
    o = np.argsort(K, kind='stable'); K, N, I, C, F = K[o], N[o], I[o], C[o], F[o]
    uk, st = np.unique(K, return_index=True)
    return (uk, np.add.reduceat(N, st), np.bitwise_and.reduceat(I, st), np.add.reduceat(C, st, axis=0),
            np.add.reduceat(F, st))


class Acc:
    def __init__(self):
        self.parts = []; self.rows = 0; self.tab = None

    def add(self, keys, m):
        if not len(keys): return
        o = np.argsort(keys, kind='stable'); k = keys[o]; mm = m[o]
        uk, st = np.unique(k, return_index=True)
        n = np.diff(np.append(st, len(k))).astype(np.int64)
        inter = np.bitwise_and.reduceat(mm, st)
        cols = [np.add.reduceat(((mm >> b) & 1).astype(np.int64), st) for b in range(5)]
        cols.append(np.add.reduceat((mm == 0).astype(np.int64), st))
        self.parts.append((uk, n, inter, np.stack(cols, 1), np.ones(len(uk), np.int64)))
        self.rows += len(uk)
        if self.rows > 15000000: self.merge()

    def merge(self):
        parts = self.parts + ([self.tab] if self.tab is not None else [])
        if not parts: return
        self.tab = reduce_rows(*[np.concatenate([p[c] for p in parts]) for c in range(5)])
        self.parts = []; self.rows = 0


def base_names():
    xn = load(L + 'Tomb Raider Underworld (Xenon).txt')
    return sorted(set(v[len('xenon-w' + BS):] for v in xn.values()
                      if v.lower().startswith('xenon-w' + BS) and v.lower().endswith('.drm')))


def profile(out, limit=None):
    log = Log(os.path.join(out, 'profile_run_%s.log' % time.strftime('%Y%m%d_%H%M%S')))
    XA = [Archive(p, 'be') for p in XB_BASE]; PA = [Archive(p, 'le') for p in PC_BASE]

    def get(arcs, prefix, name, e):
        for a in arcs:
            r = [x for x in a.find(crc(prefix + BS + name)) if x['spec'] == 0xffffffff]
            if r: return cdrm_decode(a.read(r[0]), e)
        return None
    names = base_names()
    if limit: names = names[:limit]
    log('base names (xenon-w, .drm): %d' % len(names))
    intern = Intern(); acc = [Acc() for _ in range(LEVELS)]
    st = collections.Counter(); bytype = collections.Counter()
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
        lbs = labels(xs, 'be')
        bx = collections.defaultdict(list); bp = collections.defaultdict(list)
        for s in xs: bx[s['type']].append(s)
        for s in ps: bp[s['type']].append(s)
        for t in bx:
            if t in MEDIA: continue
            if len(bx[t]) != len(bp.get(t, [])): st['type count differs (skipped)'] += len(bx[t]); continue
            for a, b in zip(bx[t], bp[t]):
                if a['size'] != b['size']: st['section size differs'] += 1; continue
                if a['size'] < 4: continue
                st['section pairs'] += 1
                w, m, keys, keep, nptr, nid, _ = word_table(a, b, lbs[a['i']], intern)
                inf = keep & (m != ALL)
                st['words'] += len(w); st['ptr words'] += nptr; st['id words'] += nid
                st['informative words'] += int(inf.sum()); bytype[t] += int(inf.sum())
                for lv in range(LEVELS):
                    acc[lv].add(keys[lv][inf], m[inf])
        if (ni + 1) % 50 == 0:
            log('  %d / %d names, %d pairs, %.0f s' % (ni + 1, len(names), st['file pairs'], time.time() - t0))
    for a in acc: a.merge()
    np.savez(os.path.join(out, 'profile.npz'), **{('%s%d' % (c, lv)): acc[lv].tab[ci]
                                                 for lv in range(LEVELS) for ci, c in enumerate('knicf')})
    pickle.dump(intern.t, open(os.path.join(out, 'profile_labels.pkl'), 'wb'))
    log('stats: ' + ', '.join('%s %d' % kv for kv in sorted(st.items())))
    log('informative words by section type: ' + ', '.join('%d %s %d' % (t, TNAME.get(t, '?'), c)
                                                         for t, c in sorted(bytype.items())))
    for lv in range(LEVELS):
        k, n, i, c, f = acc[lv].tab
        q = (n >= NMIN) & (f >= FMIN)
        firm = q & (i != 0)
        log('level L%d: keys %d, qualified (n>=%d, files>=%d) %d, firm %d, not firm %d' % (
            lv + 1, len(k), NMIN, FMIN, int(q.sum()), int(firm.sum()), int((q & (i == 0)).sum())))
        cl = collections.Counter(mname(int(x)) for x in i[firm])
        log('    firm rules by class: ' + ', '.join('%s %d' % kv for kv in cl.most_common()))
    log('time %.0f s' % (time.time() - t0))
    return 0


# ------------------------------------------------------------------ DLC check
def load_profile(pdir):
    z = np.load(os.path.join(pdir, 'profile.npz'))
    tabs = [tuple(z['%s%d' % (c, lv)] for c in 'knicf') for lv in range(LEVELS)]
    return tabs, Intern(pickle.load(open(os.path.join(pdir, 'profile_labels.pkl'), 'rb')))


def xbox_dlc_index(stems):
    xn = load(L + 'Tomb Raider Underworld (Xenon).txt')
    xb = {}
    for path in sorted(glob.glob(DLC_PACKS)):
        A = Archive(path, 'be')
        for r in A.idx:
            name = xn.get(r['hash'])
            if not name: continue
            stem = name.replace(BS, '/').split('/')[-1].lower()
            stem = stem[:-4] if stem.endswith('.drm') else stem
            if stem not in stems: continue
            raw = cdrm_decode(A.read(r), 'be')
            h = hashlib.md5(raw).hexdigest()
            if any(h == c[1] for c in xb.get(stem, [])): continue
            xb.setdefault(stem, []).append((raw, h, os.path.basename(path), r['spec']))
    return xb


def pair_sections(xs, ps):
    """[(xbox sec, pc sec)]: by ordinal inside the type when both sides have the same number of sections of that type
    (the converter keeps the order and renumbers base ids, e.g. scripts 55 -> 54); other types by (type, id) when
    unique, the rest by ordinal"""
    bx = collections.defaultdict(list); bp = collections.defaultdict(list)
    for s in xs: bx[s['type']].append(s)
    for s in ps: bp[s['type']].append(s)
    out = []
    odd_x = []; odd_p = []
    for t in bx:
        if len(bx[t]) == len(bp.get(t, [])): out += list(zip(bx[t], bp[t]))
        else: odd_x += bx[t]; odd_p += bp.get(t, [])
    for t in bp:
        if t not in bx: odd_p += bp[t]
    return out + _pair_by_id(odd_x, odd_p)


def _pair_by_id(xs, ps):
    out = []; used = set()
    cx = collections.Counter((s['type'], s['id']) for s in xs); cp = collections.Counter((s['type'], s['id']) for s in ps)
    pm = {(s['type'], s['id']): s for s in ps}
    rest_x = collections.defaultdict(list); rest_p = collections.defaultdict(list)
    for s in xs:
        k = (s['type'], s['id'])
        if cx[k] == 1 and cp.get(k) == 1: out.append((s, pm[k])); used.add(pm[k]['i'])
        else: rest_x[s['type']].append(s)
    for s in ps:
        if s['i'] not in used and not (cx.get((s['type'], s['id'])) == 1 and cp[(s['type'], s['id'])] == 1):
            rest_p[s['type']].append(s)
    for t in rest_x:
        out += list(zip(rest_x[t], rest_p.get(t, [])))
    return out


def match_score(xs, ps):
    a = collections.Counter((s['type'], s['id'], s['size']) for s in xs)
    b = collections.Counter((s['type'], s['id'], s['size']) for s in ps)
    return sum((a & b).values())


def check(pdir, tree, out, tag):
    log = Log(os.path.join(out, 'check_%s_run_%s.log' % (tag, time.strftime('%Y%m%d_%H%M%S'))))
    tabs, intern = load_profile(pdir)
    pcs = {}
    for root, dirs, files in os.walk(tree):
        dirs[:] = [d for d in dirs if 'truguard' not in d.lower()]
        for f in files:
            if f.lower().endswith('.drm') and 'truguard' not in f.lower():
                pcs.setdefault(f.lower()[:-4], []).append(os.path.join(root, f))
    log('PC DRMs in %s: %d names' % (tree, len(pcs)))
    xb = xbox_dlc_index(set(pcs))
    st = collections.Counter(); per_file = []
    fh = open(os.path.join(out, 'check_%s_findings.tsv' % tag), 'w', encoding='utf-8')
    fh.write('file\tsec\ttype\tsec_id\toffset\tregion_off\tlabel\tf\tlevel\trule\tn\tfiles\trule_counts\txbox\tpc\tpc_fits\tkind\n')
    nviol = 0
    for stem in sorted(pcs):
        for path in pcs[stem]:
            rel = os.path.relpath(path, tree)
            cands = xb.get(stem, [])
            if not cands: st['no xbox original'] += 1; per_file.append((rel, 'no xbox original')); continue
            try:
                ps = sections(open(path, 'rb').read(), 'le')
            except Exception as ex:
                st['pc unreadable'] += 1; per_file.append((rel, 'unreadable %s' % ex)); continue
            best = None
            for c in cands:
                xs = sections(c[0], 'be'); sc = match_score(xs, ps)
                if best is None or sc > best[0]: best = (sc, xs, c)
            sc, xs, c = best
            st['files'] += 1
            lbs = labels(xs, 'be')
            fc = collections.Counter()
            for a, b in pair_sections(xs, ps):
                if a['type'] in MEDIA: fc['media sections'] += 1; continue
                if a['size'] != b['size']: fc['size differs'] += 1; continue
                if a['size'] < 4: continue
                fc['sections'] += 1
                w, m, keys, keep, nptr, nid, rk = word_table(a, b, lbs[a['i']], intern, add=False)
                fc['words'] += len(w); fc['ptr'] += nptr; fc['id'] += nid
                inf = keep & (m != ALL)
                fc['informative'] += int(inf.sum())
                lvl = np.full(len(w), -1, np.int64); inter = np.zeros(len(w), np.uint8)
                nn = np.zeros(len(w), np.int64); ff = np.zeros(len(w), np.int64); row = np.full(len(w), -1, np.int64)
                undecided = inf.copy()
                for lv in range(LEVELS):
                    K, N, I, C, F = tabs[lv]
                    kk = keys[lv]
                    pos = np.searchsorted(K, kk); pos = np.minimum(pos, len(K) - 1)
                    hit = undecided & (kk >= 0) & (K[pos] == kk) & (N[pos] >= NMIN_L[lv]) & (F[pos] >= FMIN_L[lv])
                    lvl[hit] = lv; inter[hit] = I[pos[hit]]; nn[hit] = N[pos[hit]]; ff[hit] = F[pos[hit]]
                    row[hit] = pos[hit]
                    undecided &= ~hit
                firm = (lvl >= 0) & (inter != 0)
                fc['no rule'] += int((inf & (lvl < 0)).sum())
                fc['rule not firm'] += int(((lvl >= 0) & (inter == 0)).sum())
                fc['firm checked'] += int(firm.sum())
                for lv in range(LEVELS): fc['firm L%d' % (lv + 1)] += int((firm & (lvl == lv)).sum())
                bad = firm & ((m & inter) == 0)
                fc['ok'] += int((firm & ((m & inter) != 0)).sum())
                fc['violations perm'] += int((bad & (m != 0)).sum()); fc['violations value'] += int((bad & (m == 0)).sum())
                starts, labs, strides = lbs[a['i']]
                for x in np.nonzero(bad)[0]:
                    o = int(w[x]); lv = int(lvl[x]); r = int(row[x]); reg = int(rk[x])
                    cnt = tabs[lv][3][r]
                    cs = ' '.join('%s:%d' % (CNAME[b2], cnt[b2]) for b2 in range(5) if cnt[b2]) + (' other:%d' % cnt[5] if cnt[5] else '')
                    fh.write('\t'.join(str(v) for v in (
                        rel, a['i'], a['type'], a['id'], '0x%x' % o, '0x%x' % int(starts[reg]), repr(labs[reg]),
                        '0x%x' % (keys[lv][x] & 0xffffffff), 'L%d' % (lv + 1), mname(int(inter[x])), int(nn[x]),
                        int(ff[x]), cs, a['data'][o:o + 4].hex(), b['data'][o:o + 4].hex(), mname(int(m[x])),
                        'perm' if m[x] else 'value')) + '\n')
                    nviol += 1
            st.update(fc)
            per_file.append((rel, 'xbox %s spec 0x%x match %d/%d, %s' % (c[2], c[3], sc, len(ps), ', '.join(
                '%s %d' % kv for kv in sorted(fc.items())))))
    fh.close()
    with open(os.path.join(out, 'check_%s_files.txt' % tag), 'w', encoding='utf-8') as g:
        for rel, s in per_file: g.write('%-60s %s\n' % (rel, s))
    log('totals: ' + ', '.join('%s %d' % kv for kv in sorted(st.items())))
    log('violations (firm rule broken): %d -> check_%s_findings.tsv' % (nviol, tag))
    return 1 if nviol else 0


def main(argv):
    if len(argv) >= 2 and argv[0] == 'profile':
        os.makedirs(argv[1], exist_ok=True)
        lim = int(argv[argv.index('--limit') + 1]) if '--limit' in argv else None
        return profile(argv[1], lim)
    if len(argv) >= 4 and argv[0] == 'check':
        tag = argv[argv.index('--tag') + 1] if '--tag' in argv else 'dlc'
        os.makedirs(argv[3], exist_ok=True)
        return check(argv[1], argv[2], argv[3], tag)
    print(__doc__); return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
