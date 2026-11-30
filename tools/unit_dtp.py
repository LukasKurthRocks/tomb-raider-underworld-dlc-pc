"""Unit DTP (Level+0x74) word classes: base-game pairs vs the DLC copy. Read-only.

For a unit DRM, finds section 0 (Level) and the section its +0x74 pointer targets (external relocation), then:
  * root words 0..0xb0 (pointer / value)
  * intro records (count +0xc, array +0x10, 0x90 B): object id (+0x50 u16), unique id (+0x58), intro data pointer +0x78
    and its block size, word at +0x7c
Modes:
  info SIDE REL            SIDE = pc (bigfile, base) / xbox (layer1/2) / dlcx (pack11) / inst / b270
  classes REL_BASE_X REL_BASE_PC   per intro-word offset (0..0x8c) the class histogram over all intros of a base pair,
                                   and for intro data blocks: per (object id, block size) the class per word offset
usage (from trudlcport): ../bin/pyt -t 900 tools/unit_dtp.py info inst dlc_yggdrasil_end.drm [--intro N]
                         ../bin/pyt -t 900 tools/unit_dtp.py classes l7_yggdrasil_end.drm [--obj ID]
SIDE inst reads the game's mods folder from TRU_GAME_MODS (tools/base_twin.py).
Moved from the work package endb270_0811 to tools/ (C4, 2026-11-30); only the paths changed.
"""
import sys, os, struct, collections
os.environ.setdefault('TRUDLC_PACK_FIRST', 'pack11')
HERE = os.path.dirname(os.path.abspath(__file__))
T = HERE; sys.path.insert(0, T)
import drm, drm_reloc as R
import base_twin as BT
from convert_dlc import raw_dlc
from archive import Archive
from names import crc


def load(side, rel):
    if side == 'pc':
        P = Archive(BT.PCB, 'le'); return P.read(P.find(crc('pc-w\\' + rel))[0]), 'le'
    if side == 'xbox':
        for p in BT.XB:
            A = Archive(p, 'be'); r = A.find(crc('xenon-w\\' + rel))
            if r: return A.read(r[0]), 'be'
    if side == 'dlcx': return raw_dlc(rel)[0], 'be'
    if side == 'inst': return open(os.path.join(BT.GAME, rel), 'rb').read(), 'le'
    if side == 'b270': return open(os.path.join(BT.B270, rel), 'rb').read(), 'le'
    raise SystemExit('side?')


def unit(d, e):
    S = drm.sections_with_data(drm.cdrm_decode(d, e), e)[1]
    lv = S[0]; r = R.parse(lv['reloc'], e)
    tgt = [si for si, s, dd in r.external if s == 0x74]
    u = S[tgt[0]]
    ur = R.parse(u['reloc'], e)
    ptr = {o: t for o, t in ur.internal}
    return S, u, ptr


def intros(u, ptr, e):
    E = '>' if e == 'be' else '<'
    d = u['data']; n = struct.unpack_from(E + 'I', d, 0xc)[0]; a = ptr.get(0x10)
    tg = sorted(set(ptr.values()))
    out = []
    for k in range(n):
        o = a + 0x90 * k
        obj = struct.unpack_from(E + 'H', d, o + 0x50)[0]; uid = struct.unpack_from(E + 'I', d, o + 0x58)[0]
        dp = ptr.get(o + 0x78)
        nxt = min([t for t in tg if dp is not None and t > dp] + [len(d)]) if dp is not None else None
        out.append(dict(k=k, o=o, obj=obj, uid=uid, dp=dp, dsz=(nxt - dp) if dp is not None else 0))
    return out


def main():
    a = sys.argv[1:]
    if a[0] == 'info':
        d, e = load(a[1], a[2]); S, u, ptr = unit(d, e)
        print('unit DTP id %d size %#x, %d internal pointers' % (u['id'], u['size'], len(ptr)))
        E = '>' if e == 'be' else '<'
        for o in range(0, 0xb0, 4):
            print('  root +%#04x %08x%s' % (o, struct.unpack_from(E + 'I', u['data'], o)[0], ' -> %#x' % ptr[o] if o in ptr else ''))
        for it in intros(u, ptr, e):
            if '--intro' in a and it['k'] != int(a[a.index('--intro') + 1]): continue
            print('  intro %3d @%#06x obj %4d uid %6d data %s size %s  +0x7c %s' % (
                it['k'], it['o'], it['obj'], it['uid'], hex(it['dp']) if it['dp'] is not None else '-', hex(it['dsz']),
                u['data'][it['o'] + 0x7c:it['o'] + 0x80].hex()))
        return
    if a[0] == 'classes':
        rel = a[1]
        dx, ex = load('xbox', rel); dp, ep = load('pc', rel)
        _, ux, px = unit(dx, ex); _, up, pp = unit(dp, ep)
        IX, IP = intros(ux, px, 'be'), intros(up, pp, 'le')
        print('%s: Xbox unit DTP %d (%d intros), PC %d (%d intros)' % (rel, ux['id'], len(IX), up['id'], len(IP)))
        h = collections.defaultdict(collections.Counter)
        for x, p in zip(IX, IP):
            for w in range(0, 0x90, 4):
                h[w][BT.cls(ux['data'][x['o'] + w:x['o'] + w + 4], up['data'][p['o'] + w:p['o'] + w + 4])] += 1
        for w in sorted(h): print('  intro +%#04x %s' % (w, dict(h[w])))
        obj = int(a[a.index('--obj') + 1]) if '--obj' in a else None
        for x, p in zip(IX, IP):
            if obj is not None and p['obj'] != obj: continue
            if x['dp'] is None or p['dp'] is None: continue
            xd = ux['data'][x['dp']:x['dp'] + x['dsz']]; pd = up['data'][p['dp']:p['dp'] + p['dsz']]
            if obj is not None:
                print('  intro %d obj X %d PC %d data %#x: %s' % (p['k'], x['obj'], p['obj'], p['dsz'],
                      ' '.join('%x:%s' % (w, BT.cls(xd[w:w + 4], pd[w:w + 4])) for w in range(0, min(len(xd), len(pd)) - 3, 4))))
        return


if __name__ == '__main__':
    main()
