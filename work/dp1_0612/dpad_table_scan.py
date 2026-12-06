"""DP1 (2026-12-06), helper: look for tables in a PE (tru.exe) or any binary that hold the four gameplay D-pad
actions of the input map set 2 (61 right, 63 up, 64 left, 66 down; PC generalbank DTP 47) close together, as u8,
u16 or u32 values (read-only). Finding: workspace docs/Befund-DP1-0612.md.

Usage (repo root): ../bin/pyt -t 110 work/dp1_0612/dpad_table_scan.py FILE [--window 8] [--values 61,63,64,66]
            [--le|--be] [--out OUT.txt]
A hit = a window of `window` consecutive elements that contains every value at least once.
"""
import sys, struct


def opt(argv, name, default):
    if name not in argv: return default
    k = argv.index(name); v = argv[k + 1]; del argv[k:k + 2]; return v


def scan(data, size, endian, values, window):
    fmt = {1: 'B', 2: endian + 'H', 4: endian + 'I'}[size]
    hits = []
    for align in range(size):
        n = (len(data) - align) // size
        if n <= 0: continue
        arr = struct.unpack_from('%s%d%s' % (endian if size > 1 else '', n, fmt[-1]), data, align)
        for k in range(0, n - window + 1):
            if arr[k] not in values: continue
            win = arr[k:k + window]
            if all(v in win for v in values):
                hits.append((align + k * size, win))
    return hits


def main(argv):
    window = int(opt(argv, '--window', '8'))
    values = set(int(x) for x in opt(argv, '--values', '61,63,64,66').split(','))
    out = opt(argv, '--out', None)
    endian = '>' if '--be' in argv else '<'
    argv = [a for a in argv if a not in ('--le', '--be')]
    data = open(argv[0], 'rb').read()
    lines = []
    for size in (1, 2, 4):
        hits = scan(data, size, endian, values, window)
        seen = set()
        for off, win in hits:
            key = off // 64
            if key in seen: continue
            seen.add(key)
            lines.append('u%d file+0x%08x  %s' % (size * 8, off, ' '.join(str(x) for x in win)))
        lines.append('u%d: %d hit(s)' % (size * 8, len(hits)))
    text = '\n'.join(lines) + '\n'
    if out:
        with open(out, 'w', encoding='utf-8', newline='\n') as f: f.write(text)
        print('%s: %d lines' % (out, len(lines)))
    else:
        print(text, end='')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
