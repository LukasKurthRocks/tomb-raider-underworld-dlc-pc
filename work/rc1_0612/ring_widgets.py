"""RC1 (read-only): list the uibitmap (89) and uitext (92) members of generalbank script 7 with the init words that
matter for colour: position x / y / z (+0x18..+0x20), scale x / y (+0x34 / +0x38), the ARGB words +0x4c / +0x50 /
+0x54 / +0x58 and +0x5c (texture id of a uibitmap, text id of a uitext). Goal: which widget is the disc in the ring
centre and whether its colour is a data word.

Usage (from the repository root): ../bin/pyt -t 110 work/rc1_0612/ring_widgets.py GENERALBANK.drm [--near R]
  --near R: only widgets whose init position is within R units of (0, 0) (default: all)
  --id A,B: only widgets whose +0x5c word is one of these (text ids / texture ids)
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW
import menu_ring_p14 as P14

KINDS = {89: 'uibitmap', 92: 'uitext'}


def f32(w): return struct.unpack('<f', struct.pack('<I', w))[0]


def show(s, off, entry, kind, near, want):
    ini = s.it.get(entry + 16)
    if ini is None: return
    base = s.it.get(ini, ini)
    if base + 0x60 > len(s.d): return
    x, y, z = (f32(s.w(base + k)) for k in (0x18, 0x1c, 0x20))
    if near is not None and (x * x + y * y) ** 0.5 > near: return
    if want is not None and s.w(base + 0x5c) not in want: return
    sx, sy = f32(s.w(base + 0x34)), f32(s.w(base + 0x38))
    cols = ' '.join('%08x' % s.w(base + k) for k in (0x4c, 0x50, 0x54, 0x58))
    t = s.w(base + 0x5c)
    tid = ('id%d:%d' % (s.ids[base + 0x5c], t)) if base + 0x5c in s.ids else '%08x' % t
    print('0x%03x %-8s init @0x%05x pos (%.3g, %.3g, %.3g) scale (%.3g, %.3g) argb +4c/50/54/58 %s  +5c %s' % (
        off, kind, base, x, y, z, sx, sy, cols, tid))


def main(argv):
    near = want = None
    if '--near' in argv:
        k = argv.index('--near'); near = float(argv[k + 1]); del argv[k:k + 2]
    if '--id' in argv:
        k = argv.index('--id'); want = {int(v) for v in argv[k + 1].split(',')}; del argv[k:k + 2]
    s = P14.S7(DW.read(open(argv[0], 'rb').read(), 'le'))
    for off in sorted(s.mem):
        e = s.mem[off]
        if e + 8 not in s.ids: continue
        kind = KINDS.get(s.w(e + 8))
        if kind: show(s, off, e, kind, near, want)


if __name__ == '__main__':
    main(sys.argv[1:])
