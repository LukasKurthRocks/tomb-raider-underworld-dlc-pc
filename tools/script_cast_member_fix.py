"""Member offsets of cast-then-access code in converted DLC scripts (2026-12-01, workspace docs
Befund-Absturz-Maschinenraum-0112.md; crash tru+0x3b35de in the DLC 2 machine room).

Fault: a DLC script class whose super chain grew on the PC is re-laid by dlc_generic.script_rebase (root size, own
member offsets, sfi, and the member operands of its OWN code: ops 0x0c / 0x0f / 0x10). Code of OTHER scripts that
reaches a member of such a class through a cast keeps the Xbox offset:

    op7e <script T>      cast the object on the stack to class T
    op13 / op14 / op15 X load / address member X of that object ([[obj]+0xc] + X)

In dlc2_machine_room the switch class 25894 (base 16787 -> PC 12424: Xbox 108 B, PC 120 B) has its stickybool at
Xbox +108, PC +120; the room script reads it with `op7e 25894; op14 0x6c; op65 stickybool get` -> the native
0x7b6220 / sticky getter 0x7b35a0 takes the 'animation' member of the PC base class as a sticky (store pointer +8,
index +0xc) -> access violation.

Rule: X is the offset of one member of T's class chain (level = T, its super, ...; index in that class's member
list). X_pc = the offset of the member with the same level and index in T's PC class chain (same chain length and the
same member count at that level, else the word is not touched and reported). The PC chain of a DLC target is its
copy in the same PC DRM, then its supers in that DRM, then the PC base store (resident / base-game scripts).
Only words whose PC operand is still the Xbox operand are changed; a PC operand that is neither is NOT PAIRED.

Base proof (`--selftest`): every op7e T + op13/14/15 X of the base Xbox / PC script pairs (generic_store, same
length): the PC operand must equal the rule's offset. Exit 0 only when 0 are wrong and at least one pair moves.

Usage (from the repository root):
  ../bin/pyt -t 1800 tools/script_cast_member_fix.py --selftest
  ../bin/pyt -t 1800 tools/script_cast_member_fix.py check PC.drm [PC.drm ...]        exit 1 when a word is wrong
  ../bin/pyt -t 1800 tools/script_cast_member_fix.py fix OUTDIR PC.drm [PC.drm ...]   repaired copies into OUTDIR
  The Xbox original of each file is found by its name (convert_dlc.raw_dlc; set TRUDLC_PACK_FIRST=pack11 for DLC 2).
"""
import sys, os, struct, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import drm_write as DW, drm_reloc as R

CAST = 0x7e
MEMBER_OPS = (0x13, 0x14, 0x15)
_ST = None


def store():
    global _ST
    if _ST is None:
        import generic_store, dlc_generic as DG
        st = generic_store.load()
        _ST = (st, DG.DlcIds(st, None))
    return _ST


def layout(d, rl, e):
    """(super script id or None, [(own member offset, name Symbol)]) of one script section"""
    E = '>' if e == 'be' else '<'
    if len(d) < 0x30: return None, []
    rel = R.parse(rl, e)
    it = dict(rel.internal); ids = rel.id_offsets()
    sup = struct.unpack_from(E + 'I', d, 0x18)[0] if ids.get(0x18) == 8 else None
    mem = []
    t = it.get(0x2c)
    if t is not None and t >= 4:
        for k in range(struct.unpack_from(E + 'I', d, t - 4)[0]):
            a = t + 20 * k
            if a + 20 > len(d): break
            mem.append(struct.unpack_from(E + 'HH', d, a + 12))
    return sup, mem


def chain(sid, getters, e, limit=32):
    """[[(own member offset, name Symbol)] per level, T first]; None when a level cannot be found"""
    out = []; seen = set()
    while sid and sid not in seen and len(out) < limit:
        seen.add(sid)
        q = None
        for g in getters:
            q = g(sid)
            if q is not None: break
        if q is None: return None
        sup, mem = layout(q[0], q[1], e)
        out.append(mem)
        sid = sup
    return out


def map_member(xc, pc, xo, sym):
    """PC offset of the member at Xbox offset xo: same level, same index when the level has the same member count on
    both platforms, else the one PC member of that level whose name Symbol = sym(Xbox name Symbol) (classes
    re-authored on the PC). None = not provable (no exact member, other chain shape, name not unique)"""
    if xc is None or pc is None or len(xc) != len(pc): return None
    for lv, mem in enumerate(xc):
        offs = [m[0] for m in mem]
        if xo not in offs: continue
        k = offs.index(xo)
        if len(pc[lv]) == len(mem): return pc[lv][k][0]
        want = sym(mem[k][1])
        hit = [m[0] for m in pc[lv] if m[1] == want]
        return hit[0] if len(hit) == 1 else None
    return None


def casts(xd, rel):
    """[(offset of the member op, Xbox cast target id, member op, Xbox operand)] of one big-endian script"""
    import script_conv as S
    W = S.walk(xd, rel)
    ids = rel.id_offsets()
    out = []
    for o, lab in W.lab.items():
        if lab[:2] != ('code.op', CAST) or o + 12 > len(xd): continue
        a = o + 4
        if ids.get(a) != 8: continue                      # cast target = an id reference to a script
        t = struct.unpack_from('>I', xd, a)[0]
        w = struct.unpack_from('>I', xd, o + 8)[0]
        if W.lab.get(o + 8, ('',))[:1] != ('code.op',) or (w >> 24) not in MEMBER_OPS: continue
        out.append((o + 8, t, w >> 24, w & 0xffffff))
    return out


def _sec(stmap, t):
    def g(sid):
        q = stmap.get((t, sid))
        return None if q is None else (q['data'], q['reloc'])
    return g


