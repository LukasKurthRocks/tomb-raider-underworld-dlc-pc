"""MOD1 proof "the same as before": TruMenu's tables before (a commit, TruMenu.cpp alone) and now (the working tree,
core + modules spliced by tools/trumenu_sources.py) - entry by entry.

Tables: kOpts (INI keys, in DefaultIniText order), kItems (command items, in `menu list` order), every bar row table
kQb* (QbRow, page order), kQbHelp (help rows). An entry is compared as its text without comments and white space.

  ../bin/pyt -t 110 work/mod1_0612/menu_tables.py [--base 81bcf2a] [--out FILE]

Exit 0 = every table equal except the differences listed in EXPECTED (printed as "expected"); 1 = other differences.
The base file is written to <workspace>/local_results/mod1_0612/base/TruMenu.cpp (git show, read only).
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import trumenu_sources  # noqa: E402

BASE_DIR = os.path.join(os.path.dirname(ROOT), 'local_results', 'mod1_0612', 'base')
TABLE_HEAD = re.compile(r'^(?:const )?(OptDef|Item|QbRow|QbHelp) (k\w+)\[\] = \{[^\n]*\n', re.M)
# the differences MOD1 makes on purpose
EXPECTED = {
    'kOpts': 'two new keys at the end: [Modules] HideOff, [Modules] Golden',
    'kItems': 'golden.sentence now right after golden.pda (the module table), before hints.nofreeze (was after it); '
              'new item menu.modules at the end; reward.reset takes its value from ValRewardReset (= golden.state\'s '
              'value through the item, was ValGoldenState directly)',
    'kQbHelp': 'golden.sentence help row now with the other golden.* rows (lookup by id, order without effect)',
}


def strip_comments(text):
    out, i, n, in_str = [], 0, len(text), False
    while i < n:
        c = text[i]
        if in_str:
            out.append(c)
            if c == '\\' and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if c == '"':
                in_str = False
            i += 1
            continue
        if c == '"':
            in_str = True
            out.append(c)
            i += 1
            continue
        if text.startswith('//', i):
            j = text.find('\n', i)
            i = n if j < 0 else j
            continue
        out.append(c)
        i += 1
    return ''.join(out)


def entries(body):
    """Top-level {...} entries of a table body (string literals respected), white space collapsed."""
    body = strip_comments(body)
    res, depth, start, in_str, i = [], 0, -1, False, 0
    while i < len(body):
        c = body[i]
        if in_str:
            if c == '\\':
                i += 2
                continue
            if c == '"':
                in_str = False
        elif c == '"':
            in_str = True
        elif c == '{':
            if depth == 0:
                start = i
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                res.append(re.sub(r'\s+', ' ', body[start:i + 1]))
        i += 1
    return res


def tables(text):
    found = {}
    for m in TABLE_HEAD.finditer(text):
        end = text.find('\n};', m.end())
        if end < 0 or m.group(2) in found:
            continue
        found[m.group(2)] = entries(text[m.end():end + 1])
    return found


def base_text(rev):
    os.makedirs(BASE_DIR, exist_ok=True)
    raw = subprocess.run(['git', 'show', '%s:src/asi/TruMenu/TruMenu.cpp' % rev], cwd=ROOT, capture_output=True,
                         check=True).stdout
    path = os.path.join(BASE_DIR, 'TruMenu.cpp')
    with open(path, 'wb') as f:
        f.write(raw)
    return raw.decode('utf-8').replace('\r\n', '\n')


def first_id(entry):
    m = re.match(r'\{\s*"([^"]*)",\s*"([^"]*)"', entry)
    return m.groups() if m else (entry[:40],)


def compare(name, before, after, lines):
    if before == after:
        lines.append('%-14s equal (%d entries)' % (name, len(before)))
        return True
    added = [e for e in after if e not in before]
    removed = [e for e in before if e not in after]
    same_set = sorted(before) == sorted(after)
    kind = 'expected' if name in EXPECTED else 'DIFFERENT'
    lines.append('%-14s %s: before %d, after %d entries; %d added, %d removed%s' % (
        name, kind, len(before), len(after), len(added), len(removed), ', same entries in another order' if same_set else ''))
    for e in added:
        lines.append('    + %s' % ' / '.join(first_id(e)))
    for e in removed:
        lines.append('    - %s' % ' / '.join(first_id(e)))
    if not added and not removed:
        for i, (a, b) in enumerate(zip(before, after)):
            if a != b:
                lines.append('    first order difference at entry %d: before %s, after %s' % (
                    i, ' / '.join(first_id(a)), ' / '.join(first_id(b))))
                break
    elif kind == 'expected':
        common_before = [e for e in before if e in after]
        common_after = [e for e in after if e in before]
        if common_before != common_after:
            moved_ids = [first_id(a) for a, b in zip(common_before, common_after) if a != b][:3]
            lines.append('    order of the common entries differs, first: %s' % moved_ids)
    if name in EXPECTED:
        lines.append('    (%s)' % EXPECTED[name])
    return name in EXPECTED


def main(argv):
    rev = argv[argv.index('--base') + 1] if '--base' in argv[:-1] else '81bcf2a'
    out = argv[argv.index('--out') + 1] if '--out' in argv[:-1] else None
    before = tables(base_text(rev))
    now_text = trumenu_sources.read_sources()
    after = tables(now_text)
    lines = ['MOD1 menu tables: base %s (TruMenu.cpp alone) vs working tree (core + %s)' % (
        rev, ', '.join(os.path.basename(p) for p in trumenu_sources.module_files()))]
    ok = True
    for name in sorted(set(before) | set(after)):
        if re.match(r'k[A-Z][a-z]+(Opts|Items|Rows|Help)$', name) and name not in before and name != 'kQbHelp':
            lines.append('%-14s module table (spliced into the core table, not compared on its own)' % name)
            continue
        ok = compare(name, before.get(name, []), after.get(name, []), lines) and ok
    lines.append('result: %s' % ('ok - only the expected differences' if ok else 'DIFFERENCES - see above'))
    text = '\n'.join(lines) + '\n'
    if out:
        with open(out, 'w', encoding='utf-8') as f:
            f.write(text)
    print(text, end='')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
