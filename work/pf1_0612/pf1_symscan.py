"""PF1 (2026-12-06): find words in a ported script (type 8) of a PC DRM that still hold a TU-only Xbox Symbol, read-only.

A u16 half v is reported when v is a DLC-new Xbox Symbol (above the Xbox base maximum of dlc_generic.DlcIds) whose
PC Symbol DlcIds.sym(v) != v names a member / argument / local of the same script, while v itself names none of them
(the converter renamed the member, the word still names the Xbox one: generalbank 8:6 +0x10cfc 16417 -> 16897).
Every word of the section is looked at; the walker's label ('init', 'code', ...) is printed with it.

Usage (from the repository root):
  ../bin/pyt -t 110 work/pf1_0612/pf1_symscan.py PC.drm SCRIPT_ID[,SCRIPT_ID...]
"""
import sys, os, struct
T = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools')
sys.path.insert(0, T)
import drm_write as DW, drm_reloc as R, script_conv as SC, dlc_generic as DG
import script_init_from_pc as SI


def scan(D, sid, ids):
    s = next(x for x in D.sections if x.type == 8 and x.id == sid)
    ra = R.parse(s.reloc, 'le'); w = SC.Walk(s.data, ra, 'le'); w.run()
    names = {k[1] for k in SI.members(w, s.data, 'le')}
    ptr = {o for o, _ in ra.internal}
    hits = []
    for o in range(0, len(s.data) - 3, 4):
        if o in ptr: continue
        for h in (0, 2):
            v = struct.unpack_from('<H', s.data, o + h)[0]
            if v <= ids.xs_max or v in (0xffff,) or v in names: continue
            pv = ids.sym(v)
            if pv != v and pv in names:
                hits.append((o, h // 2, v, pv, (w.lab.get(o) or ('-',))[0]))
    print('script %d: %d bytes, %d names; %d word half(s) with a TU-only Symbol whose PC name is in the script' % (
        sid, len(s.data), len(names), len(hits)))
    for o, h, v, pv, lab in hits:
        word = struct.unpack_from('<I', s.data, o)[0]; fl = struct.unpack_from('<f', s.data, o)[0]
        print('  +%#07x half %d: %d (PC %d), label %s, word %08x = float %g%s' % (
            o, h, v, pv, lab, word, fl, ' (a float, not a Symbol)' if h == 1 and word & 0xffff == 0 else ''))
    return len(hits)


def main(argv):
    D = DW.read(open(argv[0], 'rb').read(), 'le'); ids = DG.DlcIds()
    print('Xbox Symbol base max %d, DLC shift %d' % (ids.xs_max, ids.sym_shift))
    for sid in argv[1].split(','): scan(D, int(sid), ids)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
