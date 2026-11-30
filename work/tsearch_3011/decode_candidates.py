"""tsearch_3011: read the PC jump target search lists through TruLink logs and decode them (no TruMenu build needed).

TruLink reads only plain addresses (names player / playerstate + offset), so the pointers are followed in rounds:
  round 1  run local_results/tsearch_3011/trulink_candidates.txt (static: list headers, Lara, P, tracker fields, code)
  round n  ../bin/pyt -t 60 work/tsearch_3011/decode_candidates.py next OUT.txt LOG [LOG ...]
           writes the reads still missing into OUT.txt (absolute addresses) - run it with Invoke-TruLink -Script,
           then call 'next' again with all logs, until it prints 'complete'
  decode   ../bin/pyt -t 60 work/tsearch_3011/decode_candidates.py decode LOG [LOG ...]
           the table: every candidate {box, segment} of the box list 0xfae35c (count, cap, data 0xfae364), its markup id,
           type, flags, segment points, distance / height to Lara, whether it is in the result array 0xfae350
           (0xe0-byte entries: +0 box, +8 t, +0x10 segment position, +0x20 point; push_back 0x70bc40), in the chooser
           list 0xfae2d4 (0xd0-byte entries) and whether it is the tracker's target T+0xa64; plus which tuning block
           the PC getter 0x5d5930 gives a vein (TU 0x8229ed50: [P+0x5c0]+0xa0 for type 22) and the code bytes there.
  selftest ../bin/pyt -t 60 work/tsearch_3011/decode_candidates.py selftest
Log lines parsed: '<command> -> ok 0x<addr> <len> <hex>' (read) and '<command> -> ok 0x<addr> 0x<val> <dec>' (read32),
as Invoke-TruLink writes them; the last answer for an address wins. Exit 0 = complete / decoded, 2 = reads missing.
"""
import os
import re
import struct
import sys
import math

BOXLIST, RESULTS, CHOOSER = 0xfae35c, 0xfae350, 0xfae2d4
GETTER = 0x5d5930
GETTER_RETAIL = bytes.fromhex('56578b7c240c8bcf33f6e8018afeff83f815750ea194f0e7008b48508bb1c005000085f67508e845feffff5f5ec35f8bc65ec3')
MAX_N = 64
RE_READ = re.compile(r'^(?:.*?\s)?(read\S*\s+[^>]*?)\s*->\s*ok\s+0x([0-9a-fA-F]{8})\s+(\d+)\s+([0-9a-fA-F]+)\s*$')
RE_R32 = re.compile(r'^(?:.*?\s)?(read32\s+[^>]*?)\s*->\s*ok\s+0x([0-9a-fA-F]{8})\s+0x([0-9a-fA-F]{8})\s+-?\d+\s*$')


class Mem:
    def __init__(self):
        self.b = {}                                   # address -> byte
        self.names = {}                               # 'player+0x20' -> resolved address

    def put(self, a, data):
        for i, v in enumerate(data):
            self.b[a + i] = v

    def get(self, a, n):
        if a is None or any((a + i) not in self.b for i in range(n)):
            return None
        return bytes(self.b[a + i] for i in range(n))

    def u32(self, a):
        d = self.get(a, 4)
        return None if d is None else struct.unpack('<I', d)[0]

    def f32(self, a):
        d = self.get(a, 4)
        return None if d is None else struct.unpack('<f', d)[0]

    def vec(self, a):
        d = self.get(a, 12)
        return None if d is None else struct.unpack('<3f', d)


def load(paths):
    m = Mem()
    for p in paths:
        with open(p, 'r', encoding='utf-8-sig', errors='replace') as f:
            for ln in f:
                ln = ln.rstrip('\r\n')
                r = RE_R32.match(ln)
                if r:
                    a = int(r.group(2), 16)
                    m.put(a, struct.pack('<I', int(r.group(3), 16)))
                    m.names[r.group(1).split()[1].lower()] = a
                    continue
                r = RE_READ.match(ln)
                if r and r.group(1).split()[0] == 'read':
                    a, n, h = int(r.group(2), 16), int(r.group(3)), r.group(4)
                    if len(h) == 2 * n:
                        m.put(a, bytes.fromhex(h))
                        m.names[r.group(1).split()[1].lower()] = a
    return m


