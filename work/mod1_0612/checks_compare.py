"""MOD1 proof: every byte check of TruMenu before (a commit, TruMenu.cpp alone) and now (core + modules) - the table rows
{0xADDR, "hex"} and the calls HexBytesAt(<addr expr>, "hex"), compared as multisets (adjacent string literals joined,
hex without spaces, lower case). Read only.

  ../bin/pyt -t 110 work/mod1_0612/checks_compare.py [--base 81bcf2a] [--out FILE]
Exit 0 = the same checks, 1 = a difference (listed).
"""
import collections
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import trumenu_sources  # noqa: E402

LIT = r'"(?:[^"\\]|\\.)*"(?:\s*"(?:[^"\\]|\\.)*")*'
ROW = re.compile(r'\{\s*(0x[0-9a-fA-F]+)\s*,\s*(' + LIT + r')')
CALL = re.compile(r'HexBytesAt\(\s*([^,()]+?)\s*,\s*(' + LIT + r')\s*\)')


def join_literal(text):
    return ''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', text)).replace(' ', '').lower()


def checks(text):
    found = collections.Counter()
    for m in ROW.finditer(text):
        hexs = join_literal(m.group(2))
        if re.fullmatch(r'[0-9a-f]+', hexs or 'x'):
            found[('row', int(m.group(1), 16), hexs)] += 1
    for m in CALL.finditer(text):
        found[('call', m.group(1).strip(), join_literal(m.group(2)))] += 1
    return found


def main(argv):
    rev = argv[argv.index('--base') + 1] if '--base' in argv[:-1] else '81bcf2a'
    out = argv[argv.index('--out') + 1] if '--out' in argv[:-1] else None
    raw = subprocess.run(['git', 'show', '%s:src/asi/TruMenu/TruMenu.cpp' % rev], cwd=ROOT, capture_output=True,
                         check=True).stdout.decode('utf-8')
    before = checks(raw)
    after = checks(trumenu_sources.read_sources())
    lines = ['MOD1 byte checks: base %s %d rows + %d calls, now %d rows + %d calls (core + modules)' % (
        rev, sum(v for k, v in before.items() if k[0] == 'row'), sum(v for k, v in before.items() if k[0] == 'call'),
        sum(v for k, v in after.items() if k[0] == 'row'), sum(v for k, v in after.items() if k[0] == 'call'))]
    gone, new = before - after, after - before
    for k, v in sorted(gone.items(), key=str):
        lines.append('  only before (%d x): %s' % (v, k))
    for k, v in sorted(new.items(), key=str):
        lines.append('  only now (%d x): %s' % (v, k))
    lines.append('result: %s' % ('the same byte checks' if not gone and not new else 'DIFFERENT'))
    text = '\n'.join(lines) + '\n'
    if out:
        with open(out, 'w', encoding='utf-8') as f:
            f.write(text)
    print(text, end='')
    return 0 if not gone and not new else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
