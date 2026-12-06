"""MOD1 helper: line ends and BOM of text files (read only), or rewrite them in the form of a reference file.

  ../bin/pyt -t 60 work/mod1_0612/eol_check.py FILE [FILE ...]            -> BOM yes/no, lines, CR, LF per file
  ../bin/pyt -t 60 work/mod1_0612/eol_check.py --like REF FILE [FILE ...]  -> FILE gets the BOM / CRLF form of REF
"""
import sys

BOM = b'\xef\xbb\xbf'


def show(path):
    raw = open(path, 'rb').read()
    print('%s: BOM %s, %d bytes, CR %d, LF %d, CRLF %d' % (path, 'yes' if raw.startswith(BOM) else 'no', len(raw),
                                                          raw.count(b'\r'), raw.count(b'\n'), raw.count(b'\r\n')))


def form(path):
    raw = open(path, 'rb').read()
    return raw.startswith(BOM), raw.count(b'\r\n') > 0


def rewrite(path, bom, crlf):
    raw = open(path, 'rb').read()
    body = raw[3:] if raw.startswith(BOM) else raw
    text = body.decode('utf-8').replace('\r\n', '\n').replace('\r', '\n')
    if crlf:
        text = text.replace('\n', '\r\n')
    out = (BOM if bom else b'') + text.encode('utf-8')
    if out != raw:
        open(path, 'wb').write(out)
    show(path)


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    if argv[0] == '--like':
        bom, crlf = form(argv[1])
        for p in argv[2:]:
            rewrite(p, bom, crlf)
        return 0
    for p in argv:
        show(p)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
