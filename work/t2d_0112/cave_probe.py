"""t2d_0112 (read-only): where is free room for a small code cave in the PC tru.exe?

Prints the section table of every exe given and, for .text, the zero run at its end (file bytes) and which catalogue
sites (docs/data/exe_patches.json) lie in that run. A cave for an own patch must lie in the zero run of every exe
given (Steamless, B138, B270) and outside every catalogue site, so it never collides with an upstream entry.

Usage (from the repository root):
  ../bin/pyt -t 120 work/t2d_0112/cave_probe.py EXE [EXE ...]
Only addresses, sizes and md5 values are printed. Exit 0.
"""
import json
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO, 'tools'))
import exe_patches as X  # noqa: E402


def zero_tail(pe, name):
    for sname, sva, vsize, rptr, rsize in pe.sections:
        if sname != name:
            continue
        end = rptr + rsize
        pos = end
        while pos > rptr and pe.data[pos - 1] == 0:
            pos -= 1
        return sva + (pos - rptr), sva + rsize, vsize
    return None


def catalogue_sites(lo, hi):
    cat = json.load(open(os.path.join(REPO, 'docs', 'data', 'exe_patches.json'), 'r', encoding='utf-8'))
    out = []
    for entry in cat['patches']:
        for site in entry['sites']:
            va = int(site['va'], 16)
            if va < hi and lo < va + site['len']:
                out.append((va, site['len'], entry['id']))
    return sorted(out)


def main(argv):
    tails = []
    for path in argv:
        data = open(path, 'rb').read()
        pe = X.Pe(data)
        print('%s md5 %s' % (os.path.basename(path), X.md5(data)))
        for name, sva, vsize, rptr, rsize in pe.sections:
            print('  %-8s va 0x%08x vsize 0x%07x raw 0x%07x @0x%07x' % (name, sva, vsize, rsize, rptr))
        tail = zero_tail(pe, '.text')
        tails.append(tail)
        print('  .text zero run 0x%x .. 0x%x (%d B), section end by vsize 0x%x' % (tail[0], tail[1], tail[1] - tail[0],
                                                                                  pe.sections[0][1] + tail[2]))
    lo = max(t[0] for t in tails)
    hi = min(t[1] for t in tails)
    print('common zero run of .text: 0x%x .. 0x%x (%d B)' % (lo, hi, hi - lo))
    for va, length, ident in catalogue_sites(lo - 0x400, hi):
        print('  catalogue site 0x%x %d B  %s' % (va, length, ident))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
