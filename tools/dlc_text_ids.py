"""Every text id the title update / DLC packs add or change, with its PC id and where it comes from. Read-only.

The game refers to localised strings by INDEX (tools/locals.py). The Xbox base disc table has 1284 entries
(0..1283), the DLC 1 pack table (pack10) 1375, the title-update table 1407 (byte-identical to the DLC 2 pack
table pack11). The PC table has 5136 entries with a different order; tools/locals.py build_map() maps every Xbox
index to a PC id (base ids by string votes, DLC / unmatched ids APPENDED from PC 5136 on, in Xbox order) and
writes that map as locmap_xbox_to_pc.json. This tool recomputes the same map (or reads one with --locmap and checks
it is equal) and lists, per Xbox index that is NOT in the base table or reads differently there:
  Xbox id, PC id, origin, English, German, notes - plus all six languages in the TSV.
Origin = the first table in the order base disc -> pack10 (DLC 1) -> title update = pack11 (DLC 2) whose English
entry is non-empty (for changed base ids: the first table that holds the changed wording). Notes flag placeholder /
test wording, untranslated entries (all six languages equal), empty entries, ids whose PC table entry differs from
the title update, and differing costume-pack layouts (pack1 / pack2 / pack20). No game text is stored here: every
string comes from the archives listed in tools/locals.py SRC at run time; output only to --out.

Second mode 'refs': text ids in script init blocks (`id << 16`, big-endian on Xbox; the PC conversion stores the
16-bit id little-endian, so the PC word reads `pc_id`). For every converted PC DRM in PC_DIR whose Xbox original
exists in tu / pack11 / pack10, every type-8 section with the same (type, id) is compared word by word (sections
of different size over the common prefix, marked in the TSV): where the Xbox word is `x << 16` with x a DLC id (>= base table size), the PC word should be locmap[x];
the PC word equal to x means the id was copied unconverted (shows PC text x instead). Words that are neither are
not text ids at that place (or the layout moved) and are only counted.

Usage (from the repository root):
  ../bin/pyt -t 110 tools/dlc_text_ids.py list --out DIR [--pc TABLE_DIR] [--locmap locmap_xbox_to_pc.json]
       DIR/dlc_text_ids.md + DIR/dlc_text_ids.tsv. TABLE_DIR = folder with the PC tables locals.bin_001 ... _032
       (names may carry a '.<md5>' suffix, e.g. a backup); without --pc the PC text is what tools/locals.py build
       would write (merged + rules), computed in memory.
  ../bin/pyt -t 110 tools/dlc_text_ids.py refs --out DIR --pcdrm PC_DIR [--part K/N]
       DIR/dlc_text_refs[_K].tsv; --part splits the PC DRM list into N slices (run time limit).
"""
import sys, os, re, json, struct, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import locals as L

LANGS = ((0xfffff7e1, 'EN', '001'), (0xfffff7e2, 'FR', '002'), (0xfffff7e4, 'DE', '004'),
         (0xfffff7e8, 'IT', '008'), (0xfffff7f0, 'ES', '016'), (0xffffffe0, 'NL', '032'))
EN, DE = 0xfffff7e1, 0xfffff7e4
LIST_SRC = ('xbase', 'pcpatch', 'tu', 'pack10', 'pack11', 'pack1', 'pack2', 'pack20')
# placeholder wording, checked on the English entry; 'no text' markers in any language
PLACEHOLDER = re.compile(r'(?i)^\s*(dlc )?test\b|\btest (weapon|mission|level)\b|placeholder|\btodo\b|\btbd\b')
NO_TEXT = re.compile(r'(?i)^\s*(no|kein) text\s*$')
REF_SRC = ('tu', 'pack11', 'pack10')


def opt(argv, name, default=None):
    if name not in argv:
        return default
    i = argv.index(name)
    v = argv[i + 1]
    del argv[i:i + 2]
    return v


def load_tables(srcs):
    V = {}
    for s in srcs:
        f, e = L.files(s)
        if not f:
            continue
        L.files_cache[s] = f
        V[s] = {spec: L.parse(b, e)[:2] for spec, b in f.items()}
    return V


def load_pc_dir(d):
    """{spec: strings} of the six PC tables in d (file names locals.bin_NNN or locals.bin_NNN.<suffix>)."""
    names = os.listdir(d)
    out = {}
    for spec, _, sfx in LANGS:
        hit = [n for n in names if n == 'locals.bin_' + sfx or n.startswith('locals.bin_%s.' % sfx)]
        if len(hit) != 1:
            raise SystemExit('PC table %s: %d files in %s' % (sfx, len(hit), d))
        out[spec] = L.parse(open(os.path.join(d, hit[0]), 'rb').read(), 'le')[1]
    return out


def built_tables(V, m):
    """What tools/locals.py build writes (without the opt-in pad glyph rule)."""
    out = {}
    for spec, _, _ in LANGS:
        _, strings, _ = L.merged(V, spec, m)
        L.unfilled_from_packs(V, m, spec, strings)
        L.unwrap_descriptions(m, strings)
        out[spec] = strings
    return out


