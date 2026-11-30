"""SoundPlex Indirect node ids of converted DLC DRMs, checked / fixed against the decoded Xbox original.

Rule (base game, 975 Xbox / PC DRM pairs, 2026-11-29): an Indirect node {u32 type 1, pointer data} in a DTP (data
pointer = internal relocation, type word no relocation slot) holds at data +0 the section id of another DTP; the
walker looks it up in the section table, so the word is no relocation. When that DTP lies in the same DRM, the PC
word is ALWAYS the PC id of the paired DTP: 129 508 words, 0 contradicting. Paired DTP = the Xbox DTP of that id
paired with a PC DTP of the same DRM (by order inside the type, else by id), else the base / DLC-new id map type 7.

The DLC converter wrote 320 of these words wrong in 13 installed DRMs (workspace docs Befund-Byte-Audit-2811.md,
check A): 312 x the WAVE id map (type 6) instead of the DTP map, 7 x the Xbox value, 1 x byte-swapped. Example:
dlc1_uo_pillar_of_doom_b DTP 21176 +0xc0 Xbox 1039 -> PC 1174 (wave map) instead of 3634 - DTP 1174 is the costume
event list of dlc_costume_a, the walker ran into it (crash 2026-11-28 22:27 / 23:57).

Only words whose wanted DTP lies in the DRM are written (the rule says nothing about other targets); pointer / id
relocation words of either side are never touched; same-size section pairs only.

Library (tools/dlc_struct_fixes.py step `indirect`):
  plan(xs, ps)         -> rows (pc index, pc id, offset, xbox, pc, want, form, in_drm, verdict)
  fix_drm(XD, cur)     -> (new raw or None, changes, info); XD = drm_write.read(xbox raw, 'be'), cur = PC raw
  proven()             -> (ok, lines): the base proof once per process (pinned: >= PIN_OK words, 0 wrong)
Usage (from the repository root):
  ../bin/pyt -t 1800 tools/soundplex_indirect_fix.py selftest
  ../bin/pyt -t 3600 tools/soundplex_indirect_fix.py scan PC_TREE [--names a.drm,b.drm] [--pack pack11]
  ../bin/pyt -t 3600 tools/soundplex_indirect_fix.py fix PC_TREE OUT_TREE [--names a.drm,b.drm] [--pack pack11]
        Xbox original per DRM: convert_dlc.raw_dlc (TRUDLC_PACK_FIRST honoured, as the pipeline steps)
Exit code: 0 = rule holds (selftest) / no wrong word (scan) / all written files clean (fix), 1 = wrong words /
proof failed / a written file still wrong, 2 = usage.
"""
import sys, os, json, struct, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import drm_write as DW, drm_reloc as R

BS = chr(92)
ROOT = os.path.join(HERE, '..')
W = os.path.join(ROOT, 'work', 'generic')
XB_BASE = [os.path.join(ROOT, '..', 'data', 'TombRaiderUnderworld_Patched', f) for f in
           ('TitleUpdate.000', 'layer1.000', 'layer2.000')]
PC_BASE = [os.path.join(ROOT, '..', 'data', 'pc', f) for f in ('patch.000', 'bigfile.000')]
PIN_OK = 132360          # base proof 2026-11-29: Indirect words with the target DTP in the DRM, all = PC DTP id
                         # (129 508 unique + 2 852 where the DTP id equals the wave / Xbox id as well); 2 426 not ruled
_IDS = None
_PROVEN = None


def maps():
    """ids(type, x): base id map, else the DLC-new table, else x"""
    global _IDS
    if _IDS is None:
        base = json.load(open(os.path.join(W, 'idmap.json')))
        new = json.load(open(os.path.join(W, 'dlc_idmap.json')))['new']
        b = {int(t): {int(a): v for a, v in d.items()} for t, d in base.items()}
        n = {int(t): {int(a): v for a, v in d.items()} for t, d in new.items()}

        def ids(t, x):
            if x in b.get(t, {}): return b[t][x]
            if x in n.get(t, {}): return n[t][x]
            return x
        _IDS = ids
    return _IDS


def sections(D, e):
    return [{'i': i, 'type': s.type, 'id': s.id, 'data': bytes(s.data), 'size': len(s.data),
             'rel': R.parse(bytes(s.reloc), e)} for i, s in enumerate(D.sections)]


def pair_sections(xs, ps):
    """[(xbox sec, pc sec)]: by ordinal inside the type when both sides have the same number of sections of that
    type (the converter keeps the order and renumbers base ids), other types by (type, id) when unique, the rest by
    ordinal (same pairing as the byte audit 2811)"""
    bx = collections.defaultdict(list); bp = collections.defaultdict(list)
    for s in xs: bx[s['type']].append(s)
    for s in ps: bp[s['type']].append(s)
    out = []; odd_x = []; odd_p = []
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


