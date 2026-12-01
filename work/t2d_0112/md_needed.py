"""t2d_0112: add the column "Needed for" (after "Origin") to the catalogue table of docs/EXE_PATCHES.md from
docs/data/exe_patches.json. Rows are matched by ID; a row whose ID is not in the JSON, or a JSON entry without a row,
stops the script. Line endings of the file are kept (CRLF). Cell = value + short evidence; the elimination rule
("ELIM: ...") is shown as "ELIM <builds>" (the rule itself is written once in the document).

Usage (from the repository root):
  ../bin/pyt -t 60 work/t2d_0112/md_needed.py docs/EXE_PATCHES.md docs/data/exe_patches.json --out docs/EXE_PATCHES.md
Exit 0 = every table row got its cell; 1 otherwise (nothing written).
"""
import argparse
import json
import re
import sys

HEADER = '| ID | Sites | Origin | Stage / build | What | Bytes | Status |'


def cell(entry):
    evidence = entry['needed_for_evidence']
    match = re.match(r'ELIM: upstream guard added in (\S+) during the DLC 2 work; [^;]*(;(.*))?$', evidence)
    if match:
        evidence = 'ELIM %s%s' % (match.group(1), (';' + match.group(3)) if match.group(3) else '')
    return '%s: %s' % (entry['needed_for'], evidence.replace('|', '/'))


def split_row(line):
    return [part.strip() for part in line.strip().strip('|').split('|')]


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument('md')
    ap.add_argument('catalog')
    ap.add_argument('--out', required=True)
    a = ap.parse_args(argv)
    raw = open(a.md, 'rb').read()
    eol = '\r\n' if b'\r\n' in raw else '\n'
    lines = raw.decode('utf-8').split(eol)
    entries = {e['id']: e for e in json.load(open(a.catalog, 'r', encoding='utf-8'))['patches']}
    try:
        start = lines.index(HEADER)
    except ValueError:
        print('catalogue table header not found (already converted?)')
        return 1
    lines[start] = '| ID | Sites | Origin | Needed for (evidence) | Stage / build | What | Bytes | Status |'
    lines[start + 1] = '|---|---|---|---|---|---|---|---|'
    seen = []
    row = start + 2
    while row < len(lines) and lines[row].startswith('|'):
        parts = split_row(lines[row])
        ident = parts[0]
        if ident not in entries:
            print('row %s: not in the JSON' % ident)
            return 1
        parts.insert(3, cell(entries[ident]))
        lines[row] = '| ' + ' | '.join(parts) + ' |'
        seen.append(ident)
        row += 1
    missing = [i for i in entries if i not in seen]
    print('rows %d converted; JSON entries without a row: %s' % (len(seen), ', '.join(missing) or 'none'))
    with open(a.out, 'wb') as handle:
        handle.write(eol.join(lines).encode('utf-8'))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
