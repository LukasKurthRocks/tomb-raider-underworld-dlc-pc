"""Base-game pair (Xbox layer1/2 + PC bigfile) of a DTP id vs the DLC section (Xbox pack11 / installed / B270).

Prints the word-class runs of the base pair (s32 / s16 / raw / both / other, run-length) and, for the DLC side,
the runs of the words where installed and B270 differ, with the base class at the same offset and at the offset
shifted by the size difference (when the DLC copy is longer). Also the longest common prefix / suffix of the
Xbox base vs Xbox DLC data, to locate the inserted bytes. Read-only.

usage (from trudlcport): ../bin/pyt -t 600 tools/base_twin.py REL_BASE XBOX_ID PC_ID REL_DLC [--hex FROM TO]
   e.g. l7_yggdrasil_end.drm 10994 18577 dlc_yggdrasil_end.drm
Installed side = the game's mods folder from the environment variable TRU_GAME_MODS (as character_anim_report.py).
Moved from the work package endb270_0811 to tools/ (C4, 2026-11-30); only the paths changed.
"""
import sys, os
os.environ.setdefault('TRUDLC_PACK_FIRST', 'pack11')
HERE = os.path.dirname(os.path.abspath(__file__))
T = HERE; sys.path.insert(0, T)
import drm
from convert_dlc import raw_dlc
from archive import Archive
from names import crc

GAME = os.environ.get('TRU_GAME_MODS', '')
B270 = os.path.join(HERE, '..', 'work', 'b270_kit', 'mods')
XB = [os.path.join(T, '..', '..', 'data', 'TombRaiderUnderworld_Patched', 'layer%d.000' % i) for i in (1, 2)]
PCB = os.path.join(T, '..', '..', 'data', 'pc', 'bigfile.000')


def secs(d, e): return drm.sections_with_data(drm.cdrm_decode(d, e), e)[1]


def cls(x, p):
    if x == p: return 'raw' if x[::-1] != p else 'both'
    if x[::-1] == p and x[1::-1] + x[3:1:-1] == p: return 'both'
    if x[::-1] == p: return 's32'
    if x[1::-1] + x[3:1:-1] == p: return 's16'
    return 'other'


def runs(lst):
    out = []
    for o, c in lst:
        if out and out[-1][2] == c and out[-1][1] + 4 == o: out[-1][1] = o
        else: out.append([o, o, c])
    return out


def find(t, d, typ, sid):
    return [s for s in secs(d, 'be' if t == 'x' else 'le') if s['type'] == typ and s['id'] == sid]


def main():
    a = sys.argv[1:]
    relb, xid, pid, reld = a[0], int(a[1]), int(a[2]), a[3]
    xa = None
    for p in XB:
        A = Archive(p, 'be'); r = A.find(crc('xenon-w\\' + relb))
        if r: xa = A.read(r[0]); break
    P = Archive(PCB, 'le'); pr = P.find(crc('pc-w\\' + relb))
    xb = find('x', xa, 7, xid)[0]['data']; pb = find('p', P.read(pr[0]), 7, pid)[0]['data']
    xr, _ = raw_dlc(reld)
    xd = find('x', xr, 7, xid)[0]['data']
    ins = find('p', open(os.path.join(GAME, reld), 'rb').read(), 7, pid)[0]['data']
    b27 = find('p', open(os.path.join(B270, reld), 'rb').read(), 7, pid)[0]['data']
    print('base X %d B, base PC %d B, DLC X %d B, inst %d B, b270 %d B' % (len(xb), len(pb), len(xd), len(ins), len(b27)))
    pre = 0
    while pre < min(len(xb), len(xd)) and xb[pre] == xd[pre]: pre += 1
    suf = 0
    while suf < min(len(xb), len(xd)) - pre and xb[-1 - suf] == xd[-1 - suf]: suf += 1
    print('Xbox base vs DLC: common prefix %#x, common suffix %#x (DLC differs in %#x..%#x)' % (pre, suf, pre, len(xd) - suf))
    bc = [(o, cls(xb[o:o + 4], pb[o:o + 4])) for o in range(0, len(xb) - 3, 4)]
    print('base pair class runs:')
    for s, e, c in runs(bc): print('   %05x-%05x %-5s (%d words)' % (s, e + 4, c, (e - s) // 4 + 1))
    sh = len(xd) - len(xb)
    dw = [o for o in range(0, len(xd) - 3, 4) if ins[o:o + 4] != b27[o:o + 4]]
    print('DLC words where inst != b270: %d' % len(dw))
    rr = runs([(o, (cls(xd[o:o + 4], ins[o:o + 4]), cls(xd[o:o + 4], b27[o:o + 4]))) for o in dw])
    bcd = dict(bc)
    for s, e, c in rr:
        bs = bcd.get(s if s < pre else s - sh)
        print('   %05x-%05x inst %-5s b270 %-5s (%d words); base class at %s: %s' % (
            s, e + 4, c[0], c[1], (e - s) // 4 + 1, 'same offset' if s < pre else 'offset-%#x' % sh, bs))
    if '--hex' in a:
        f, t = int(a[a.index('--hex') + 1], 16), int(a[a.index('--hex') + 2], 16)
        for o in range(f, t, 16):
            print('   %05x X %s | inst %s | b270 %s' % (o, xd[o:o + 16].hex(' '), ins[o:o + 16].hex(' '), b27[o:o + 16].hex(' ')))


if __name__ == '__main__':
    main()
