r"""DTP id word gate (DG1a, 2026-12-05; proposed in the DG1 finding of 2026-12-03, docs/ENGINE.md 2.2). Read only.

Why: DTP data holds DTP ids as plain u32 words without an id-ref reloc. The engine looks them up with 0x54df80 =
table[id] and no bounds check (the table has 0x8000 entries), so a wrongly converted id word reads far behind the table
and crashes (0x621a0000 = the u16 pair of DTP 25114 in the model record list of doppelganger_casual DTP 20134, record 9
word 5; 0x24910000 in an AI record). The typed fix steps repair the known lists; this gate looks at every DTP word.
It closes two gaps of the older checkers: tools/dtpid_sweep.py only sees ids that are renumbered on the PC
(ids(7, x) != x), so it never sees a DLC-new id such as 25114, and the u16-pair signature scan of
tools/objdata_idword_fix.py only knows ids of the same file.

Rule: for every PC DRM of the tree with an Xbox twin (convert_dlc.raw_dlc; --pack PACK = that pack first) and every
type-7 section pair (dtpid_sweep.pairs; same size, or a model record list with 36-byte Xbox / 40-byte PC records),
every 4-aligned word whose Xbox value (big endian) is a type-7 id of a loaded source and that is not a pointer /
id-ref reloc slot is compared with the PC word. want = ids(7, Xbox value).
  ok           PC word == want (renumbered where the id is renumbered)
  u16pair      Xbox 0000vvvv -> PC vvvv0000 (converted as two u16)
  raw          the Xbox bytes, not swapped
  range        any other PC word >= 0x8000 that is not -1 (outside the section table)
  notremapped  u32 swapped, but ids(7, x) != x and the PC word is still x
  other        anything else below 0x8000

False alarms: a word that equals an id by chance (count, size, index, flag, byte field) is not an id slot. 9010 base
ids lie in 1..20052, so about every second small integer "is" a base id; DLC-new ids lie in 20079..26888. The Xbox
value therefore decides how much a wrong PC word proves (tier). Measured 2026-12-05 on two trees (upstream B281 and the
installed tree; per tier ok / not ok): new_own 27403 / 8 and 27606 / 13, every one a real conversion fault (see
docs/ENGINE.md 2.2); new_other 17 / 135 and 28 / 200, all of them the one value 0x5e00 kept as bytes in a record of
stride 0x17c (a byte field); own_hi 7545 / 10 and 7563 / 22 (8 real u16 pairs in an AI record, the rest notremapped /
other); own_lo 248246 / 8881 and 450591 / 17283; base tiers 169964 / 110963 and 290705 / 379400.
  new_own      a DLC-new id that is a section of this file: every class but ok FAILS
  new_other    a DLC-new id of another DLC file: u16pair / range / notremapped / other FAIL, raw is 'info'
  own_hi       a base id >= 0x1000 that is a section of this file: u16pair / raw / range FAIL,
               notremapped / other are 'info' (dtpid_sweep.py decides those with base-pair evidence)
  own_lo       a base id < 0x1000 that is a section of this file: 'info' (counts and indices live here)
  base_hi / base_lo    a base id that is no section of this file: only counted ('chance'), never listed; only
               range is 'info' there (7 and 6 words on the two trees)
Exit 1 on at least one failing word, 0 otherwise; 'info' and 'chance' never change the exit code.

Limits: section pairs of different size are skipped unless they are a re-spaced model record list (needs
tools/model_reclist_fix.py; without it they are counted as dtp_size_differs); words whose Xbox value is no id (a slot
the Xbox leaves 0 or -1) are not seen; a wrong base id below 0x1000 or of another file only shows up as 'info' /
'chance'; raw copies of ids of another DLC file are 'info'.

  check TREE[,TREE..] [--pack PACK] [--report R.json] [--out TXT] [--files A.drm,B.drm] [--known R.json]
        [--poke NAME:DTP:OFF=HEX]
        TREE,TREE: the first tree that holds a file wins (layer stack, as the other gates)
        --known R.json: failing words of an earlier report (same file, section, offset and PC word) are listed as
                KNOWN and do not fail the gate - a baseline, so the gate can guard a tree before its faults are fixed
        --poke sets one PC word in memory before the scan (positive test on real data; nothing is written)
  selftest   synthetic sections in memory, no game data: one good pair, then one falsified word per class
Usage (from the repository root): ../bin/pyt -t 1800 tools/dtpid_range_scan.py check work/rebuild/asm_stage2b/mods --pack pack10
"""
import sys, os, json, struct, collections
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import drm_write as DW, drm_reloc as R
try:
    import model_reclist_fix as MR      # optional: aligns model record lists (36-byte Xbox / 40-byte PC records)
