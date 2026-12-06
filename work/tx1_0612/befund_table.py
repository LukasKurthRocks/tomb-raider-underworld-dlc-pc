"""TX1 (2026-12-06), helper: German Markdown table from the output of tools/dlc_text_ids.py (list + refs), written
into a workspace finding at the marker line '<!-- TABELLE -->' (and '<!-- ZAHLEN -->' for the counts). Read-only
for everything else. No game text in the repository: this script only moves the TSV the tool wrote locally.

Usage (repo root): ../bin/pyt -t 110 work/tx1_0612/befund_table.py LIST.tsv REFS_DIR DOC.md
"""
import sys, os, glob, collections

ORIGIN = {'TU = pack11': 'TU = pack11 (DLC 2)', 'TU = pack11 (empty)': 'TU = pack11 (DLC 2), leer',
          'pack10 (DLC 1)': 'pack10 (DLC 1)', 'base, changed by pack10 (DLC 1)': 'Basis, geändert in pack10 (DLC 1)',
          'base, changed by TU = pack11': 'Basis, geändert in TU = pack11',
          'base, changed only in pack10': 'Basis, nur in pack10 geändert'}
NOTE = {'not in pack10': 'nicht in pack10', 'pack10 differs (empty)': 'pack10 leer', 'pack10 differs': 'pack10 anders',
        'empty in all languages': 'überall leer', 'empty in English': 'EN leer',
        'placeholder / test wording': '**Platzhalter / Test**', 'untranslated (all languages equal)': '**nicht übersetzt**',
        'missing on PC': '**fehlt am PC**', 'PC empty': 'PC leer'}
DASHES = {'–': '-', '—': '-'}


def note_de(notes):
    out, packs = [], []
    for n in [x for x in notes.split('; ') if x]:
        if n in ('pack1 differs', 'pack2 differs', 'pack20 differs'):
            packs.append(n.split()[0][4:])
        elif n.startswith('untranslated except '):
            out.append('**nicht übersetzt** (außer %s)' % n[len('untranslated except '):])
        elif n.startswith('PC differs from TU: '):
            out.append('**PC ≠ TU**: ' + n[len('PC differs from TU: '):])
        else:
            out.append(NOTE.get(n, n))
    if packs:
        out.append('pack%s anders' % '/'.join(packs))
    return ' · '.join(out)


def cell(s):
    for k, v in DASHES.items():
        s = s.replace(k, v)
    if len(s) > 80:
        s = s[:80].rstrip() + ' ...'
    return s.replace('|', '\\|')


def main(argv):
    lst, refs_dir, doc = argv
    refs = collections.Counter()
    for p in sorted(glob.glob(os.path.join(refs_dir, 'dlc_text_refs*.tsv'))):
        for line in open(p, encoding='utf-8').read().splitlines()[1:]:
            f = line.split('\t')
            if f[7] in ('converted', 'UNCONVERTED'):
                refs[int(f[4])] += 1
    rows = [l.split('\t') for l in open(lst, encoding='utf-8').read().splitlines()[1:]]
    table = ['| Xbox | PC | Herkunft | Englisch (TU) | Deutsch (TU) | Skript-Verweise | Hinweis |',
             '|---|---|---|---|---|---|---|']
    count = collections.Counter()
    for f in rows:
        x = int(f[0])
        base = x < 1284
        nref = '-' if base else str(refs[x])
        table.append('| %d | %s | %s | %s | %s | %s | %s |' % (x, f[1], ORIGIN.get(f[2], f[2]), cell(f[4]), cell(f[6]),
                                                              nref, note_de(f[3])))
        count[ORIGIN.get(f[2], f[2])] += 1
        if not base and refs[x] == 0:
            count['DLC-Nummer ohne Skript-Verweis (Suchweg siehe unten)'] += 1
    nums = ['| Herkunft / Zahl | Anzahl |', '|---|---|'] + ['| %s | %d |' % kv for kv in sorted(count.items())]
    text = open(doc, encoding='utf-8-sig').read()
    for marker, block in (('<!-- TABELLE -->', table), ('<!-- ZAHLEN -->', nums)):
        if marker not in text:
            print('marker %s missing' % marker)
            return 1
        text = text.replace(marker, '\n'.join(block))
    with open(doc, 'w', encoding='utf-8-sig', newline='\n') as h:
        h.write(text.replace('\r\n', '\n'))
    print('rows %d, refs ids %d, written %s' % (len(rows), len(refs), os.path.basename(doc)))
    for k, v in sorted(count.items()):
        print('  %-55s %d' % (k, v))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