def indirect_nodes(s):
    """[(node offset, data offset)] of the type-1 nodes of a big-endian type-7 section"""
    r = s['rel']
    slots = set(r.pointer_offsets()) | set(r.id_offsets())
    out = []
    for o, tg in r.internal:
        if o < 4 or o % 4 or (o - 4) in slots or tg % 4 or tg + 4 > s['size']: continue
        if struct.unpack_from('>I', s['data'], o - 4)[0] != 1: continue
        if tg in slots: continue
        out.append((o - 4, tg))
    return out


def plan(xs, ps):
    """rows (pc index, pc id, offset, xbox, pc, want, form, in_drm, verdict) of every Indirect word of the DRM pair;
    verdict 'ok' / 'WRONG' / 'free' (target DTP not in the DRM: the rule does not speak, never written)"""
    ids0 = maps()
    allp = pair_sections(xs, ps)
    pairs = [(a, b) for a, b in allp if a['type'] == 7 and a['size'] == b['size']]
    pc_dtp = set(b['id'] for b in ps if b['type'] == 7)
    pairmap = {a['id']: b['id'] for a, b in allp if a['type'] == 7}
    ids = lambda t, x: pairmap[x] if t == 7 and x in pairmap else ids0(t, x)
    rows = []
    for a, b in pairs:
        slots = set(a['rel'].pointer_offsets()) | set(a['rel'].id_offsets()) | \
            set(b['rel'].pointer_offsets()) | set(b['rel'].id_offsets())
        for node, d in indirect_nodes(a):
            if d in slots: continue
            x = struct.unpack_from('>I', a['data'], d)[0]; p = struct.unpack_from('<I', b['data'], d)[0]
            if x in (0, 0xffffffff): continue
            want = ids(7, x)
            forms = [f for f, v in (('dtp', want), ('dtp', ids0(7, x)), ('wave', ids(6, x)), ('kept', x)) if v == p]
            form = '+'.join(sorted(set(forms), key=['dtp', 'wave', 'kept'].index)) or 'other'
            in_drm = want in pc_dtp
            verdict = 'ok' if 'dtp' in form else ('WRONG' if in_drm else 'free')
            rows.append((b['i'], b['id'], d, x, p, want, form, in_drm, verdict))
    return rows


def fix_drm(XD, cur):
    """(new raw or None, changes [(pc index, offset, old bytes, new bytes, pc id, form)], info). Proof per DRM: the
    decoded DRM differs only in the planned words, headers / relocations / names identical, re-plan 0 WRONG
    (AssertionError otherwise - the caller leaves the DRM unchanged)"""
    PD = DW.read(cur, 'le')
    rows = plan(sections(XD, 'be'), sections(PD, 'le'))
    todo = [r for r in rows if r[8] == 'WRONG']
    info = {'rows': rows, 'free': sum(1 for r in rows if r[8] == 'free'), 'ok': sum(1 for r in rows if r[8] == 'ok')}
    if not todo: return None, [], info
    data = {}; changes = []
    for si, sid, o, x, p, want, form, in_drm, v in todo:
        d = data.setdefault(si, bytearray(PD.sections[si].data))
        old = bytes(d[o:o + 4]); assert struct.unpack('<I', old)[0] == p
        struct.pack_into('<I', d, o, want)
        changes.append((si, o, old, bytes(d[o:o + 4]), sid, form))
    for si, d in data.items(): PD.sections[si].data = bytes(d)
    new = PD.write('le')
    if cur[:4] == b'CDRM': new = DW.cdrm_encode(new, 'le')
    A = DW.read(cur, 'le'); B = DW.read(new, 'le')
    assert len(A.sections) == len(B.sections) and A.names == B.names, 'section list / names differ'
    want = set((si, o) for si, o, _, _, _, _ in changes); n = 0
    for i, (a, b) in enumerate(zip(A.sections, B.sections)):
        assert (a.type, a.id, bytes(a.reloc), len(a.data)) == (b.type, b.id, bytes(b.reloc), len(b.data)), \
            'section %d header / relocations differ' % i
        for o in range(0, len(a.data) - 3, 4):
            if a.data[o:o + 4] != b.data[o:o + 4]:
                assert (i, o) in want, 'unplanned change section %d +0x%x' % (i, o); n += 1
    assert n == len(changes), 'changed words %d != planned %d' % (n, len(changes))
    again = [r for r in plan(sections(XD, 'be'), sections(B, 'le')) if r[8] == 'WRONG']
    assert not again, 're-plan: %d WRONG left' % len(again)
    return new, changes, info


