"""Script Symbol rules of 2026-11-30 (D2, workspace docs Befund-D2-Regeln-3011.md): the hand repairs of 30.11. as rules,
so a rebuild does not write the repaired words wrong again.

Rule 1 (step symplace, DlcIds): the B138 calibration (docs/data/b138_symbol_calibration.json) holds 40 collision
placeholders (>= 40000); 5 still act (Xbox 1178, 2047, 2048, 16310, 16311). Where the base pairs prove the PC Symbol
of such an Xbox Symbol, the placeholder yields to it: docs/data/symbol_placeholder_evidence.json, read by
dlc_generic.DlcIds._sym_setup. Proof: every base script pair of generalbank (Xbox <-> PC by the name Symbol), every
Symbol half (walker kinds: root name / +0x4c, state, prototype name, DataType userType, DataMember name) at the same
offset with the same walker label votes; an entry needs >= 1 vote, all votes on one PC Symbol < 40000 that no other
Xbox Symbol has (map, twins, calibration). Measured 2026-11-30: 2047 -> 2108, 2048 -> 2109 (generalbank script 72,
prototypes 3 / 4); 1178 / 16310 / 16311 have no base vote and keep their values (16310 / 16311 = DLC 1 names,
1178 = in the DLC only a text id, locals map 1255). The step symplace sets a Symbol half of a DLC script (paired by
the converter's id map; same offset, same walker label, any size) whose Xbox Symbol has an entry and whose PC value is
still the calibration placeholder (12 DLC 1 level copies of script 72: +0x6a40 / +0x6a5c 42047 / 42048 -> 2108 /
2109; B281's PC-layout copies the same 24 words). No / several PC sections (h -1) or another label (h -2): NOT PAIRED.

Rule 3 (step gbsym, DlcIds): a guessed PC Symbol (DlcIds.sym 'guess_lower') never takes a PC name the calibration /
placeholder evidence already gives another Xbox Symbol (the map and twin values were already excluded since Q58;
calibration entries shadowed by a twin never act and are left out - with them Xbox 1914 - 1918 would have moved off
the stale calibration name 1952 - 1956 of Xbox 1974). Measured 2026-11-30: 0 Xbox Symbols change today (a guard).
The ported title-update scripts of generalbank (GB_PORTS, PC id: TU id; Xbox offsets, the port's tail ignored) come
from recorded knowledge (docs/data/generalbank_pc.json, built before the twins): the step gbsym / the command gbfix
set every Symbol half of a port whose PC value is the PC name of ANOTHER Xbox Symbol (map / twin / calibration) to
DlcIds.sym of its Xbox Symbol (script 6 +0xb414, member m1 of uibitmap: Xbox 2932 had 3181 = the twin of Xbox 3012
-> 42932). Halves that differ for another reason are only counted. Not adopted: a guess against EVERY PC Symbol of
pc:generalbank (Xbox 2931 -> 3180 hits a type name of PC script 201): it would rename 526 Xbox Symbols, 8 472 Symbol
halves in 112 DLC sources + 918 in the TU generalbank (work/d2_3011/measure.py) - owner decision.

Rule 2 (step uireauth) lives in tools/ui_init_fix.py (reauth_learn / reauth_word / reauth_fix).

Usage (from the repository root):
  ../bin/pyt -t 1800 tools/script_symbol_rules.py proof            rule 1 / rule 3 base proof (exit 1 on a contradicting
                                                                  vote or another count than pinned)
  ../bin/pyt -t 1800 tools/script_symbol_rules.py build [--out F]  derive docs/data/symbol_placeholder_evidence.json
  ../bin/pyt -t 1800 tools/script_symbol_rules.py check            derive again, exit 1 when it differs from the file
  ../bin/pyt -t 600 tools/script_symbol_rules.py gbfix IN.drm OUT.drm [--tu SRC]
        rule 3 on a generalbank (only the planned halves written, the file re-read); exit 1 on a write that does not prove
"""
import sys, os, json, struct, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import drm_write as DW, drm_reloc as R, script_conv as SC, script_func_list as FL

