"""RC1 (read-only): which widgets the colour / vec3 timelines of generalbank script 7 drive. Every timeline member
(uicolortimeline 83 / uivec3timeline 84) has an init chain of nodes [?, flags, mode, -> desc, key count, -> keys, ?,
-> next node]; desc words hold {u16 member name Symbol, u16 property Symbol} paths (ENGINE §8.2 banner row: PC
`07a3 0131` = {name of m1, colour property}). Prints per timeline member: node chain, desc words decoded as u16 pairs
(with the instance offset of the member that has that name), and the keys (time, ARGB or x / y / z).

Usage (from the repository root):
  ../bin/pyt -t 110 work/rc1_0612/timeline_targets.py GENERALBANK.drm [--name N,N,...] [--dump HEX COUNT]
  --name: only timelines whose desc paths name one of these member name Symbols
  --dump: raw words at a section offset (pointer / u16-pair view)
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW
import menu_ring_p14 as P14

KINDS = {83: 'colour', 84: 'vec3'}


def f32(w): return struct.unpack('<f', struct.pack('<I', w))[0]


def names(s):
    """{member name Symbol: instance offset}"""
    out = {}
    for off, e in s.mem.items():
        out[struct.unpack_from('<H', s.d, e + 14)[0]] = off
    return out


def word_view(s, a, nm):
    if a in s.it: return '->%x' % s.it[a]
    w = s.w(a)
    lo, hi = w & 0xffff, w >> 16
    tag = (' [%d=0x%x]' % (lo, nm[lo])) if lo in nm and hi else ''
    return '%08x%s' % (w, tag)


def desc_paths(s, desc, nm, limit=64):
    """the u16 pairs reachable from desc: desc words, then the words behind every internal pointer of desc"""
    out = []
    seen = set()
    for k in range(limit):
        a = desc + 4 * k
        if a + 4 > len(s.d): break
        if k and a in s.it and s.it[a] in seen: break
        if a in s.it:
            t = s.it[a]
            seen.add(t)
            w = s.w(t)
            if (w & 0xffff) in nm and (w >> 16): out.append((w & 0xffff, w >> 16))
            continue
        w = s.w(a)
        if k > 0 and w == 0: break
    return out


def show_timeline(s, off, kind, nm, want):
    e = s.mem[off]
    ini = s.it.get(e + 16)
    if ini is None: return
    node = s.it.get(ini)
    rows, hit = [], False
    seen = set()
    while node is not None and node not in seen and len(rows) < 32:
        seen.add(node)
        desc, cnt, keys = s.it.get(node + 12), s.w(node + 16), s.it.get(node + 20)
        paths = desc_paths(s, desc, nm) if desc is not None else []
        if want is None or any(p[0] in want for p in paths): hit = True
        kv = []
        if keys is not None and cnt < 64:
            step = 8 if kind == 'colour' else 16
            for q in range(cnt):
                b = keys + step * q
                if kind == 'colour': kv.append('%.3g:%08x' % (f32(s.w(b)), s.w(b + 4)))
                else: kv.append('%.3g:(%.3g,%.3g,%.3g)' % tuple(f32(s.w(b + 4 * z)) for z in range(4)))
        rows.append('    node +0x%x desc %s paths %s keys %s' % (
            node, ('+0x%x' % desc) if desc is not None else '-',
            ' '.join('%d/0x%x(prop %d)' % (n_, nm[n_], p_) for n_, p_ in paths), ' '.join(kv)))
        node = s.it.get(node + 28)
    if not hit: return
    print('0x%03x %s timeline' % (off, kind))
    for r in rows: print(r)


def main(argv):
    want = None
    dump = None
    if '--name' in argv:
        k = argv.index('--name'); want = {int(v) for v in argv[k + 1].split(',')}; del argv[k:k + 2]
    if '--dump' in argv:
        k = argv.index('--dump'); dump = (int(argv[k + 1], 16), int(argv[k + 2])); del argv[k:k + 3]
    s = P14.S7(DW.read(open(argv[0], 'rb').read(), 'le'))
    nm = names(s)
    if dump:
        for q in range(dump[1]):
            a = dump[0] + 4 * q
            print('+0x%05x %s' % (a, word_view(s, a, nm)))
        return
    for off in sorted(s.mem):
        e = s.mem[off]
        if e + 8 not in s.ids: continue
        kind = KINDS.get(s.w(e + 8))
        if kind: show_timeline(s, off, kind, nm, want)


if __name__ == '__main__':
    main(sys.argv[1:])
