"""Check (and with --out repair) every condition record a state chart's transitions point at, by the transition layout
instead of by recognising records by their ids (read-only unless --out; wall run 2026-11-02, condition 528 audit).

Why: tools/statechart_cond_fix.py recognises a record only when its key is the id, the id's group or 1000. Records
such as {800, 501, 1} (key 800, id 501, group 500 - used next to 528 in the transitions to the aim states 113 / 114 /
115 / 150) do not match that rule; in the converted DLC 2 chart (doppelganger_casual.drm DTP 20212) they were left
u32-swapped and read {501, 800, 0, NOT} on PC.

Layouts used (both proven on the base pair x_lara.drm 12647 / pc_lara.drm 850, see docs Befund-Felsrinne):
  transition = 20 bytes {u16 target, u16 kind count, u16 condition count, u16, ptr u16 kind list (+8), ptr conditions
  (+0xc), u32} (tools/shape_proof.py, 2 573 / 2 574; ENGINE.md section 12 "Transition kinds": 0x785920 walks [t+0xc] x
  [t+4]; without kinds +8 = +0xc); condition record = 8 bytes {u16 key, u16 id, u16 value, u8 flags, u8} (6 427 / 6 427).
A transition is a relocation-target block of exactly 0x14 bytes with relocated words at +8 and +0xc (as
tools/chart_transitions.py); its list = `count` (+4) records at the +0xc target. Correct PC bytes of a record = the
Xbox u16 / u16 / u16 swapped, the two flag bytes kept.
Fixed 2026-12-02 (F1): the list was read at the +8 target. For a transition with kinds that is the kind list (+0xc =
+8 + 0x10 in every base and DLC chart), so the walk covered the kind list, its padding and only the first count - 2
conditions; the last two stayed as the converter wrote them (DTP 20212: 11 records, e.g. {610,611,628} read
{25090,611,0}; the DLC costume charts: 216 records each).

Transition headers (F2, 2026-12-02): the same walk also repairs every transition's header words, +0 / +4 = the four
u16 (target, kind count, condition count, +6) swapped, +0x10 the u32 swapped when it is not a relocated word. The
converted DLC costume charts (dlc_costume_a / h / k / l / m / p, a copy of Lara's chart built with transition names)
carry a third pointer at +0x10 (the transition's name string, e.g. "default_to_swim_..."; the base / DLC 2 charts
hold 0 there), so the proven "hhhhppw" shape of statechart_fix_all step 5 / statechart_fix_tree.proven (pointer set
exactly +8 / +0xc) found none of their 2575 transitions, and statechart_typed's learned path keys had written 1844
headers u32-wise ({94,0,4,0} read {0,94,0,4}: target 0, 94 kinds, 0 conditions). A block whose Xbox u16 +6 is not 0
is no transition and is left alone (base pair: the one such block, {u32 188, u32 3} at lara 12647 +0x2e934 with
pointers +8 / +0xc / +0x10, is u32 on PC; it is in every chart copy). Base proof: converted Xbox headers vs PC
headers (multiset); an Xbox header whose u16 conversion has no PC twin but whose u32 conversion has one is a
contradiction and stops the tool.

Step 1 (proof): the same walk over the base pair; the multisets of converted Xbox records and PC records must agree,
and the transition headers must show 0 contradictions.
Step 2: the target pair (same DTP size, same relocations); every listed record and every transition header compared;
--out writes the repaired PC file (CDRM kept), read back.

Usage (from the repository root):
  ../bin/pyt -t 600 tools/chart_condlist_fix.py XBOX_REF.drm PC_REF.drm XREF_ID PCREF_ID XBOX.drm PC.drm SID
        [--out OUT.drm] [--list N]
  e.g. work/rockvein/ref/x_lara.drm work/rockvein/ref/pc_lara.drm 12647 850
       work/rockvein/ref/x_doppelganger_casual.drm <mods>/doppelganger_casual.drm 20212
"""
import sys, os, struct, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import drm_write as DW, drm_reloc as R


