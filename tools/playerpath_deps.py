"""Read-only dependency scan for the player path (2026-11-10).

For every tool that a step of scripts/windows/Invoke-TruPipeline.ps1 runs, follow the local imports (ast) and the
tool files named in string literals (subprocess / runpy), and report which input classes the closure touches:
  XBOX_BASE  layer1 / layer2 of the Xbox base game (TombRaiderUnderworld_Patched, pairs.py, xbox_drm)
  TU         TitleUpdate.000
  PAIRS      the base pair caches (pairs.pkl / pairs_patch.pkl / load_pairs / pairs_render.pkl)
  STORE      store.pkl (PC + Xbox base section store)
  IDX_XB     work/idx_xbox_base.json
  YURA       Yura FileLists (names.py)
  PC         PC game files (data/pc, bigfile, patch.000, idx_pc.json)
  DLC        the player's DLC packs (Xenia content folder, idx_dlc.json, pack10/11, dlc_drms.pkl)
  B138       the original kit / baselines (release/B138, b138_pristine, work/baseline)
  LEARNED    learned tables under work/ (mask_table, type0/7, idmap, unit_idmaps, script pairs, render tables ...)
Nothing is executed or imported; only the source text is read. Files named *TruGuard* are never opened.

Usage: python -I tools/playerpath_deps.py <out_dir>
  -> <out_dir>/deps_files.tsv   (file, class, line no, line)
     <out_dir>/deps_steps.tsv   (step, tool, closure size, classes, files per class)
"""
import ast, os, re, sys, collections

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PS1 = os.path.join(REPO, 'scripts', 'windows', 'Invoke-TruPipeline.ps1')

CLASSES = [
    ('XBOX_BASE', re.compile(r'layer1|layer2|TombRaiderUnderworld_Patched|xbox_drm\(|\bimport pairs\b|from pairs import|\bpairs\.xl\b')),
    ('TU', re.compile(r'TitleUpdate|tu_be|[\'"]tu[\'"]')),
    ('PAIRS', re.compile(r'pairs\.pkl|pairs_patch|load_pairs|pairs_render\.pkl')),
    ('STORE', re.compile(r'store\.pkl|generic_store|xb_store|pc_store')),
    ('IDX_XB', re.compile(r'idx_xbox_base')),
    ('YURA', re.compile(r'FileLists|from names import|\bimport names\b')),
    ('PC', re.compile(r'data/pc|pc/bigfile|pc/patch|patch\.000|bigfile\.000|idx_pc')),
    ('DLC', re.compile(r'Xenia-SteveRepack|idx_dlc|dlc_drms\.pkl|\bpack1[01]\b|xbox-dlc')),
    ('B138', re.compile(r'release/B138|release\\\\B138|b138_pristine|work/baseline|base_b138|kit/manifest')),
    ('LEARNED', re.compile(r'mask_table|type0_table|type7_table|idmap\.json|unit_idmaps|script/pairs_|script_table\.pkl|'
                           r'pc_vers|model_point_rules|dtpid_evidence|work/render|render/|sf_rules|dtp_audit_rules|'
                           r'objdata_rec_rules|soundplex_nodes_rules|learn_bad|detail\.pkl|merged/')),
]


def tool_files():
    out = {}
    for fn in os.listdir(HERE):
        if fn.endswith('.py') and 'truguard' not in fn.lower():
            out[fn[:-3]] = os.path.join(HERE, fn)
    return out


def local_refs(path, mods):
    src = open(path, encoding='utf8', errors='replace').read()
    refs = set()
    try:
        tree = ast.parse(src)
        for n in ast.walk(tree):
            if isinstance(n, ast.Import):
                for a in n.names:
                    m = a.name.split('.')[0]
                    if m in mods: refs.add(m)
            elif isinstance(n, ast.ImportFrom) and n.module:
                m = n.module.split('.')[0]
                if m in mods: refs.add(m)
            elif isinstance(n, ast.Constant) and isinstance(n.value, str):
                for m in re.findall(r'(\w+)\.py\b', n.value):
                    if m in mods: refs.add(m)
    except SyntaxError:
        pass
    return src, refs


