"""PU3 (2026-12-06), read-only: the native binders of the PC exe. A binder registers the functions of one native
script type with runs of `push ADDR; push INDEX; mov ecx, esi; call REGISTER` (REGISTER = 0x5768f0). The scan
collects those runs (a new binder starts where the index falls back to 0) and prints, per binder, the number of
functions and the addresses of selected indices - to turn "script type T function N" into a code address.

Usage (repo root):
  ../bin/pyt -t 110 work/pu3_0612/binder_find.py EXE --out OUT.txt [--count N[,N..]] [--show I[,I..]]
    --count  only binders with exactly one of these function counts (as the native script section declares them)
    --show   print these indices for every selected binder (default: 0 and the last)
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import pe_callers as PE

REGISTER = 0x5768f0


def main(argv):
    counts = None; show = None
    if '--count' in argv:
        i = argv.index('--count'); counts = set(int(x) for x in argv[i + 1].split(',')); del argv[i:i + 2]
    if '--show' in argv:
        i = argv.index('--show'); show = [int(x) for x in argv[i + 1].split(',')]; del argv[i:i + 2]
    i = argv.index('--out'); outp = argv[i + 1]; del argv[i:i + 2]
    exe = open(argv[0], 'rb').read()
    base, secs = PE.sections(exe)
    regs = []                                   # (va of the first push, index, address)
    for name, va, rptr, size, ch in secs:
        if not (ch & 0x20000000):
            continue
        blob = exe[rptr:rptr + size]
        p = blob.find(b'\xe8', 12)
        while p >= 0 and p + 5 <= len(blob):
            tgt = (va + p + 5 + struct.unpack_from('<i', blob, p + 1)[0]) & 0xffffffff
            # `mov ecx, REG` (8b c8 .. 8b cf) in front of the call; the object register differs per binder
            if tgt == REGISTER and blob[p - 2] == 0x8b and 0xc8 <= blob[p - 1] <= 0xcf:
                q = p - 2
                if blob[q - 2] == 0x6a and blob[q - 7] == 0x68:
                    regs.append((va + q - 7, blob[q - 1], struct.unpack_from('<I', blob, q - 6)[0]))
                elif blob[q - 5] == 0x68 and blob[q - 10] == 0x68:
                    regs.append((va + q - 10, struct.unpack_from('<I', blob, q - 4)[0],
                                 struct.unpack_from('<I', blob, q - 9)[0]))
            p = blob.find(b'\xe8', p + 1)
    binders = []
    for va, idx, addr in regs:
        if idx == 0 or not binders or va - binders[-1]['last'] > 0x40:
            binders.append({'start': va, 'f': {}, 'last': va})
        binders[-1]['f'][idx] = addr
        binders[-1]['last'] = va
    L = ['%d register calls, %d binders' % (len(regs), len(binders))]
    n = 0
    for b in binders:
        c = max(b['f']) + 1
        if counts is not None and c not in counts:
            continue
        n += 1
        idxs = show if show is not None else [0, c - 1]
        L.append('binder first push %#x: %d functions (%d registered) | %s' % (
            b['start'], c, len(b['f']),
            ' '.join('f%d=%s' % (k, ('%#x' % b['f'][k]) if k in b['f'] else '-') for k in idxs)))
    with open(outp, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(L) + '\n')
    print('%d register calls, %d binders, %d selected -> %s' % (len(regs), len(binders), n, os.path.basename(outp)))


if __name__ == '__main__':
    main(sys.argv[1:])