def selftest(log=print):
    """the rule on the REAL PC bytes of the base game: every Indirect word whose target DTP is in the DRM must already
    hold the PC DTP id (0 WRONG) and the count must reach PIN_OK"""
    from archive import Archive
    from names import load, L, crc
    from drm import cdrm_decode
    XA = [Archive(p, 'be') for p in XB_BASE]; PA = [Archive(p, 'le') for p in PC_BASE]

    def get(arcs, prefix, name, e):
        for a in arcs:
            r = [x for x in a.find(crc(prefix + BS + name)) if x['spec'] == 0xffffffff]
            if r: return cdrm_decode(a.read(r[0]), e)
        return None
    xn = load(L + 'Tomb Raider Underworld (Xenon).txt')
    names = sorted(set(v[len('xenon-w' + BS):] for v in xn.values()
                       if v.lower().startswith('xenon-w' + BS) and v.lower().endswith('.drm')))
    st = collections.Counter(); bad = []
    for nm in names:
        xr = get(XA, 'xenon-w', nm, 'be'); pr = get(PA, 'pc-w', nm, 'le') if xr is not None else None
        if pr is None: continue
        try:
            xs = sections(DW.read(xr, 'be'), 'be'); ps = sections(DW.read(pr, 'le'), 'le')
        except Exception:
            continue
        st['file pairs'] += 1
        for r in plan(xs, ps):
            st[r[8]] += 1
            if r[8] == 'WRONG': bad.append((nm,) + r)
    for b in bad[:20]: log('  WRONG %s DTP %d +0x%x: xbox %d pc %d want %d (%s)' % (b[0], b[2], b[3], b[4], b[5], b[6], b[7]))
    ok = not st['WRONG'] and st['ok'] >= PIN_OK
    lines = ['base proof: %d file pairs, in-DRM Indirect words ok %d (pinned >= %d), WRONG %d, target not in the DRM '
             '%d (not ruled) -> %s' % (st['file pairs'], st['ok'], PIN_OK, st['WRONG'], st['free'], 'OK' if ok else 'FAILED')]
    for l in lines: log(l)
    return ok, lines


def proven():
    global _PROVEN
    if _PROVEN is None:
        lines = []
        _PROVEN = selftest(log=lines.append)
    return _PROVEN


def _xbox(rel):
    from convert_dlc import raw_dlc
    from drm import cdrm_decode
    raw, pk = raw_dlc(rel.replace('/', BS))
    if raw is None: raw, pk = raw_dlc(os.path.basename(rel))
    if raw is None: return None
    return DW.read(cdrm_decode(raw, 'be'), 'be')


def _tree(tree, names):
    out = []
    for root, dirs, files in os.walk(tree):
        dirs[:] = sorted(d for d in dirs if 'truguard' not in d.lower())
        for f in sorted(files):
            if f.lower().endswith('.drm') and 'truguard' not in f.lower() and (not names or f.lower() in names):
                p = os.path.join(root, f); out.append((os.path.relpath(p, tree).replace(BS, '/'), p))
    return out


def main(argv):
    names = None
    if '--names' in argv: k = argv.index('--names'); names = set(argv[k + 1].lower().split(',')); del argv[k:k + 2]
    if '--pack' in argv: k = argv.index('--pack'); os.environ['TRUDLC_PACK_FIRST'] = argv[k + 1]; del argv[k:k + 2]
    if argv == ['selftest']: return 0 if selftest()[0] else 1
    if len(argv) not in (2, 3) or argv[0] not in ('scan', 'fix') or (argv[0] == 'fix') != (len(argv) == 3):
        print(__doc__); return 2
    tree = argv[1]; out = argv[2] if len(argv) == 3 else None
    if out and os.path.abspath(out) == os.path.abspath(tree): print('OUT_TREE must not be the input tree'); return 2
    st = collections.Counter(); still = 0
    for rel, path in _tree(tree, names):
        XD = _xbox(rel)
        if XD is None: st['no xbox original'] += 1; continue
        cur = open(path, 'rb').read()
        st['drms'] += 1
        try:
            new, changes, info = fix_drm(XD, cur)
        except AssertionError as e:
            print('%s: proof failed (%s) - nothing written' % (rel, e)); st['proof failed'] += 1; continue
        st['ok words'] += info['ok']; st['free words'] += info['free']
        if not changes: continue
        st['wrong words'] += len(changes); st['drms with wrong words'] += 1
        for si, o, a, b, sid, form in changes:
            print('%s sec %d DTP %d +0x%x: %s (%s) -> %s' % (rel, si, sid, o, a.hex(), form, b.hex()))
        if out:
            q = os.path.join(out, rel); os.makedirs(os.path.dirname(q), exist_ok=True); open(q, 'wb').write(new)
            again = [r for r in plan(sections(XD, 'be'), sections(DW.read(new, 'le'), 'le')) if r[8] == 'WRONG']
            still += len(again)
            print('  written %s, check again: %d wrong' % (q, len(again)))
    print('total %s' % ', '.join('%s %d' % kv for kv in sorted(st.items())))
    if st['proof failed']: return 1
    if out: return 1 if still else 0
    return 1 if st['wrong words'] else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
