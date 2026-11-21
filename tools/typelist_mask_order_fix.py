"""Byte order of two small data families in converted DLC DRMs, checked / fixed against the decoded Xbox original.
Read-only unless --out is given; never writes into the input tree.

  L1 u8 markup-type lists of the jump-mode filters (player object DTP, e.g. doppelganger_casual DTP 20212).
     Player data block P = target of the relocated pointer +0xc8 (tools/player_block_fix.block); jump table P+0xde4
     count, P+0xde8 -> {u32 id, X*}; a jump record X points at two filters F at X+0x94 (box query of the target
     search, 0x70f516) and X+0x9c (0x729d14 -> 0x729540). Readers (all `movsx byte [list + i]` against the box's
     markup type 0x5be340):
       F  +0x08 flags (bit 1 = invert), +0x0c count, +0x10 -> u8 list        0x7232e0
       F  +0x14 entry count, +0x18 -> array of entry pointers               0x729540
       E  +0x14 flags (0x10 = on, bit 0 = invert), +0x18 count, +0x1c -> u8 0x723330
       E  +0x14 flags (0x04 = on, bit 3 = invert), +0x20 count, +0x24 -> u8 0x723380
     The lists are bytes: the PC must keep the Xbox bytes. A list converted as u32 / u16 words moves type 22 (rock
     vein) to another byte, and a mode whose list should hold 22 never accepts a vein (upstream B272 / B273).
  T1 terrain group data block word +0x24 (unit DRM): section 0 +0 -> Terrain, Terrain+8 count, Terrain+0xc -> groups
     of 0x50 B, group +0x30 -> data block; word +0x24 is a u32 mask (Xbox 0x2000 / 0x4000 / 0x1000 on the three
     dlc2_machine_room structure tiers, 1 on the others) and must be byte-reversed (upstream B275: a copied word
     hides one tier's render section while its collision stays).
A span is only rewritten when every PC word of it is a byte permutation of the Xbox word (so a remapped id or a changed
value is never touched) and the walk of PC and Xbox finds the same structure; a walk that differs (e.g. a raw
conversion with swapped counts) is reported as W1 / W2 and counts as a failure, nothing is rewritten there.

Rules proven on the base game's own Xbox -> PC conversion (work/dlc2_2111/base_typelists.py, tgroup_words.py):
L1 5 player pairs (lara, lara_casual, lara_bikini, lara_wetsuit_cold, lara_snow_light), 845 lists kept byte for byte,
0 swapped; T1 5 units (l3_bedroom_hall, l1_seatop, l7_yggdrasil, l7_helheim01, l3_chapel), 31 words swapped, 0 copied.

Found 2026-11-21 (workspace docs Befund-DLC2-Test2011-2111.md): the installed doppelganger_casual.drm and its clone
dlc_doppel_costume_a.drm break L1 in 8 lists of DTP 20212 (upstream B272: 7 of its 9 offsets - 0x7f020 / 0x7f740 are
already Xbox bytes in our tree - plus +0x80740 of modes 56 / 111; the B273 profile list 0x80ed0 is already right);
dlc2_machine_room T1 is already right (B275 not needed in our tree). Installed tree: 234 DRMs with an Xbox original,
only these 16 words.

Xbox originals: work/generic/dlc_drms.pkl (packs ack10 / ack11), or --xbox DIR with <name>.drm (raw big-endian DRMs,
e.g. extracted by work/dlc2_2111/xbox_extract.py). A name without its own original uses its clone (CLONES).

Usage (from the repository root):
  ../bin/pyt -t 3600 tools/typelist_mask_order_fix.py PC_TREE [--xbox DIR] [--pack ack10.000,ack11.000]
        [--names a.drm,b.drm] [--out OUT_TREE] [--verbose]
  ../bin/pyt -t 120 tools/typelist_mask_order_fix.py --selftest
  without --out: report only; with --out: every DRM with a rewritten span is written to OUT_TREE/<name>.drm and checked
  again (0 wrong expected)
Exit code: 0 = no wrong span (report) / all written files clean (fix) / selftest passed, 1 = wrong spans found
(report), a written file still wrong or selftest failed, 2 = usage error.
"""
import sys, os, struct, pickle
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import drm_write as DW
import drm_reloc as R
import player_block_fix as PB

