"""DLC1 2111 helper (read-only, 2026-11-21): byte-order check of every DTP (type 7) and object (type 11) section of
one DLC object DRM, converted PC file (game mods folder) against the decoded Xbox original (work/generic/dlc_drms.pkl).
Sections are paired by (type, id), else by their order within the type. Per non-relocated 32-bit word:
  same   PC == Xbox bytes (an all-zero / palindrome word counts here)
  u32    PC == the Xbox word byte-reversed (u32 / float)
  u16    PC == each Xbox half byte-reversed in place (u16 pair)
  other  none of these (a remapped id, a changed value - or a wrong conversion)
Words with a relocation on either side are skipped. Output is game data: redirect it to the local results folder.

Usage (from the repository root):
  ../bin/pyt -t 600 work/dlc1_2111/dtp_order_check.py OBJECT_NAME MODS_DIR [--pack ack10.000] [--list N] [--sid ID]
  --list N  print up to N 'other' / 'u16' words per section (default 20)
  --sid ID  only this section id
  --show H,H  also print these word offsets (hex) whatever their class
Exit code: 0 = done, 2 = usage / not found.
"""
import sys, os, struct, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
sys.path.insert(0, HERE)
import puzzle_switch_scan as PS
import drm_reloc as R
import slider_graph as SG


def relocs(s, e):
    r = R.parse(bytes(s['reloc']), e)
    out = set(o - o % 4 for o in r.pointer_offsets())
    out |= set(o - o % 4 for o in r.id_offsets())
    return out


def main(argv):
    n = 20; sid = None; pack = 'ack10.000'; show = set()
    if '--show' in argv:
        k = argv.index('--show'); show = set(int(x, 16) for x in argv[k + 1].split(',')); del argv[k:k + 2]
    if '--list' in argv: k = argv.index('--list'); n = int(argv[k + 1]); del argv[k:k + 2]
    if '--sid' in argv: k = argv.index('--sid'); sid = int(argv[k + 1]); del argv[k:k + 2]
    if '--pack' in argv: k = argv.index('--pack'); pack = argv[k + 1]; del argv[k:k + 2]
    if len(argv) != 2:
        print(__doc__); return 2
    name, mods = argv
    pc = PS.Source('dlc', mods).drm(name)
    xb = SG.xbox_secs(name, pack)
    if not pc or not xb:
        print('not found'); return 2
    for ty in (7, 11):
        P = [s for s in pc if s['type'] == ty]; X = [s for s in xb if s['type'] == ty]
        xid = {s['id']: s for s in X}
        for i, p in enumerate(P):
            if sid is not None and p['id'] != sid: continue
            x = xid.get(p['id']) or (X[i] if i < len(X) else None)
            if x is None or not p.get('data') or not x.get('data'):
                print('type %d id %d: no pair' % (ty, p['id'])); continue
            a = bytes(p['data']); b = bytes(x['data'])
            skip = relocs(p, 'le') | relocs(x, 'be')
            cnt = collections.Counter(); lst = []
            for o in range(0, min(len(a), len(b)) - 3, 4):
                if o in skip: cnt['reloc'] += 1; continue
                wa = a[o:o + 4]; wb = b[o:o + 4]
                if wa == wb: c = 'same'
                elif wa == wb[::-1]: c = 'u32'
                elif wa == wb[1::-1] + wb[:1:-1]: c = 'u16'
                else: c = 'other'
                cnt[c] += 1
                if (c in ('other', 'u16') and len(lst) < n) or o in show:
                    lst.append('    +%#06x %s PC %s Xbox %s (f %.4g / %.4g)' % (
                        o, c, wa.hex(), wb.hex(), struct.unpack('<f', wa)[0], struct.unpack('>f', wb)[0]))
            print('type %d id %d (Xbox id %d) size PC %d Xbox %d: %s' % (ty, p['id'], x['id'], len(a), len(b),
                                                                     dict(cnt)))
            for ln in lst: print(ln)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
