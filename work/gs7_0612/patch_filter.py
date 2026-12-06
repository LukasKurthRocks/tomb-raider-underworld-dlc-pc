"""GS7 (2026-12-06): keep only the own changes of a `git diff <file>` patch for `git apply --cached --recount`.

Several agents edit the same files at once. An added line ('+') that contains one of the DROP texts belongs to another
agent and is left out (the line then stays unstaged); a hunk with a removed line ('-') that contains a DROP text is
left out whole; a hunk without any change left is dropped. Read-only on the input, writes only --out.

Usage (repo root):
  ../bin/pyt -t 110 work/gs7_0612/patch_filter.py IN.patch --out OUT.patch --drop TEXT[,TEXT..]
"""
import sys


def has(line, drops):
    return any(d in line for d in drops)


def filter_hunk(hunk, drops):
    if any(x[:1] == '-' and has(x, drops) for x in hunk[1:]):
        return None
    body = [x for x in hunk[1:] if not (x[:1] == '+' and has(x, drops))]
    if not any(x[:1] in '+-' for x in body):
        return None
    return [hunk[0]] + body


def main(argv):
    i = argv.index('--out'); out = argv[i + 1]; del argv[i:i + 2]
    i = argv.index('--drop'); drops = argv[i + 1].split(','); del argv[i:i + 2]
    lines = open(argv[0], encoding='utf-8', newline='').read().splitlines(keepends=True)
    head, hunks, cur = [], [], None
    for ln in lines:
        if ln.startswith('@@'):
            cur = [ln]
            hunks.append(cur)
        elif cur is None:
            head.append(ln)
        else:
            cur.append(ln)
    keep = [k for k in (filter_hunk(h, drops) for h in hunks) if k]
    with open(out, 'w', encoding='utf-8', newline='') as f:
        f.write(''.join(head) + ''.join(''.join(h) for h in keep))
    print('%d hunks, %d kept, %d dropped -> %s' % (len(hunks), len(keep), len(hunks) - len(keep), out))
    return 0 if keep else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
