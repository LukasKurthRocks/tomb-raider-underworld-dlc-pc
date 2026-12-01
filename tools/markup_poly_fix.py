"""Object markup poly lines (edges, rings, ledge lines) of converted DLC DRMs, checked / fixed word for word against the
decoded Xbox original (T2c 2026-12-01, workspace docs Befund-Kantenlinien-Objekte-0112.md). Read-only unless --out.

Layout (tools/markup_level.py, tools/markup_fix.py; PC tru+0x5d0656 / 0x5ce4f0): an object DTP holds its markup array
at +0x54 (u32 count) / +0x58 (relocated pointer, records of 0x5c bytes); record +0x58 = relocated pointer to its poly
line {+0x00 s32 point count, +0x04 .. +0x0c, +0x10 points of 16 bytes {f32 x, y, z, w}}.
Rule (proven on the base game's own Xbox -> PC pairs by --selftest, 0 words may change):
  P1 every word of the poly line (count, header words, all point words) is a u32 = the Xbox word byte-reversed
The records themselves are not ruled here: their +0x2c markup id is remapped on the PC (base: 267 records with another
id) - tools/markup_fix.py (step `markup`) owns the record words. Only arrays that look like markup are walked: every
record +0x28 = 0, +0x32 in {0, 1}, type char +0x33 in 1 .. 23; a poly line needs count 1 .. 4096, head words +4 .. +0xc
zero and finite point floats (|v| < 1e6) on the Xbox side (the fx particle / chunkdoll data of some object DTPs has a
pointer at +0x58 too).
A word is only rewritten when the PC word is a byte permutation of the wanted word (a re-authored value is never
touched; it is logged OTHER and fails the check). Xbox / PC sections are paired by position in the DRM (the converter
keeps the section order) with the same type, size, markup array offset and poly pointers; else NOT PAIRED.

Cause (T2c): the converter (tools/dlc_generic._convert_drm route 'convert' -> generic_type0.convert_section0) types a
DLC-new object DTP word by the learned type-7 table. Poly-line words lie in a region labelled by the record +0x58 path;
where no base poly line reached that offset (f >= 0x180 = point 23 on), the label / shape keys are missing and the
coarse key ('C', root, last path component 88, f) of any +0x58-pointer region answers - at f 0x180 / 0x18c / 0x198 /
0x19c with 'id16a:2' (u16 pair). dlc2_uo_gooconverter DTP 22645 poly 0 (25 points): +0x938 (point 24 z) 3273.258 ->
4c452294 = -0.0 (ring seam, the ledge ends askew); +0x920 was written the same way by the converter (7b433e59) and set
right by a later step.

Usage (from the repository root):
  ../bin/pyt -t 3600 tools/markup_poly_fix.py PC_TREE[,PC_TREE2 ...] [--names a.drm,b.drm] [--out OUT_TREE] [--verbose]
  ../bin/pyt -t 3600 tools/markup_poly_fix.py --selftest
  --selftest: P1 / P2 on the real PC bytes of every base object DTP with a markup array (Xbox -> PC pairs from the
  game archives, tools/puzzle_switch_scan.Source); must change 0 words, 0 other.
  PC_TREE: comma list = overlay, the later folder wins (dtp_audit.overlay). --out writes every DRM with a rewritten word
  to OUT_TREE/<rel> and checks it again.
  Pipeline: step `markuppoly` of tools/dlc_struct_fixes.py (fix_drm / proven), after castmember.
Exit code: 0 = no wrong word (report) / all written files clean (fix) / selftest ok, 1 = wrong / other / unpaired words
(report), a written file still wrong or a failed selftest, 2 = usage error.
"""
import sys, os, struct, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import drm_write as DW, drm_reloc as R

STRIDE = 0x5c
MAX_POINTS = 4096
MAX_RECORDS = 1000
MAX_TYPE = 23                 # markup type chars 1 .. 23 (tools/markup_level.TYPE_NAME; 22 / 23 = TU types)
PERMS = ((3, 2, 1, 0), (1, 0, 3, 2), (0, 1, 2, 3), (0, 1, 3, 2), (1, 0, 2, 3))
STATS = collections.Counter()   # compared object DTPs / poly lines / words (plan_section, this process)


def informative(xw):
    """the five byte orders of the word give more than one value (zeros / palindromes prove nothing)"""
    return len({bytes(xw[i] for i in p) for p in PERMS}) > 1


def reloc_info(reloc, e):
    r = R.parse(bytes(reloc), e)
    return dict(r.internal), set(o for o, _ in r.internal) | set(o for _, o, _ in r.external) | set(r.id_offsets())