def load(path, e, sid):
    D = DW.read(open(path, 'rb').read(), e)
    for s in D.sections:
        if s.id == sid and s.type == 7: return D, s
    raise SystemExit('DTP %d not in %s' % (sid, path))


def lists(s, e, kinds_out=None):
    """{list offset: record count} of every transition's condition list (+0xc target, count +4; count = max over the
    transitions). kinds_out (a list) receives (transition, kind count, +8 target, +0xc target) of the transitions
    with kinds."""
    f = '>' if e == 'be' else '<'
    d = bytes(s.data); it = dict(R.parse(bytes(s.reloc), e).internal)
    t = sorted(set(it.values()) | {0})
    out = {}
    ntr = 0
    for k, a in enumerate(t):
        end = t[k + 1] if k + 1 < len(t) else len(d)
        if end - a != 0x14 or (a + 8) not in it or (a + 0xc) not in it: continue
        ntr += 1
        nk, cnt = struct.unpack_from(f + '2H', d, a + 2)
        if cnt > 64: continue
        c0 = it[a + 0xc]
        if nk and kinds_out is not None: kinds_out.append((a, nk, it[a + 8], c0))
        out[c0] = max(out.get(c0, 0), cnt)
    return out, ntr


def blocks(s, e):
    """offsets of the transition-shaped blocks: relocation-target blocks of exactly 0x14 bytes with relocated words at
    +8 and +0xc (+0x10 may be relocated too: the transition name of the costume charts)"""
    d = bytes(s.data); it = dict(R.parse(bytes(s.reloc), e).internal)
    t = sorted(set(it.values()) | {0})
    return [a for k, a in enumerate(t) if (t[k + 1] if k + 1 < len(t) else len(d)) - a == 0x14
            and (a + 8) in it and (a + 0xc) in it]


def skip_offsets(s, e):
    """offsets of relocated (pointer) and id-ref words of a section"""
    r = R.parse(bytes(s.reloc), e)
    return set(r.pointer_offsets()) | set(r.id_offsets())


def head_wants(xs, skip=frozenset()):
    """[(offset, field +0 / +4 / +0x10, Xbox 4 bytes, wanted 4 PC bytes)] of the header words of every transition of
    the Xbox chart section xs: +0 / +4 the two u16 swapped, +0x10 the u32 swapped; words in skip (pointer / id-ref
    words of the PC side) and the Xbox pointer / id-ref words are left out, and blocks whose Xbox u16 +6 is not 0 (no
    transition) too"""
    xd = bytes(xs.data); out = []
    skip = set(skip) | skip_offsets(xs, 'be')
    for a in blocks(xs, 'be'):
        if struct.unpack_from('>H', xd, a + 6)[0]: continue
        for f in (0, 4, 0x10):
            if a + f in skip: continue
            b = xd[a + f:a + f + 4]
            out.append((a + f, f, b, b[::-1] if f == 0x10 else bytes((b[1], b[0], b[3], b[2]))))
    return out


