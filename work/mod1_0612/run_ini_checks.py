"""MOD1: run single checks of tools/trumenu_ini_check.py (the whole checker needs more than the 110 s limit).

The calls are taken from trumenu_ini_check.main in their order; arguments are the checker's own names (ini_path,
radial_path, tour_path, rows, rlevels, tlevels) or opt.get('--switches', SWITCHES). Each check prints
"<check>: ok <summary>" or "<check>: PROBLEM <text>" per problem.

  ../bin/pyt -t 110 work/mod1_0612/run_ini_checks.py [--from check_02279] [--to check_02300] [--first N] [--last M]
                                                      [--base FILE] [--out FILE]
     --base FILE   read FILE alone as TruMenu.cpp (the state before MOD1: no modules spliced)
Exit 0 always when every selected check ran (the result is the text); 2 = a check raised.
"""
import inspect
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import trumenu_ini_check as c  # noqa: E402

CALL = re.compile(r'^\s+[\w, ]+ = (check_\w+)\((.*?)\)\s*(?:#.*)?$')


def calls():
    found = []
    for line in inspect.getsource(c.main).splitlines():
        m = CALL.match(line)
        if m:
            found.append((m.group(1), m.group(2)))
    return found


def arg_value(token, names):
    token = token.strip()
    if token in names:
        return names[token]
    if token == "opt.get('--switches', SWITCHES)":
        return c.SWITCHES
    raise KeyError(token)


def split_args(text):
    parts, depth, cur = [], 0, ''
    for ch in text:
        if ch == ',' and depth == 0:
            parts.append(cur)
            cur = ''
            continue
        depth += ch in '([{'
        depth -= ch in ')]}'
        cur += ch
    if cur.strip():
        parts.append(cur)
    return parts


def base_names():
    names = {'ini_path': c.INI, 'radial_path': c.RADIAL, 'tour_path': c.TOUR}
    names['header'], names['rows'] = c.table(c.read_cpp())
    names['rlevels'] = c.check_radial(c.RADIAL, os.path.basename(c.RADIAL))[2]
    names['tlevels'] = c.check_radial(c.TOUR, os.path.basename(c.TOUR), '# TruMenu tour')[2]
    return names


def run(name, args, names, lines):
    try:
        values = [arg_value(a, names) for a in split_args(args)]
    except KeyError as e:
        lines.append('%s: not run (argument %s)' % (name, e))
        return True
    try:
        result = getattr(c, name)(*values)
    except Exception as e:  # noqa: BLE001 - reported, the run goes on
        lines.append('%s: RAISED %s: %s' % (name, type(e).__name__, e))
        return False
    problems = result[0] if isinstance(result, tuple) else result
    summary = result[1] if isinstance(result, tuple) and len(result) > 1 else ''
    for p in problems:
        lines.append('%s: PROBLEM %s' % (name, p))
    if not problems:
        lines.append('%s: ok %s' % (name, summary if isinstance(summary, str) else ''))
    return True


def main(argv):
    opt = {k: argv[i + 1] for i, k in enumerate(argv[:-1]) if k in ('--from', '--to', '--base', '--out', '--first',
                                                                       '--last')}
    if '--base' in opt:
        base = opt['--base']
        c.CPP = base
        c.read_raw = lambda: open(base, encoding='utf-8').read()
    names = base_names()
    order = calls()
    ids = [n for n, _ in order]
    start = ids.index(opt['--from']) if '--from' in opt else int(opt.get('--first', 1)) - 1
    end = ids.index(opt['--to']) + 1 if '--to' in opt else int(opt.get('--last', len(ids)))
    lines = ['run_ini_checks: %s, checks %d .. %d of %d (%s .. %s)' % (
        'base ' + opt['--base'] if '--base' in opt else 'working tree (core + modules)', start + 1, end, len(ids),
        ids[start], ids[end - 1])]
    ok = True
    for name, args in order[start:end]:
        ok = run(name, args, names, lines) and ok
    text = '\n'.join(lines) + '\n'
    if '--out' in opt:
        with open(opt['--out'], 'w', encoding='utf-8') as f:
            f.write(text)
    print(text, end='')
    return 0 if ok else 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