def text(t, spec, x):
    if t is None or spec not in t:
        return None
    st = t[spec][1]
    return st[x] if x < len(st) else None


def show(b, n=None):
    if b is None:
        return '-'
    s = b.decode('utf-8', 'replace').replace('\r', '\\r').replace('\n', '\\n').replace('\t', ' ')
    if n and len(s) > n:
        s = s[:n].rstrip() + ' ...'
    return s


def row_for(V, PC, m, x, nbase):
    tu = {spec: text(V['tu'], spec, x) for spec, _, _ in LANGS}
    base = {spec: text(V['xbase'], spec, x) for spec, _, _ in LANGS}
    p10 = {spec: text(V.get('pack10'), spec, x) for spec, _, _ in LANGS}
    in_base = x < nbase
    changed = in_base and any(tu[s] != base[s] for s in tu)
    p10_changed = in_base and any(p10[s] is not None and p10[s] != base[s] for s in p10)
    if in_base and not changed and not p10_changed:
        return None
    notes = []
    if in_base:
        origin = 'pack10 (DLC 1)' if p10_changed and all(p10[s] == tu[s] for s in tu) else 'TU = pack11'
        origin = 'base, changed by ' + origin
        if p10_changed and not changed:
            origin = 'base, changed only in pack10'
    elif p10[EN]:
        origin = 'pack10 (DLC 1)'
    elif tu[EN]:
        origin = 'TU = pack11'
    else:
        origin = 'TU = pack11 (empty)'
    if not in_base:
        if p10[EN] is None:
            notes.append('not in pack10')
        elif any(p10[s] != tu[s] for s in tu):
            notes.append('pack10 differs' + (' (empty)' if not any(p10.values()) else ''))
    if all(not tu[s] for s in tu):
        notes.append('empty in all languages')
    elif not tu[EN]:
        notes.append('empty in English')
    if (tu[EN] and PLACEHOLDER.search(tu[EN].decode('utf-8', 'replace'))) or any(
            tu[s] and NO_TEXT.search(tu[s].decode('utf-8', 'replace')) for s in tu):
        notes.append('placeholder / test wording')
    if tu[EN] and re.search(rb'[A-Za-z]{3}', tu[EN]):
        other = [n for s, n, _ in LANGS if tu[s] != tu[EN]]
        if not other:
            notes.append('untranslated (all languages equal)')
        elif len(other) <= 1:
            notes.append('untranslated except ' + '/'.join(other))
    for k in ('pack1', 'pack2', 'pack20'):
        o = {spec: text(V.get(k), spec, x) for spec, _, _ in LANGS}
        if o[EN] is not None and any(o[s] != tu[s] for s in tu):
            notes.append('%s differs' % k)
    p = m.get(x)
    pc = {spec: (PC[spec][p] if p is not None and p < len(PC[spec]) else None) for spec, _, _ in LANGS}
    if p is None or pc[EN] is None:
        notes.append('missing on PC')
    else:
        diff = [n for spec, n, _ in LANGS if pc[spec] != tu[spec]]
        if diff:
            notes.append('PC differs from TU: ' + '/'.join(diff))
        if not pc[EN] and tu[EN]:
            notes.append('PC empty')
    return dict(x=x, pc=p, origin=origin, tu=tu, pc_text=pc, notes=notes)


def cmd_list(argv):
    out = opt(argv, '--out')
    pcdir = opt(argv, '--pc')
    locmap = opt(argv, '--locmap')
    if not out:
        print(__doc__)
        return 2
    V = load_tables(LIST_SRC)
    m, info = L.build_map(V)
    if locmap:
        lm = {int(k): v for k, v in json.load(open(locmap))['map'].items()}
        same = lm == m
        print('locmap %s: %s (%d entries)' % (os.path.basename(locmap), 'equal to build_map' if same else 'DIFFERS', len(lm)))
        if not same:
            return 1
    PC = load_pc_dir(pcdir) if pcdir else built_tables(V, m)
    nbase = len(V['xbase'][EN][1])
    ntu = len(V['tu'][EN][1])
    rows = [r for r in (row_for(V, PC, m, x, nbase) for x in range(1, ntu)) if r]
    os.makedirs(out, exist_ok=True)
    write_tsv(os.path.join(out, 'dlc_text_ids.tsv'), rows)
    write_md(os.path.join(out, 'dlc_text_ids.md'), rows, info, nbase, ntu, pcdir)
    for line in summary(rows, nbase):
        print(line)
    return 0


def write_tsv(path, rows):
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\t'.join(['xbox', 'pc', 'origin', 'notes'] + ['tu_' + n for _, n, _ in LANGS]
                          + ['pc_' + n for _, n, _ in LANGS]) + '\n')
        for r in rows:
            f.write('\t'.join([str(r['x']), str(r['pc']), r['origin'], '; '.join(r['notes'])]
                              + [show(r['tu'][s]) for s, _, _ in LANGS] + [show(r['pc_text'][s]) for s, _, _ in LANGS]) + '\n')