except ImportError:
    MR = None

LIMIT = 0x8000          # entries of the section table read by 0x54df80
SMALL = 0x1000          # base ids below are mostly counts / indices (objdata_idword_fix.py scan, 2026-11-04)
NONE = 0xffffffff
CLASSES = ('ok', 'u16pair', 'raw', 'range', 'notremapped', 'other')
TIERS = ('new_own', 'new_other', 'own_hi', 'own_lo', 'base_hi', 'base_lo')
FAIL_ANY = ('new_own',)
FAIL_SHAPE = {'new_other': ('u16pair', 'range', 'notremapped', 'other'), 'own_hi': ('u16pair', 'raw', 'range')}
INFO_TIERS = ('new_other', 'own_hi', 'own_lo')
INFO_ROWS = 4000        # cap of the own_lo info rows kept for the report (the other info rows are all kept)


def opt(a, key):
    if key not in a: return None
    k = a.index(key); v = a[k + 1]; del a[k:k + 2]
    return v


class IdTables:
    """lookup arrays over 0..LIMIT from an id map (attributes base / new: {type: {xbox id: pc id}}, as DlcIds)"""
    def __init__(self, ids):
        self.want = np.arange(LIMIT + 1, dtype=np.uint32)
        self.is_base = np.zeros(LIMIT + 1, dtype=bool)
        self.known = np.zeros(LIMIT + 1, dtype=bool)
        self._fill(ids.new.get(7, {}), False)
        self._fill(ids.base.get(7, {}), True)       # ids(): the base map wins over the DLC-new map

    def _fill(self, m, base):
        for x, p in m.items():
            if not 0 < x < LIMIT: continue
            self.want[x] = p; self.known[x] = True; self.is_base[x] = base

    def own_mask(self, xs):
        own = np.zeros(LIMIT + 1, dtype=bool)
        own[[s['id'] for s in xs if s['type'] == 7 and 0 < s['id'] < LIMIT]] = True
        return own


def verdict(tier, cls):
    """ok | the class itself (fails the gate) | info | chance"""
    if cls == 'ok': return 'ok'
    if tier in FAIL_ANY or cls in FAIL_SHAPE.get(tier, ()): return cls
    if tier in INFO_TIERS or cls == 'range': return 'info'     # range: no plain conversion of the Xbox word gives it
    return 'chance'


# per (tier, class) code = class index + len(CLASSES) * tier index: is the word listed (fails or info)?
LISTED = np.array([verdict(t, c) not in ('ok', 'chance') for t in TIERS for c in CLASSES])


def model_list_map(xs, p, xo):
    """offset map of a re-spaced model record list (model_reclist_fix.fix: +4 per record, later bytes moved)"""
    if MR is None: return None
    a = MR.model_list(DW.Section(7, xs['id'], xs['data'], xs['reloc']), 'be'); b = MR.model_list(p, 'le')
    if a is None or b is None or a[:2] != b[:2]: return None
    L, n, xe = a; pe = b[2]
    if L % 4 or (pe - xe) % 4 or MR.stride(*a) != MR.XS or MR.stride(*b) != MR.PS: return None
    if len(xs['data']) - xe != len(p.data) - pe: return None
    end = L + n * MR.XS
    k, r = np.divmod(xo - L, MR.XS)
    po = np.where(xo < L, xo, np.where(xo < end, L + k * MR.PS + r, xo + (pe - xe)))
    keep = (xo < end) | (xo >= xe)          # the padding behind the list has no partner
    return xo[keep], po[keep]


