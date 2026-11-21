"""DLC1 2111 helper (read-only, 2026-11-21): uber graph of one DLC object, converted PC file (game mods folder)
next to the decoded Xbox original (work/generic/dlc_drms.pkl, pack 'ack10.000' = DLC 1). Prints per DESC (link)
the start node, the nodes with their transitions (to, condition, argument) and action kinds, plus the command table,
for both sides, and flags every difference. Output is game data: redirect it to the local results folder.

Usage (from the repository root):
  ../bin/pyt -t 600 work/dlc1_2111/slider_graph.py OBJECT_NAME MODS_DIR [--pack ack10.000] [--raw]
  --raw  also print every DESC word by word (both sides)
Exit code: 0 = same graph, 1 = differences, 2 = usage / not found.
"""
import sys, os, pickle, struct
HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, '..', '..', 'tools')
sys.path.insert(0, TOOLS)
import puzzle_switch_scan as PS
import drm_reloc as R

GEN = os.path.join(HERE, '..', 'generic')


def xbox_secs(name, pack):
    C = pickle.load(open(os.path.join(GEN, 'dlc_drms.pkl'), 'rb'))
    base = lambda n: os.path.splitext(n.replace('\\', '/').split('/')[-1])[0].lower()
    hits = [(k, v) for k, v in C.items() if k[0] == pack and base(k[1]) == name.lower()]
    if not hits: return None
    return hits[0][1][1]


def show(tag, oi):
    out = []
    out.append('%s: DTP %s, %d DESC, %d commands' % (tag, oi.dtp, len(oi.descs), len(oi.cmds)))
    for k, D in enumerate(oi.descs):
        st = D['start']
        sn = D['nodes'][st]['name'] if st is not None and st < len(D['nodes']) else '?'
        out.append('  link %d start %s (%s)' % (k, st, sn))
        for q, n in enumerate(D['nodes']):
            tr = ', '.join('->%s c%s a%s' % (t, c, a) for t, c, a in n['trans'])
            out.append('    node %d %-20s acts %s | %s' % (q, n['name'], n['acts'], tr))
    for c, recs in enumerate(oi.cmds):
        out.append('  cmd %d: %s' % (c, recs))
    return out


def raw_descs(tag, secs, e):
    E = '>' if e == 'be' else '<'
    for s in secs or []:
        if s['type'] != 7 or not s.get('data'): continue
        d = bytes(s['data']); it = dict(R.parse(bytes(s['reloc']), e).internal)
        u = lambda o: struct.unpack_from(E + 'I', d, o)[0] if 0 <= o <= len(d) - 4 else None
        U = it.get(0xc8)
        if U is None or u(U + 4) not in (PS.UBER_MAGIC, PS.UBER_MAGIC_BE): continue
        nd = u(U + 8) or 0; D0 = it.get(U + 0xc)
        print('%s raw: DTP %d uber %#x, %d DESC at %#x' % (tag, s['id'], U, nd, D0))
        for m in range(nd):
            D = D0 + 0x54 * m
            ws = []
            for k in range(0x54 // 4):
                p = D + 4 * k
                v = u(p)
                ws.append(('%08x' % v) + ('*' if p in it else ''))
            print('  DESC %2d: %s' % (m, ' '.join(ws)))
        return


def main(argv):
    raw = '--raw' in argv; argv = [a for a in argv if a != '--raw']
    pack = 'ack10.000'
    if '--pack' in argv:
        k = argv.index('--pack'); pack = argv[k + 1]; del argv[k:k + 2]
    if len(argv) != 2:
        print(__doc__); return 2
    name, mods = argv
    S = PS.Source('dlc', mods)
    pc = S.drm(name)
    xb = xbox_secs(name, pack)
    if not pc or not xb:
        print('not found: pc %s xbox %s' % (bool(pc), bool(xb))); return 2
    if xb and 'reloc' not in xb[0]:
        print('xbox section keys: %s' % sorted(xb[0].keys())); return 2
    a = show('PC', PS.ObjInfo(pc, 'le'))
    b = show('Xbox', PS.ObjInfo(xb, 'be'))
    for ln in a: print(ln)
    for ln in b: print(ln)
    diff = 0
    for i in range(max(len(a), len(b))):
        x = a[i] if i < len(a) else '-'; y = b[i] if i < len(b) else '-'
        if x.split(':', 1)[-1] != y.split(':', 1)[-1] and i:
            print('DIFF %d\n  PC   %s\n  Xbox %s' % (i, x, y)); diff += 1
    if raw:
        raw_descs('PC', pc, 'le'); raw_descs('Xbox', xb, 'be')
    print('differences: %d' % diff)
    return 1 if diff else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
