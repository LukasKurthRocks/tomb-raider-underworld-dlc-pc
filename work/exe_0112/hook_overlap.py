"""exe_0112: plugin addresses against the exe patch catalogue (read-only).

Collects every hex literal in the plugin sources (src/asi/<plugin>/*.cpp / *.h; the crash-diagnostics plugin of the
colleague and third_party are skipped and never opened) that looks like a tru.exe address, and lists each one whose
window [A, A + WINDOW) touches a catalogue site. WINDOW covers a hook (5..9 bytes) or a byte check (up to 32 bytes)
that starts at A. Each hit is printed with the source line so it can be classified by hand.

Usage (from the repository root):
  ../bin/pyt -t 120 work/exe_0112/hook_overlap.py --out OUT.tsv [--window 32]
"""
import argparse
import json
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LIT = re.compile(r'0x([0-9a-fA-F]{6,8})\b')
LO, HI = 0x401000, 0x1300000
SKIP = ('third_party',)


def skip_dir(name):
    return name in SKIP or 'truguard' in name.lower()


def sources(root):
    for plugin in sorted(os.listdir(root)):
        if skip_dir(plugin) or not os.path.isdir(os.path.join(root, plugin)):
            continue
        for base, dirs, files in os.walk(os.path.join(root, plugin)):
            dirs[:] = [d for d in dirs if not skip_dir(d)]
            for name in sorted(files):
                if name.endswith(('.cpp', '.h', '.hpp')):
                    yield plugin, os.path.join(base, name)


def sites():
    cat = json.load(open(os.path.join(REPO, 'docs', 'data', 'exe_patches.json'), encoding='utf-8'))
    out = []
    for entry in cat['patches']:
        for site in entry['sites']:
            if site.get('kind') == 'section':
                continue
            lo = int(site['va'], 16)
            out.append((lo, lo + site['len'], entry['id']))
    return out


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', required=True)
    ap.add_argument('--window', type=int, default=32)
    a = ap.parse_args(argv)
    spans = sites()
    rows = []
    files = 0
    literals = 0
    plugins = set()
    for plugin, path in sources(os.path.join(REPO, 'src', 'asi')):
        files += 1
        plugins.add(plugin)
        for number, line in enumerate(open(path, encoding='utf-8', errors='replace'), 1):
            for match in LIT.finditer(line):
                value = int(match.group(1), 16)
                if not LO <= value < HI:
                    continue
                literals += 1
                for lo, hi, ident in spans:
                    if lo < value + a.window and value < hi:
                        rows.append((ident, '0x%x' % lo, plugin, os.path.relpath(path, REPO).replace(os.sep, '/'), number,
                                     '0x%x' % value, line.strip()[:160]))
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out, 'w', encoding='utf-8', newline='\n') as handle:
        handle.write('entry\tsite\tplugin\tfile\tline\taddress\ttext\n')
        for row in sorted(rows):
            handle.write('\t'.join(str(x) for x in row) + '\n')
    print('plugins %d (%s), files %d, address literals %d, hits %d -> %s' % (
        len(plugins), ', '.join(sorted(plugins)), files, literals, len(rows), a.out))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