OUT = os.path.join(HERE, '..', 'docs', 'data', 'symbol_placeholder_evidence.json')
BASE = 'generalbank.drm'
GB_PORTS = {6: 6, 9: 10, 37: 38, 213: 211}     # ported TU scripts of generalbank, PC id: TU id (Befund-SkriptIds-*-3011)
TU_SRC = 'xtu:generalbank.drm'
# pinned proof counts (first run 2026-11-30); changing data or code must not move them silently
PINNED = {'placeholder entries': 2, 'placeholder contradicting': 0, 'guess contradicting': 0}
_IDS = {}
_PROVEN = None


def ids(placeholder=True):
    """DlcIds with (default) or without the placeholder evidence (the derivation must not read its own output)"""
    if placeholder not in _IDS:
        import dlc_generic as DG
        old = os.environ.get('TRUDLC_SYM_PLACEHOLDER')
        if not placeholder: os.environ['TRUDLC_SYM_PLACEHOLDER'] = 'off'
        try:
            _IDS[placeholder] = DG.DlcIds()
        finally:
            if old is None: os.environ.pop('TRUDLC_SYM_PLACEHOLDER', None)
            else: os.environ['TRUDLC_SYM_PLACEHOLDER'] = old
    return _IDS[placeholder]


def sym_halves(lab):
    """the u16 halves of a walker-labelled word that hold a cdc::Symbol"""
    k = lab[0]
    if k == 'root': return (0, 1) if lab[1] == 8 else (1,) if lab[1] == 0x4c else ()
    if k == 'state' or lab[:2] == ('proto', 8): return (0, 1)
    if k == 'dt.user': return (0,)
    if k == 'dm.off': return (1,)
    return ()


def halves(d, rl, e):
    """{offset: (label, halves, (u16, u16))} of the Symbol words of one script (relocation / id slots left out)"""
    rel = R.parse(rl, e)
    W = SC.Walk(d, rel, e).run()
    skip = set(rel.pointer_offsets()) | set(rel.id_offsets()) | set(dict(rel.internal))
    E = '<' if e == 'le' else '>'
    out = {}
    for o, lab in W.lab.items():
        hs = sym_halves(lab)
        if hs and o not in skip and o + 4 <= len(d): out[o] = (lab, hs, struct.unpack_from(E + 'HH', d, o))
    return out


def base_votes(I, want):
    """{Xbox Symbol: Counter(PC Symbol)} for the Xbox Symbols in want, from the generalbank base pairs"""
    X, _ = FL.sections('xbox:' + BASE)
    P, _ = FL.sections('pc:' + BASE)
    pmap = collections.defaultdict(list)
    for t, sid, d, rl in P:
        if t == 8 and d: pmap[struct.unpack_from('<HH', d, 8)].append((d, rl))
    votes = collections.defaultdict(collections.Counter); st = collections.Counter()
    for t, sid, xd, xrl in X:
        if t != 8 or not xd: continue
        a, b = struct.unpack_from('>HH', xd, 8)
        c = pmap.get((I.sym(a), I.sym(b)))
        if not c or len(c) > 1: st['base scripts without one PC script of the same name'] += 1; continue
        pd, prl = c[0]
        try:
            hx, hp = halves(xd, xrl, 'be'), halves(pd, prl, 'le')
        except Exception:
            st['base pairs not walked'] += 1; continue
        st['base script pairs'] += 1
        for o, (lab, hs, xh) in hx.items():
            q = hp.get(o)
            if q is None or q[0] != lab: continue
            for k in hs:
                if xh[k] in want: votes[xh[k]][q[2][k]] += 1
    return votes, st


