"""PFX helper: 'fix FILE' rewrites a text file as UTF-8 with BOM and CRLF; 'check FILE...' reports BOM, CR / LF counts
and forbidden dashes (U+2013 / U+2014) and exits 1 when a file is not BOM + CRLF or holds such a dash.

Usage (from the repository root):
  ../bin/pyt -t 60 work/pfx_0612/text_fix.py fix FILE
  ../bin/pyt -t 60 work/pfx_0612/text_fix.py check FILE [FILE...] [--no-bom]
"""
import sys


def fix(path):
    text = open(path, encoding='utf-8-sig').read().replace('\r\n', '\n')
    open(path, 'w', encoding='utf-8-sig', newline='\r\n').write(text)
    print('%s: %d lines, UTF-8 BOM + CRLF' % (path, text.count('\n')))
    return 0


def check(paths, want_bom):
    bad = 0
    for path in paths:
        raw = open(path, 'rb').read()
        bom = raw[:3] == b'\xef\xbb\xbf'
        cr, lf, crlf = raw.count(b'\r'), raw.count(b'\n'), raw.count(b'\r\n')
        text = raw.decode('utf-8-sig')
        dash = sum(text.count(chr(c)) for c in (0x2013, 0x2014))
        ok = bom == want_bom and cr == lf == crlf and not dash and not raw.startswith(b'\xef\xbb\xbf\xef\xbb\xbf')
        bad += not ok
        print('%s: bom %s, CR %d, LF %d, CRLF %d, dashes %d -> %s' % (path, bom, cr, lf, crlf, dash, 'ok' if ok else 'BAD'))
    return 1 if bad else 0


def main(argv):
    if argv[0] == 'fix': return fix(argv[1])
    if argv[0] == 'check':
        want_bom = '--no-bom' not in argv
        return check([a for a in argv[1:] if a != '--no-bom'], want_bom)
    raise SystemExit(__doc__)


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
