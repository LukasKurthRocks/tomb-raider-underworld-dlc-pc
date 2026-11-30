"""markup2 item flag word +0x50 of converted DLC units, checked / fixed against the decoded Xbox original.

markup2 items: Level (section 0) +0x74 -> unit DTP, +0x2c count, +0x30 pointer list -> one item per entry. The word
+0x50 .. +0x53 holds flag BYTES (tru.exe reads the byte: bit 0x04 at 0x5be650, bit 0x01 at 0x74fec5 / 0x75e5b1 /
0x6e96bc, bit 0x02 at 0x721d20 = screen z-bias while Lara hangs at that edge; Xbox partner 0x8240cdc0 reads the
same byte). Rule (base game, 49 units / 1779 item pairs, 2026-11-28): the PC keeps the four Xbox bytes, 227 words
!= 0, 0 exceptions. The DLC converter (learned type-7 table, per-item label without a shape sample -> coarse s32)
u32-swapped 18 of them in dlc2_goo_room (items 45 .. 79, ledgegrab; workspace docs Befund-Markup-Byte50-2811.md).

Only a PC word that is a byte permutation of the Xbox word is written (anything else is reported UNEXPECTED and
left); items are paired by index and only when both sides list the same number of items.

Library (tools/dlc_struct_fixes.py step `markup2`):
  items_of(D, e)       -> [(k, section index, item offset)] or None (no unit)
  fix_drm(XD, cur)     -> (new raw or None, changes, info)
  proven()             -> (ok, lines): the base proof once per process (pinned: PIN_PAIRS pairs, 0 other)
Usage (from the repository root):
  ../bin/pyt -t 1800 tools/markup2_item_fix.py selftest
Exit code: 0 = rule holds, 1 = proof failed, 2 = usage.
"""
import sys, os, struct, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import drm_write as DW, drm_reloc as R

BS = chr(92)
ROOT = os.path.join(HERE, '..')
XB_BASE = [os.path.join(ROOT, '..', 'data', 'TombRaiderUnderworld_Patched', f) for f in
           ('TitleUpdate.000', 'layer1.000', 'layer2.000')]
PC_BASE = [os.path.join(ROOT, '..', 'data', 'pc', f) for f in ('patch.000', 'bigfile.000')]
WORD = 0x50
PIN_PAIRS = 1779         # base proof 2026-11-28 (markup50_cmp base): item pairs, +0x50 bytes kept in all of them
_PROVEN = None


def _rels(D, e):
    out = []
    for s in D.sections:
        r = R.parse(bytes(s.reloc), e)
        out.append((dict(r.internal), {o: (xi, t) for xi, o, t in r.external}))
    return out


def _target(rel, si, o):
    r = rel[si]
    if o in r[0]: return si, r[0][o]
    if o in r[1]: return r[1][o]
    return None


def items_of(D, e):
    """[(k, section index, item offset)] of the markup2 items of a unit DRM, None when the DRM is no unit"""
    f = '>' if e == 'be' else '<'
    if not D.sections or len(D.sections[0].data) < 0x84: return None
    rel = _rels(D, e)
    if _target(rel, 0, 0) is None: return None
    t = _target(rel, 0, 0x74)
    if t is None: return None
    ds, do = t
    dd = bytes(D.sections[ds].data)
    if do + 0x34 > len(dd): return None
    n = struct.unpack_from(f + 'I', dd, do + 0x2c)[0]
    lst = _target(rel, ds, do + 0x30)
    out = []
    if not n or lst is None or n > 20000: return out
    for k in range(n):
        it = _target(rel, lst[0], lst[1] + 4 * k)
        if it is None: continue
        si, o = it
        if o + 0xb0 > len(D.sections[si].data): continue
        out.append((k, si, o))
    return out


def plan(XD, PD):
    """(rows [(k, pc section, offset of the word, xbox bytes, pc bytes, verdict)], note); verdict ok / WRONG /
    UNEXPECTED"""
    xi = items_of(XD, 'be'); pi = items_of(PD, 'le')
    if pi is None: return [], None
    if xi is None or len(xi) != len(pi) or [k for k, _, _ in xi] != [k for k, _, _ in pi]:
        return [], 'NOT PAIRED (items Xbox %s, PC %d)' % (None if xi is None else len(xi), len(pi))
    rows = []
    for (k, xs, xo), (_, ps, po) in zip(xi, pi):
        xw = bytes(XD.sections[xs].data[xo + WORD:xo + WORD + 4]); pw = bytes(PD.sections[ps].data[po + WORD:po + WORD + 4])
        v = 'ok' if pw == xw else ('WRONG' if sorted(pw) == sorted(xw) else 'UNEXPECTED')
        rows.append((k, ps, po + WORD, xw, pw, v))
    return rows, None