PKL = os.path.join(HERE, '..', 'work', 'generic', 'dlc_drms.pkl')
CLONES = {'dlc_doppel_costume_a': 'doppelganger_casual'}


def _u(d, E):
    return lambda o: struct.unpack_from(E + 'I', d, o)[0] if 0 <= o <= len(d) - 4 else None


def typelists(data, reloc, e):
    """[(list offset, count, first reference)] of every u8 type list reachable from the jump table, walk order,
    each list once"""
    E = '>' if e == 'be' else '<'
    d = bytes(data); it = dict(R.parse(bytes(reloc), e).internal); u = _u(d, E)
    t = it.get(0xc8)
    if t is None or t + 0xdec > len(d): return []
    if struct.unpack_from(E + 'h', d, t + 0xf8)[0] != PB.AIR: return []     # a player data block only
    n = u(t + 0xde4); arr = it.get(t + 0xde8)
    if arr is None or not n or n > 4096: return []
    out = []; seen = {}

    def add(cnt_off, ptr_off, ref):
        c = u(cnt_off); p = it.get(ptr_off)
        if p is None or not c or c > 256 or p + c > len(d): return
        if p in seen:
            seen[p].append(ref); return
        seen[p] = [ref]; out.append((p, c, seen[p]))

    for j in range(n):
        rid = u(arr + 8 * j); X = it.get(arr + 8 * j + 4)
        if X is None: continue
        for fo in (0x94, 0x9c):
            F = it.get(X + fo)
            if F is None: continue
            add(F + 0xc, F + 0x10, 'mode %d X+0x%x F+0x10' % (rid, fo))
            ne = u(F + 0x14) or 0; ea = it.get(F + 0x18)
            if ea is None or ne > 256: continue
            for i in range(ne):
                Ei = it.get(ea + 4 * i)
                if Ei is None: continue
                add(Ei + 0x18, Ei + 0x1c, 'mode %d X+0x%x entry %d +0x1c' % (rid, fo, i))
                add(Ei + 0x20, Ei + 0x24, 'mode %d X+0x%x entry %d +0x24' % (rid, fo, i))
    return out


def mask_words(D, e):
    """[(section index, word offset, group)] of every terrain group data block word +0x24"""
    def ptrs(k):
        r = R.parse(bytes(D.sections[k].reloc), e)
        m = {s: (k, t) for s, t in r.internal}
        for si, s, t in r.external: m[s] = (si, t)
        return m
    if not D.sections or not D.sections[0].reloc: return []
    E = '>' if e == 'be' else '<'
    p0 = ptrs(0)
    if 0 not in p0: return []
    tk, T = p0[0]
    if tk >= len(D.sections): return []
    pt = ptrs(tk); d = bytes(D.sections[tk].data)
    if T + 0x10 > len(d) or T + 0xc not in pt: return []
    n = struct.unpack_from(E + 'I', d, T + 8)[0]
    gk, G = pt[T + 0xc]
    if n > 4096 or gk >= len(D.sections): return []
    pg = ptrs(gk); out = []
    for g in range(n):
        a = G + 0x50 * g + 0x30
        if a not in pg: continue
        k, t = pg[a]
        if k < len(D.sections) and t + 0x28 <= len(D.sections[k].data): out.append((k, t + 0x24, g))
    return out


def _perm_words(have, want):
    return all(sorted(have[i:i + 4]) == sorted(want[i:i + 4]) for i in range(0, len(want), 4))


def check_lists(pc, xb):
    """[(offset, 'L1', pc bytes, wanted bytes, reference)] for one DTP pair (PC Section, Xbox section dict)"""
    a = bytes(pc.data); b = bytes(xb['data'])
    A = typelists(a, pc.reloc, 'le'); B = typelists(b, xb['reloc'], 'be')
    if [(c, r) for _, c, r in A] != [(c, r) for _, c, r in B]:
        # different structure (e.g. a raw conversion with swapped counts): not repairable here, but never silent
        return [(0, 'W1', b'', b'', 'list walk differs: PC %d lists, Xbox %d - not checked' % (len(A), len(B)))]
    res = []
    for (p, c, ref), (q, _, _) in zip(A, B):
        n = (c + 3) & ~3
        if p + n > len(a) or q + n > len(b): continue
        have = a[p:p + n]; want = b[q:q + n]
        if have == want or not _perm_words(have, want): continue
        modes = sorted({int(r.split()[1]) for r in ref})
        txt = '%s, %d types at +%#x, modes %s' % (ref[0], c, p, ' / '.join(map(str, modes)))
        for i in range(0, n, 4):
            if have[i:i + 4] != want[i:i + 4]:
                res.append((p + i, 'L1', have[i:i + 4], want[i:i + 4], txt))
    return res