def walk(d, e, intern):
    """object markup of one section: (records offset, [(record offset, poly offset or None, count or None)]) or None"""
    E = '>' if e == 'be' else '<'
    if len(d) < 0x5c: return None
    n = struct.unpack_from(E + 'I', d, 0x54)[0]; ro = intern.get(0x58)
    if ro is None or not 1 <= n <= MAX_RECORDS or ro + n * STRIDE > len(d): return None
    if not all(struct.unpack_from(E + 'I', d, ro + k * STRIDE + 0x28)[0] == 0 for k in range(n)): return None
    if not all(1 <= d[ro + k * STRIDE + 0x33] <= MAX_TYPE and d[ro + k * STRIDE + 0x32] in (0, 1) for k in range(n)):
        return None
    out = []
    for k in range(n):
        r = ro + k * STRIDE; po = intern.get(r + 0x58); cnt = None
        if po is not None and po + 0x10 <= len(d):
            c = struct.unpack_from(E + 'i', d, po)[0]
            if 1 <= c <= MAX_POINTS and po + 0x10 + 16 * c <= len(d) and is_poly(d, E, po, c): cnt = c
        if po is not None and cnt is None and e == 'be': return None   # a pointer to something else: no markup array
        out.append((r, po, cnt))
    return ro, out


def is_poly(d, E, po, cnt):
    """poly line shape: head words +4 .. +0xc zero, every point word a finite float below 1e6 in magnitude"""
    if any(struct.unpack_from(E + 'I', d, po + h)[0] for h in (4, 8, 12)): return False
    for v in struct.unpack_from(E + '%df' % (4 * cnt), d, po + 0x10):
        if v != v or abs(v) >= 1e6: return False
    return True


