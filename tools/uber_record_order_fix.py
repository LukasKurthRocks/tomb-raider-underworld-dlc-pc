"""Byte order of uber record fields in converted DLC object DRMs, checked / fixed against the decoded Xbox
original (work/generic/dlc_drms.pkl). Read-only unless --out is given; never writes into the input tree.

Rules, both proven on the base game's own Xbox -> PC pairs (207 objects with an uber block,
work/dlc1_2111/base_joint_bytes.py, 2026-11-21):
  R1 joint record (argument 1 of uber action 9 / 12 / 13, record type word an integer): bytes +0xc / +0xd are two
     u8 indices that the joint builder 0x4d8000 reads with movzx (+0xc = entry of the object's model list, +0xd = a
     0x30-byte bone record of that model) - the PC keeps the Xbox bytes (94 records kept, 0 swapped). Only records
     whose +0xc / +0xd are small indices (< 0x40) and +0xe / +0xf zero; type 0x0b records hold a float there.
  R2 joint-range record (argument 3 of uber action 20): word +4 is a u32 (type 0 / 2: float minimum; type 7: an
     integer) - the PC has it byte-reversed (90 records reversed, 0 kept).
  R3 object-check record (argument of a condition-9 transition, engine 0x4d1360 {+4 count, +8 entries of 12 B}):
     the count is a u32 - the PC has it byte-reversed (129 records reversed, 0 kept;
     work/dlc1_2111/objcheck_counts.py base). A kept Xbox count 3 reads 50331648 on the PC: the check walks past the
     real entries into a kind-0 entry and is never true.
Rules added 2026-11-28 (DLC 1 dragon puzzle, workspace docs Befund-Drachen-Platten-2811.md); the PC keeps the Xbox
bytes in all three:
  R4 joint record of data type 7 (runtime type 10, map 0x4d1040): +0x5c is a u8 mask - bits 0-2 limits of axes 0-2
     on, bits 3-5 motors on (0x4d24c0 movzx byte [rec+0x5c] -> 0x4d9f50, 0x4d2550 -> 0x4da0c0). No informative base
     sample; proven by the code. Only when the Xbox word holds one byte (+0x5d..+0x5f zero).
  R5 limit record (argument 2 of uber action 12 / 13): u8 axis mask - type 7 at +0x1c (0x4d2960 movzx [rec+0x1c],
     base 14 kept / 0 changed), type 0 / 2 at +0xc (base 113 / 75 kept, 0 changed).
  R6 node transition (0x38 B) +0x34: base 1070 kept / 0 changed over all 16 conditions seen (114 of them condition 9).
Rule added 2026-11-29 (D6, DLC 2 machine column, workspace docs Befund-Werkzeuge-D5-D9-2911.md):
  R7 node transition (0x38 B) +0x10: the PC keeps the Xbox bytes. Base: every one of the 1146 transitions of the 207
     objects holds Xbox 01 00 00 00 there and the PC the same bytes (selftest 1145 informative ok / 0 changed, 230 of
     them condition 16). No reader of +0x10 in the uber code (tools/reader_width.py: node transition arrays and the
     running transition uber +0x80 in 0x4d0000-0x4da000 / 0x6d0000-0x6e0000 read +0x4, +0x18 .. +0x34 only) - the
     meaning is open; the rule comes from the data. DLC: dlc2_uo_machine_column DTP 25548 +0x11e0 (condition 16)
     had 00 00 00 01.
Rule added 2026-12-01 (T2b, DLC 2 machine column, workspace docs Befund-Saeule-Maschinenraum-0112.md):
  R8 object command table (uber block +0x10 count, +0x14 entries 12 B {+0 word, +4 record count, +8 records},
     records 12 B {link index, message kind, value}; X vf+4 0x4d77a0 -> 0x4d7680): every word is a u32 - the PC has
     it byte-reversed (base: 1214 informative words ok, 0 kept / other). Walked on the Xbox section (its counts), the
     PC section paired only when its relocations give the same pointer slots / targets. DLC: dlc2_uo_machine_column
     DTP 25548 had 5 wrong words: entry 2 record 2 value 00 00 02 00 (u16 pair) -> command 0x20000 never reached link
     2 (stuck in idle_two after the third switch), entry 5 record 1 kept in Xbox order (link 0x01000000: skipped by
     the bounds check 0x4d77e1) and record 2 value 00 00 00 05.
A word is only rewritten when the PC word is a byte permutation of the Xbox word (so a remapped id or a changed value
is never touched) and the PC / Xbox sections have the same size.
  --selftest applies all rules to the real PC bytes of the base game's uber DTPs (Xbox -> PC pairs, read from the
  game archives via tools/puzzle_switch_scan.Source) and must change 0 words.

Found 2026-11-21 (DLC 1 dragon puzzle, workspace docs Befund-DLC1-Test2011-2111.md): the installed
dlc1_uo_dragon_slider.drm DTP 20457 breaks R1 once (+0x8e0, plate-1 rail), R2 twice (+0xd14 / +0xd24, the lock
ranges of links 0 and 6) and R3 once (+0xd54, link 9 Locked -> move: the "all three tiles solved" check); the B138
kit file follows R1 / R2 but breaks R3 the same way.

Usage (from the repository root):
  ../bin/pyt -t 3600 tools/uber_record_order_fix.py PC_TREE [--pack ack10.000,ack11.000] [--names a.drm,b.drm]
        [--out OUT_TREE] [--verbose]
  ../bin/pyt -t 3600 tools/uber_record_order_fix.py --selftest
  without --out: report only; with --out: every DRM with a rewritten word is written to OUT_TREE/<name>.drm and
  checked again (0 wrong expected)
  Pipeline (2026-11-29): step `uberorder` of tools/dlc_struct_fixes.py (fix_drm / proven), run by
  tools/dlc_fixes_build.py after the converter fault steps and gated by dlc_struct_fixes.py check.
Exit code: 0 = no wrong word (report) / all written files clean (fix), 1 = wrong words found (report) or a written
file still wrong, 2 = usage error.
"""
import sys, os, struct, pickle
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import drm_write as DW
import drm_reloc as R

