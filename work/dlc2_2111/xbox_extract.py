"""Read-only on the packs: extract named DRMs from the Xbox DLC packs (input/xbox-dlc/*/pack*.000), decode CDRM and
write the raw big-endian DRM to OUT_DIR/<name>.drm (truth for the upstream B272 / B273 / B275 checks, 2026-11-21).
Every pack record whose file name (Yura Xenon list) ends with one of the names is written; several records of the
same name with different content are written as <name>.<spec>.drm.

Usage (from the repository root):
  ../bin/pyt -t 1800 work/dlc2_2111/xbox_extract.py OUT_DIR NAME[,NAME..]
"""
import sys, os, glob, hashlib
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
from archive import Archive
from names import load, L
from drm import cdrm_decode

PACKS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'input', 'xbox-dlc', '*', 'pack*.000')


def main(argv):
    out = argv[0]; want = [n.lower() for n in argv[1].split(',')]
    xn = load(L + 'Tomb Raider Underworld (Xenon).txt')
    os.makedirs(out, exist_ok=True)
    seen = {}
    for path in sorted(glob.glob(PACKS)):
        A = Archive(path, 'be')
        for r in A.idx:
            name = xn.get(r['hash'])
            if not name: continue
            base = name.replace('\\', '/').split('/')[-1].lower()
            stem = base[:-4] if base.endswith('.drm') else base
            if stem not in want: continue
            raw = cdrm_decode(A.read(r), 'be')
            h = hashlib.md5(raw).hexdigest()
            if h in seen.get(stem, {}):
                continue
            q = os.path.join(out, stem + ('' if stem not in seen else '.%x' % r['spec']) + '.drm')
            open(q, 'wb').write(raw)
            seen.setdefault(stem, {})[h] = q
            print('%s %s spec 0x%x -> %s (%d bytes, md5 %s)' % (os.path.basename(os.path.dirname(path))[:8],
                  os.path.basename(path), r['spec'], q, len(raw), h))
    missing = [n for n in want if n not in seen]
    print('missing: %s' % (', '.join(missing) or 'none'))
    return 1 if missing else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