def derive():
    """rule 1: (entries {Xbox: PC}, report lines, contradicting count)"""
    import dlc_generic as DG
    I = ids(False)
    cand = {xs: v for xs, v in I.sym_extra.items() if v >= 40000 and xs not in I.sym_twins}   # twins come first
    votes, st = base_votes(I, set(cand))
    taken = set(I.base[DG.SYM].values()) | set(I.sym_twins.values()) | {v for v in I.sym_extra.values() if v < 40000}
    entries, lines, contra = {}, [], 0
    for xs in sorted(cand):
        c = votes.get(xs)
        if not c:
            lines.append('  Xbox %d: calibration %d, no base vote - kept' % (xs, cand[xs])); continue
        if len(c) > 1:
            contra += 1; lines.append('  Xbox %d: CONTRADICTING base votes %s' % (xs, dict(c))); continue
        v, n = next(iter(c.items()))
        if v >= 40000 or v in taken:
            lines.append('  Xbox %d: base vote %d x%d not usable (>= 40000 or another Symbol\'s name) - kept' % (xs, v, n))
            continue
        entries[xs] = v
        lines.append('  Xbox %d: calibration %d -> PC %d (%d base votes, 0 other)' % (xs, cand[xs], v, n))
    head = 'rule 1 placeholder evidence: %d calibration placeholders acting, %d base pairs, %d entries, %d contradicting' % (
        len(cand), st['base script pairs'], len(entries), contra)
    return entries, [head] + lines, contra


def guess_proof():
    """rule 3: the Xbox Symbols whose guess changes because the calibration / evidence names joined the collision set,
    against the PC base votes (contradicting = the old guess was the PC base value)"""
    import dlc_generic as DG
    I = ids(True); m = I.base[DG.SYM]
    old = set(m.values()) | set(I.sym_twins.values()); new = I.sused
    changed = {}
    for xs in range(1, I.xs_max + 1):
        if xs in m or xs in I.sym_twins or xs in I.sym_extra: continue
        I.sused = old; a = I.sym(xs)
        I.sused = new; b = I.sym(xs)
        if a != b: changed[xs] = (a, b)
    I.sused = new
    votes, _ = base_votes(I, set(changed))
    contra = sum(1 for xs, (a, b) in changed.items() if a in votes.get(xs, {}))
    lines = ['rule 3 guess collision set: %d Xbox Symbols change (guess -> 40000 + Xbox): %s; base votes on them %d, '
             'contradicting (old guess = PC base value) %d' % (len(changed), ', '.join(
                 '%d:%d->%d' % (x, a, b) for x, (a, b) in sorted(changed.items())[:20]),
                 sum(sum(votes.get(x, {}).values()) for x in changed), contra)]
    return changed, lines, contra


def proof(log=print):
    entries, lines, contra = derive()
    file_ok = os.path.exists(OUT) and {int(a): b for a, b in json.load(open(OUT, encoding='utf-8'))['symbols'].items()} == entries
    lines.append('docs/data/symbol_placeholder_evidence.json %s' % ('= derived' if file_ok else 'DIFFERS from derived (run build)'))
    _, l3, c3 = guess_proof()
    lines += l3
    got = {'placeholder entries': len(entries), 'placeholder contradicting': contra, 'guess contradicting': c3}
    pin = [k for k, v in PINNED.items() if got[k] != v]
    for k in pin: lines.append('PINNED COUNT DIFFERS: %s = %s (pinned %s)' % (k, got[k], PINNED[k]))
    ok = not pin and file_ok
    lines.append('proof %s' % ('OK' if ok else 'FAILED'))
    for l in lines: log(l)
    return ok, lines


def proven():
    global _PROVEN
    if _PROVEN is None:
        lines = []
        _PROVEN = proof(log=lines.append)
    return _PROVEN


def _secs_of(XD):
    return [dict(type=s.type, id=s.id, data=s.data, reloc=s.reloc) for s in XD.sections]


