"""PU2 (2026-12-06), read-only: line-end and dash check of text files (CR bytes, LF bytes, BOM, U+2013 / U+2014,
control characters below 32 other than tab / CR / LF).

Usage (from the repository root):
  ../bin/pyt -t 60 work/pu2_0612/eol_count.py FILE [FILE ...]
Exit code 1 when a file mixes line ends or holds a dash / control character.
"""
import sys


def check(path):
    b = open(path, 'rb').read()
    cr, lf, crlf = b.count(b'\r'), b.count(b'\n'), b.count(b'\r\n')
    t = b.decode('utf-8')
    dash = t.count(chr(0x2013)) + t.count(chr(0x2014))
    ctrl = sum(1 for c in b if c < 32 and c not in (9, 10, 13))
    mixed = not (cr == 0 or cr == lf == crlf)
    print('%s: bytes %d, BOM %s, CR %d, LF %d, CRLF %d, dashes %d, control %d%s' % (
        path, len(b), b[:3] == b'\xef\xbb\xbf', cr, lf, crlf, dash, ctrl, ' MIXED' if mixed else ''))
    return mixed or dash or ctrl


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    bad = [p for p in sys.argv[1:] if check(p)]
    sys.exit(1 if bad else 0)
