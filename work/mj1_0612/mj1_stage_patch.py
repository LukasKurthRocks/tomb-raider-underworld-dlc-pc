"""Write a zero-context patch that adds only MJ1's own rows to the index versions of three docs (MJ1 2026-12-06).

Other agents edit the same files at the same time; their changes must not be staged. For each file the row that starts
with MJ1's marker is taken from the working tree (line ending dropped), and the line number of the anchor row (the row
it was inserted after) is looked up in the index version (`git show :path`). The patch is applied by the caller with
`git apply --cached --unidiff-zero PATCH`.

Usage (from the repository root):
  ../bin/pyt -t 110 work/mj1_0612/mj1_stage_patch.py --out work/mj1_0612/mj1_index.patch
Exit code: 0 = patch written, 1 = a marker or anchor not found (nothing written), 2 = usage error.
"""
import sys, subprocess

ROWS = [
    ('docs/ENGINE.md', "| How the game keeps Thor's hammer (MJ1", '| Player message 35 '),
    ('docs/TRU-Knowledge.md', "| How the game keeps Thor's hammer, and what that means", '| Why a reset relic had no pickup prompt'),
    ('CHANGELOG.md', '| 2026-12-06 | Docs only (MJ1', '| 2026-12-06 | Docs + one read-only script (RR1'),
]


def lines_of(text):
    return [ln.rstrip('\r') for ln in text.split('\n')]


def main(argv):
    if len(argv) != 2 or argv[0] != '--out':
        print(__doc__); return 2
    out = []
    for path, marker, anchor in ROWS:
        work = lines_of(open(path, 'r', encoding='utf-8', newline='').read())
        mine = [ln for ln in work if ln.startswith(marker)]
        if len(mine) != 1:
            print('%s: %d rows with the marker' % (path, len(mine))); return 1
        idx = lines_of(subprocess.run(['git', 'show', ':' + path], capture_output=True, check=True).stdout.decode('utf-8'))
        if any(ln.startswith(marker) for ln in idx):
            print('%s: already in the index' % path); return 1
        hits = [k for k, ln in enumerate(idx) if ln.startswith(anchor)]
        if len(hits) != 1:
            print('%s: %d anchor rows in the index' % (path, len(hits))); return 1
        n = hits[0] + 1                      # 1-based line number of the anchor
        out += ['diff --git a/%s b/%s' % (path, path), '--- a/%s' % path, '+++ b/%s' % path,
                '@@ -%d,0 +%d @@' % (n, n + 1), '+' + mine[0]]
        print('%s: after index line %d (%d chars)' % (path, n, len(mine[0])))
    with open(argv[1], 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(out) + '\n')
    print('patch -> %s' % argv[1])
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