def summary(rows, nbase):
    c = collections.Counter(r['origin'] for r in rows)
    lines = ['rows %d (DLC range %d, changed base ids %d)' % (len(rows), sum(r['x'] >= nbase for r in rows),
                                                            sum(r['x'] < nbase for r in rows))]
    lines += ['  origin %-32s %d' % (k, v) for k, v in sorted(c.items())]
    n = collections.Counter()
    for r in rows:
        for t in r['notes']:
            n[t.split(':')[0]] += 1
    lines += ['  note   %-32s %d' % (k, v) for k, v in sorted(n.items())]
    lines.append('  on PC %d, missing on PC %d' % (sum('missing on PC' not in r['notes'] for r in rows),
                                                  sum('missing on PC' in r['notes'] for r in rows)))
    return lines


def write_md(path, rows, info, nbase, ntu, pcdir):
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# DLC text ids (tools/dlc_text_ids.py)\n\n')
        f.write('Base table %d entries, title update %d; map %s. PC text from %s.\n\n' % (
            nbase, ntu, info, 'the tables in --pc' if pcdir else 'an in-memory locals.py build'))
        f.write('```\n' + '\n'.join(summary(rows, nbase)) + '\n```\n\n')
        f.write('| Xbox | PC | Origin | English | German | Notes |\n|---|---|---|---|---|---|\n')
        for r in rows:
            cell = lambda b: show(b, 80).replace('|', '\\|')
            f.write('| %d | %s | %s | %s | %s | %s |\n' % (r['x'], r['pc'], r['origin'], cell(r['tu'][EN]),
                                                          cell(r['tu'][DE]), '; '.join(r['notes'])))


def cmd_refs(argv):
    out = opt(argv, '--out')
    pcdrm = opt(argv, '--pcdrm')
    part = opt(argv, '--part')
    if not out or not pcdrm:
        print(__doc__)
        return 2
    import drm_write as DW
    from archive import Archive
    from names import crc
    V = load_tables(('xbase', 'pcpatch', L.TU_TABLE))
    m, _ = L.build_map(V)
    nbase = len(V['xbase'][EN][1])
    ntu = len(V[L.TU_TABLE][EN][1])
    names = sorted(n for n in os.listdir(pcdrm) if n.lower().endswith('.drm'))
    tag = ''
    if part:
        k, n = (int(v) for v in part.split('/'))
        names = names[k - 1::n]
        tag = '_%d' % k
    arch = {}
    stat = collections.Counter()
    hits = []
    for name in names:
        pcd = DW.read(open(os.path.join(pcdrm, name), 'rb').read(), 'le')
        pcsec = {(s.type, s.id): s for s in pcd.sections if s.type == 8}
        for src in REF_SRC:
            apath, ae, pre = L.SRC[src]
            A = arch.setdefault(src, Archive(apath, ae))
            recs = A.find(crc(pre + '\\' + name))
            if not recs:
                continue
            stat['xbox files'] += 1
            xd = DW.read(A.read(recs[-1]), ae)
            for s in xd.sections:
                if s.type != 8:
                    continue
                p = pcsec.get((s.type, s.id))
                if p is None:
                    stat['sections not on PC'] += 1
                    continue
                same = len(p.data) == len(s.data)
                stat['sections compared, same size' if same else 'sections compared, size differs (prefix)'] += 1
                compare_section(src, name, s, p, m, nbase, ntu, stat, hits, same)
    path = os.path.join(out, 'dlc_text_refs%s.tsv' % tag)
    os.makedirs(out, exist_ok=True)
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('source\tdrm\tsection\toffset\txbox_id\tpc_expected\tpc_word\tstate\tsection_size\n')
        for h in hits:
            f.write('\t'.join(str(v) for v in h) + '\n')
    print('pc drm files %d' % len(names))
    for k, v in sorted(stat.items()):
        print('  %-36s %d' % (k, v))
    return 0


def compare_section(src, name, xs, ps, m, nbase, ntu, stat, hits, same):
    """Sections of different size (the PC layout gained / lost words) are compared over the common prefix only:
    a word after the first layout change is then not aligned, so 'other' there means nothing; 'UNCONVERTED'
    still needs the exact 16-bit value at the same offset."""
    xd, pd = bytes(xs.data), bytes(ps.data)
    for off in range(0, min(len(xd), len(pd)) - 3, 4):
        w = struct.unpack_from('>I', xd, off)[0]
        x = w >> 16
        if w & 0xffff or x < nbase or x >= ntu:
            continue
        v = struct.unpack_from('<I', pd, off)[0]
        state = 'converted' if v == m[x] else ('UNCONVERTED' if v == x else 'other')
        stat['dlc id words %s%s' % (state, '' if same else ' (size differs)')] += 1
        hits.append((src, name, '8:%d' % xs.id, '0x%05x' % off, x, m[x], v, state, 'same' if same else 'differs'))


def main(argv):
    if not argv or argv[0] not in ('list', 'refs'):
        print(__doc__)
        return 2
    return cmd_list(argv[1:]) if argv[0] == 'list' else cmd_refs(argv[1:])


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
