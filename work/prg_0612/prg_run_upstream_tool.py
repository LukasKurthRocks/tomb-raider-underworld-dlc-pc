"""PR-G (2026-12-07): run a tool of work/prg_0612/upstream_new/tools/ (the files of the PR) with the helper modules of
this tree behind it - upstream's convert_dlc.py / locals.py hold placeholder paths, ours the real pack paths.
Module order: upstream_new/tools first (the patched script_learn.py wins), then tools/.

Usage (from trudlcport): ../bin/pyt -t 110 work/prg_0612/prg_run_upstream_tool.py TOOL.py ARGS..
"""
import sys, os, runpy
HERE = os.path.dirname(os.path.abspath(__file__))
UP = os.path.join(HERE, 'upstream_new', 'tools')
OURS = os.path.normpath(os.path.join(HERE, '..', '..', 'tools'))


def main(argv):
    tool = os.path.join(UP, argv[0])
    sys.path[:0] = [UP, OURS]
    sys.argv = [tool] + argv[1:]
    import script_learn     # load the patched one now: helper modules of tools/ put their own folder first on import
    print('script_learn from %s' % script_learn.__file__, flush=True)
    try:
        runpy.run_path(tool, run_name='__main__')
    except SystemExit as ex:
        return ex.code if isinstance(ex.code, int) else 0
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
