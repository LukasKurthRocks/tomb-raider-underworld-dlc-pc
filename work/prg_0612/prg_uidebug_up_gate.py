"""PR-G (2026-12-07): gate for the upstream form of the uidebugtext fix, read-only.

Loads tools/script_learn.py twice from work/prg_0612: upstream_base (= origin/main) and upstream_new (= with the fix,
written by prg_make_upstream.py). For each named DLC DRM, every type-8 section of the Xbox file (dlc:NAME) that has
uidebugtext init leaves is converted by both with the same table (this tree's learned table) and id map. Checks:
  (a) every word that differs between base and new is a uidebugtext init leaf
  (b) at those words the B281 file (upstream's tree) holds the base output   -> the fault is upstream's converter
  (c) at those words the fork's fixed build (PFX) holds the new output        -> the upstream fix gives the same result
B281 / PFX sections may differ in size from the Xbox one; only the compared words must lie inside them.
Exit 1 on any violation of (a) or on a word where B281 / PFX hold neither output.

Usage (from trudlcport):
  ../bin/pyt -t 110 work/prg_0612/prg_uidebug_up_gate.py B281_DIR FIXED_DIR NAME[,NAME..] [--list]
"""
import sys, os, struct, collections, importlib.util
HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.normpath(os.path.join(HERE, '..', '..', 'tools'))
sys.path.insert(0, TOOLS)
import drm_write as DW, drm_reloc as R, script_conv as SC, dlc_generic as DG, script_learn as OURS
import script_func_list as FL


def load(tag):
    p = os.path.join(HERE, 'upstream_' + tag, 'tools', 'script_learn.py')
    spec = importlib.util.spec_from_file_location('script_learn_' + tag, p)
    mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod)
    return mod


def scripts(path):
    D = DW.read(open(path, 'rb').read(), 'le')
    return {s.id: s.data for s in D.sections if s.type == 8}


def main(argv):
    show = '--list' in argv; argv = [a for a in argv if a != '--list']
    b281_dir, fixed_dir, names = argv[0], argv[1], argv[2].split(',')
    BASE, NEW = load('base'), load('new')
    os.environ.pop('TRUDLC_SCRIPT_UIDEBUG', None)
    T = OURS.table(); ids = DG.DlcIds(); st = collections.Counter(); per = collections.Counter(); bad = 0
    for name in names:
        b281, fixed = scripts(os.path.join(b281_dir, name)), scripts(os.path.join(fixed_dir, name))
        xs, _ = FL.sections('dlc:' + name)
        for t, sid, xd, xr in xs:
            if t != 8: continue
            W = SC.walk(xd, R.parse(xr, 'be'))
            ud = NEW.uidebug_words(xd, W)
            if not ud: continue
            st['scripts with uidebugtext init'] += 1
            off = BASE.convert(xd, R.parse(xr, 'be'), ids, T)[0]
            on = NEW.convert(xd, R.parse(xr, 'be'), ids, T)[0]
            bd, fd = b281.get(sid), fixed.get(sid)
            for o in range(0, len(xd) // 4 * 4, 4):
                a, b = off[o:o + 4], on[o:o + 4]
                if o in ud: st['uidebugtext leaves'] += 1
                if a == b: continue
                st['words changed by the fix'] += 1
                if o not in ud: bad += 1; st['(a) violated: changed outside uidebugtext'] += 1; continue
                w281 = bd[o:o + 4] if bd is not None and o + 4 <= len(bd) else None
                wfix = fd[o:o + 4] if fd is not None and o + 4 <= len(fd) else None
                if w281 == a: st['(b) B281 = base output (fault)'] += 1; per[sid] += 1
                elif w281 == b: st['(b) B281 already = new output'] += 1
                else: bad += 1; st['(b) B281 neither / missing'] += 1
                if wfix == b: st['(c) fixed build = new output'] += 1
                else: bad += 1; st['(c) fixed build differs / missing'] += 1
                if show and w281 == a:
                    print('  %s 8:%d +%#06x B281 %08x -> new %08x' % (name, sid, o, struct.unpack('<I', a)[0],
                                                                       struct.unpack('<I', b)[0]))
    print('B281 fault words per script id: %s' % dict(sorted(per.items())))
    print('%s; violations %d' % (dict(st), bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
