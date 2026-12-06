"""RC1 (read-only): every use of chosen script-7 members in the code of generalbank script 7, with a decoded window
(op0f member, op65 / op66 native call names, op02 floats, op03 / op04 ints, jumps). Goal: which code shows / colours
the widgets in the ring centre (disc, icon, texts 122 / 123) and which colour timelines drive them.

Usage (from the repository root):
  ../bin/pyt -t 110 work/rc1_0612/centre_code.py GENERALBANK.drm MEMBER_HEX[,MEMBER_HEX...] [BEFORE] [AFTER]
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW
import menu_ring_p14 as P14
import menu_dlc_probe as P


def decode(s, o, opc, w, ex):
    if opc in (0x65, 0x66): return 'op%02x %s' % (opc, s.call_name(ex[0]))
    if opc == 0x68: return 'op68 func %s' % s.proto_func(s.it.get(ex[0]))
    if opc in P14.JUMPS: return 'op%02x -> +0x%x' % (opc, o + 4 + 4 * P14.s24(w))
    if opc == P.PUSHF: return 'op02 %.5f' % struct.unpack('<f', struct.pack('<I', s.w(ex[0])))[0]
    if opc in (0x03, 0x04): return 'op%02x %d' % (opc, P14.s24(w))
    if opc in (0x0c, 0x0f, 0x10): return 'op%02x 0x%x' % (opc, w & 0xffffff)
    return 'op%02x %d' % (opc, w & 0xffffff)


def main(argv):
    s = P14.S7(DW.read(open(argv[0], 'rb').read(), 'le'))
    want = {int(v, 16) for v in argv[1].split(',')}
    before = int(argv[2]) if len(argv) > 2 else 4
    after = int(argv[3]) if len(argv) > 3 else 10
    for j, lo, hi in s.code:
        ins = list(s.instrs(lo, hi))
        hits = [k for k, (o, opc, w, ex) in enumerate(ins) if opc in (0x0c, 0x0f, 0x10) and (w & 0xffffff) in want]
        shown = -1
        for k in hits:
            a, b = max(k - before, shown + 1), min(k + after + 1, len(ins))
            if a >= b: continue
            print('--- f%d +0x%x (member 0x%x)' % (j, ins[k][0], ins[k][2] & 0xffffff))
            for q in range(a, b):
                o, opc, w, ex = ins[q]
                print('   %s+0x%05x %s' % ('>' if q == k else ' ', o, decode(s, o, opc, w, ex)))
            shown = b - 1


if __name__ == '__main__':
    main(sys.argv[1:])
