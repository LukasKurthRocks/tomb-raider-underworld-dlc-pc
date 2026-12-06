"""GS4 helper: copy a git patch, keeping only the hunks whose text contains a marker (byte-exact, CR / LF kept).

Usage (from trudlcport):
  ../bin/pyt -t 60 work/gs4_0612/keep_hunks.py IN.patch OUT.patch MARKER
"""
import sys


def split_hunks(data):
    head, _, rest = data.partition(b'\n@@ ')
    if not rest:
        return head, []
    return head + b'\n', [b'@@ ' + h for h in rest.split(b'\n@@ ')]


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    data = open(argv[0], 'rb').read()
    head, hunks = split_hunks(data)
    marker = argv[2].encode()
    kept = [h for h in hunks if marker in h]
    if not kept:
        print('no hunk contains %r' % argv[2])
        return 1
    body = b'\n'.join(kept)
    if not body.endswith(b'\n'):
        body += b'\n'
    open(argv[1], 'wb').write(head + body)
    print('%d of %d hunks kept' % (len(kept), len(hunks)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
