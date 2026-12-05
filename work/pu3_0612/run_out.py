"""PU3 (2026-12-06), helper: run one of the read-only tools and write its standard output to a file instead of the
console (several tools have no --out option; shell redirections are not allowed in this workspace).

Usage (repo root): ../bin/pyt -t 110 work/pu3_0612/run_out.py OUT.txt TOOL.py [tool arguments...]
Prints the number of lines written and the tool's exit code.
"""
import sys, os, io, runpy, contextlib


def main(argv):
    out, tool, rest = argv[0], argv[1], argv[2:]
    sys.path.insert(0, os.path.dirname(os.path.abspath(tool)))
    buf = io.StringIO()
    code = 0
    sys.argv = [tool] + rest
    try:
        with contextlib.redirect_stdout(buf):
            runpy.run_path(tool, run_name='__main__')
    except SystemExit as ex:
        code = ex.code if isinstance(ex.code, int) else (0 if ex.code is None else 1)
        if not isinstance(ex.code, int) and ex.code is not None:
            buf.write(str(ex.code) + '\n')
    text = buf.getvalue()
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)
    print('%s: %d lines, tool exit %d' % (os.path.basename(out), text.count('\n'), code))
    return code


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
