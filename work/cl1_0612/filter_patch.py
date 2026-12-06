"""Keep only the own added lines of a `git diff -U0` patch (pure additions), so that `git apply --cached
--unidiff-zero` stages them without the lines other agents added in the same files.

Usage (from the repository root):
  ../bin/pyt -t 110 work/cl1_0612/filter_patch.py IN.patch OUT.patch MARKER
Every '+' line that contains MARKER is kept; other '+' lines are dropped and the new-side line numbers of the following
hunks in the same file are shifted. Hunks that remove lines are refused (exit 1). Bytes (CRLF) are kept as they are.
"""
import re
import sys

HUNK = re.compile(rb'^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@(.*)$', re.S)


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    src, dst, marker = argv[0], argv[1], argv[2].encode('utf-8')
    lines = open(src, 'rb').read().split(b'\n')
    out, kept, dropped = [], 0, 0
    i = 0
    shift = 0
    while i < len(lines):
        ln = lines[i]
        if ln.startswith(b'diff --git'):
            shift = 0
            out.append(ln)
            i += 1
            continue
        m = HUNK.match(ln)
        if not m:
            out.append(ln)
            i += 1
            continue
        old_start, old_count = int(m.group(1)), int(m.group(2) or b'1')
        if old_count != 0:
            print('refused: hunk removes lines: %r' % ln[:80])
            return 1
        body = []
        i += 1
        while i < len(lines) and lines[i].startswith(b'+'):
            body.append(lines[i])
            i += 1
        mine = [b for b in body if marker in b]
        dropped += len(body) - len(mine)
        if mine:
            new_start = old_start + 1 + shift
            out.append(b'@@ -%d,0 +%d,%d @@%s' % (old_start, new_start, len(mine), m.group(5)))
            out.extend(mine)
            kept += len(mine)
        shift += len(mine)
    open(dst, 'wb').write(b'\n'.join(out))
    print('kept %d own lines, dropped %d other lines' % (kept, dropped))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
