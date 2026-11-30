"""Unit light records (U4) of converted DLC units: the byte fields keep the Xbox bytes; checked / fixed against the
decoded Xbox original (D5, 2026-11-29; workspace docs Befund-Werkzeuge-D5-D9-2911.md).

Records: Level (section 0) +0x74 -> unit DTP {+0 count, +4 pointer list, +8 first record}, records of 0xe0 B in a row
(the walk of work/audit2_2911/byte_audit2.struct_labels, level L0 'U4'). They are the unit's light records: tru.exe
GetLight 0x5c03c0 = [[[unit+8]+0x74]+4][i] (caller NtLight::Start 0x4ac269), RelocateUnit 0x5c6210 loops them, and
0x5c6530 builds the light from one record (esi = record). Field widths from tools/reader_width.py (registry entry
"U4 light record build", calibrated on the hand-proven +0x51 .. +0x53 / +0x88 / +0xa8 / +0xd4): the words below are
read ONLY as single bytes (movzx / cmp / test byte) - the four Xbox bytes stay in their places:
  +0x50 (+0x50 on, +0x51 .. +0x53 = R / G / B), +0x54, +0x5c (+0x5c / +0x5d), +0x6c, +0x88 (+0x88 / +0x89),
  +0x8c, +0x94, +0x98, +0x9c, +0xa0, +0xa4 (+0xa6 / +0xa7), +0xa8, +0xac, +0xb0, +0xb4, +0xd4
Floats +0x4c / +0x58 / +0x60 .. +0x78 / +0xc4 .. +0xcc and the dwords +0x0 / +0x40 / +0x48 / +0x90 / +0xbc / +0xd0
are not touched (the converter swaps them as u32, as it should).

Rule (base proof `selftest`, every base unit Xbox -> PC with paired records): PC word == Xbox word for every field:
79 units, 573 records, 9168 field words, 9167 kept, 0 byte permutations, 1 word of another value (re-authored,
l3_caverns_start +0xd4), 2 units with another record count (not paired) - pinned PIN_RECORDS / PIN_OTHER. Informative
base samples (word != its u32 / u16-pair swap) per field: +0x50 573, +0x54 417, +0x5c 460, +0x8c 567, +0xa4 522,
+0xd4 573, +0x94 71, +0xa8 22, +0xb0 23, +0x88 6, +0x9c 4; +0x6c / +0x98 / +0xa0 / +0xac / +0xb4 none (code only). A PC word that is a byte permutation of the Xbox word is rewritten (WRONG);
the colour word +0x50 also when it is no permutation (the converter ran its first u16 through an id map: Audit 2 N4,
`016e98b1` -> `c202b198`); any other non-permutation is left and reported UNEXPECTED (the check fails on it).
Records are paired by index, only when both sides list the same number.

Library (tools/dlc_struct_fixes.py step `unitrec`):
  records_of(D, e)   -> [(k, section index, record offset)] or None (no unit / no light list)
  plan(XD, PD)       -> (rows, note)
  fix_drm(XD, cur)   -> (new raw or None, changes, info)
  proven()           -> (ok, lines): base proof once per process
Usage (from the repository root):
  ../bin/pyt -t 1800 tools/unit_light_fix.py selftest
  ../bin/pyt -t 1800 tools/unit_light_fix.py scan TREE [--pack pack11] [--names a.drm,b.drm] [--out OUT_TREE]
        report (and with --out write fixed copies; the input tree is never written)
Exit code: 0 = rule holds / nothing wrong / all written files clean, 1 = proof failed / words wrong / UNEXPECTED,
2 = usage.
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
REC = 0xe0
FIELDS = (0x50, 0x54, 0x5c, 0x6c, 0x88, 0x8c, 0x94, 0x98, 0x9c, 0xa0, 0xa4, 0xa8, 0xac, 0xb0, 0xb4, 0xd4)
VALUE_FIELDS = (0x50,)       # written even when no byte permutation (colour word, the converter's id map)
PIN_RECORDS = 573            # base proof 2026-11-29: 79 units, 573 paired records, 9168 field words, 9167 kept
PIN_OTHER = 1                # base words of another value (re-authored on the PC, no byte order): l3_caverns_start
                             # record 9 +0xd4 Xbox 01 PC 00; 2 units not paired (l1 / l6_ship_engine_hall: 7 / 6 records)
_PROVEN = None


def _rels(D, e):
    out = []
    for s in D.sections:
        r = R.parse(bytes(s.reloc), e)
        out.append((dict(r.internal), {o: (xi, t) for xi, o, t in r.external}))
    return out


def records_of(D, e):
    """[(k, section index, record offset)] of the unit light records, None when the DRM has no such list"""
    f = '>' if e == 'be' else '<'
    if not D.sections or len(D.sections[0].data) < 0x78: return None
    rel = _rels(D, e)
    t = rel[0][1].get(0x74)
    if t is None and 0x74 in rel[0][0]: t = (0, rel[0][0][0x74])
    if t is None or t[0] >= len(D.sections): return None
    si, d0 = t
    dd = bytes(D.sections[si].data); it = rel[si][0]
    if d0 + 0xc > len(dd): return None
    n = struct.unpack_from(f + 'I', dd, d0)[0]
    L = it.get(d0 + 4); first = it.get(d0 + 8)
    if not n or n > 20000 or L is None or first is None: return None
    recs = [it.get(L + 4 * k) for k in range(n)]
    if not all(r == first + REC * k for k, r in enumerate(recs)) or first + REC * n > len(dd): return None
    return [(k, si, r) for k, r in enumerate(recs)]


def _perm(a, b):
    return sorted(a) == sorted(b)


def plan(XD, PD):
    """(rows [(k, pc section, word offset, field, xbox bytes, pc bytes, verdict)], note); verdict ok / WRONG (byte
    permutation) / VALUE (colour word +0x50, no permutation, written) / UNEXPECTED (left)"""
    xr = records_of(XD, 'be'); pr = records_of(PD, 'le')
    if pr is None: return [], None
    if xr is None or len(xr) != len(pr):
        return [], 'NOT PAIRED (records Xbox %s, PC %d)' % (None if xr is None else len(xr), len(pr))
    rows = []
    for (k, xs, xo), (_, ps, po) in zip(xr, pr):
        xd = XD.sections[xs].data; pd = PD.sections[ps].data
        for fo in FIELDS:
            xw = bytes(xd[xo + fo:xo + fo + 4]); pw = bytes(pd[po + fo:po + fo + 4])
            if pw == xw: v = 'ok'
            elif _perm(pw, xw): v = 'WRONG'
            elif fo in VALUE_FIELDS: v = 'VALUE'
            else: v = 'UNEXPECTED'
            rows.append((k, ps, po + fo, fo, xw, pw, v))
    return rows, None


def fix_drm(XD, cur):
    """(new raw or None, changes [(k, pc section, offset, field, old, new, pc section id, verdict)], info). Proof per
    DRM: only the planned words differ, headers / relocations / names identical, re-plan 0 WRONG / VALUE
    (AssertionError otherwise - the caller leaves the DRM unchanged)"""
    PD = DW.read(cur, 'le')
    rows, note = plan(XD, PD)
    info = {'note': note, 'records': len(set(r[0] for r in rows)), 'words': len(rows),
            'unexpected': [r for r in rows if r[6] == 'UNEXPECTED']}
    todo = [r for r in rows if r[6] in ('WRONG', 'VALUE')]
    if not todo: return None, [], info
    data = {}; changes = []
    for k, si, o, fo, xw, pw, v in todo:
        d = data.setdefault(si, bytearray(PD.sections[si].data))
        assert bytes(d[o:o + 4]) == pw
        d[o:o + 4] = xw
        changes.append((k, si, o, fo, pw, xw, PD.sections[si].id, v))
    for si, d in data.items(): PD.sections[si].data = bytes(d)
    new = PD.write('le')
    if cur[:4] == b'CDRM': new = DW.cdrm_encode(new, 'le')
    A = DW.read(cur, 'le'); B = DW.read(new, 'le')
    assert len(A.sections) == len(B.sections) and A.names == B.names, 'section list / names differ'
    want = set((si, o) for _, si, o, _, _, _, _, _ in changes); n = 0
    for i, (a, b) in enumerate(zip(A.sections, B.sections)):
        assert (a.type, a.id, bytes(a.reloc), len(a.data)) == (b.type, b.id, bytes(b.reloc), len(b.data)), \
            'section %d header / relocations differ' % i
        for o in range(0, len(a.data) - 3, 4):
            if a.data[o:o + 4] != b.data[o:o + 4]:
                assert (i, o) in want, 'unplanned change section %d +0x%x' % (i, o); n += 1
    assert n == len(changes), 'changed words %d != planned %d' % (n, len(changes))
    assert not [r for r in plan(XD, B)[0] if r[6] in ('WRONG', 'VALUE')], 're-plan: WRONG left'
    return new, changes, info


def _informative(w):
    """a word proves the byte order only when it differs from its u32- and u16-pair-swapped forms"""
    return w != w[::-1] and w != bytes(w[i] for i in (1, 0, 3, 2))


def selftest(log=print):
    """the rule on the REAL PC bytes of the base game: every paired record field = the Xbox bytes"""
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
    st = collections.Counter(); per = collections.defaultdict(collections.Counter)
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
        if note: st['units not paired'] += 1; log('  not paired %s: %s' % (nm, note)); continue
        if not rows: continue
        st['units'] += 1; st['records'] += len(set(r[0] for r in rows))
        for k, si, o, fo, xw, pw, v in rows:
            per[fo][v] += 1
            if _informative(xw): per[fo]['informative'] += 1
            st[v] += 1
            if v != 'ok': log('  %s %s record %d +0x%x (field +0x%x): xbox %s pc %s' % (v, nm, k, o, fo, xw.hex(), pw.hex()))
    # the rule: no byte permutation and no colour word of another value on the PC side; words of another value in the
    # other fields are re-authored content (pinned, never written by fix_drm)
    ok = st['records'] >= PIN_RECORDS and st['WRONG'] == 0 and st['VALUE'] == 0 and st['UNEXPECTED'] <= PIN_OTHER
    lines = ['base proof: %d units, %d records (pinned >= %d), %d field words: kept %d, WRONG %d, VALUE %d, '
             'other value %d (pinned <= %d), units not paired %d -> %s' % (
                 st['units'], st['records'], PIN_RECORDS, st['ok'] + st['WRONG'] + st['VALUE'] + st['UNEXPECTED'],
                 st['ok'], st['WRONG'], st['VALUE'], st['UNEXPECTED'], PIN_OTHER, st['units not paired'],
                 'OK' if ok else 'FAILED')]
    for fo in FIELDS:
        c = per[fo]
        lines.append('  +0x%02x: kept %d (informative %d), WRONG %d, VALUE %d, UNEXPECTED %d' % (
            fo, c['ok'], c['informative'], c['WRONG'], c['VALUE'], c['UNEXPECTED']))
    for l in lines: log(l)
    return ok, lines


def proven():
    global _PROVEN
    if _PROVEN is None:
        lines = []
        _PROVEN = selftest(log=lines.append)
    return _PROVEN


def scan(tree, names=None, out=None):
    """report / fix over a PC tree (Xbox original: convert_dlc.raw_dlc, as the pipeline steps)"""
    from convert_dlc import raw_dlc
    from drm import cdrm_decode
    files = sorted(f for f in os.listdir(tree) if f.lower().endswith('.drm') and 'truguard' not in f.lower())
    st = collections.Counter(); bad = 0
    for f in files:
        if names and f.lower() not in names: continue
        raw, pk = raw_dlc(f)
        if raw is None: continue
        st['drms'] += 1
        XD = DW.read(cdrm_decode(raw, 'be'), 'be')
        cur = open(os.path.join(tree, f), 'rb').read()
        PD = DW.read(cur, 'le')
        rows, note = plan(XD, PD)
        if note: print('%s: %s' % (f, note)); st['not paired'] += 1; bad += 1; continue
        if rows: st['units'] += 1; st['records'] += len(set(r[0] for r in rows))
        for k, si, o, fo, xw, pw, v in rows:
            st[v] += 1
            if v != 'ok':
                print('%s record %d DTP %d +0x%x (field +0x%02x) %s: PC %s -> Xbox %s' % (
                    f, k, PD.sections[si].id, o, fo, v, pw.hex(), xw.hex()))
                bad += 1
        if out and any(r[6] in ('WRONG', 'VALUE') for r in rows):
            new, changes, info = fix_drm(XD, cur)
            os.makedirs(out, exist_ok=True)
            q = os.path.join(out, f); open(q, 'wb').write(new)
            again = [r for r in plan(XD, DW.read(new, 'le'))[0] if r[6] in ('WRONG', 'VALUE')]
            st['written'] += 1; st['still'] += len(again)
            print('  written %s: %d words, check again: %d' % (q, len(changes), len(again)))
    print('DRMs with an Xbox original: %d, units with light records: %d, records %d; ok %d, WRONG %d, VALUE %d, '
          'UNEXPECTED %d, not paired %d%s' % (st['drms'], st['units'], st['records'], st['ok'], st['WRONG'], st['VALUE'],
                                              st['UNEXPECTED'], st['not paired'],
                                              (', files written %d, still wrong %d' % (st['written'], st['still']))
                                              if out else ''))
    if out: return 1 if st['still'] or st['UNEXPECTED'] or st['not paired'] else 0
    return 1 if bad else 0


def main(argv):
    if argv == ['selftest']: return 0 if selftest()[0] else 1
    if argv and argv[0] == 'scan':
        argv = argv[1:]; names = None; out = None
        if '--names' in argv: k = argv.index('--names'); names = set(argv[k + 1].lower().split(',')); del argv[k:k + 2]
        if '--out' in argv: k = argv.index('--out'); out = argv[k + 1]; del argv[k:k + 2]
        if '--pack' in argv: k = argv.index('--pack'); os.environ['TRUDLC_PACK_FIRST'] = argv[k + 1]; del argv[k:k + 2]
        if len(argv) != 1 or not os.path.isdir(argv[0]): print(__doc__); return 2
        if out and os.path.abspath(out) == os.path.abspath(argv[0]): print('--out must not be the input tree'); return 2
        return scan(argv[0], names, out)
    print(__doc__); return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
