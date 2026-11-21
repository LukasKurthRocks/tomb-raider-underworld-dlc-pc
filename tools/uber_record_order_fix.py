"""Byte order of two uber record fields in converted DLC object DRMs, checked / fixed against the decoded Xbox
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
A word is only rewritten when the PC word is a byte permutation of the Xbox word (so a remapped id or a changed value
is never touched) and the PC / Xbox sections have the same size.

Found 2026-11-21 (DLC 1 dragon puzzle, workspace docs Befund-DLC1-Test2011-2111.md): the installed
dlc1_uo_dragon_slider.drm DTP 20457 breaks R1 once (+0x8e0, plate-1 rail), R2 twice (+0xd14 / +0xd24, the lock
ranges of links 0 and 6) and R3 once (+0xd54, link 9 Locked -> move: the "all three tiles solved" check); the B138
kit file follows R1 / R2 but breaks R3 the same way.

Usage (from the repository root):
  ../bin/pyt -t 3600 tools/uber_record_order_fix.py PC_TREE [--pack ack10.000,ack11.000] [--names a.drm,b.drm]
        [--out OUT_TREE] [--verbose]
  without --out: report only; with --out: every DRM with a rewritten word is written to OUT_TREE/<name>.drm and
  checked again (0 wrong expected)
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


def check_section(pc, xb):
    """[(offset, rule, pc bytes, wanted bytes)] for one DTP pair (PC Section, Xbox section dict)"""
    a = bytes(pc.data); b = bytes(xb['data'])
    if len(a) != len(b): return []
    A = uber_records(a, pc.reloc, 'le'); B = uber_records(b, xb['reloc'], 'be')
    if [x[:2] for x in A] != [x[:2] for x in B]: return []
    res = {}
    for (kind, w, t), (_, _, tx) in zip(A, B):
        if t != tx or t + 0x10 > len(a): continue
        if (kind in (9, 12, 13) and w == 1 and b[t + 1:t + 4] == b'\0\0\0' and b[t] != 0x0b
                and b[t + 0xe:t + 0x10] == b'\0\0' and b[t + 0xc] < 0x40 and b[t + 0xd] < 0x40):
            # type 0x0b records carry a float at +0xc (u32-swapped in the base game) - only small u8 pairs here
            o = t + 0xc; want = b[o:o + 4]; rule = 'R1'
        elif kind == 20 and w == 3:
            o = t + 4; want = b[o:o + 4][::-1]; rule = 'R2'
        else:
            continue
        have = a[o:o + 4]
        if have != want and sorted(have) == sorted(want): res[o] = (o, rule, have, want)
    RA = objcheck_records(a, pc.reloc, 'le'); RB = objcheck_records(b, xb['reloc'], 'be')
    if RA == RB:
        for rec in RA:
            o = rec + 4; want = b[o:o + 4][::-1]; have = a[o:o + 4]
            if have != want and sorted(have) == sorted(want): res[o] = (o, 'R3', have, want)
    return [res[o] for o in sorted(res)]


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


def main(argv):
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
