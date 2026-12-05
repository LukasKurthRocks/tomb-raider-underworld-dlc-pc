"""PU2 (2026-12-06), read-only: which script sections refer to given function entries of one native type script?

Walks every DRM record of the given archives (or every *.drm below a folder) and lists the external relocations that
point into script (8:SID) at one of the given offsets (function entries: root +0x38 table, 0x1c bytes each). For a
hit the three words before the relocated word are printed (the pushed arguments of the call).

Usage (from the repository root):
  ../bin/pyt -t 280 work/pu2_0612/native_refs.py SID OFF[,OFF..] --out OUT.txt SOURCE [SOURCE ...]
  SOURCE = be:ARCHIVE.000 (Xbox, big endian) | le:ARCHIVE.000 (PC) | a folder of PC DRM files
The full list goes to OUT.txt (raw data, stays outside the repository); stdout carries numbers only.
"""
import sys, os, struct, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
import drm_reloc as R
from archive import Archive
from drm import cdrm_decode, sections_with_data


def records(src):
    """yield (label, sections, endian)"""
    if os.path.isdir(src):
        for dp, dn, fn in os.walk(src):
            for f in sorted(fn):
                if not f.lower().endswith('.drm'):
                    continue
                raw = open(os.path.join(dp, f), 'rb').read()
                yield f, raw, 'le'
        return
    e, path = src.split(':', 1)
    a = Archive(path, e)
    for r in a.idx:
        if r['spec'] != 0xffffffff:
            continue
        yield '%s#%08x' % (os.path.basename(path), r['hash']), a.read(r), e


def scan(label, raw, e, sid, offs, st, lines, hist):
    try:
        secs = sections_with_data(cdrm_decode(raw, e), e)[1]
    except Exception:
        st['not a DRM'] += 1
        return
    st['DRM records'] += 1
    E = '>' if e == 'be' else '<'
    for s in secs:
        if not s['reloc']:
            continue
        try:
            rel = R.parse(s['reloc'], e)
        except Exception:
            st['reloc parse errors'] += 1
            continue
        for si, so, do in rel.external:
            if si >= len(secs) or secs[si]['type'] != 8 or secs[si]['id'] != sid:
                continue
            st['relocations into 8:%d' % sid] += 1
            hist[do] += 1
            if do not in offs:
                continue
            st['HIT +0x%x' % do] += 1
            d = s['data']
            before = ' '.join('%08x' % struct.unpack_from(E + 'I', d, so - 4 * k)[0] for k in (3, 2, 1) if so >= 4 * k)
            lines.append('%s: section %d:%d +0x%x -> 8:%d +0x%x ; words before: %s' % (
                label, s['type'], s['id'], so, sid, do, before))


def main(argv):
    out = argv[argv.index('--out') + 1]
    del argv[argv.index('--out'):argv.index('--out') + 2]
    sid = int(argv[0])
    offs = {int(x, 0) for x in argv[1].split(',')}
    lines = []
    for src in argv[2:]:
        st, hist = collections.Counter(), collections.Counter()
        lines.append('== ' + os.path.basename(src.replace(':', '/')))
        scan_all(src, sid, offs, st, lines, hist)
        lines.append('   entry histogram (function index = (offset - first) / 0x1c): ' + ' '.join(
            '+0x%x:%d' % (o, n) for o, n in sorted(hist.items())))
        print('%s: %s' % (os.path.basename(src.replace(':', '/')), dict(sorted(st.items()))))
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')


def scan_all(src, sid, offs, st, lines, hist):
    for label, raw, e in records(src):
        scan(label, raw, e, sid, offs, st, lines, hist)


if __name__ == '__main__':
    if len(sys.argv) < 6:
        sys.exit(__doc__)
    main(sys.argv[1:])
