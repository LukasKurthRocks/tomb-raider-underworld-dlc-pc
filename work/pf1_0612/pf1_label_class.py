"""PF1 (2026-12-06): which conversion class the DLC script converter (tools/script_learn.convert, used by
dlc_generic for every type-8 section on route 'convert') picks for the init words of one member of an Xbox script,
and at which label level of the learned table (work/script/script_table.pkl) it was decided; read-only.

Usage (from the repository root):
  ../bin/pyt -t 110 work/pf1_0612/pf1_label_class.py XBOX.drm SCRIPT_ID MEMBER_INDEX[,MEMBER_INDEX...] [--pc PC.drm]
  --pc: also print the word of the converted PC file and whether class(Xbox word) reproduces it
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW, drm_reloc as R, script_conv as SC, script_learn as SL, dlc_generic as DG
import script_init_from_pc as SI


def decided(T, lab):
    """the first prefix of lab with more than one entry (Table._compute), its counter"""
    for p in SL.prefixes(lab):
        c = T.v.get(p)
        if c and len(c) > 1: return p, c
    return None, None


def main(argv):
    pc = None
    if '--pc' in argv: k = argv.index('--pc'); pc = argv[k + 1]; del argv[k:k + 2]
    D = DW.read(open(argv[0], 'rb').read(), 'be'); sid = int(argv[1])
    s = next(x for x in D.sections if x.type == 8 and x.id == sid)
    rel = R.parse(s.reloc, 'be'); W = SC.walk(s.data, rel); it = dict(rel.internal)
    T = SL.table(); ids = DG.DlcIds(); paths = SL.path_words(s.data, W)
    pd = None
    if pc:
        P = DW.read(open(pc, 'rb').read(), 'le'); pd = next(x for x in P.sections if x.type == 8 and x.id == sid).data
    arr = next((t, n) for nm, t, n, sz in W.arrays if nm == 'members' and sz == 20)
    for k in (int(x) for x in argv[2].split(',')):
        a = arr[0] + 20 * k
        tag, ut = struct.unpack_from('>IH', s.data, a); name = struct.unpack_from('>H', s.data, a + 14)[0]
        ia = it.get(a + 16)
        print('m%d name %d userType %d init %s' % (k, name, ut, hex(ia) if ia else None))
        if ia is None: continue
        bad = 0
        for path, o in SI.leaves(W, it, ia):
            xw = s.data[o:o + 4]; lab = W.lab.get(o)
            if xw == b'\0\0\0\0': continue
            full = lab + ('~' + SL._shape(xw),)
            c = 'id16ab:100 (path word)' if o in paths else T.best(full)
            out = SL.apply_word(xw, c.split()[0], ids)
            p, cnt = decided(T, full)
            lvl = 'full label' if p == full else ('label without shape' if p == lab else 'prefix %s' % (p,))
            top = ', '.join('%s %d' % kv for kv in sorted(((kk, vv) for kk, vv in (cnt or {}).items() if kk != '#'),
                                                          key=lambda kv: -kv[1])[:3])
            line = '  %-10s +%#06x Xbox %08x -> class %-11s -> %08x | decided at %s (%s)' % (
                str(path), o, struct.unpack('>I', xw)[0], c, struct.unpack('<I', out)[0], lvl, top)
            if pd is not None:
                pw = pd[o:o + 4]; same = pw == out; bad += not same
                line += ' | installed %08x %s' % (struct.unpack('<I', pw)[0], 'same' if same else 'DIFFERS')
            print(line)
        if pd is not None: print('  %d non-zero leaves where the class result differs from the installed word' % bad)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
