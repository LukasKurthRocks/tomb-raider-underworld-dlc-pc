"""DLC1 2111 helper (read-only, 2026-11-21): the joint records (uber action kind 9, argument pointer) and the limit /
range records (kinds 12 / 13 / 20) of one object, as raw bytes, for one source:
  dlc   converted PC file in MODS_DIR (+ the Xbox original from work/generic/dlc_drms.pkl next to it)
  pc    PC base game archives
  xbox  Xbox base game archives
Shows per link / node / action the record offset and its first 16 words as bytes (PC and Xbox side by side for dlc),
so a field's byte order can be compared with the base game's own PC / Xbox pair. Output is game data: local only.

Usage (from the repository root):
  ../bin/pyt -t 600 work/dlc1_2111/joint_records.py SOURCE OBJECT_NAME [MODS_DIR] [--words N]
Exit code: 0 = done, 2 = usage / not found.
"""
import sys, os, struct
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
sys.path.insert(0, HERE)
import puzzle_switch_scan as PS
import drm_reloc as R
import menu_dlc_probe as P
import slider_graph as SG


def uber_dtp(secs, e):
    E = '>' if e == 'be' else '<'
    for s in secs or []:
        if s['type'] != 7 or not s.get('data'): continue
        d = bytes(s['data']); it = dict(R.parse(bytes(s['reloc']), e).internal)
        u = lambda o: struct.unpack_from(E + 'I', d, o)[0] if 0 <= o <= len(d) - 4 else None
        U = it.get(0xc8)
        if U is None or u(U + 4) not in (PS.UBER_MAGIC, PS.UBER_MAGIC_BE): continue
        return s, d, it, u
    return None


def records(secs, e, nw):
    """[(link, node name, action index, kind, target offset, bytes hex)]"""
    r = uber_dtp(secs, e)
    if not r: return []
    s, d, it, u = r
    U = it[0xc8]; nd = u(U + 8) or 0; D0 = it.get(U + 0xc)
    out = []
    if D0 is None: return out
    for m in range(nd):
        D = D0 + 0x54 * m
        nb0 = it.get(D + 8)
        if nb0 is None: continue
        for q in range(min(u(D + 4) or 0, 64)):
            nb = nb0 + 28 * q
            nm = P.cstr(d, it[nb + 8]) if nb + 8 in it else '?'
            ac = it.get(nb + 0x18)
            for j in range(min(u(nb + 0x14) or 0, 64)):
                if ac is None: break
                a = ac + 0x10 * j
                kind = u(a)
                for w in range(1, 4):
                    t = it.get(a + 4 * w)
                    if t is None: continue
                    raw = d[t:t + 4 * nw]
                    out.append((m, nm, j, kind, w, t, ' '.join(raw[i:i + 4].hex() for i in range(0, len(raw), 4))))
    return out


def main(argv):
    nw = 16
    if '--words' in argv: k = argv.index('--words'); nw = int(argv[k + 1]); del argv[k:k + 2]
    if len(argv) < 2:
        print(__doc__); return 2
    src, name = argv[0], argv[1]
    if src == 'dlc':
        if len(argv) < 3: print(__doc__); return 2
        pc = PS.Source('dlc', argv[2]).drm(name); xb = SG.xbox_secs(name, 'ack10.000')
        A = records(pc, 'le', nw); B = records(xb, 'be', nw)
        for i, a in enumerate(A):
            b = B[i] if i < len(B) else None
            print('link %d %-14s act %d kind %d arg%d @%#06x' % a[:6])
            print('   PC   %s' % a[6])
            if b: print('   Xbox %s%s' % (b[6], '' if b[:6] == a[:6] else '   (pair differs: %s)' % (b[:6],)))
        return 0 if A else 2
    S = PS.Source(src, None)
    secs = S.drm(name)
    A = records(secs, S.e, nw)
    for a in A:
        print('link %d %-14s act %d kind %d arg%d @%#06x' % a[:6])
        print('   %s %s' % (src, a[6]))
    return 0 if A else 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