PKL = os.path.join(HERE, '..', 'work', 'generic', 'dlc_drms.pkl')
UBER_MAGIC = (0x8080b00b, 0xb00b8080)
RULES = ('R1', 'R2', 'R3', 'R4', 'R5', 'R6', 'R7', 'R8')


def uber_records(data, reloc, e):
    """[(kind, arg index, record offset)] of every action argument pointer of the uber block (DTP +0xc8)"""
    E = '>' if e == 'be' else '<'
    d = bytes(data); it = dict(R.parse(bytes(reloc), e).internal)
    u = lambda o: struct.unpack_from(E + 'I', d, o)[0] if 0 <= o <= len(d) - 4 else None
    U = it.get(0xc8)
    if U is None or u(U + 4) not in UBER_MAGIC: return []
    nd = u(U + 8) or 0; D0 = it.get(U + 0xc)
    if D0 is None: return []
    out = []
    for m in range(min(nd, 64)):
        D = D0 + 0x54 * m
        nb0 = it.get(D + 8)
        if nb0 is None: continue
        for q in range(min(u(D + 4) or 0, 64)):
            nb = nb0 + 28 * q
            ac = it.get(nb + 0x18)
            if ac is None: continue
            for j in range(min(u(nb + 0x14) or 0, 64)):
                a = ac + 0x10 * j
                kind = u(a)
                for w in range(1, 4):
                    t = it.get(a + 4 * w)
                    if t is not None: out.append((kind, w, t))
    return out