def plan_section(xd, xreloc, pd, preloc):
    """compare one Xbox / PC section pair: (status, rows) - status 'ok' / 'none' (no markup) / 'NOT PAIRED: why';
    rows [(offset, what, xbox word, pc word, wanted word, verdict ok / wrong / other)]"""
    xi, xrel = reloc_info(xreloc, 'be'); pi, prel = reloc_info(preloc, 'le')
    xw = walk(xd, 'be', xi)
    if xw is None or all(po is None for _, po, _ in xw[1]): return 'none', []    # no poly line: nothing to rule
    if len(xd) != len(pd): return 'NOT PAIRED: size Xbox %d PC %d' % (len(xd), len(pd)), []
    pw = walk(pd, 'le', pi)
    if pw is None or pw[0] != xw[0] or [(r, po) for r, po, _ in pw[1]] != [(r, po) for r, po, _ in xw[1]]:
        return 'NOT PAIRED: markup array / poly pointers differ', []
    words = {}
    for k, (r, po, cnt) in enumerate(xw[1]):
        if po is None: continue
        if cnt is None: return 'NOT PAIRED: record %d poly +0x%x is no poly line' % (k, po), []
        for w in range(po, po + 0x10 + 16 * cnt, 4):
            f = w - po
            what = 'poly %d %s' % (k, 'head +0x%x' % f if f < 0x10 else 'point %d %s' % ((f - 0x10) // 16, 'xyzw'[(f % 16) // 4]))
            words.setdefault(w, (what, xd[w:w + 4][::-1]))
    STATS['dtps'] += 1; STATS['polys'] += sum(1 for _, po, _ in xw[1] if po is not None)
    STATS['words'] += sum(1 for o in words if o not in xrel and o not in prel)
    rows = []
    for o in sorted(words):
        if o in xrel or o in prel: continue
        what, want = words[o]; x4 = xd[o:o + 4]; p4 = pd[o:o + 4]
        if p4 == want: v = 'ok'
        elif sorted(p4) == sorted(want): v = 'wrong'
        else: v = 'other'
        rows.append((o, what, x4, p4, want, v))
    return 'ok', rows


def pair_sections(XS, PS):
    """[(xbox index, pc index)] by position (same type and size), else the single Xbox type-7 section of the same id"""
    out = []
    for i, p in enumerate(PS):
        if p.type != 7: continue
        if i < len(XS) and XS[i].type == 7 and len(XS[i].data) == len(p.data): out.append((i, i)); continue
        c = [j for j, x in enumerate(XS) if x.type == 7 and x.id == p.id]
        if len(c) == 1: out.append((c[0], i))
    return out


def check_drm(XD, PD):
    """[(sid, offset, what, x4, p4, want, verdict, pc section index)] of the wrong / other words, [notes] (NOT PAIRED
    sections)"""
    bad, notes = [], []
    for xi, pi in pair_sections(XD.sections, PD.sections):
        xs, ps = XD.sections[xi], PD.sections[pi]
        st, rows = plan_section(bytes(xs.data), xs.reloc, bytes(ps.data), ps.reloc)
        if st.startswith('NOT PAIRED'):
            notes.append('DTP %d: %s' % (ps.id, st)); continue
        bad += [(ps.id,) + r + (pi,) for r in rows if r[5] != 'ok']
    # a PC section with markup that found no Xbox partner at all
    paired = {pi for _, pi in pair_sections(XD.sections, PD.sections)}
    for i, ps in enumerate(PD.sections):
        if ps.type == 7 and i not in paired and walk(bytes(ps.data), 'le', reloc_info(ps.reloc, 'le')[0]) is not None:
            notes.append('DTP %d: NOT PAIRED: no Xbox section' % ps.id)
    return bad, notes


def fix_drm(XD, cur):
    """pipeline form: XD = drm_write.read(Xbox raw, 'be'), cur = PC raw bytes -> (new raw or None, changes, others,
    notes); changes / others = [(sid, offset, what, x4, p4, want, verdict, pc section index)]. Proof: only the planned words differ,
    section headers / relocations / names identical, re-check 0 wrong (AssertionError otherwise)"""
    D = DW.read(cur, 'le')
    bad, notes = check_drm(XD, D)
    changes = [b for b in bad if b[6] == 'wrong']; others = [b for b in bad if b[6] == 'other']
    if not changes: return None, [], others, notes
    plan = collections.defaultdict(list)
    for c in changes: plan[c[7]].append((c[1], c[5]))
    for i, lst in plan.items():
        d = bytearray(D.sections[i].data)
        for o, want in lst: d[o:o + 4] = want
        D.sections[i].data = bytes(d)
    new = D.write('le')
    if cur[:4] == b'CDRM': new = DW.cdrm_encode(new, 'le')
    A = DW.read(cur, 'le'); B = DW.read(new, 'le')
    assert len(A.sections) == len(B.sections) and A.names == B.names, 'section list / names differ'
    want = set((i, o) for i, lst in plan.items() for o, _ in lst); n = 0
    for i, (a, b) in enumerate(zip(A.sections, B.sections)):
        assert (a.type, a.id, bytes(a.reloc), len(a.data)) == (b.type, b.id, bytes(b.reloc), len(b.data)), \
            'section %d header / relocations differ' % i
        for o in range(0, len(a.data) - 3, 4):
            if a.data[o:o + 4] != b.data[o:o + 4]:
                assert (i, o) in want, 'unplanned change section %d +0x%x' % (i, o); n += 1
    assert n == len(want), 'changed words %d != planned %d' % (n, len(want))
    again, _ = check_drm(XD, B)
    assert not [b for b in again if b[6] == 'wrong'], 're-check: wrong words left'
    return new, changes, others, notes


# ------------------------------------------------------------------------------------------------ base proof
def _xbox_partner(xsecs, pd, pi_, n, ro):
    """Xbox type-7 section of the same size whose markup array lies at the same offset with the same count"""
    c = []
    for x in xsecs:
        if x['type'] != 7 or not x.get('data') or len(x['data']) != len(pd): continue
        xi, _ = reloc_info(x['reloc'], 'be')
        if xi.get(0x58) == ro and struct.unpack_from('>I', x['data'], 0x54)[0] == n: c.append(x)
    same = [x for x in c if x['id'] == pi_]
    return same[0] if len(same) == 1 else (c[0] if len(c) == 1 else None)


def selftest(verbose=False):
    """P1 / P2 on the REAL PC bytes of every base object DTP with a markup array: must change 0 words, 0 other"""
    import puzzle_switch_scan as PS
    pc = PS.Source('pc', None); xb = PS.Source('xbox', None)
    names = sorted(set(v for v in pc.names.values() if v)) if isinstance(pc.names, dict) else sorted(set(pc.names))
    st = collections.Counter(); objs = polys = pts = 0; unpaired = []; bad = []
    for nm in names:
        p = pc.drm(nm); pc.cache.clear()
        if not p: continue
        cand = []
        for s in p:
            if s['type'] != 7 or not s.get('data'): continue
            pi, _ = reloc_info(s['reloc'], 'le')
            w = walk(s['data'], 'le', pi)
            if w is not None: cand.append((s, w))
        if not cand: continue
        x = xb.drm(nm); xb.cache.clear()
        if not x:
            unpaired.append('%s (no Xbox DRM)' % nm); continue
        for s, w in cand:
            xs = _xbox_partner(x, s['data'], s['id'], len(w[1]), w[0])
            if xs is None:
                unpaired.append('%s DTP %d' % (nm, s['id'])); continue
            status, rows = plan_section(xs['data'], xs['reloc'], s['data'], s['reloc'])
            if status != 'ok':
                unpaired.append('%s DTP %d %s' % (nm, s['id'], status)); continue
            objs += 1
            polys += sum(1 for _, po, _ in w[1] if po is not None)
            pts += sum(c or 0 for _, _, c in w[1])
            for o, what, x4, p4, want, v in rows:
                st['all', v] += 1
                if informative(x4): st['poly', v] += 1
                elif v != 'ok': st['poly', v] += 1
                if v != 'ok':
                    bad.append('%s DTP %d +0x%x %s: Xbox %s PC %s want %s %s' % (nm, s['id'], o, what, x4.hex(),
                                                                              p4.hex(), want.hex(), v))
    print('base object DTPs with a markup array, paired: %d (poly lines %d, points %d); not paired: %d' % (
        objs, polys, pts, len(unpaired)))
    for u in unpaired[:20 if not verbose else None]: print('  NOT PAIRED %s' % u)
    print('  poly words: %d (informative: ok %d, would rewrite %d, other %d)' % (
        sum(v for k, v in st.items() if k[0] == 'all'), st['poly', 'ok'], st['poly', 'wrong'], st['poly', 'other']))
    for b in bad[:40]: print('  CHANGE %s' % b)
    print('selftest on real PC bytes of the base game: %d words would change / differ' % len(bad))
    return not bad and objs > 0


_PROVEN = None


def proven():
    """selftest once per process (pipeline step `markuppoly`): (ok, lines)"""
    global _PROVEN
    if _PROVEN is None:
        import io, contextlib
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            ok = selftest()
        lines = [l for l in buf.getvalue().splitlines() if l.strip()]
        _PROVEN = (ok, [lines[-1]] + lines[:-1])
    return _PROVEN


# ------------------------------------------------------------------------------------------------ trees
def main(argv):
    if argv and argv[0] == '--selftest':
        return 0 if selftest('--verbose' in argv) else 1
    import dtp_audit as DA
    from convert_dlc import raw_dlc
    from drm import cdrm_decode
    verbose = '--verbose' in argv; argv = [a for a in argv if a != '--verbose']
    names = out = None
    if '--names' in argv: k = argv.index('--names'); names = set(argv[k + 1].split(',')); del argv[k:k + 2]
    if '--out' in argv: k = argv.index('--out'); out = argv[k + 1]; del argv[k:k + 2]
    if len(argv) != 1:
        print(__doc__); return 2
    trees = [os.path.abspath(t) for t in argv[0].split(',')]
    if out and any(os.path.abspath(out) == t for t in trees):
        print('--out must not be an input tree'); return 2
    files = sorted(DA.overlay(trees, names).items())
    seen = nox = wrong = other = written = still = 0; unp = 0
    for rel, path in files:
        if not rel.lower().endswith('.drm'): continue
        raw, _ = raw_dlc(rel.replace('/', '\\'))
        if raw is None: raw, _ = raw_dlc(os.path.basename(rel))
        if raw is None: nox += 1; continue
        seen += 1
        XD = DW.read(cdrm_decode(raw, 'be'), 'be'); cur = open(path, 'rb').read()
        new, changes, others, notes = fix_drm(XD, cur)
        for n in notes: print('%s: %s' % (rel, n))
        unp += len(notes)
        for sid, o, what, x4, p4, want, v, _ in changes + others:
            print('%s DTP %d +0x%x %s: Xbox %s PC %s -> %s %s' % (rel, sid, o, what, x4.hex(), p4.hex(), want.hex(),
                                                                  'WRONG' if v == 'wrong' else 'OTHER (left)'))
        wrong += len(changes); other += len(others)
        if out and new is not None:
            q = os.path.join(out, rel); os.makedirs(os.path.dirname(q), exist_ok=True); open(q, 'wb').write(new)
            written += 1
            again, _ = check_drm(XD, DW.read(open(q, 'rb').read(), 'le'))
            left = [a for a in again if a[6] == 'wrong']
            still += len(left)
            print('  written %s (%d bytes), check again: %d wrong' % (q, len(new), len(left)))
    print('compared: %d object DTPs, %d poly lines, %d words' % (STATS['dtps'], STATS['polys'], STATS['words']))
    print('DRMs with an Xbox original: %d (without: %d), wrong words: %d, other: %d, not paired: %d%s' % (
        seen, nox, wrong, other, unp,(', files written: %d, still wrong: %d' % (written, still)) if out else ''))
    if out: return 1 if still or other or unp else 0
    return 1 if wrong or other or unp else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