def head_proof(xs, ps):
    """the transition-header layout on the base pair; returns (text, contradictions)"""
    xd, pd = bytes(xs.data), bytes(ps.data)
    xa = [a for a in blocks(xs, 'be') if not struct.unpack_from('>H', xd, a + 6)[0]]
    other = [a for a in blocks(xs, 'be') if struct.unpack_from('>H', xd, a + 6)[0]]
    pa = blocks(ps, 'le')
    h16 = lambda b: bytes((b[1], b[0], b[3], b[2], b[5], b[4], b[7], b[6]))
    u32 = lambda b: b[3::-1] + b[7:3:-1]
    pc = collections.Counter(pd[a:a + 8] for a in pa)
    xc = collections.Counter(h16(xd[a:a + 8]) for a in xa)
    common = sum((xc & pc).values())
    left = xc - pc
    # h16 is its own inverse: h16(h) = the Xbox bytes; a contradiction = the u32 conversion of them is on the PC side
    contra = [h for h in left.elements() if u32(h16(h)) != h and pc[u32(h16(h))]]
    oth = sum(1 for a in other if pc[u32(xd[a:a + 8])])
    xs10 = skip_offsets(xs, 'be'); ps10 = skip_offsets(ps, 'le')
    x10 = collections.Counter(xd[a + 0x10:a + 0x14][::-1] for a in xa if a + 0x10 not in xs10)
    p10 = collections.Counter(pd[a + 0x10:a + 0x14] for a in pa if a + 0x10 not in ps10)
    txt = ('headers: Xbox %d transitions (+6 = 0), %d identical on PC after the u16 x4 conversion, Xbox-only %d (%d of '
           'them u32 on PC = contradictions; the rest re-authored values: %s); blocks with +6 != 0: %d (u32 on PC: %d); '
           '+0x10 words (not relocated): Xbox %d, identical on PC after the u32 conversion %d (Xbox-only %d)' % (
               len(xa), common, sum(left.values()), len(contra),
               ', '.join('{%d,%d,%d,%d}' % struct.unpack('<4H', h) for h in list(left.elements())[:4]) or '-',
               len(other), oth, sum(x10.values()), sum((x10 & p10).values()), sum((x10 - p10).values())))
    return txt, len(contra) + sum((x10 - p10).values())


def kinds_note(kl):
    """one line on the transitions with kinds: how many, and how far the kind list lies before the conditions"""
    dist = collections.Counter(c0 - k0 for a, nk, k0, c0 in kl)
    return '%d transitions with kinds (conditions read at +0xc; +0xc - +8: %s)' % (
        len(kl), ', '.join('%+#x x%d' % (x, n) for x, n in sorted(dist.items())) or '-')


def recs(d, f, ls):
    """[(offset, key, id, value, f6, f7)] of all listed records (each offset once)"""
    seen = {}
    for c0, n in ls.items():
        for j in range(n):
            o = c0 + 8 * j
            if o + 8 > len(d) or o in seen: continue
            k, i, v = struct.unpack_from(f + '3H', d, o)
            seen[o] = (o, k, i, v, d[o + 6], d[o + 7])
    return [seen[o] for o in sorted(seen)]