class Plan:
    """collects the reads still needed; 'want' returns the bytes when known, else registers the read"""
    def __init__(self, m):
        self.m, self.need = m, []

    def want(self, a, n):
        d = self.m.get(a, n)
        if d is None and a:
            for off in range(0, n, 4096):
                cmd = 'read 0x%08x %d' % (a + off, min(4096, n - off))
                if cmd not in self.need:
                    self.need.append(cmd)
        return d

    def u32(self, a):
        d = self.want(a, 4)
        return None if d is None else struct.unpack('<I', d)[0]


def named(m, name):
    return m.names.get(name)


def box_info(pl, box):
    """markup id (record s16 +0x2e, else item u16 +0x48), type (item s8 +0x4d, else record s8 +0x33), flags, points"""
    d = pl.want(box, 0x40)
    if d is None:
        return None
    rec, item, fl = struct.unpack_from('<III', d, 0x20)
    out = {'rec': rec, 'item': item, 'flags': fl, 'id': None, 'type': None, 'pts': None}
    if rec:
        r = pl.want(rec, 0x5c)
        if r is not None:
            out['id'] = struct.unpack_from('<h', r, 0x2e)[0]
            out['type'] = struct.unpack_from('<b', r, 0x33)[0]
            line = struct.unpack_from('<I', r, 0x58)[0]
            ld = pl.want(line, 0x10 + 0x10 * 4) if line else None
            if ld is not None:
                cnt = struct.unpack_from('<I', ld, 0)[0]
                out['pts'] = [struct.unpack_from('<3f', ld, 0x10 + 0x10 * i) for i in range(min(max(cnt, 0), 4))]
    if item:
        it = pl.want(item, 0x50)
        if it is not None:
            if out['id'] is None:
                out['id'] = struct.unpack_from('<H', it, 0x48)[0]
            out['type'] = struct.unpack_from('<b', it, 0x4d)[0]
    return out


def seg_dist(p, a, b):
    d = [b[i] - a[i] for i in range(3)]
    ll = sum(x * x for x in d)
    t = 0.0 if ll < 1e-6 else max(0.0, min(1.0, sum((p[i] - a[i]) * d[i] for i in range(3)) / ll))
    q = [a[i] + t * d[i] for i in range(3)]
    return math.sqrt(sum((p[i] - q[i]) ** 2 for i in range(3))), q[2] - p[2], t


def array(pl, hdr, stride):
    h = pl.want(hdr, 12)
    if h is None:
        return None, []
    cnt, cap, data = struct.unpack('<III', h)
    n = min(cnt, MAX_N) if cnt < 0x10000 else 0
    raw = pl.want(data, n * stride) if n and data else b''
    if raw is None:
        return cnt, None
    return cnt, [raw[k * stride:(k + 1) * stride] for k in range(n)]


def analyse(m):
    pl = Plan(m)
    rows = []
    lara = pl.want(named(m, 'player+0x20'), 12)
    lara = struct.unpack('<3f', lara) if lara else None
    P = m.u32(named(m, 'player+0x50')) if named(m, 'player+0x50') else None
    tgt = m.u32(named(m, 'playerstate+0xa64')) if named(m, 'playerstate+0xa64') else None
    att = m.u32(named(m, 'playerstate+0xc94')) if named(m, 'playerstate+0xc94') else None
    code = m.get(GETTER, len(GETTER_RETAIL))
    blocks = pl.want(P + 0x580, 0x48) if P else None
    nb, boxes = array(pl, BOXLIST, 8)
    nr, results = array(pl, RESULTS, 0xe0)
    nc, chooser = array(pl, CHOOSER, 0xd0)
    res_by_box = {}
    for e in results or []:
        box, = struct.unpack_from('<I', e, 0)
        t, segpos = struct.unpack_from('<f', e, 8)[0], struct.unpack_from('<f', e, 0x10)[0]
        res_by_box.setdefault(box, []).append((t, segpos, struct.unpack_from('<3f', e, 0x20)))
    ch_boxes = {struct.unpack_from('<I', e, 0)[0] for e in chooser or []}
    for k, e in enumerate(boxes or []):
        box, seg = struct.unpack('<II', e)
        bi = box_info(pl, box)
        rows.append((k, box, seg, bi))
    for b in (tgt, att):
        if b:
            box_info(pl, b)
    return pl, dict(lara=lara, P=P, tgt=tgt, att=att, code=code, blocks=blocks, nb=nb, boxes=boxes, nr=nr,
                    results=results, nc=nc, chooser=chooser, res_by_box=res_by_box, ch_boxes=ch_boxes, rows=rows)


