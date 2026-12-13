"""tmp_exh1_crlf.py - line endings of text files: count, or convert LF -> CRLF (EXH1, 2026-12-13).
usage: python -I tmp_exh1_crlf.py count FILE ...      lines, CRLF lines, bare LF lines, BOM yes/no
       python -I tmp_exh1_crlf.py crlf FILE ...       every bare LF becomes CRLF (no BOM added or removed)
exit: 0 ok, 2 usage"""
import sys


def count(path):
    data = open(path, 'rb').read()
    lines = data.count(b'\n')
    crlf = data.count(b'\r\n')
    print('%s: %d lines, %d CRLF, %d LF only, BOM %s' % (path, lines, crlf, lines - crlf,
                                                         'yes' if data.startswith(b'\xef\xbb\xbf') else 'no'))


def to_crlf(path):
    data = open(path, 'rb').read()
    fixed = data.replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')
    if fixed != data:
        open(path, 'wb').write(fixed)
    count(path)


def main(argv):
    if len(argv) < 3 or argv[1] not in ('count', 'crlf'):
        print(__doc__)
        return 2
    for path in argv[2:]:
        (count if argv[1] == 'count' else to_crlf)(path)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