def objcheck_records(data, reloc, e):
    """[record offset] of every object-check transition (condition 9, argument pointer +0x1c)"""
    E = '>' if e == 'be' else '<'
    d = bytes(data); it = dict(R.parse(bytes(reloc), e).internal)
    u = lambda o: struct.unpack_from(E + 'I', d, o)[0] if 0 <= o <= len(d) - 4 else None
    U = it.get(0xc8)
    if U is None or u(U + 4) not in UBER_MAGIC: return []
    nd = u(U + 8) or 0; D0 = it.get(U + 0xc)
    if D0 is None: return []
    out = []
    for m in range(min(nd, 64)):
        D = D0 + 0x54 * m; nb0 = it.get(D + 8)
        if nb0 is None: continue
        for q in range(min(u(D + 4) or 0, 64)):
            nb = nb0 + 28 * q; ta = it.get(nb + 0x10)
            for j in range(min(u(nb + 0xc) or 0, 64)):
                tt = it.get(ta + 4 * j) if ta is not None else None
                if tt is None or u(tt + 0x18) != 9: continue
                rec = it.get(tt + 0x1c)
                if rec is not None and rec + 8 <= len(d): out.append(rec)
    return out


def transition_records(data, reloc, e):
    """[transition record offset] of every node transition (node +0x10 pointer array, count node +0xc), 0x38 B each"""
    E = '>' if e == 'be' else '<'
    d = bytes(data); it = dict(R.parse(bytes(reloc), e).internal)
    u = lambda o: struct.unpack_from(E + 'I', d, o)[0] if 0 <= o <= len(d) - 4 else None
    U = it.get(0xc8)
    if U is None or u(U + 4) not in UBER_MAGIC: return []
    nd = u(U + 8) or 0; D0 = it.get(U + 0xc)
    if D0 is None: return []
    out = []
    for m in range(min(nd, 64)):
        D = D0 + 0x54 * m; nb0 = it.get(D + 8)
        if nb0 is None: continue
        for q in range(min(u(D + 4) or 0, 64)):
            nb = nb0 + 28 * q; ta = it.get(nb + 0x10)
            for j in range(min(u(nb + 0xc) or 0, 64)):
                tt = it.get(ta + 4 * j) if ta is not None else None
                if tt is not None and tt + 0x38 <= len(d): out.append(tt)
    return out


def cmdtable_words(data, reloc, e):
    """R8: offsets of the u32 words of the object command table (uber block +0x10 count, +0x14 entries 12 B {+0 word,
    +4 record count, +8 records}, records 12 B {link index, message kind, value}; engine 0x4d77a0 -> 0x4d7680) and the
    pointer slots it walked ({slot: target}: uber block +0xc8, table +0x14, entry +8). Walked on the Xbox section (its
    counts are the authority); the PC section is paired when its relocations give the same slots / targets.
    ([], {}) when the DTP has no uber block or the table cannot be walked"""
    E = '>' if e == 'be' else '<'
    d = bytes(data); it = dict(R.parse(bytes(reloc), e).internal)
    u = lambda o: struct.unpack_from(E + 'I', d, o)[0] if 0 <= o <= len(d) - 4 else None
    U = it.get(0xc8)
    if U is None or u(U + 4) not in UBER_MAGIC or U + 0x18 > len(d): return [], {}
    cnt = u(U + 0x10); lst = it.get(U + 0x14)
    if not cnt or cnt > 64 or lst is None: return [], {}
    words = [U + 0x10]; ptrs = {0xc8: U, U + 0x14: lst}
    for c in range(cnt):
        eo = lst + 12 * c
        if eo + 12 > len(d): return [], {}
        rn = u(eo + 4); r = it.get(eo + 8)
        if rn > 32 or (rn and (r is None or r + 12 * rn > len(d))): return [], {}
        words += [eo, eo + 4]
        if r is not None: ptrs[eo + 8] = r
        for j in range(rn):
            words += [r + 12 * j, r + 12 * j + 4, r + 12 * j + 8]
    return words, ptrs


def _u8_word(b, o):
    """Xbox word at o holds one u8 (bytes 1..3 zero)"""
    return o + 4 <= len(b) and b[o + 1:o + 4] == b'\0\0\0'