def fix_symplace(XD, cur):
    """rule 1 on one converted DLC DRM -> (changed drm_write object or None, [(script id, offset, half, old, new)],
    unexpected [(script id, offset, half, Xbox, PC)])"""
    import dlc_script_pairs as SP     # clash_ids only
    I = ids(True)
    cal = json.load(open(I.SYM_CALIBRATION)); cal = cal.get('symbols', cal)
    ph = {xs: (v, cal[str(xs)]) for xs, v in I.sym_placeholder.items() if str(xs) in cal}   # {Xbox: (PC, placeholder)}
    if not ph: return None, [], []
    PD = DW.read(cur, 'le')
    # pairing by the converter's id map alone (not dlc_script_pairs: its name check fails exactly where the name
    # Symbol is wrong too, e.g. B281's script 72 copies with the calibration name 1952); the halves are compared where
    # the PC walker gives the same label at the same offset (any size: PC-layout copies keep these offsets)
    pool = collections.defaultdict(list)
    for si, s in enumerate(PD.sections):
        if s.type == 8 and s.data: pool[s.id].append(si)
    clash = SP.clash_ids()
    changes, unexpected = [], []
    for x in _secs_of(XD):
        xd = x['data']
        if x['type'] != 8 or not xd: continue
        if not any(struct.unpack_from('>H', xd, o)[0] in ph for o in range(0, len(xd) - 1, 2)): continue
        hx = {o: v for o, v in halves(xd, x['reloc'], 'be').items() if any(v[2][k] in ph for k in v[1])}
        if not hx: continue
        nid = I(8, x['id'])
        ks = [k for i in [nid] + ([clash[nid]] if nid in clash else []) for k in pool.get(i, ())]
        if len(ks) != 1:
            unexpected += [(x['id'], o, -1, 0, len(ks)) for o in sorted(hx)]; continue    # no / several PC sections
        s = PD.sections[ks[0]]
        hp = halves(s.data, s.reloc, 'le')
        d = bytearray(s.data); ch = False
        for o, (lab, hs, xh) in sorted(hx.items()):
            q = hp.get(o)
            if q is None or q[0] != lab: unexpected.append((s.id, o, -2, 0, 0)); continue   # other walker label
            for k in hs:
                if xh[k] not in ph: continue
                want, placeholder = ph[xh[k]]
                got = q[2][k]
                if got == want: continue
                if got != placeholder: unexpected.append((s.id, o, k, xh[k], got)); continue
                struct.pack_into('<H', d, o + 2 * k, want); ch = True
                changes.append((s.id, o, k, got, want))
        if ch: s.data = bytes(d)
    return (PD if changes else None), changes, unexpected


def gb_plan(PD, tu_src=TU_SRC, pc_src='pc:' + BASE):
    """rule 3 on a generalbank (drm_write object, le) -> ([(section index, script id, offset, half, Xbox, old, new)],
    Counter)"""
    I = ids(True)
    import dlc_generic as DG
    owner = {}
    for src in (I.base[DG.SYM], I.sym_twins, I.sym_extra):
        for a, b in src.items(): owner.setdefault(b, set()).add(a)
    T, _ = FL.sections(tu_src)
    tu = {sid: (d, rl) for t, sid, d, rl in T if t == 8 and d}
    P, _ = FL.sections(pc_src)
    porig = {sid: d for t, sid, d, rl in P if t == 8 and d}
    plan, st = [], collections.Counter()
    for si, s in enumerate(PD.sections):
        if s.type != 8 or s.id not in GB_PORTS or not s.data: continue
        if porig.get(s.id) == s.data: st['scripts = PC original (no port, skipped)'] += 1; continue
        td = tu.get(GB_PORTS[s.id])
        if td is None or len(s.data) < len(td[0]): st['ports without a TU script of at most their size'] += 1; continue
        hx, hp = halves(td[0], td[1], 'be'), halves(s.data, s.reloc, 'le')
        st['ports checked'] += 1
        for o, (lab, hs, xh) in sorted(hx.items()):
            q = hp.get(o)
            if q is None or q[0] != lab: st['TU Symbol words without the same label in the port'] += 1; continue
            for k in hs:
                xs, got = xh[k], q[2][k]
                if xs in (0, 0xffff) and got == xs: continue
                st['halves'] += 1
                want = I.sym(xs)
                if got == want: st['halves = DlcIds.sym'] += 1; continue
                if owner.get(got, set()) - {xs}:
                    plan.append((si, s.id, o, k, xs, got, want)); st['halves naming another Xbox Symbol (set)'] += 1
                else:
                    st['halves != DlcIds.sym for another reason (kept)'] += 1
    return plan, st