def check_masks(Dp, Dx):
    """{section index: [(offset, 'T1', pc bytes, wanted bytes, reference)]}"""
    A = mask_words(Dp, 'le'); B = mask_words(Dx, 'be')
    if [g for _, _, g in A] != [g for _, _, g in B]:
        return {0: [(0, 'W2', b'', b'', 'terrain group walk differs: PC %d, Xbox %d - not checked' % (len(A), len(B)))]}
    res = {}
    for (k, o, g), (kx, ox, _) in zip(A, B):
        have = bytes(Dp.sections[k].data[o:o + 4]); want = bytes(Dx.sections[kx].data[ox:ox + 4])[::-1]
        if have != want and sorted(have) == sorted(want):
            res.setdefault(k, []).append((o, 'T1', have, want, 'terrain group %d block +0x24' % g))
    return res


class XSec:
    """Xbox DRM given as raw big-endian file: dict sections like the pickle's"""
    def __init__(self, path):
        self.D = DW.read(open(path, 'rb').read(), 'be')
        self.secs = [{'type': s.type, 'id': s.id, 'data': s.data, 'reloc': s.reloc} for s in self.D.sections]


def process(path, xsecs, xdrm=None):
    """(drm object, raw was CDRM, [(section index, sid, offset, rule, have, want, reference)])"""
    raw = open(path, 'rb').read()
    D = DW.read(raw, 'le')
    xd = {}
    for s in xsecs:
        if s['type'] == 7 and s.get('data'): xd.setdefault(s['id'], s)
    hits = []
    for k, s in enumerate(D.sections):
        if s.type != 7 or s.id not in xd or not s.reloc: continue
        for o, rule, have, want, ref in check_lists(s, xd[s.id]):
            hits.append((k, s.id, o, rule, have, want, ref))
    if xdrm is not None and len(xdrm.sections) == len(D.sections):
        for k, lst in sorted(check_masks(D, xdrm).items()):
            for o, rule, have, want, ref in lst:
                hits.append((k, D.sections[k].id, o, rule, have, want, ref))
    return D, raw[:4] == b'CDRM', hits


def xbox_source(name, xdir, idx):
    """(section dict list, Drm or None, source name) of the Xbox original of `name`, or (None, None, None)"""
    for n in (name, CLONES.get(name)):
        if not n: continue
        if xdir:
            q = os.path.join(xdir, n + '.drm')
            if os.path.isfile(q):
                X = XSec(q); return X.secs, X.D, n
        elif n in idx:
            secs = idx[n]
            D = DW.Drm([DW.Section(s['type'], s['id'], s.get('data') or b'', s.get('reloc') or b'') for s in secs])
            return secs, D, n
    return None, None, None


def xbox_index(packs):
    C = pickle.load(open(PKL, 'rb'))
    base = lambda n: os.path.splitext(n.replace('\\', '/').split('/')[-1])[0].lower()
    idx = {}
    for key, v in C.items():
        if key[0] in packs and base(key[1]) not in idx: idx[base(key[1])] = v[1]
    return idx


def apply_fix(D, hits):
    fix = {}
    for k, sid, o, rule, have, want, ref in hits:
        if not rule.startswith('W'): fix.setdefault(k, []).append((o, want))
    for k, lst in fix.items():
        d = bytearray(D.sections[k].data)
        for o, want in lst: d[o:o + len(want)] = want
        D.sections[k].data = bytes(d)