def selftest():
    st, ids = store()
    xg, pg = _sec(st['xb_store'], 8), _sec(st['pc_store'], 8)
    c = collections.Counter(); bad = []
    for (t, x), xb in st['xb_store'].items():
        if t != 8 or len(xb['data']) < 0x54: continue
        pc = st['pc_store'].get((8, ids.base[8].get(x)))
        if pc is None or len(pc['data']) != len(xb['data']): continue
        rel = R.parse(xb['reloc'], 'be')
        for o, tx, op, xo in casts(xb['data'], rel):
            tp = ids.base[8].get(tx)
            want = map_member(chain(tx, [xg], 'be'), chain(tp, [pg], 'le') if tp is not None else None, xo, ids.sym)
            if want is None: c['unprovable'] += 1; continue
            pw = struct.unpack_from('<I', pc['data'], o)[0]
            if pw >> 24 != op: c['op_differs'] += 1; continue
            c['pairs'] += 1
            if want != xo: c['moved'] += 1
            if (pw & 0xffffff) == want: c['ok'] += 1
            else:
                c['wrong'] += 1; bad.append((x, o, tx, xo, pw & 0xffffff, want))
    ok = c['wrong'] == 0 and c['moved'] > 0
    lines = ['cast member base proof: %s' % dict(sorted(c.items()))]
    lines += ['  WRONG script %d +0x%x cast %d Xbox %d PC %d rule %d' % b for b in bad[:20]]
    return ok, lines


_PROVEN = None


def proven():
    global _PROVEN
    if _PROVEN is None: _PROVEN = selftest()
    return _PROVEN


def fix_drm(XD, cur):
    """(new DRM object or None, changes, unexpected); XD = the Xbox original (drm_write.Drm, big endian), cur = PC bytes.
    changes / unexpected: (PC script id, offset, cast target, Xbox operand, PC operand, rule operand)"""
    st, ids = store()
    PD = DW.read(cur, 'le'); ids.local = {}
    xloc = {s.id: (s.data, s.reloc) for s in XD.sections if s.type == 8}
    ploc = {s.id: (s.data, s.reloc) for s in PD.sections if s.type == 8}
    xg = [xloc.get, _sec(st['xb_store'], 8)]
    pg = [ploc.get, _sec(st['pc_store'], 8)]
    pool = collections.defaultdict(list)
    for o in PD.sections: pool[o.type, o.id].append(o)
    changes, unexpected = [], []
    for s in XD.sections:
        if s.type != 8 or len(s.data) < 0x54: continue
        lst = pool.get((8, ids(8, s.id)))
        if not lst: continue
        o = lst.pop(0)
        if len(o.data) != len(s.data): continue
        hits = casts(s.data, R.parse(s.reloc, 'be'))
        if not hits: continue
        b = bytearray(o.data)
        for off, tx, op, xo in hits:
            want = map_member(chain(tx, xg, 'be'), chain(ids(8, tx), pg, 'le'), xo, ids.sym)
            if want is None: continue
            pw = struct.unpack_from('<I', b, off)[0]
            if pw >> 24 != op: unexpected.append((o.id, off, tx, xo, pw, want)); continue
            got = pw & 0xffffff
            if got == want: continue
            if got != xo: unexpected.append((o.id, off, tx, xo, got, want)); continue
            struct.pack_into('<I', b, off, (op << 24) | (want & 0xffffff))
            changes.append((o.id, off, tx, xo, got, want))
        if bytes(b) != o.data: o.data = bytes(b)
    return (PD if changes else None), changes, unexpected


def _xbox(path):
    from convert_dlc import raw_dlc
    from drm import cdrm_decode
    raw, _ = raw_dlc(os.path.basename(path))
    if raw is None: return None
    return DW.read(cdrm_decode(raw, 'be'), 'be')


def main(argv):
    if not argv: print(__doc__); return 2
    if argv[0] == '--selftest':
        ok, lines = selftest()
        print('\n'.join(lines)); print('selftest', 'OK' if ok else 'FAILED')
        return 0 if ok else 1
    mode = argv[0]
    if mode == 'fix':
        out_dir, files = argv[1], argv[2:]
    elif mode == 'check':
        out_dir, files = None, argv[1:]
    else:
        print(__doc__); return 2
    ok, lines = proven()
    print(lines[0])
    if not ok: print('\n'.join(lines)); print('base proof FAILED - nothing checked'); return 1
    total = wrong = 0
    for p in files:
        XD = _xbox(p)
        if XD is None: print('%s: no Xbox original - skipped' % p); continue
        cur = open(p, 'rb').read()
        new, changes, unexpected = fix_drm(XD, cur)
        total += 1
        for c in changes:
            print('  %s script %d +0x%x cast %d Xbox %d PC %d -> %d' % ((os.path.basename(p),) + c))
        for u in unexpected:
            print('  %s NOT PAIRED script %d +0x%x cast %d Xbox %d PC %d rule %d' % ((os.path.basename(p),) + u))
        print('%s: %d words wrong, %d not paired' % (os.path.basename(p), len(changes), len(unexpected)))
        wrong += len(changes) + len(unexpected)
        if out_dir and new is not None:
            data = new.write('le')
            if cur[:4] == b'CDRM': data = DW.cdrm_encode(data, 'le')
            q = os.path.join(out_dir, os.path.basename(p))
            if os.path.abspath(q) == os.path.abspath(p): print('refusing to overwrite the source'); return 1
            os.makedirs(out_dir, exist_ok=True)
            open(q, 'wb').write(data)
            print('  written %s' % q)
    print('files %d, words wrong or not paired %d' % (total, wrong))
    return 1 if (mode == 'check' and wrong) else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
