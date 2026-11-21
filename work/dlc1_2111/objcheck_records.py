"""DLC1 2111 helper (read-only, 2026-11-21): the object-check transitions (condition 9) of one converted DLC object,
decoded like the engine (0x4d1360, ENGINE.md "Uber condition 9"): record {+4 count, +8 entries of 12 B {link index,
kind, node}}, kind 1 = link in node, kind 2 = link without uber state. Shows which link has to be in which node for
the transition (e.g. dragon slider link 9 Locked -> move). PC file from MODS_DIR, Xbox original next to it.

Usage (from the repository root):
  ../bin/pyt -t 600 work/dlc1_2111/objcheck_records.py OBJECT_NAME MODS_DIR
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
import joint_records as JR


def decode(secs, e, tag):
    r = JR.uber_dtp(secs, e)
    if not r: print('%s: no uber block' % tag); return
    s, d, it, u = r
    U = it[0xc8]; nd = u(U + 8) or 0; D0 = it.get(U + 0xc)
    names = {}
    for m in range(nd):
        D = D0 + 0x54 * m; nb0 = it.get(D + 8)
        names[m] = [P.cstr(d, it[nb0 + 28 * q + 8]) if nb0 + 28 * q + 8 in it else '?' for q in range(u(D + 4) or 0)]
    for m in range(nd):
        D = D0 + 0x54 * m; nb0 = it.get(D + 8)
        for q in range(u(D + 4) or 0):
            nb = nb0 + 28 * q; ta = it.get(nb + 0x10)
            for j in range(u(nb + 0xc) or 0):
                tt = it.get(ta + 4 * j) if ta is not None else None
                if tt is None or u(tt + 0x18) != 9: continue
                rec = it.get(tt + 0x1c)
                to = u(tt + 4)
                print('%s: link %d %s -> %s on object check, record @%s' % (
                    tag, m, names[m][q], names[m][to] if to is not None and to < len(names[m]) else to,
                    ('%#x' % rec) if rec is not None else '?'))
                if rec is None: continue
                n = u(rec + 4) or 0; ent = it.get(rec + 8)
                for k in range(min(n, 32)):
                    if ent is None: break
                    lk, kd, nd_ = struct.unpack_from(('>' if e == 'be' else '<') + 'iii', d, ent + 12 * k)
                    nm = names.get(lk, [])
                    print('    entry %d: link %d kind %d node %d (%s)' % (
                        k, lk, kd, nd_, nm[nd_] if 0 <= nd_ < len(nm) else '-'))


def main(argv):
    if len(argv) != 2:
        print(__doc__); return 2
    pc = PS.Source('dlc', argv[1]).drm(argv[0]); xb = SG.xbox_secs(argv[0], 'ack10.000')
    if not pc or not xb:
        print('not found'); return 2
    decode(pc, 'le', 'PC'); decode(xb, 'be', 'Xbox')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