def fix_drm(XD, cur):
    """(new raw or None, changes [(k, pc section, offset, old, new, pc section id)], info). Proof per DRM: only the
    planned words differ, headers / relocations / names identical, re-plan 0 WRONG (AssertionError otherwise)"""
    PD = DW.read(cur, 'le')
    rows, note = plan(XD, PD)
    info = {'note': note, 'items': len(rows), 'unexpected': [r for r in rows if r[5] == 'UNEXPECTED']}
    todo = [r for r in rows if r[5] == 'WRONG']
    if not todo: return None, [], info
    data = {}; changes = []
    for k, si, o, xw, pw, v in todo:
        d = data.setdefault(si, bytearray(PD.sections[si].data))
        assert bytes(d[o:o + 4]) == pw
        d[o:o + 4] = xw
        changes.append((k, si, o, pw, xw, PD.sections[si].id))
    for si, d in data.items(): PD.sections[si].data = bytes(d)
    new = PD.write('le')
    if cur[:4] == b'CDRM': new = DW.cdrm_encode(new, 'le')
    A = DW.read(cur, 'le'); B = DW.read(new, 'le')
    assert len(A.sections) == len(B.sections) and A.names == B.names, 'section list / names differ'
    want = set((si, o) for _, si, o, _, _, _ in changes); n = 0
    for i, (a, b) in enumerate(zip(A.sections, B.sections)):
        assert (a.type, a.id, bytes(a.reloc), len(a.data)) == (b.type, b.id, bytes(b.reloc), len(b.data)), \
            'section %d header / relocations differ' % i
        for o in range(0, len(a.data) - 3, 4):
            if a.data[o:o + 4] != b.data[o:o + 4]:
                assert (i, o) in want, 'unplanned change section %d +0x%x' % (i, o); n += 1
    assert n == len(changes), 'changed words %d != planned %d' % (n, len(changes))
    assert not [r for r in plan(XD, B)[0] if r[5] == 'WRONG'], 're-plan: WRONG left'
    return new, changes, info


def selftest(log=print):
    """the rule on the REAL PC bytes of the base game: every paired item word +0x50 = the Xbox bytes"""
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
    st = collections.Counter()
    for nm in names:
        xr = get(XA, 'xenon-w', nm, 'be')
        if xr is None: continue
        pr = get(PA, 'pc-w', nm, 'le')
        if pr is None: continue
        try:
            XD = DW.read(xr, 'be'); PD = DW.read(pr, 'le')
        except Exception:
            continue
        rows, note = plan(XD, PD)
        if note: st['units not paired'] += 1; continue
        if not rows: continue
        st['units'] += 1
        for r in rows:
            st['pairs'] += 1; st[r[5]] += 1
            if r[3] != b'\0\0\0\0': st['nonzero'] += 1
            if r[5] != 'ok': log('  %s %s item %d +0x%x: xbox %s pc %s' % (r[5], nm, r[0], r[2], r[3].hex(), r[4].hex()))
    ok = st['pairs'] >= PIN_PAIRS and st['ok'] == st['pairs']
    lines = ['base proof: %d units, %d item pairs (pinned >= %d), +0x50 bytes kept %d, nonzero %d, WRONG %d, '
             'UNEXPECTED %d, units not paired %d -> %s' % (st['units'], st['pairs'], PIN_PAIRS, st['ok'], st['nonzero'],
                                                         st['WRONG'], st['UNEXPECTED'], st['units not paired'],
                                                         'OK' if ok else 'FAILED')]
    for l in lines: log(l)
    return ok, lines


def proven():
    global _PROVEN
    if _PROVEN is None:
        lines = []
        _PROVEN = selftest(log=lines.append)
    return _PROVEN


def main(argv):
    if argv == ['selftest']: return 0 if selftest()[0] else 1
    print(__doc__); return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