def check_section(pc, xb, stats=None):
    """[(offset, rule, pc bytes, wanted bytes)] for one DTP pair (PC Section, Xbox section dict).
    stats (optional Counter): per (rule, 'ok' | 'wrong' | 'other') every word a rule covers - ok = PC already as the
    rule says, wrong = byte permutation of the wanted word (rewritten), other = not a permutation (left alone)"""
    a = bytes(pc.data); b = bytes(xb['data'])
    if len(a) != len(b): return []
    A = uber_records(a, pc.reloc, 'le'); B = uber_records(b, xb['reloc'], 'be')
    if [x[:2] for x in A] != [x[:2] for x in B]: return []
    res = {}; cand = {}
    for (kind, w, t), (_, _, tx) in zip(A, B):
        if t != tx or t + 0x10 > len(a): continue
        typed = b[t + 1:t + 4] == b'\0\0\0'          # record type = u8 at +0, bytes 1..3 zero
        if (kind in (9, 12, 13) and w == 1 and typed and b[t] != 0x0b
                and b[t + 0xe:t + 0x10] == b'\0\0' and b[t + 0xc] < 0x40 and b[t + 0xd] < 0x40):
            # type 0x0b records carry a float at +0xc (u32-swapped in the base game) - only small u8 pairs here
            cand[t + 0xc] = ('R1', b[t + 0xc:t + 0x10])
        if kind == 20 and w == 3:
            cand[t + 4] = ('R2', b[t + 4:t + 8][::-1])
        if ((kind in (9, 12, 13) and w == 1) or (kind == 20 and w == 2)) and typed and b[t] == 7 and _u8_word(b, t + 0x5c):
            # R4: joint record of data type 7 (runtime type 10): +0x5c = u8 mask, bits 0-2 limits on, 3-5 motors on
            cand[t + 0x5c] = ('R4', b[t + 0x5c:t + 0x60])
        if kind in (12, 13) and w == 2 and typed:
            # R5: limit record: u8 axis mask, type 7 at +0x1c (code 0x4d2960), type 0 / 2 at +0xc
            o = {7: 0x1c, 0: 0xc, 2: 0xc}.get(b[t])
            if o is not None and t + o + 4 <= len(b): cand[t + o] = ('R5', b[t + o:t + o + 4])
    RA = objcheck_records(a, pc.reloc, 'le'); RB = objcheck_records(b, xb['reloc'], 'be')
    if RA == RB:
        for rec in RA: cand[rec + 4] = ('R3', b[rec + 4:rec + 8][::-1])
    TA = transition_records(a, pc.reloc, 'le'); TB = transition_records(b, xb['reloc'], 'be')
    if TA == TB:
        for tt in TA: cand.setdefault(tt + 0x34, ('R6', b[tt + 0x34:tt + 0x38]))   # R6: transition +0x34 kept
        for tt in TA: cand.setdefault(tt + 0x10, ('R7', b[tt + 0x10:tt + 0x14]))   # R7: transition +0x10 kept
    CW, CP = cmdtable_words(b, xb['reloc'], 'be')
    if CW:
        ip = dict(R.parse(bytes(pc.reloc), 'le').internal)
        if all(ip.get(slot) == tgt for slot, tgt in CP.items()):
            for o in CW: cand.setdefault(o, ('R8', b[o:o + 4][::-1]))   # R8: command table words are u32
    for o, (rule, want) in cand.items():
        have = a[o:o + 4]
        if have == want: st = 'ok'
        elif sorted(have) == sorted(want): st = 'wrong'; res[o] = (o, rule, have, want)
        else: st = 'other'
        # informative only when the wanted word differs from its u32- and u16-swapped forms (zeros prove nothing)
        if stats is not None and want != want[::-1] and want != bytes(want[i] for i in (1, 0, 3, 2)):
            stats[rule, st] += 1
    return [res[o] for o in sorted(res)]


