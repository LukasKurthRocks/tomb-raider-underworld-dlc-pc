"""B5 helper (2026-11-21): insert the text of a file into src/asi/TruMenu/TruMenu.cpp right after the one line that
equals MARKER (LF line ends, ASCII only - umlauts as octal escapes).
Usage (from the repository root):
  ../bin/pyt work/b5_2111/insert_after.py NEW_TEXT_FILE "MARKER"
Exit code: 0 = inserted, 1 = marker not unique / non-ASCII text (nothing changed), 2 = usage.
"""
import sys, os

CPP = os.path.join('src', 'asi', 'TruMenu', 'TruMenu.cpp')


def main(argv):
    if len(argv) != 2:
        print(__doc__)
        return 2
    newf, marker = argv
    data = open(CPP, 'rb').read().decode('utf-8')
    eol = '\r\n' if '\r\n' in data else '\n'      # the file keeps its own line ends
    lines = data.split(eol)
    hits = [i for i, l in enumerate(lines) if l == marker]
    if len(hits) != 1:
        print('marker %r: %d hit(s) - nothing changed (%d lines, cwd %s, substring %s)' % (
            marker, len(hits), len(lines), os.getcwd(), marker in data))
        return 1
    new = open(newf, 'rb').read().decode('utf-8').replace('\r\n', '\n').rstrip('\n').split('\n')
    bad = [n for n, l in enumerate(new, 1) if any(ord(ch) > 127 for ch in l)]
    if bad:
        print('the new text holds non-ASCII characters (lines %s) - nothing changed' % bad[:10])
        return 1
    at = hits[0] + 1
    lines[at:at] = new
    open(CPP, 'wb').write(eol.join(lines).encode('utf-8'))
    print('inserted %d line(s) after line %d' % (len(new), at))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
