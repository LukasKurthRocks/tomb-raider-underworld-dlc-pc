"""RC1 (read-only): alpha values along the middle row of one PC texture (type 5) of a DRM - is a white texture a
ring, a dot or a glow (the shape is in the alpha only)?

Usage (from the repository root): ../bin/pyt -t 110 work/rc1_0612/alpha_row.py FILE.drm TEXTURE_ID [STEP]
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW, tex_convert as T


def main(argv):
    D = DW.read(open(argv[0], 'rb').read(), 'le')
    tid = int(argv[1]); step = int(argv[2]) if len(argv) > 2 else 2
    s = next(x for x in D.sections if x.type == 5 and x.id == tid)
    a = T.pc_image(s.data)                       # H x W x 4 (RGBA) array
    h, w = a.shape[0], a.shape[1]
    row = [int(a[h // 2, x, 3]) for x in range(0, w, step)]
    print('texture %d %dx%d, alpha of row %d every %d px:' % (tid, w, h, h // 2, step))
    print(' '.join('%d' % v for v in row))
    print('RGB of the same pixels (only where alpha > 0):')
    print(' '.join('%02x%02x%02x' % tuple(int(c) for c in a[h // 2, x, :3]) for x in range(0, w, step) if a[h // 2, x, 3]))


if __name__ == '__main__':
    main(sys.argv[1:])
