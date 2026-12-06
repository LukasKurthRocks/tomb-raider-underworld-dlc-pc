"""MOD1 module plan helper: every section ("// ---- <title> ----") of TruMenu.cpp and the module files with its line
range and the topic module it belongs to (keyword rules below, first match wins; no rule = core). Read only.

  ../bin/pyt -t 110 work/mod1_0612/section_map.py [--out FILE]      FILE = a Markdown table (German headings)
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
DIR = os.path.join(ROOT, 'src', 'asi', 'TruMenu')
SECTION = re.compile(r'^// ---- (.*?)(?: ----)?\s*$')
# (module, sub-module hint, words in the section title; lower case)
RULES = [
    ('Fliegen & Bewegung', 'Spruenge', ('goto', 'pos.go', 'cp.jump', 'teleport', 'unit move', 'facing', 'bookmark')),
    ('Belohnungen', '', ('reward',)),
    ('Anzeige & Debug-Ebenen', '', ('debug view', 'debug-zeichnung', 'thrall-labels', 'shader labels', 'navmesh labels',
                                    'render mode', 'census', 'markup')),
    ('UI-Bildschirme & Hinweise', '', ('hint', 'attract', 'panel slide', 'loading screen', 'teaser', 'subtitle',
                                       'unlock screen')),
    ('Raetsel & Welt', '', ('puzzle', 'plates', 'crusher', 'uber', 'joint', 'thor', 'lamp', 'rune', 'pole', 'holder',
                            'multibody', 'perch', 'ledge')),
    ('Fliegen & Bewegung', 'Fliegen / Koerper', ('flight', 'body follow', 'draw guard', 'fl1', 'flbody')),
    ('Fliegen & Bewegung', 'Unstuck / Fall-Netz', ('unstuck', 'fall watch', 'fall net', 'safe ground', 'landing')),
    ('Spielstand & Fortsetzen / DLC laden', '', ('autosave', 'continue', 'm44e', 'save', 'end-scene', 'end scene', 'tucf',
                                                 'tu-cf', 'dlc marker')),
    ('Belohnungen', '', ('achievement', 'toast', 'collectible')),
    ('Waffen & Ausruestung', '', ('weapon', 'gear', 'ammo', 'give list')),
    ('Kostueme', '', ('costume',)),
    ('DLC 2 / Doppelgaengerin', '', ('dlc2', 'doppel', 'dpad', 'shadow power', 'power.infinite')),
    ('PDA', '', ('pda', 'sonar')),
    ('Gegner & KI', '', ('ai.', 'ai ', 'enemy', 'enemies', 'arachno', 'spawn', 'kill', 'sticky', 'fight', 'arena',
                         'thrall', 'room check', 'physics', 'dumb', 'purge', 'the gates')),
    ('Raetsel & Welt', '', ('pull', 'light', 'part', 'insert', 'hall02', 'motion', 'jump', 'throw')),
    ('Ton', '', ('sound', 'snd', 'music', 'reverb', 'fmod', 'wave', 'voice', 'srmusic', 'w6', 'w7', 'w8', 'w9', 'w12')),
    ('Anzeige & Debug-Ebenen', '', ('debug', 'dbg', 'label', 'overlay', 'markup', 'nav', 'trigger', 'census', 'flat', 'render',
                                    'depth', 'shader', 'p5', 'w3', 'w5', 'note', 'camera hint', 'collision', 'readab',
                                    'mark', 'legend', 'occl', 'checkpoint list')),
    ('Grafik & Leistung', '', ('gfx', 'frame', 'shot', 'photo', 'graphics', 'settings page', 'game settings', 'cam.')),
    ('Fixes & Exe-Patches', '', ('exe patch', 'exe.', 'fix', 'guard', 'switches', 'low read', 'ab2', 'id guard', 'b7')),
    ('Level & Einheiten', '', ('unit', 'level', 'chapter', 'checkpoint', 'kapitel', 'intro', 'cp.reload')),
]
CORE_WORDS = ('pad', 'd3d9', 'pages', 'items', 'options', 'state', 'log page', 'command bar', 'radial', 'quick',
              'favourite', 'input', 'mouse', 'keyboard', 'flow', 'tests', 'regression', 'modules', 'addresses',
              'developer menu', 'cmd', 'menu', 'videos', 'media', 'device glyphs', 'reads below')


def module_of(title, file_name):
    low = title.lower()
    if file_name != 'TruMenu.cpp':
        return 'Goldene Schrotflinte (eingebaut)', file_name
    if any(w in low for w in ('golden', 'gs4', 'gs7')) and 'reward' not in low:
        return 'Goldene Schrotflinte', ''
    for module, sub, words in RULES:
        if any(w in low for w in words):
            return module, sub
    return 'Kern', ('Kern' if any(w in low for w in CORE_WORDS) else 'nicht zugeordnet (Kern)')


def sections(path):
    lines = open(path, encoding='utf-8').read().split('\n')
    found = [(i + 1, SECTION.match(l).group(1)) for i, l in enumerate(lines) if SECTION.match(l)]
    res = []
    for k, (start, title) in enumerate(found):
        end = found[k + 1][0] - 1 if k + 1 < len(found) else len(lines)
        res.append((start, end, title))
    return res


def md_cell(text):
    return text.replace('|', '/').replace('\\', '/').strip()[:150]


def main(argv):
    out = argv[argv.index('--out') + 1] if '--out' in argv[:-1] else None
    files = ['TruMenu.cpp'] + sorted(f for f in os.listdir(DIR) if re.match(r'TruMenu_\w+\.cpp$', f) and
                                     'truguard' not in f.lower())
    rows, counts = [], {}
    for name in files:
        for start, end, title in sections(os.path.join(DIR, name)):
            module, sub = module_of(title, name)
            counts[module] = counts.get(module, 0) + end - start + 1
            rows.append('| %s | %d - %d | %s | %s | %s |' % (name, start, end, md_cell(title), module, sub))
    head = ['| Datei | Zeilen | Abschnitt | Modul | Untermodul / Hinweis |', '|---|---|---|---|---|']
    summary = ['| Modul | Zeilen (Summe der Abschnitte) |', '|---|---|'] + [
        '| %s | %d |' % (m, n) for m, n in sorted(counts.items(), key=lambda x: -x[1])]
    text = '\n'.join(summary) + '\n\n' + '\n'.join(head + rows) + '\n'
    if out:
        with open(out, 'w', encoding='utf-8') as f:
            f.write(text)
    print('%d sections in %d files; modules: %s' % (len(rows), len(files),
                                                   ', '.join('%s %d' % kv for kv in sorted(counts.items()))))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
