"""PF1 (2026-12-06): gate for script_learn.uidebug_words, read-only. For each named DLC DRM: every type-8 section of the
Xbox file (dlc:NAME) is converted by tools/script_learn.convert twice - TRUDLC_SCRIPT_UIDEBUG=off (the learned classes,
as installed) and on (the fix) - with the same table and fallback. Checks:
  (a) every word that differs between off and on is a uidebugtext init leaf (nothing else moves)
  (b) on those words the installed PC copy is either off (the error comes from this converter; listed) or already on
      (converted right by another route; counted)
  (c) on = the PC layout of the reference pair (s32, text raw, (0, 108) raw) on every uidebugtext leaf
Exit 1 on any violation.

Usage (from the repository root):
  ../bin/pyt -t 110 work/pf1_0612/pf1_uidebug_gate.py PC_DIR NAME[,NAME...] [--list]
"""
import sys, os, struct, collections
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW, drm_reloc as R, script_conv as SC, script_learn as SL, dlc_generic as DG
import script_func_list as FL


def conv(xd, xr, ids, T, on):
    os.environ['TRUDLC_SCRIPT_UIDEBUG'] = '' if on else 'off'
    rel = R.parse(xr, 'be')
    return SL.convert(xd, rel, ids, T)[0]


def main(argv):
    show = '--list' in argv; argv = [a for a in argv if a != '--list']
    pc_dir = argv[0]; T = SL.table(); ids = DG.DlcIds(); st = collections.Counter(); bad = 0
    for name in argv[1].split(','):
        P = DW.read(open(os.path.join(pc_dir, name), 'rb').read(), 'le')
        psec = {s.id: s.data for s in P.sections if s.type == 8}
        xs, _ = FL.sections('dlc:' + name)
        for t, sid, xd, xr in xs:
            if t != 8 or sid not in psec or len(psec[sid]) != len(xd): continue
            W = SC.walk(xd, R.parse(xr, 'be')); ud = SL.uidebug_words(xd, W)
            if not ud: continue
            st['scripts with uidebugtext init'] += 1
            off, on, pd = conv(xd, xr, ids, T, False), conv(xd, xr, ids, T, True), psec[sid]
            for o in range(0, len(xd) // 4 * 4, 4):
                a, b = off[o:o + 4], on[o:o + 4]
                if o in ud:
                    st['uidebugtext leaves'] += 1
                    if b != SL.apply_word(xd[o:o + 4], ud[o], ids): bad += 1; st['(c) violated'] += 1
                if a == b: continue
                st['words changed by the fix'] += 1
                if o not in ud: bad += 1; st['(a) violated: changed outside uidebugtext'] += 1
                if pd[o:o + 4] == b: st['(b) installed already right (other route)'] += 1; continue
                if pd[o:o + 4] != a: bad += 1; st['(b) violated: installed is neither off nor on'] += 1
                st['(b) installed = off (the error), fixed by on'] += 1
                if show:
                    print('  %s 8:%d +%#06x installed %08x -> fixed %08x' % (
                        name, sid, o, struct.unpack('<I', pd[o:o + 4])[0], struct.unpack('<I', b)[0]))
    os.environ.pop('TRUDLC_SCRIPT_UIDEBUG', None)
    print('%s; violations %d' % (dict(st), bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
