"""TruMenu's tables before (a commit) and now (the working tree) - entry by entry. Both sides are put together the same
way: the core TruMenu.cpp with the module tables spliced in by tools/trumenu_sources.py (a base commit without
TruMenu_Module.h, i.e. before MOD1, is the core alone, as it was built then).

Tables: kOpts (INI keys, in DefaultIniText order), kItems (command items, in `menu list` order), every bar row table
kQb* (QbRow, page order), kQbHelp (help rows). An entry is compared as its text without comments and white space.
Module tables (TRUMENU_MODULE_TABLE) are compared where they are spliced into the core tables, not on their own.

  ../bin/pyt -t 110 work/mod1_0612/menu_tables.py [--base 81bcf2a] [--out FILE]

Base = the last TruMenu build tested in game (PreBuild passes it, scripts/ProjectIndex/checks_profiles.psd1 of the
workspace). Exit 0 = every table equal except the differences listed in EXPECTED for that base (printed as
"expected"); 1 = other differences. EXPECTED only holds the MOD1 proof (base 81bcf2a); any other base: no exceptions.
The base files are written to <workspace>/local_results/mod1_0612/base/<sha>/ (git show of src/asi/TruMenu: the core,
TruMenu_Module.h and TruMenu_*.cpp; read only).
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
SRC_DIR = 'src/asi/TruMenu'
EMPTY_TREE = '4b825dc642cb6eb9a060e54bf8d69288fbee4904'
TABLE_HEAD = re.compile(r'^(?:const )?(OptDef|Item|QbRow|QbHelp) (k\w+)\[\] = \{[^\n]*\n', re.M)
MODULE_TABLE_HEAD = re.compile(r'^(?:const )?(?:OptDef|Item|QbRow|QbHelp) (k\w+)\[\] = \{[^\n]*TRUMENU_MODULE_TABLE\(', re.M)
# the differences MOD1 makes on purpose (base 81bcf2a = before MOD1)
EXPECTED_BY_BASE = {'81bcf2a': {
    'kOpts': 'two new keys at the end: [Modules] HideOff, [Modules] Golden',
    'kItems': 'golden.sentence now right after golden.pda (the module table), before hints.nofreeze (was after it); '
              'new item menu.modules at the end; reward.reset takes its value from ValRewardReset (= golden.state\'s '
              'value through the item, was ValGoldenState directly)',
    'kQbHelp': 'golden.sentence help row now with the other golden.* rows (lookup by id, order without effect)',
}}
EXPECTED = {}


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


def git(*args):
    return subprocess.run(['git'] + list(args), cwd=ROOT, capture_output=True, check=True).stdout


def resolve(rev):
    return git('rev-parse', '--verify', rev + '^{commit}').decode('ascii').strip()


def base_files(sha):
    """The core, the module header and the module files of src/asi/TruMenu at a commit (repo paths)."""
    names = git('diff', '--name-only', EMPTY_TREE, sha, '--', SRC_DIR, ':!*TruGuard*').decode('utf-8').split('\n')
    keep = []
    for name in names:
        base = name.rsplit('/', 1)[-1]
        if not name.startswith(SRC_DIR + '/') or '/' in name[len(SRC_DIR) + 1:] or 'truguard' in base.lower():
            continue
        if base in ('TruMenu.cpp', trumenu_sources.HEADER_NAME) or re.fullmatch(r'TruMenu_\w+\.cpp', base):
            keep.append(name)
    return keep


def export_base(sha):
    """Writes the base files to BASE_DIR/<sha>/ (fresh per run); returns that folder."""
    folder = os.path.join(BASE_DIR, sha)
    os.makedirs(folder, exist_ok=True)
    for old in os.listdir(folder):
        if old.endswith(('.cpp', '.h')):
            os.remove(os.path.join(folder, old))
    for name in base_files(sha):
        with open(os.path.join(folder, name.rsplit('/', 1)[-1]), 'wb') as f:
            f.write(git('show', '%s:%s' % (sha, name)))
    return folder


def base_sources(rev):
    """The base text put together like trumenu_sources.read_sources() does for the working tree: core + module
    tables spliced in (+ header and module code); a commit without TruMenu_Module.h = the core alone."""
    folder = export_base(resolve(rev))
    core = os.path.join(folder, 'TruMenu.cpp')
    if not os.path.isfile(os.path.join(folder, trumenu_sources.HEADER_NAME)):
        return trumenu_sources.read_text(core)
    return trumenu_sources.splice(core, folder, None)


def expected_for(rev):
    sha = resolve(rev)
    for short, expected in EXPECTED_BY_BASE.items():
        if sha.startswith(short):
            return expected
    return {}


def module_table_names(text):
    return set(MODULE_TABLE_HEAD.findall(text))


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


def describe(folder):
    names = [os.path.basename(p) for p in trumenu_sources.module_files(folder)]
    return 'core + %s' % ', '.join(names) if names else 'TruMenu.cpp alone'


def main(argv):
    global EXPECTED
    rev = argv[argv.index('--base') + 1] if '--base' in argv[:-1] else '81bcf2a'
    out = argv[argv.index('--out') + 1] if '--out' in argv[:-1] else None
    EXPECTED = expected_for(rev)
    base_text = base_sources(rev)
    before = tables(base_text)
    now_text = trumenu_sources.read_sources()
    after = tables(now_text)
    lines = ['menu tables: base %s (%s) vs working tree (%s)' % (
        rev, describe(os.path.join(BASE_DIR, resolve(rev))), describe(trumenu_sources.DIR))]
    if EXPECTED:
        lines.append('expected differences of this base (MOD1 proof): %s' % ', '.join(sorted(EXPECTED)))
    module_tables = module_table_names(base_text) | module_table_names(now_text)
    ok = True
    for name in sorted(set(before) | set(after)):
        if name in module_tables:
            lines.append('%-14s module table (spliced into the core table, not compared on its own)' % name)
            continue
        ok = compare(name, before.get(name, []), after.get(name, []), lines) and ok
    ok_text = 'ok - only the expected differences' if EXPECTED else 'ok - every table equal'
    lines.append('result: %s' % (ok_text if ok else 'DIFFERENCES - see above'))
    text = '\n'.join(lines) + '\n'
    if out:
        with open(out, 'w', encoding='utf-8') as f:
            f.write(text)
    print(text, end='')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
