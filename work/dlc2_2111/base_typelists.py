"""Read-only: rule proof for tools/typelist_mask_order_fix.py L1 on the base game's own Xbox -> PC conversion - for each
base player pair, walk the jump-mode filter type lists in the player DTP of both (DTP ids differ, the section with the
player block is taken) and count lists whose PC bytes equal the Xbox bytes (kept), are a byte permutation per word
(swapped) or differ otherwise (2026-11-21).

Usage (from the repository root):
  ../bin/pyt -t 600 work/dlc2_2111/base_typelists.py XBOX.drm PC.drm [XBOX.drm PC.drm ..]
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW
import player_block_fix as PB
import typelist_mask_order_fix as T


def player_sec(path, e):
    D = DW.read(open(path, 'rb').read(), e)
    b = PB.block(D, e)
    return D.sections[b[0]] if b else None


def main(argv):
    tot = {'kept': 0, 'swapped': 0, 'other': 0}
    for xp, pp in zip(argv[0::2], argv[1::2]):
        x = player_sec(xp, 'be'); p = player_sec(pp, 'le')
        if x is None or p is None:
            print('%s: no player block' % os.path.basename(pp)); continue
        A = T.typelists(p.data, p.reloc, 'le'); B = T.typelists(x.data, x.reloc, 'be')
        c = {'kept': 0, 'swapped': 0, 'other': 0}
        same_walk = [n for _, n, _ in A] == [n for _, n, _ in B]
        for (pa, n, _), (xa, _, _) in zip(A, B):
            m = (n + 3) & ~3
            h = bytes(p.data[pa:pa + m]); w = bytes(x.data[xa:xa + m])
            k = 'kept' if h == w else ('swapped' if T._perm_words(h, w) else 'other')
            c[k] += 1; tot[k] += 1
        print('%s (PC DTP %d / Xbox DTP %d): lists PC %d Xbox %d, same walk %s, kept %d, swapped %d, other %d' % (
            os.path.basename(pp), p.id, x.id, len(A), len(B), same_walk, c['kept'], c['swapped'], c['other']))
    print('total: kept %d, swapped %d, other %d' % (tot['kept'], tot['swapped'], tot['other']))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
