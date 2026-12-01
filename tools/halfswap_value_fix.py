"""Float words written as two u16 halves although the same Xbox value is a u32 elsewhere in the same section (T2f
2026-12-01, workspace docs Befund-16Bit-Haelften-0112.md). Read-only unless --out.

Fault: the converter (tools/dlc_generic._convert_drm route 'convert' -> generic_type0.convert_section0) types every
word of a DLC-new DTP by the learned type-7 table; where no base structure reached the offset, a coarse key answers
(shape-coarse / coarse / shape-global) and can say u16 pair (s16 / id16a) for a word that is one f32. The PC then holds
Xbox b1 b0 b3 b2 instead of b3 b2 b1 b0. The two cases of the game test 2026-11-30 have the same signature: the SAME
Xbox 32-bit value is a u32 a few words away in the same section (dlc2_uo_gooconverter DTP 22645 +0x928 / +0x938
454c9422; dlc2_uo_machine_column DTP 25548 +0x4b4 / +0x4c0 00000002).
Rule VF (proven on the base game's own Xbox retail -> PC retail pairs, work/generic/pairs.pkl, by --selftest: the rule
must not fire on a single base word):
  in a section of type 0 / 2 / 7 / 13, a word whose Xbox value
    - is a plausible f32 (finite, 1e-5 <= |v| <= 1e6) with a non-zero low 24 bits (not a byte flag XX000000 - the base
      holds {u16 0x4000, u16 0} / {0xc000, 0} pairs next to f32 2.0 / -2.0, 186 such words),
    - is not four printable bytes (name text) and not a byte-pair run (b0 == b1 and b2 == b3: u8 arrays),
    - and is held by the PC as the u16 pair (s16) while the same Xbox value is a u32 (s32) elsewhere in the section,
  is a u32: PC = the Xbox word byte-reversed. Integers (not a plausible f32) are NOT ruled here: the base holds the same
  small value as u32 and as u16 pair in one section thousands of times (structure rules such as uber_record_order_fix
  R8 own those). Mesh sections (type 12) have no base pairs in the cache and are not ruled.
A word is only rewritten when the PC word is the u16-pair form of the Xbox word (a byte permutation).
Sections are paired by position (same type and size), else by the single Xbox section of the same type and id.

Usage (from the repository root):
  ../bin/pyt -t 3600 tools/halfswap_value_fix.py PC_TREE[,PC_TREE2 ...] [--names a.drm,b.drm] [--out OUT_TREE]
  ../bin/pyt -t 3600 tools/halfswap_value_fix.py --selftest
  PC_TREE: comma list = overlay, the later folder wins (dtp_audit.overlay). --out writes every DRM with a rewritten word
  to OUT_TREE/<rel> and checks it again.
  Pipeline: step `halfswap` of tools/dlc_struct_fixes.py (fix_drm / proven), after markuppoly.
Exit code: 0 = no wrong word (report) / all written files clean (fix) / selftest ok, 1 = wrong words (report), a written
file still wrong or a failed selftest, 2 = usage error.
"""
import sys, os, struct, collections
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import drm_write as DW, drm_reloc as R

TYPES = (0, 2, 7, 13)


def slots(reloc, n):
    m = np.zeros(n, bool)
    r = R.parse(reloc, 'be')
    for o in list(r.pointer_offsets()) + list(r.id_offsets()):
        if o % 4 == 0 and 0 <= o // 4 < n: m[o // 4] = True
    return m


def plan_section(xd, xreloc, pd):
    """[(offset, x4, p4, want)] of the words rule VF rewrites; the number of words the rule tested (s16 candidates)"""
    n = min(len(xd), len(pd)) // 4
    if n == 0: return [], 0
    xb = np.frombuffer(xd[:4 * n], '>u4').astype(np.uint32)
    pc = np.frombuffer(pd[:4 * n], '<u4').astype(np.uint32)
    rot = ((xb << np.uint32(16)) | (xb >> np.uint32(16))).astype(np.uint32)
    inf = ~slots(xreloc, n) & (xb != 0) & (xb != 0xffffffff) & (rot != xb)
    s32 = inf & (pc == xb)
    s16 = inf & (pc == rot)
    with np.errstate(all='ignore'):
        f = np.frombuffer(xd[:4 * n], '>f4').astype(np.float64)
        a = np.abs(f)
        pf = np.isfinite(f) & (a >= 1e-5) & (a <= 1e6)
    by = np.frombuffer(xd[:4 * n], np.uint8).reshape(n, 4)
    pr = (by >= 0x20) & (by < 0x7f)
    text = pr.all(axis=1)
    pairrun = (by[:, 0] == by[:, 1]) & (by[:, 2] == by[:, 3])
    cand = s16 & pf & ((xb & 0x00ffffff) != 0) & ~text & ~pairrun
    idx = np.nonzero(cand)[0]
    if not len(idx): return [], 0
    have = set(xb[s32].tolist())
    out = []
    for j in idx.tolist():
        if int(xb[j]) not in have: continue
        o = 4 * j; x4 = xd[o:o + 4]
        out.append((o, x4, pd[o:o + 4], x4[::-1]))
    return out, len(idx)