def offset_map(xs, p):
    """(Xbox offsets, PC offsets) of the comparable words of one section pair, or None"""
    xo = np.arange(len(xs['data']) // 4, dtype=np.int64) * 4
    if len(p.data) == len(xs['data']): return xo, xo
    return model_list_map(xs, p, xo)


def candidate_words(xs, p, mask):
    """(Xbox offset, PC offset, Xbox word, PC word) arrays of the words whose Xbox value is a known id, or None"""
    m = offset_map(xs, p)
    if m is None: return None
    xi, pi = m[0] // 4, m[1] // 4
    xw = np.frombuffer(xs['data'], dtype='>u4', count=len(xs['data']) // 4)
    pw = np.frombuffer(p.data, dtype='<u4', count=len(p.data) // 4)
    sel = mask[np.minimum(xw, LIMIT)]
    rel = R.parse(xs['reloc'], 'be')
    slots = [o // 4 for o in list(rel.pointer_offsets()) + list(rel.id_offsets()) if o % 4 == 0 and o // 4 < len(xw)]
    sel[slots] = False
    hit = sel[xi]
    xi, pi = xi[hit], pi[hit]
    return xi * 4, pi * 4, xw[xi].astype(np.uint32), pw[pi].astype(np.uint32)


def classify(xv, pv, want):
    """index into CLASSES per word; the later assignment wins (ok > u16pair > raw > range > notremapped > other)"""
    c = np.full(len(xv), CLASSES.index('other'), dtype=np.int64)
    c[pv == xv] = CLASSES.index('notremapped')
    c[(pv >= LIMIT) & (pv != NONE)] = CLASSES.index('range')
    c[pv == xv.byteswap()] = CLASSES.index('raw')
    c[pv == (xv << 16)] = CLASSES.index('u16pair')      # xv < 0x8000: the u16 pair of 0000vvvv is vvvv0000
    c[pv == want] = CLASSES.index('ok')
    return c


def tier_of(xv, T, own):
    """index into TIERS per word"""
    base = T.is_base[xv]; mine = own[xv]; hi = xv >= SMALL
    t = np.where(hi, TIERS.index('base_hi'), TIERS.index('base_lo'))
    t[mine] = np.where(hi[mine], TIERS.index('own_hi'), TIERS.index('own_lo'))
    t[~base] = np.where(mine[~base], TIERS.index('new_own'), TIERS.index('new_other'))
    return t


def poke(D, pokes):
    """set PC words in memory (positive test); pokes = [(dtp id, offset, value)]"""
    for sid, off, val in pokes:
        for s in D.sections:
            if s.type != 7 or s.id != sid or off + 4 > len(s.data): continue
            d = bytearray(s.data); struct.pack_into('<I', d, off, val); s.data = bytes(d)


def scan_pair(name, xs, p, T, own, tot, matrix, rows):
    w = candidate_words(xs, p, T.known | own)
    if w is None: tot['dtp_size_differs'] += 1; return
    xo, po, xv, pv = w
    tot['dtp_compared'] += 1
    if not len(xv): return
    want = T.want[xv]
    code = classify(xv, pv, want) + len(CLASSES) * tier_of(xv, T, own)
    for c, n in enumerate(np.bincount(code, minlength=len(CLASSES) * len(TIERS))):
        if n: matrix[TIERS[c // len(CLASSES)], CLASSES[c % len(CLASSES)]] += int(n)
    for i in np.nonzero(LISTED[code])[0]:
        tier, cls = TIERS[code[i] // len(CLASSES)], CLASSES[code[i] % len(CLASSES)]
        v = verdict(tier, cls)
        if tier == 'own_lo' and tot['own_lo_rows_kept'] >= INFO_ROWS: continue
        tot['own_lo_rows_kept'] += tier == 'own_lo'
        rows.append(dict(file=name, dtp=p.id, xbox_dtp=xs['id'], off=int(xo[i]), pc_off=int(po[i]), xbox=int(xv[i]),
                         pc=int(pv[i]), want=int(want[i]), tier=tier, cls=cls, verdict=v))


def scan_file(name, xs, D, ids, T, pairs, tot, matrix, rows):
    """one PC DRM (drm_write.Drm) against its Xbox sections (dicts, as drm.sections_with_data)"""
    ids.local = {}
    own = T.own_mask(xs)
    tot['files'] += 1
    tot['dtp_xbox'] += sum(1 for s in xs if s['type'] == 7 and s['data'] is not None)
    for s, k in pairs(xs, D, ids):
        scan_pair(name, s, D.sections[k], T, own, tot, matrix, rows)


def totals(tot, matrix, rows):
    """adds the per-verdict word counts to tot; returns the failing rows"""
    for (tier, cls), n in matrix.items():
        v = verdict(tier, cls)
        tot['words_chance_tiers' if tier.startswith('base') else 'words'] += n
        tot[v if v in ('ok', 'info', 'chance') else 'fail_' + v] += n
    return [r for r in rows if r['verdict'] != 'info']


def row_key(r):
    return (r['file'], r['dtp'], r['pc_off'], r['pc'])


def load_known(path):
    """row keys of the failing words of an earlier report (--known)"""
    if not path: return set()
    return {row_key(r) for r in json.load(open(path, encoding='utf-8'))['wrong']}


def row_text(r, label='WRONG'):
    return '%-5s %s DTP %d (xbox %d) +0x%x (pc +0x%x): Xbox %08x PC %08x want %08x [%s %s]' % (
        'INFO' if r['verdict'] == 'info' else label, r['file'], r['dtp'], r['xbox_dtp'], r['off'], r['pc_off'],
        r['xbox'], r['pc'], r['want'], r['tier'], r['cls'])


def summary_lines(label, tot, matrix, rc):
    out = ['%s: %s %s' % ('ok' if rc == 0 else 'FAIL', label, dict(sorted(tot.items())))]
    for t in TIERS:
        row = {c: matrix[t, c] for c in CLASSES if matrix[t, c]}
        if row: out.append('  tier %-9s %s' % (t, row))
    return out


def scan_tree(trees, files, pokes):
    import dtpid_sweep as S
    store, ids = S.ctx()
    T = IdTables(ids)
    tot = collections.Counter(); matrix = collections.Counter(); rows = []
    for rel, path in sorted(S.load_overlay(list(reversed(trees)), files).items()):      # reversed: the first tree wins
        xs = S.xsecs_of(rel)
        if xs is None: tot['no_xbox'] += 1; continue
        D = DW.read(open(path, 'rb').read(), 'le')
        poke(D, pokes.get(os.path.basename(rel), ()))
        scan_file(rel, xs, D, ids, T, S.pairs, tot, matrix, rows)
    return tot, matrix, rows


def parse_pokes(spec):
    """NAME:DTP:OFF=HEX[,NAME:DTP:OFF=HEX..] -> {name: [(dtp, off, value)]}"""
    out = collections.defaultdict(list)
    for item in (spec or '').split(','):
        if not item: continue
        left, val = item.split('=')
        name, sid, off = left.split(':')
        out[name].append((int(sid), int(off, 0), int(val, 16)))
    return out


def check(a):
    pack = opt(a, '--pack'); report = opt(a, '--report'); out = opt(a, '--out')
    files = opt(a, '--files'); pokes = parse_pokes(opt(a, '--poke')); known = load_known(opt(a, '--known'))
    if len(a) != 2: sys.exit(__doc__)
    trees = a[1].split(',')
    if pack: os.environ['TRUDLC_PACK_FIRST'] = pack
    tot, matrix, rows = scan_tree(trees, set(files.split(',')) if files else None, pokes)
    failing = totals(tot, matrix, rows)
    wrong = [r for r in failing if row_key(r) not in known]
    old = [r for r in failing if row_key(r) in known]
    info = [r for r in rows if r['verdict'] == 'info']
    tot['wrong'] = len(wrong); tot['known'] = len(old)
    rc = 1 if wrong else 0
    lines = ['  ' + row_text(r) for r in wrong] + ['  ' + row_text(r, 'KNOWN') for r in old]
    lines += summary_lines(','.join(trees), tot, matrix, rc)
    print('\n'.join(lines))
    if out:
        os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
        open(out, 'w', encoding='utf-8', newline='\n').write('\n'.join(lines + [row_text(r) for r in info]) + '\n')
    if report:
        os.makedirs(os.path.dirname(os.path.abspath(report)), exist_ok=True)
        json.dump(dict(gate='dtpid_range', trees=trees, pack=pack, totals=dict(tot),
                       matrix={'%s %s' % k: v for k, v in sorted(matrix.items())}, wrong=wrong, known=old, info=info,
                       exit=rc), open(report, 'w', encoding='utf-8'), indent=1)
    return rc


# ---- selftest: synthetic sections, no game data -----------------------------------------------------------------
class _StubIds:
    """the id rule of DlcIds on a hand-made map: base first, then DLC-new, else the Xbox value"""
    base = {7: {826: 836, 0x1234: 0x1300, 300: 310}}
    new = {7: {25114: 25114, 21000: 26000}}
    local = {}

    def __call__(self, t, x):
        return self.base[t].get(x, self.new[t].get(x, x))


def _pairs(xs, D, ids):
    """dtpid_sweep.pairs without its imports (the selftest must run without the converter data)"""
    pool = {(o.type, o.id): k for k, o in enumerate(D.sections)}
    for s in xs:
        k = pool.get((7, ids(7, s['id'])))
        if s['type'] == 7 and k is not None: yield s, k


def _synthetic():
    """Xbox sections + matching good PC Drm: DTP 20134 holds one id word per tier, a pointer slot, filler and the
    count 300, which equals a base id of another file by chance and stays 300 on the PC (the false-alarm case)"""
    ids = _StubIds()
    xw = [25114, 21000, 0x1234, 826, 0xdeadbeef, 25114, 300, 0]     # word 5 = pointer slot (value looks like an id)
    pw = [25114, 26000, 0x1300, 836, 0xdeadbeef, 0x55555555, 300, 0]
    xrel = R.write(R.Reloc(internal=[(20, 0)]), 'be'); prel = R.write(R.Reloc(internal=[(20, 0)]), 'le')
    xs = [dict(type=7, id=20134, data=struct.pack('>8I', *xw), reloc=xrel)]
    ps = [DW.Section(7, 20134, struct.pack('<8I', *pw), prel)]
    for x in (25114, 826, 0x1234):
        xs.append(dict(type=7, id=x, data=b'\0' * 8, reloc=b''))
        ps.append(DW.Section(7, ids(7, x), b'\0' * 8, b''))
    return ids, xs, DW.Drm(ps)


SELFTEST = (            # (word, falsified PC value, expected tier, class, verdict)
    (None, None, None, None, None),                                 # the good pair
    (0, 0x621a0000, 'new_own', 'u16pair', 'u16pair'),               # the B246 form
    (0, 0x1a620000, 'new_own', 'raw', 'raw'),
    (0, 0x00652000, 'new_own', 'range', 'range'),
    (0, 0x00006219, 'new_own', 'other', 'other'),
    (1, 21000, 'new_other', 'notremapped', 'notremapped'),
    (1, 0x52080000, 'new_other', 'u16pair', 'u16pair'),
    (1, 0x08520000, 'new_other', 'raw', 'info'),                    # byte fields look like this (0x5e00 on real trees)
    (2, 0x12340000, 'own_hi', 'u16pair', 'u16pair'),
    (2, 0x1234, 'own_hi', 'notremapped', 'info'),
    (3, 826, 'own_lo', 'notremapped', 'info'),
    (3, 0x033a0000, 'own_lo', 'u16pair', 'info'),
    (6, 0x012c0000, 'base_lo', 'u16pair', 'chance'),                # base id of another file: counted, not listed
    (6, 0x00652000, 'base_lo', 'range', 'info'),
    (5, 0x621a0000, None, None, None),                              # pointer slot: never looked at
)


def _selftest_case(word, value):
    ids, xs, D = _synthetic()
    if word is not None: poke(D, [(20134, 4 * word, value)])
    tot = collections.Counter(); matrix = collections.Counter(); rows = []
    scan_file('synthetic.drm', xs, D, ids, IdTables(ids), _pairs, tot, matrix, rows)
    return rows, len(totals(tot, matrix, rows))


def selftest():
    bad = 0
    for word, value, tier, cls, want in SELFTEST:
        rows, wrong = _selftest_case(word, value)
        got = (rows[0]['tier'], rows[0]['cls'], rows[0]['verdict']) if rows else (None, None, None)
        exp = (tier, cls, want) if want != 'chance' else (None, None, None)
        exp_wrong = 1 if want not in (None, 'info', 'chance') else 0
        ok = got == exp and wrong == exp_wrong and len(rows) <= 1
        bad += not ok
        print('%-4s word %s := %s -> %s, failing words %d (expected %s, %d)' % (
            'ok' if ok else 'FAIL', word, None if value is None else '%08x' % value, got, wrong, exp, exp_wrong))
    print('selftest %s: %d cases, %d failed' % ('ok' if not bad else 'FAIL', len(SELFTEST), bad))
    return 1 if bad else 0


def main(a):
    a = list(a)
    if a[:1] == ['selftest']: return selftest()
    if a[:1] != ['check']: sys.exit(__doc__)
    return check(a)


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
