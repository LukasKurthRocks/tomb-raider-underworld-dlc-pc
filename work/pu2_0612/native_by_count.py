"""PU2 (2026-12-06), read-only: native type scripts of a generalbank that have exactly N functions (to name the
class behind a native binder that fills N slots), or whose name contains a text.

Usage (from the repository root):
  ../bin/pyt -t 110 work/pu2_0612/native_by_count.py SOURCE N|NAMEPART   SOURCE = xtu:generalbank.drm / pc:generalbank.drm ...
Prints script id, package / name and the function count only.
"""
import sys, os
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
import drm_reloc as R
import script_conv as SC
import script_func_list as FL
import menu_dlc_probe as P


def func_count(d, rl, e):
    try:
        W = SC.Walk(d, R.parse(rl, e), e).run()
    except Exception:
        return -1
    return sum(k for name, _, k, _ in W.arrays if name == 'funcs')


def main(argv):
    S, e = FL.sections(argv[0])
    want = argv[1]
    for t, sid, d, rl in S:
        if t != 8 or not d:
            continue
        info = P.script_info({'data': d, 'reloc': rl}, e)
        if not info or not info[0]:
            continue
        n = func_count(d, rl, e)
        if (want.isdigit() and n == int(want)) or (not want.isdigit() and want in str(info[1])):
            print('8:%d %s/%s functions %d' % (sid, info[0], info[1], n))


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1:])