def pair_sections(XS, PS):
    """[(xbox index, pc index)] by position (same type and size), else the single Xbox section of that type and id"""
    out = []
    for i, p in enumerate(PS):
        if p.type not in TYPES: continue
        if i < len(XS) and XS[i].type == p.type and len(XS[i].data) == len(p.data): out.append((i, i)); continue
        c = [j for j, x in enumerate(XS) if x.type == p.type and x.id == p.id and len(x.data) == len(p.data)]
        if len(c) == 1: out.append((c[0], i))
    return out


def check_drm(XD, PD):
    """[(sid, offset, x4, p4, want, pc section index)] of the words rule VF rewrites"""
    bad = []
    for xi, pi in pair_sections(XD.sections, PD.sections):
        xs, ps = XD.sections[xi], PD.sections[pi]
        rows, _ = plan_section(bytes(xs.data), bytes(xs.reloc), bytes(ps.data))
        bad += [(ps.id,) + r + (pi,) for r in rows]
    return bad


def fix_drm(XD, cur):
    """pipeline form: XD = drm_write.read(Xbox raw, 'be'), cur = PC raw bytes -> (new raw or None, changes).
    Proof: only the planned words differ, headers / relocations / names identical, re-check 0 (AssertionError)"""
    D = DW.read(cur, 'le')
    changes = check_drm(XD, D)
    if not changes: return None, []
    plan = collections.defaultdict(list)
    for c in changes: plan[c[5]].append((c[1], c[4]))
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
        if bytes(a.data) == bytes(b.data): continue
        for o in range(0, len(a.data) - 3, 4):
            if a.data[o:o + 4] != b.data[o:o + 4]:
                assert (i, o) in want, 'unplanned change section %d +0x%x' % (i, o); n += 1
    assert n == len(want), 'changed words %d != planned %d' % (n, len(want))
    assert not check_drm(XD, B), 're-check: words left'
    return new, changes


# ------------------------------------------------------------------------------------------------ base proof
def selftest(verbose=False):
    """rule VF on the REAL PC bytes of every base Xbox retail -> PC retail section pair: must rewrite 0 words"""
    from generic_cache import load_pairs
    P = load_pairs(patch=False)
    st = collections.Counter(); bad = []
    for nm, (x, p) in sorted(P.items()):
        xs, ps = x[1], p[1]
        if len(xs) != len(ps) or any(a['type'] != b['type'] for a, b in zip(xs, ps)):
            st['drm layout differs'] += 1; continue
        st['drm'] += 1
        for k, (a, b) in enumerate(zip(xs, ps)):
            if a['type'] not in TYPES or a['data'] is None or b['data'] is None or len(a['data']) != len(b['data']):
                continue
            st['sections'] += 1
            rows, tested = plan_section(a['data'], a['reloc'], b['data'])
            st['tested'] += tested
            for o, x4, p4, want in rows:
                bad.append('%s section %d id %d +0x%x Xbox %s PC %s' % (nm, k, a['id'], o, x4.hex(), p4.hex()))
    print('base pairs: %d DRMs (%d other layout), %d sections of types %s, %d f32 u16-pair words tested' % (
        st['drm'], st['drm layout differs'], st['sections'], '/'.join(map(str, TYPES)), st['tested']))
    for b in bad[:40 if not verbose else None]: print('  WOULD CHANGE %s' % b)
    print('selftest on real PC bytes of the base game: %d words would change' % len(bad))
    return not bad and st['sections'] > 0


_PROVEN = None


def proven():
    """selftest once per process (pipeline step `halfswap`): (ok, lines)"""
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
    names = out = None
    if '--names' in argv: k = argv.index('--names'); names = set(argv[k + 1].split(',')); del argv[k:k + 2]
    if '--out' in argv: k = argv.index('--out'); out = argv[k + 1]; del argv[k:k + 2]
    if len(argv) != 1:
        print(__doc__); return 2
    trees = [os.path.abspath(t) for t in argv[0].split(',')]
    if out and any(os.path.abspath(out) == t for t in trees):
        print('--out must not be an input tree'); return 2
    seen = nox = wrong = written = still = 0
    for rel, path in sorted(DA.overlay(trees, names).items()):
        raw, _ = raw_dlc(rel.replace('/', '\\'))
        if raw is None: raw, _ = raw_dlc(os.path.basename(rel))
        if raw is None: nox += 1; continue
        seen += 1
        XD = DW.read(cdrm_decode(raw, 'be'), 'be'); cur = open(path, 'rb').read()
        new, changes = fix_drm(XD, cur)
        for sid, o, x4, p4, want, _ in changes:
            print('%s DTP %d +0x%x: Xbox %s (f32 %g) PC %s -> %s WRONG' % (rel, sid, o, x4.hex(),
                                                                      struct.unpack('>f', x4)[0], p4.hex(), want.hex()))
        wrong += len(changes)
        if out and new is not None:
            q = os.path.join(out, rel); os.makedirs(os.path.dirname(q), exist_ok=True); open(q, 'wb').write(new)
            written += 1
            left = check_drm(XD, DW.read(open(q, 'rb').read(), 'le'))
            still += len(left)
            print('  written %s (%d bytes), check again: %d wrong' % (q, len(new), len(left)))
    print('DRMs with an Xbox original: %d (without: %d), wrong words: %d%s' % (
        seen, nox, wrong, (', files written: %d, still wrong: %d' % (written, still)) if out else ''))
    if out: return 1 if still else 0
    return 1 if wrong else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