def selftest():
    """apply all rules on the REAL PC bytes of the base game's uber DTPs (Xbox -> PC pairs): must rewrite 0 words"""
    import collections, types
    import puzzle_switch_scan as PS
    pc = PS.Source('pc', None); xb = PS.Source('xbox', None)
    names = sorted(set(v for v in pc.names.values() if v)) if isinstance(pc.names, dict) else sorted(set(pc.names))
    def first_uber(secs, e):
        E = '>' if e == 'be' else '<'
        for s in secs or []:
            if s['type'] != 7 or not s.get('data'): continue
            d = bytes(s['data']); U = dict(R.parse(bytes(s['reloc']), e).internal).get(0xc8)
            if U is not None and U + 8 <= len(d) and struct.unpack_from(E + 'I', d, U + 4)[0] in UBER_MAGIC: return s
        return None
    stats = collections.Counter(); objs = 0; changed = 0
    for nm in names:
        a = first_uber(pc.drm(nm), 'le')
        if a is None: continue
        b = first_uber(xb.drm(nm), 'be')
        if b is None or len(a['data']) != len(b['data']): continue
        objs += 1
        hits = check_section(types.SimpleNamespace(data=a['data'], reloc=a['reloc']), b, stats)
        for o, rule, have, want in hits:
            print('  CHANGE %s DTP %d +%#06x %s: PC %s -> %s' % (nm, a['id'], o, rule, have.hex(), want.hex()))
        changed += len(hits)
    print('base objects with an uber block: %d' % objs)
    for rule in RULES:
        print('  %s informative words: ok %d, would rewrite %d, not a permutation %d' % (
            rule, stats[rule, 'ok'], stats[rule, 'wrong'], stats[rule, 'other']))
    print('selftest on real PC bytes of the base game: %d words would change' % changed)
    return changed == 0


def xbox_index(packs):
    C = pickle.load(open(PKL, 'rb'))
    base = lambda n: os.path.splitext(n.replace('\\', '/').split('/')[-1])[0].lower()
    idx = {}
    for key, v in C.items():
        if key[0] in packs and base(key[1]) not in idx: idx[base(key[1])] = v[1]
    return idx


def process(path, xsecs, verbose=False):
    """(drm object, raw was CDRM, [(sid, offset, rule, have, want)])"""
    raw = open(path, 'rb').read()
    D = DW.read(raw, 'le')
    xd = {}
    for s in xsecs:
        if s['type'] == 7 and s.get('data'): xd.setdefault(s['id'], s)
    hits = []
    for s in D.sections:
        if s.type != 7 or s.id not in xd: continue
        for o, rule, have, want in check_section(s, xd[s.id]):
            hits.append((s.id, o, rule, have, want))
    return D, raw[:4] == b'CDRM', hits


_PROVEN = None


def proven():
    """selftest once per process (pipeline step `uberorder` of tools/dlc_struct_fixes.py): (ok, lines)"""
    global _PROVEN
    if _PROVEN is None:
        import io, contextlib
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            ok = selftest()
        _PROVEN = (ok, [l for l in buf.getvalue().splitlines() if l.strip()])
    return _PROVEN


