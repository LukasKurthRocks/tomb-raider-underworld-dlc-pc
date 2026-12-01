"""exe_0112: rewrite repository docs as CRLF without BOM (the repo-doc rule) and report non-ASCII characters.

Usage (from the repository root):  ../bin/pyt -t 60 work/exe_0112/to_crlf.py FILE [FILE ...]
Exit 0 = every file CRLF, no BOM, ASCII only; 1 = a file holds non-ASCII characters (still rewritten, lines listed).
"""
import sys


def convert(path):
    raw = open(path, 'rb').read()
    if raw.startswith(b'\xef\xbb\xbf'):
        raw = raw[3:]
    text = raw.decode('utf-8').replace('\r\n', '\n').replace('\r', '\n')
    bad = [(n, line) for n, line in enumerate(text.split('\n'), 1) if any(ord(c) > 127 for c in line)]
    out = text.replace('\n', '\r\n').encode('utf-8')
    open(path, 'wb').write(out)
    print('%s: %d lines, CR %d, LF %d, non-ASCII lines %d' % (path, text.count('\n'), out.count(b'\r'), out.count(b'\n'), len(bad)))
    for n, line in bad[:10]:
        print('  line %d: %s' % (n, line[:100]))
    return len(bad)


def main(argv):
    bad = sum(convert(p) for p in argv)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