def parse_steps():
    """step -> [tool module names] from the $steps table and $costumeTools of the ps1."""
    txt = open(PS1, encoding='utf-8-sig').read()
    steps = collections.OrderedDict()
    cur = None
    for line in txt.splitlines():
        m = re.match(r'^\s{4}(\w+) = (@\(|\$costumeTools)', line)
        if m and line.strip() != '':
            cur = m.group(1)
            steps.setdefault(cur, [])
            if m.group(2) == '$costumeTools':
                cur = None
            continue
        if re.match(r'^\$costumeTools', line) or re.match(r'^\s+\$costumeTools \+=', line):
            for t in re.findall(r"tools\\(\w+)\.py", line):
                steps.setdefault('Costumes', [])
                if t not in steps['Costumes']: steps['Costumes'].append(t)
            continue
        if line.startswith('$outputDirs'):
            break
        if cur:
            for t in re.findall(r"tools\\(\w+)\.py", line):
                if t not in steps[cur]: steps[cur].append(t)
    # costume tool list head ($costumeTools = @( ... ) lines)
    m = re.search(r'\$costumeTools = @\((.*?)\n\)', txt, re.S)
    if m:
        for t in re.findall(r"tools\\(\w+)\.py", m.group(1)):
            steps.setdefault('Costumes', [])
            if t not in steps['Costumes']: steps['Costumes'].insert(0, t)
    return steps


BASE_READ = re.compile(r'layer1|layer2|TitleUpdate|TombRaiderUnderworld_Patched|'
                       r'[\'"](?:tu|xbase|xbase2|xl1|xl2|xl|xt|xdisc|xboxtu|xbox)[\'"]|xbox_drm\(|load_pairs\(|xb_store|'
                       r'idx_xbox_base|TU_IMAGE|pairs_render|pairs\.pkl|pairs_patch|tu_be\.drm|retail_be\.drm')


def func_hits(out_dir, mods):
    """module.function -> base-read lines (function-level view: which entry point really touches base / TU)."""
    with open(os.path.join(out_dir, 'deps_funcs.tsv'), 'w', encoding='utf8', newline='\n') as f:
        f.write('module\tfunction\tfirst_line\thits\tsample\n')
        for m in sorted(mods):
            src = open(mods[m], encoding='utf8', errors='replace').read()
            lines = src.splitlines()
            try:
                tree = ast.parse(src)
            except SyntaxError:
                continue
            spans = []
            for n in ast.walk(tree):
                if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)):
                    spans.append((n.lineno, getattr(n, 'end_lineno', n.lineno), n.name))
            covered = set()
            for a, b, name in sorted(spans):
                hits = [i for i in range(a, b + 1) if BASE_READ.search(lines[i - 1])]
                covered.update(range(a, b + 1))
                if hits:
                    f.write('%s\t%s\t%d\t%d\t%s\n' % (m, name, a, len(hits), lines[hits[0] - 1].strip()[:160].replace('\t', ' ')))
            top = [i for i in range(1, len(lines) + 1) if i not in covered and BASE_READ.search(lines[i - 1])]
            if top:
                f.write('%s\t<module>\t%d\t%d\t%s\n' % (m, top[0], len(top), lines[top[0] - 1].strip()[:160].replace('\t', ' ')))


def main():
    out_dir = sys.argv[1]
    os.makedirs(out_dir, exist_ok=True)
    mods = tool_files()
    info = {}
    for m, p in mods.items():
        src, refs = local_refs(p, mods)
        hits = collections.defaultdict(list)
        for no, line in enumerate(src.splitlines(), 1):
            s = line.strip()
            for cls, rx in CLASSES:
                if rx.search(s):
                    hits[cls].append((no, s[:200]))
        info[m] = (refs, hits)
    with open(os.path.join(out_dir, 'deps_files.tsv'), 'w', encoding='utf8', newline='\n') as f:
        f.write('file\tclass\tline\ttext\n')
        for m in sorted(info):
            for cls, lst in sorted(info[m][1].items()):
                for no, s in lst:
                    f.write('%s\t%s\t%d\t%s\n' % (m, cls, no, s.replace('\t', ' ')))

    def closure(m):
        seen, todo = set(), [m]
        while todo:
            x = todo.pop()
            if x in seen or x not in info: continue
            seen.add(x); todo.extend(info[x][0])
        return seen

    func_hits(out_dir, mods)
    steps = parse_steps()
    with open(os.path.join(out_dir, 'deps_steps.tsv'), 'w', encoding='utf8', newline='\n') as f:
        f.write('step\ttool\tclosure\t' + '\t'.join(c for c, _ in CLASSES) + '\n')
        for st, tools in steps.items():
            for t in tools:
                cl = closure(t)
                row = [st, t, str(len(cl))]
                for cls, _ in CLASSES:
                    fs = sorted(x for x in cl if info[x][1].get(cls))
                    row.append(','.join(fs))
                f.write('\t'.join(row) + '\n')
    with open(os.path.join(out_dir, 'deps_closure.tsv'), 'w', encoding='utf8', newline='\n') as f:
        f.write('step\tmodule\n')
        for st, tools in steps.items():
            u = set()
            for t in tools: u |= closure(t)
            for m in sorted(u): f.write('%s\t%s\n' % (st, m))
    print('steps', {k: len(v) for k, v in steps.items()})
    print('files', len(info))


if __name__ == '__main__':
    main()