def fix_drm(XD, cur):
    """pipeline form (2026-11-29): XD = drm_write.read(Xbox raw, 'be'), cur = PC raw bytes ->
    (new raw or None, [(sid, offset, rule, have, want)]). Same rules and pairing as process() (first Xbox DTP of the
    id). Proof: the decoded DRM differs only in the planned words, headers / relocations / names identical, re-check
    0 (AssertionError otherwise - the caller leaves the DRM unchanged)."""
    xsecs = [{'type': s.type, 'id': s.id, 'data': bytes(s.data), 'reloc': bytes(s.reloc)} for s in XD.sections]
    xd = {}
    for s in xsecs:
        if s['type'] == 7 and s['data']: xd.setdefault(s['id'], s)
    D = DW.read(cur, 'le')
    hits = []; fix = {}
    for i, s in enumerate(D.sections):
        if s.type != 7 or s.id not in xd: continue
        for o, rule, have, want in check_section(s, xd[s.id]):
            hits.append((s.id, o, rule, have, want)); fix.setdefault(i, []).append((o, want))
    if not hits: return None, []
    for i, lst in fix.items():
        d = bytearray(D.sections[i].data)
        for o, want in lst: d[o:o + 4] = want
        D.sections[i].data = bytes(d)
    new = D.write('le')
    if cur[:4] == b'CDRM': new = DW.cdrm_encode(new, 'le')
    A = DW.read(cur, 'le'); B = DW.read(new, 'le')
    assert len(A.sections) == len(B.sections) and A.names == B.names, 'section list / names differ'
    want = set((i, o) for i, lst in fix.items() for o, _ in lst); n = 0
    for i, (a, b) in enumerate(zip(A.sections, B.sections)):
        assert (a.type, a.id, bytes(a.reloc), len(a.data)) == (b.type, b.id, bytes(b.reloc), len(b.data)), \
            'section %d header / relocations differ' % i
        for o in range(0, len(a.data) - 3, 4):
            if a.data[o:o + 4] != b.data[o:o + 4]:
                assert (i, o) in want, 'unplanned change section %d +0x%x' % (i, o); n += 1
    assert n == len(want), 'changed words %d != planned %d' % (n, len(want))
    assert not any(check_section(s, xd[s.id]) for s in B.sections if s.type == 7 and s.id in xd), 're-check: wrong left'
    return new, hits


def main(argv):
    if argv == ['--selftest']: return 0 if selftest() else 1
    packs = ['ack10.000', 'ack11.000']; names = None; out = None; verbose = '--verbose' in argv
    argv = [a for a in argv if a != '--verbose']
    if '--pack' in argv: k = argv.index('--pack'); packs = argv[k + 1].split(','); del argv[k:k + 2]
    if '--names' in argv: k = argv.index('--names'); names = set(argv[k + 1].lower().split(',')); del argv[k:k + 2]
    if '--out' in argv: k = argv.index('--out'); out = argv[k + 1]; del argv[k:k + 2]
    if len(argv) != 1 or not os.path.isdir(argv[0]):
        print(__doc__); return 2
    tree = argv[0]
    if out and os.path.abspath(out) == os.path.abspath(tree):
        print('--out must not be the input tree'); return 2
    idx = xbox_index(packs)
    files = sorted(f for f in os.listdir(tree) if f.lower().endswith('.drm'))
    wrong = 0; seen = 0; written = 0; still = 0
    for f in files:
        name = f[:-4].lower()
        if names and f.lower() not in names: continue
        if name not in idx: continue
        seen += 1
        try:
            D, cdrm, hits = process(os.path.join(tree, f), idx[name], verbose)
        except (OSError, ValueError, struct.error) as ex:
            print('%s: cannot read (%s)' % (f, ex)); continue
        for sid, o, rule, have, want in hits:
            print('%s DTP %d +%#06x %s: PC %s -> %s' % (f, sid, o, rule, have.hex(), want.hex()))
        wrong += len(hits)
        if out and hits:
            fix = {}
            for sid, o, rule, have, want in hits: fix.setdefault(sid, []).append((o, want))
            for s in D.sections:
                if s.type == 7 and s.id in fix:
                    d = bytearray(s.data)
                    for o, want in fix[s.id]: d[o:o + 4] = want
                    s.data = bytes(d)
            new = D.write('le')
            if cdrm: new = DW.cdrm_encode(new, 'le')
            os.makedirs(out, exist_ok=True)
            q = os.path.join(out, f)
            open(q, 'wb').write(new)
            written += 1
            _, _, again = process(q, idx[name])
            still += len(again)
            print('  written %s (%d bytes), check again: %d wrong' % (q, len(new), len(again)))
    print('DRMs with an Xbox original: %d, wrong words: %d%s' % (
        seen, wrong, (', files written: %d, still wrong: %d' % (written, still)) if out else ''))
    if out: return 1 if still else 0
    return 1 if wrong else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