def text(pl, s):
    out = []
    code = s['code']
    out.append('getter 0x5d5930: %s' % ('retail (type 21 only: a vein type 22 / 23 gets the flag-switch block, default '
                                        '[P+0x584])' if code == GETTER_RETAIL else
                                        ('PATCHED / different: %s' % code.hex() if code else '? (not read)')))
    if s['blocks']:
        w = struct.unpack('<18I', s['blocks'])
        out.append('P 0x%08x: [P+0x584] default 0x%08x, [P+0x5c0] vein base 0x%08x (TU type 22 = +0xa0 = 0x%08x)' % (
            s['P'], w[1], w[16], w[16] + 0xa0 if w[16] else 0))
    lara = s['lara']
    out.append('Lara %s | tracker target T+0xa64 0x%08x, attach T+0xc94 0x%08x' % (
        '%.1f %.1f %.1f' % lara if lara else '?', s['tgt'] or 0, s['att'] or 0))
    out.append('box list 0xfae35c: count %s, results 0xfae350: count %s, chooser 0xfae2d4: count %s' % (
        s['nb'], s['nr'], s['nc']))
    for k, box, seg, bi in s['rows']:
        if bi is None:
            out.append('  cand %d: box 0x%08x seg %d ?' % (k + 1, box, seg))
            continue
        pts = bi['pts'] or []
        geo = '?'
        if lara and seg + 1 < len(pts):
            d, dz, t = seg_dist(lara, pts[seg], pts[seg + 1])
            geo = 'seg p%d (%.1f %.1f %.1f) p%d (%.1f %.1f %.1f), nearest %.1f u (dz %+.1f, at %.2f)' % (
                seg, pts[seg][0], pts[seg][1], pts[seg][2], seg + 1, pts[seg + 1][0], pts[seg + 1][1], pts[seg + 1][2],
                d, dz, t)
        res = s['res_by_box'].get(box, [])
        rtxt = '; '.join('t %.2f segpos %.2f point %.1f %.1f %.1f' % (t, sp, *p) for t, sp, p in res) or 'no hit'
        tags = []
        if box == s['tgt']:
            tags.append('TARGET T+0xa64')
        if box == s['att']:
            tags.append('attach box')
        if box in s['ch_boxes']:
            tags.append('in chooser list')
        blk = ('PC default block [P+0x584] / TU vein block' if bi['type'] in (22, 23) and s['code'] == GETTER_RETAIL
               else '')
        out.append('  cand %d: box 0x%08x #%s type %s flags 0x%08x seg %d | %s | results: %s | %s %s' % (
            k + 1, box, bi['id'], bi['type'], bi['flags'], seg, geo, rtxt, ' '.join(tags) or '-', blk))
    return out


def main(argv):
    if not argv or argv[0] not in ('next', 'decode', 'selftest'):
        print(__doc__)
        return 1
    if argv[0] == 'selftest':
        return selftest()
    if argv[0] == 'next':
        out, logs = argv[1], argv[2:]
    else:
        out, logs = None, argv[1:]
    pl, s = analyse(load(logs))
    print('logs: %d, known bytes: %d' % (len(logs), len(pl.m.b)))
    if pl.need:
        print('reads missing: %d' % len(pl.need))
        if out:
            with open(out, 'w', encoding='utf-8', newline='\r\n') as f:
                f.write('# tsearch_3011 next round (decode_candidates.py next) - run with Invoke-TruLink -Script\n')
                for c in pl.need:
                    f.write(c + '\n')
            print('written: %s' % out)
        return 2
    print('complete')
    for ln in text(pl, s):
        print(ln)
    return 0