def fix_gb(cur, tu_src=TU_SRC):
    PD = DW.read(cur, 'le')
    plan, st = gb_plan(PD, tu_src)
    for si, sid, o, k, xs, got, want in plan:
        s = PD.sections[si]; d = bytearray(s.data)
        struct.pack_into('<H', d, o + 2 * k, want); s.data = bytes(d)
    return (PD if plan else None), plan, st


def main(argv):
    if not argv: print(__doc__); return 2
    if argv[0] == 'proof':
        ok, _ = proof()
        return 0 if ok else 1
    if argv[0] in ('build', 'check'):
        out = OUT
        if '--out' in argv: out = argv[argv.index('--out') + 1]
        entries, lines, contra = derive()
        for l in lines: print(l)
        if contra: print('contradicting base votes - nothing written'); return 1
        data = dict(about='D2 rule 1 (2026-11-30): B138 calibration placeholders (>= 40000) whose PC Symbol the '
                          'generalbank base pairs prove (tools/script_symbol_rules.py build); read by '
                          'dlc_generic.DlcIds._sym_setup', symbols={str(a): b for a, b in sorted(entries.items())})
        if argv[0] == 'check':
            cur = json.load(open(out, encoding='utf-8')) if os.path.exists(out) else None
            same = cur is not None and cur.get('symbols') == data['symbols']
            print('check: %s' % ('ok (%d entries)' % len(entries) if same else 'DIFFERS from %s' % out))
            return 0 if same else 1
        json.dump(data, open(out, 'w', encoding='utf-8', newline='\n'), indent=1)
        print('written %s: %d entries' % (out, len(entries)))
        return 0
    if argv[0] == 'gbfix' and len(argv) >= 3:
        tu = TU_SRC
        if '--tu' in argv: tu = argv[argv.index('--tu') + 1]
        cur = open(argv[1], 'rb').read()
        PD, plan, st = fix_gb(cur, tu)
        for k in sorted(st): print('  %-55s %d' % (k, st[k]))
        for si, sid, o, k, xs, got, want in plan:
            print('  script %d +0x%x half %d: Xbox %d, %d -> %d' % (sid, o, k, xs, got, want))
        if PD is None:
            if os.path.abspath(argv[1]) != os.path.abspath(argv[2]): open(argv[2], 'wb').write(cur)
            print('gbfix: 0 halves'); return 0
        raw = PD.write('le')
        raw = DW.cdrm_encode(raw, 'le') if cur[:4] == b'CDRM' else raw
        E = DW.read(raw, 'le'); B = DW.read(cur, 'le')
        want = {(si, o + 2 * k) for si, sid, o, k, *_ in plan}
        ok = len(E.sections) == len(B.sections) and all(
            (a.type, a.id, a.reloc, len(a.data)) == (b.type, b.id, b.reloc, len(b.data)) for a, b in zip(B.sections, E.sections))
        if ok:
            for si, (a, b) in enumerate(zip(B.sections, E.sections)):
                diff = {o for o in range(0, len(a.data) - 1, 2) if a.data[o:o + 2] != b.data[o:o + 2]}
                if diff != {o for s2, o in want if s2 == si}: ok = False; break
        if not ok: print('gbfix: write does NOT prove - nothing written'); return 1
        open(argv[2], 'wb').write(raw)
        print('gbfix: %d halves written to %s' % (len(plan), argv[2]))
        return 0
    print(__doc__); return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
