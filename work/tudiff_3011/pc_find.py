"""tudiff_3011 (read-only): find PC twins of Xbox code by byte patterns that occur close together in the PC .text.

Each pattern is hex with '..' as a wildcard byte; a hit needs every pattern within WINDOW bytes after the first one.
  ../bin/pyt -t 300 work/tudiff_3011/pc_find.py EXE WINDOW PAT1 [PAT2 ...]
  e.g. 83f829 83f838   (cmp eax,0x29 ... cmp eax,0x38 within WINDOW bytes)
  callers mode:  ../bin/pyt -t 300 work/tudiff_3011/pc_find.py EXE calls TARGET   (every e8 rel32 call to TARGET)
  ppc callers:   ../bin/pyt -t 300 work/tudiff_3011/pc_find.py IMAGE.bin bl TARGET (every bl to TARGET, Xbox image)
Output: the hit addresses (PC VA / guest address), at most 60. Exit 0.
"""
import sys
import re
import struct

BASE = 0x82000000


def text(d):
    pe = struct.unpack_from('<I', d, 0x3c)[0]
    ns = struct.unpack_from('<H', d, pe + 6)[0]
    osz = struct.unpack_from('<H', d, pe + 0x14)[0]
    ib = struct.unpack_from('<I', d, pe + 0x34)[0]
    sh = pe + 0x18 + osz
    for i in range(ns):
        name = d[sh + 40 * i:sh + 40 * i + 8].rstrip(b'\0')
        vs, va0, rs, rp = struct.unpack_from('<IIII', d, sh + 40 * i + 8)
        ch = struct.unpack_from('<I', d, sh + 40 * i + 36)[0]
        if ch & 0x20:
            return ib + va0, d[rp:rp + rs]
    raise ValueError('no code section')


def pat(p):
    return re.compile(b''.join(b'.' if p[k:k + 2] == '..' else re.escape(bytes.fromhex(p[k:k + 2]))
                               for k in range(0, len(p), 2)), re.S)


def main(argv):
    d = open(argv[0], 'rb').read()
    if argv[1] == 'bl':
        t = int(argv[2], 16)
        hits = []
        for o in range(0, len(d) - 4, 4):
            w = struct.unpack_from('>I', d, o)[0]
            if (w >> 26) == 18 and (w & 3) == 1:
                li = w & 0x03fffffc
                li = li - 0x04000000 if li & 0x02000000 else li
                if (BASE + o + li) & 0xffffffff == t:
                    hits.append(BASE + o)
        print('bl 0x%08x: %d sites %s' % (t, len(hits), ' '.join('0x%08x' % h for h in hits[:60])))
        return 0
    va, code = text(d)
    if argv[1] == 'calls':
        t = int(argv[2], 16)
        hits = []
        for m in re.finditer(b'\xe8', code):
            o = m.start()
            if o + 5 <= len(code) and (va + o + 5 + struct.unpack_from('<i', code, o + 1)[0]) & 0xffffffff == t:
                hits.append(va + o)
        print('calls 0x%x: %d sites %s' % (t, len(hits), ' '.join('0x%x' % h for h in hits[:60])))
        return 0
    win = int(argv[1])
    pats = [pat(p) for p in argv[2:]]
    hits = []
    for m in pats[0].finditer(code):
        s = m.start()
        chunk = code[s:s + win]
        if all(p.search(chunk) for p in pats[1:]):
            hits.append(va + s)
    print('%d hits: %s' % (len(hits), ' '.join('0x%x' % h for h in hits[:60])))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