def selftest():
    """two rounds on invented values: header round -> missing reads; full log -> table with the target row"""
    import tempfile
    d = tempfile.mkdtemp(prefix='tsearch_')
    lines = []

    def r(cmd, a, data):
        cmd = 'read 0x%08x %d' % (a, len(data)) if cmd == 'x' else cmd
        lines.append('2026-11-30 21:00:00 INFO %s -> ok 0x%08x %d %s' % (cmd, a, len(data), data.hex()))

    def r32(cmd, a, v):
        lines.append('%s -> ok 0x%08x 0x%08x %d' % (cmd, a, v, v))
    r('read 0xfae35c 12', BOXLIST, struct.pack('<III', 2, 8, 0x30000000))
    r('read 0xfae350 12', RESULTS, struct.pack('<III', 1, 4, 0x31000000))
    r('read 0xfae2d4 12', CHOOSER, struct.pack('<III', 0, 4, 0))
    r('read player+0x20 12', 0x20000020, struct.pack('<3f', 22968.6, -4510.2, -11461.8))
    r32('read32 player+0x50', 0x20000050, 0x21000000)
    r32('read32 playerstate+0xa64', 0x22000a64, 0x196b3620)
    r32('read32 playerstate+0xc94', 0x22000c94, 0x196b3660)
    r('read 0x5d5930 %d' % len(GETTER_RETAIL), GETTER, GETTER_RETAIL)
    p1 = os.path.join(d, 'r1.log')
    open(p1, 'w').write('\n'.join(lines) + '\n')
    pl, s = analyse(load([p1]))
    ok = bool(pl.need) and 'read 0x30000000 16' in pl.need and 'read 0x31000000 224' in pl.need
    r('x', 0x21000580, struct.pack('<18I', *([0, 0x2101f80] + [0] * 14 + [0x2102980, 0])))
    r('x', 0x30000000, struct.pack('<IIII', 0x196b3620, 0, 0x196b30e0, 0))
    e = bytearray(0xe0)
    struct.pack_into('<I', e, 0, 0x196b3620); struct.pack_into('<f', e, 8, 28.98); struct.pack_into('<f', e, 0x10, 0.4)
    struct.pack_into('<3f', e, 0x20, 23283.0, -4600.0, -12200.0)
    r('x', 0x31000000, bytes(e))
    for box, rec, item, iid, pts in ((0x196b3620, 0x40000000, 0x41000000, 2528,
                                      ((23337.1, -4671.7, -11586.8), (23337.1, -4671.7, -12870.4), (23021.0, -4671.7, -12870.4))),
                                     (0x196b30e0, 0x40001000, 0x41001000, 2569,
                                      ((21124.7, -4671.7, -9707.6), (21124.7, -4671.7, -10972.8), (20808.7, -4671.7, -10972.8))),
                                     (0x196b3660, 0x40002000, 0x41002000, 2527,
                                      ((23580.7, -4671.7, -10971.8), (22889.7, -4671.7, -10971.8)))):
        b = bytearray(0x40); struct.pack_into('<III', b, 0x20, rec, item, 9)
        r('x', box, bytes(b))
        rc = bytearray(0x5c); struct.pack_into('<h', rc, 0x2e, iid); rc[0x33] = 22 if iid != 2527 else 1
        struct.pack_into('<I', rc, 0x58, rec + 0x800)
        r('x', rec, bytes(rc))
        ln = bytearray(0x50); struct.pack_into('<I', ln, 0, len(pts))
        for i, p in enumerate(pts):
            struct.pack_into('<3f', ln, 0x10 + 0x10 * i, *p)
        r('x', rec + 0x800, bytes(ln))
        it = bytearray(0x50); struct.pack_into('<H', it, 0x48, iid); it[0x4d] = 22 if iid != 2527 else 1
        r('x', item, bytes(it))
    p2 = os.path.join(d, 'r2.log')
    open(p2, 'w').write('\n'.join(lines) + '\n')
    pl, s = analyse(load([p2]))
    t = '\n'.join(text(pl, s))
    checks = [
        (ok, 'round 1 asks for the list data'),
        (not pl.need, 'round 2 complete (%s)' % pl.need[:3]),
        ('cand 1: box 0x196b3620 #2528 type 22' in t and 'TARGET T+0xa64' in t, 'target row #2528'),
        ('cand 2: box 0x196b30e0 #2569 type 22' in t and 'no hit' in t, 'row #2569 without a hit'),
        ('t 28.98 segpos 0.40 point 23283.0 -4600.0 -12200.0' in t, 'result entry decoded'),
        ('getter 0x5d5930: retail' in t, 'getter state'),
        ('PC default block [P+0x584] / TU vein block' in t, 'block note for veins'),
    ]
    bad = [w for c, w in checks if not c]
    for w in bad:
        print('FAIL: %s' % w)
    print('decode_candidates selftest %s (%d checks)' % ('PASSED' if not bad else 'FAILED', len(checks)))
    if bad:
        print(t)
    return 0 if not bad else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