def main(argv):
    out_path = None; nlist = 40
    if '--out' in argv: k = argv.index('--out'); out_path = argv[k + 1]; del argv[k:k + 2]
    if '--list' in argv: k = argv.index('--list'); nlist = int(argv[k + 1]); del argv[k:k + 2]
    # 1. proof on the base pair
    _, xs = load(argv[0], 'be', int(argv[2])); _, ps = load(argv[1], 'le', int(argv[3]))
    xk, pk = [], []
    xl, xn = lists(xs, 'be', xk); pl, pn = lists(ps, 'le', pk)
    xr = recs(bytes(xs.data), '>', xl); pr = recs(bytes(ps.data), '<', pl)
    xc = collections.Counter(r[1:] for r in xr); pc = collections.Counter(r[1:] for r in pr)
    common = sum((xc & pc).values())
    print('reference: Xbox %d transitions / %d lists / %d records, PC %d / %d / %d; %d identical after the '
          'u16/u16/u16/u8/u8 conversion (Xbox-only %d, PC-only %d)' % (xn, len(xl), len(xr), pn, len(pl), len(pr),
                                                                       common, len(xr) - common, len(pr) - common))
    print('reference: Xbox %s; PC %s' % (kinds_note(xk), kinds_note(pk)))
    if len(xr) - common: raise SystemExit('proof failed: %d Xbox records without a PC twin' % (len(xr) - common))
    odd = collections.Counter(r[1:3] for r in xr if r[1] not in (r[2], 1000) and r[1] != r[2] - r[2] % 100)
    print('reference: records whose key is not the id / 1000 / the id rounded to 100: %d (e.g. %s)' % (
        sum(odd.values()), ', '.join('{%d,%d}x%d' % (a, b, n) for (a, b), n in odd.most_common(8))))
    htxt, hbad = head_proof(xs, ps)
    print('reference: transition %s' % htxt)
    if hbad: raise SystemExit('proof failed: %d transition header words contradict the u16 x4 / u32 layout' % hbad)
    # 2. target
    XD, xs2 = load(argv[4], 'be', int(argv[6])); PD, ps2 = load(argv[5], 'le', int(argv[6]))
    xd, pdat = bytes(xs2.data), bytearray(ps2.data)
    if len(xd) != len(pdat): raise SystemExit('sizes differ: 0x%x / 0x%x - not the same layout' % (len(xd), len(pdat)))
    xk2 = []
    xl2, xn2 = lists(xs2, 'be', xk2); pl2, pn2 = lists(ps2, 'le')
    print('target: Xbox %s' % kinds_note(xk2))
    if set(xl2) != set(pl2):
        print('WARNING: list offsets differ Xbox %d / PC %d (only the Xbox walk is used)' % (len(xl2), len(pl2)))
    rr = recs(xd, '>', xl2)
    wrong = []
    for o, k, i, v, f6, f7 in rr:
        want = struct.pack('<3H', k, i, v) + bytes((f6, f7))
        if bytes(pdat[o:o + 8]) != want:
            got = struct.unpack_from('<3H', pdat, o) + (pdat[o + 6],)
            wrong.append((o, k, i, v, f6, got))
            pdat[o:o + 8] = want
    byid = collections.Counter((w[1], w[2]) for w in wrong)
    print('target: %d transitions, %d lists, %d records; %d wrong in the PC file' % (xn2, len(xl2), len(rr), len(wrong)))
    print('  wrong by {key,id}: ' + ', '.join('{%d,%d}:%d' % (a, b, n) for (a, b), n in sorted(byid.items())))
    for o, k, i, v, f6, got in wrong[:nlist]:
        print('  +0x%05x  {%d, %d, %d%s}  PC had {%d, %d, %d%s}' % (o, k, i, v, ',NOT' if f6 & 1 else '', got[0], got[1],
                                                                   got[2], ',NOT' if got[3] & 1 else ''))
    # transition headers (after the records: no record lies in a header block)
    hw = head_wants(xs2, skip_offsets(ps2, 'le'))
    hwrong = collections.Counter(); hlist = []
    for o, f, b, y in hw:
        got = bytes(pdat[o:o + 4])
        if got == y: continue
        kind = '+%x %s' % (f, 'u32 swapped' if got == b[::-1] else ('raw' if got == b else 'other'))
        hwrong[kind] += 1
        if len(hlist) < nlist: hlist.append('  +0x%05x  Xbox %s  want %s  PC had %s (%s)' % (o, b.hex(), y.hex(), got.hex(), kind))
        pdat[o:o + 4] = y
    ntr = sum(1 for a in blocks(xs2, 'be') if not struct.unpack_from('>H', xd, a + 6)[0])
    print('target: %d transitions (+6 = 0), %d header words (+0 / +4 / +0x10 not relocated); %d header words wrong in the '
          'PC file (%s)' % (ntr, len(hw), sum(hwrong.values()), ', '.join('%s %d' % kv for kv in sorted(hwrong.items())) or '-'))
    for l in hlist: print(l)
    if out_path:
        ps2.data = bytes(pdat)
        raw = PD.write('le')
        if open(argv[5], 'rb').read(4) == b'CDRM': raw = DW.cdrm_encode(raw, 'le')
        open(out_path, 'wb').write(raw)
        chk = DW.read(open(out_path, 'rb').read(), 'le')
        assert len(chk.sections) == len(PD.sections)
        c2 = [q for q in chk.sections if q.id == int(argv[6]) and q.type == 7][0]
        assert bytes(c2.data) == bytes(pdat)
        print('written %s (%d bytes, read back ok)' % (out_path, len(raw)))


if __name__ == '__main__':
    main(sys.argv[1:])