def selftest():
    """invented data: a player block with a one-mode jump table (mode 107), its X+0x94 filter with a 19-type profile
    list and two entries (lists at +0x1c and +0x24), plus a unit part with two terrain groups"""
    t = 0x100; arr = t + PB.LEN; X0 = arr + 0x10; F = X0 + 0xa0; E0 = F + 0x20; E1 = E0 + 0x28; Ea = E1 + 0x28
    l0, l1, l2 = Ea + 0x10, Ea + 0x30, Ea + 0x40

    def build(e, spans, counts, mask):
        E = '>' if e == 'be' else '<'
        d = bytearray(arr + 0x200); it = [(0xc8, t)]
        struct.pack_into(E + 'h', d, t + 0xf8, PB.AIR)
        struct.pack_into(E + 'i', d, t + 0xde4, 1); it.append((t + 0xde8, arr))
        struct.pack_into(E + 'I', d, arr, 107); it.append((arr + 4, X0))
        it.append((X0 + 0x94, F))
        struct.pack_into(E + 'I', d, F + 0xc, counts[0]); it.append((F + 0x10, l0))
        struct.pack_into(E + 'I', d, F + 0x14, 2); it.append((F + 0x18, Ea))
        it += [(Ea, E0), (Ea + 4, E1)]
        struct.pack_into(E + 'I', d, E0 + 0x18, counts[1]); it.append((E0 + 0x1c, l1))
        struct.pack_into(E + 'I', d, E1 + 0x20, counts[2]); it.append((E1 + 0x24, l2))
        for p, sp in zip((l0, l1, l2), spans): d[p:p + len(sp)] = sp
        it.sort()
        s = DW.Section(7, 20212, bytes(d), R.write(R.Reloc(internal=it), e))
        # unit part: section 0 +0 -> section 1 Terrain, groups in section 1, block in section 2
        lvl = DW.Section(0, 0, bytes(8), R.write(R.Reloc(external=[(1, 0, 0)]), e))
        ter = bytearray(0x10 + 0x50 * 2); struct.pack_into(E + 'I', ter, 8, 2)
        ext = [(1, 0xc, 0x10), (2, 0x10 + 0x30, 0), (2, 0x10 + 0x50 + 0x30, 0x30)]
        blk = bytearray(0x60); blk[0x24:0x28] = mask[0]; blk[0x54:0x58] = mask[1]
        terS = DW.Section(0, 0, bytes(ter), R.write(R.Reloc(internal=[(0xc, 0x10)], external=ext[1:]), e))
        blkS = DW.Section(0, 0, bytes(blk))
        return DW.Drm([lvl, terS, blkS, s])
    counts = [19, 3, 1]
    xl = [bytes([2, 9, 15, 5, 4, 11, 7, 14, 6, 1, 16, 17, 18, 19, 20, 13, 8, 21, 22, 0]), bytes([14, 8, 22, 0]),
          bytes([22, 0, 0, 0])]
    xm = [struct.pack('>I', 0x2000), struct.pack('>I', 1)]
    X = build('be', xl, counts, xm)
    # as the converters did it: the profile list's last word as two u16 (B273), a 3-type list as two u16 and a
    # 1-type list as a u32 (B272); the first mask word copied instead of swapped (B275), the second one right
    pl = [xl[0][:16] + bytes([0x15, 0x08, 0x00, 0x16]), bytes([0x08, 0x0e, 0x00, 0x16]), bytes([0, 0, 0, 0x16])]
    P = build('le', pl, counts, [bytes(xm[0]), struct.pack('<I', 1)])
    xs = [{'type': s.type, 'id': s.id, 'data': s.data, 'reloc': s.reloc} for s in X.sections]
    ok = True; msgs = []
    lx = typelists(X.sections[3].data, X.sections[3].reloc, 'be')
    if [c for _, c, _ in lx] != [19, 3, 1]: ok = False; msgs.append('walk Xbox %s' % lx)
    hits = []
    for k, s in enumerate(P.sections):
        if s.type == 7:
            for o, rule, have, want, ref in check_lists(s, xs[k]): hits.append((k, s.id, o, rule, have, want, ref))
    for k, lst in check_masks(P, X).items():
        for o, rule, have, want, ref in lst: hits.append((k, P.sections[k].id, o, rule, have, want, ref))
    got = sorted((r, h.hex(), w.hex()) for _, _, _, r, h, w, _ in hits)
    exp = sorted([('L1', '15080016', '08151600'), ('L1', '080e0016', '0e081600'), ('L1', '00000016', '16000000'),
                  ('T1', '00002000', '00200000')])
    if got != exp: ok = False; msgs.append('hits %s' % got)
    apply_fix(P, hits)
    again = [h for k, s in enumerate(P.sections) if s.type == 7 for h in check_lists(s, xs[k])]
    again += [h for lst in check_masks(P, X).values() for h in lst]
    if again: ok = False; msgs.append('still wrong after the fix: %d' % len(again))
    # a changed value (not a permutation) is never touched
    d = bytearray(P.sections[3].data); d[l2:l2 + 4] = bytes([0x17, 0, 0, 0]); P.sections[3].data = bytes(d)
    if check_lists(P.sections[3], xs[3]): ok = False; msgs.append('non-permutation reported')
    # a raw conversion with a swapped count changes the walk: reported as W1, never rewritten
    struct.pack_into('<I', d, F + 0xc, 19 << 24); P.sections[3].data = bytes(d)
    w = check_lists(P.sections[3], xs[3])
    if [h[1] for h in w] != ['W1']: ok = False; msgs.append('walk difference not reported: %s' % w)
    print('typelist_mask_order_fix selftest %s (%d hits%s)' % ('PASSED' if ok else 'FAILED', len(hits),
          ('; ' + '; '.join(msgs)) if msgs else ''))
    return 0 if ok else 1


