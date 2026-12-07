"""PR-G (2026-12-07): compare the fixed copies of `uidebugtext_fix.py fix` with the original tree and with our own fixed
build - read-only.

For every DRM in FIXED_DIR:
  - original md5 against a md5 list of the original tree (MD5_LIST: lines 'md5  name' or 'name<TAB>md5'; optional)
  - decoded DRM, original vs fixed: number of sections, headers, relocations equal; every differing byte collected
    as (section id, word offset) -> the number of changed words
  - each changed word against OURS_DIR (our fixed build of the same file): same section id, same offset, same bytes?
Exit 1 when a header / relocation differs, a changed word differs from OURS_DIR or an original md5 does not match.

Usage (from trudlcport):
  ../bin/pyt -t 110 work/prg_0612/prg_fixcheck_compare.py ORIG_DIR FIXED_DIR OURS_DIR [--md5 MD5_LIST]
"""
import sys, os, hashlib, re
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW


def md5_list(path):
    out = {}
    for line in open(path, encoding='utf-8', errors='replace'):
        m = re.search(r'\b([0-9a-f]{32})\b', line)
        if not m: continue
        rest = (line[:m.start()] + ' ' + line[m.end():]).strip()
        name = rest.split()[-1].lstrip('*') if rest.split() else ''      # md5sum binary mark '*name'
        out[os.path.basename(name.replace('\\', '/')).lower()] = m.group(1)
    return out


def main(argv):
    md5s = {}
    if '--md5' in argv:
        k = argv.index('--md5'); md5s = md5_list(argv[k + 1]); del argv[k:k + 2]
    orig_dir, fixed_dir, ours_dir = argv
    bad = files = words = same = 0
    for root, _, names in os.walk(fixed_dir):
        for n in sorted(names):
            if not n.endswith('.drm'): continue
            rel = os.path.relpath(os.path.join(root, n), fixed_dir)
            raw0 = open(os.path.join(orig_dir, rel), 'rb').read()
            raw1 = open(os.path.join(fixed_dir, rel), 'rb').read()
            m0 = hashlib.md5(raw0).hexdigest()
            ok_md5 = md5s.get(n.lower())
            if md5s and ok_md5 != m0: bad += 1; print('%s: original md5 %s, list %s' % (rel, m0, ok_md5))
            A, B = DW.read(raw0, 'le'), DW.read(raw1, 'le')
            if len(A.sections) != len(B.sections): bad += 1; print('%s: section count differs' % rel); continue
            O = DW.read(open(os.path.join(ours_dir, rel), 'rb').read(), 'le')
            osec = {(s.type, s.id): bytes(s.data) for s in O.sections}
            changed = set()
            for a, b in zip(A.sections, B.sections):
                if (a.type, a.id, bytes(a.reloc), len(a.data)) != (b.type, b.id, bytes(b.reloc), len(b.data)):
                    bad += 1; print('%s: section %d header / relocation differs' % (rel, a.id)); continue
                if a.data == b.data: continue
                for i in range(len(a.data)):
                    if a.data[i] != b.data[i]: changed.add((a.type, a.id, i // 4 * 4))
            nsame = 0
            for t, sid, o in sorted(changed):
                bw = next(bytes(s.data[o:o + 4]) for s in B.sections if (s.type, s.id) == (t, sid))
                ow = osec.get((t, sid), b'')[o:o + 4]
                if bw == ow: nsame += 1
                else: bad += 1; print('%s: 8:%d +%#x fixed %s ours %s' % (rel, sid, o, bw.hex(), ow.hex()))
            files += 1; words += len(changed); same += nsame
            print('%-40s md5 %s -> %s, %d words changed, %d = our build%s' % (
                rel, m0, hashlib.md5(raw1).hexdigest(), len(changed), nsame,
                ', original md5 = list' if md5s and ok_md5 == m0 else ''))
    print('files %d, words changed %d, equal to our build %d, faults %d' % (files, words, same, bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
