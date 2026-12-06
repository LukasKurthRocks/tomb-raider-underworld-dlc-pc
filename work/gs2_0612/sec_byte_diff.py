"""Byte differences between two sections of two PC DRM files that may carry different ids (read-only, GS2
2026-12-06): the golden shotgun's object data against the base shotgun's. Prints only offsets and the two byte
values, raw list to --out.

Usage (repo root): ../bin/pyt -t 100 work/gs2_0612/sec_byte_diff.py A.drm TYPE:ID B.drm TYPE:ID --out OUT.txt
"""
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW, drm_reloc as R


def sec(path, key):
    t, i = [int(x) for x in key.split(':')]
    D = DW.read(open(path, 'rb').read(), 'le')
    for s in D.sections:
        if s.type == t and s.id == i:
            r = R.parse(bytes(s.reloc), 'le')
            return bytes(s.data), set(r.internal) if isinstance(r.internal, dict) else set(o for o, _ in r.internal)
    raise SystemExit('section %s not in %s' % (key, path))


def main(argv):
    out = None
    if '--out' in argv: k = argv.index('--out'); out = argv[k + 1]; del argv[k:k + 2]
    a, ra = sec(argv[0], argv[1]); b, rb = sec(argv[2], argv[3])
    L = ['sizes %d / %d, relocated pointer slots %d / %d, same slot offsets: %s' % (
        len(a), len(b), len(ra), len(rb), ra == rb)]
    n = 0
    for o in range(min(len(a), len(b))):
        if a[o] != b[o]:
            n += 1; L.append('+0x%04x  %02x  %02x%s' % (o, a[o], b[o], '  (pointer slot)' if (o & ~3) in ra else ''))
    L.append('%d differing bytes' % n)
    text = '\n'.join(L) + '\n'
    if out: open(out, 'w', encoding='utf-8').write(text); print(L[0] + '\n' + L[-1] + '\n-> ' + out)
    else: sys.stdout.write(text)


if __name__ == '__main__':
    main(sys.argv[1:])