def main(argv):
    if argv == ['--selftest']: return selftest()
    packs = ['ack10.000', 'ack11.000']; names = None; out = None; xdir = None
    verbose = '--verbose' in argv
    argv = [a for a in argv if a != '--verbose']
    for opt in ('--pack', '--names', '--out', '--xbox'):
        if opt in argv:
            k = argv.index(opt); v = argv[k + 1]; del argv[k:k + 2]
            if opt == '--pack': packs = v.split(',')
            elif opt == '--names': names = set(v.lower().split(','))
            elif opt == '--out': out = v
            else: xdir = v
    if len(argv) != 1 or not os.path.isdir(argv[0]):
        print(__doc__); return 2
    tree = argv[0]
    if out and os.path.abspath(out) == os.path.abspath(tree):
        print('--out must not be the input tree'); return 2
    idx = {} if xdir else xbox_index(packs)
    files = sorted(f for f in os.listdir(tree) if f.lower().endswith('.drm'))
    wrong = 0; seen = 0; written = 0; still = 0; unchecked = 0
    for f in files:
        name = f[:-4].lower()
        if names and f.lower() not in names: continue
        xsecs, xdrm, src = xbox_source(name, xdir, idx)
        if xsecs is None: continue
        seen += 1
        try:
            D, cdrm, hits = process(os.path.join(tree, f), xsecs, xdrm)
        except (OSError, ValueError, struct.error) as ex:
            print('%s: cannot read (%s)' % (f, ex)); continue
        if verbose and src != name: print('%s: Xbox original of its clone %s' % (f, src))
        for k, sid, o, rule, have, want, ref in hits:
            if rule.startswith('W'):
                print('%s DTP %d %s: %s' % (f, sid, rule, ref)); unchecked += 1
            else:
                print('%s DTP %d +%#07x %s: PC %s -> %s (%s)' % (f, sid, o, rule, have.hex(), want.hex(), ref))
                wrong += 1
        if out and any(not h[3].startswith('W') for h in hits):
            apply_fix(D, hits)
            new = D.write('le')
            if cdrm: new = DW.cdrm_encode(new, 'le')
            os.makedirs(out, exist_ok=True)
            q = os.path.join(out, f)
            open(q, 'wb').write(new)
            written += 1
            _, _, again = process(q, xsecs, xdrm)
            again = [h for h in again if not h[3].startswith('W')]
            still += len(again)
            print('  written %s (%d bytes), check again: %d wrong' % (q, len(new), len(again)))
    print('DRMs with an Xbox original: %d, wrong spans: %d, sections not checked (walk differs): %d%s' % (
        seen, wrong, unchecked, (', files written: %d, still wrong: %d' % (written, still)) if out else ''))
    if out: return 1 if still or unchecked else 0
    return 1 if wrong or unchecked else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
