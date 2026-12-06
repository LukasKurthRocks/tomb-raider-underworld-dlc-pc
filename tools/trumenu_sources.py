"""TruMenu's sources as one text for the source checkers (TruMenu 0.23.1, MOD1; README "Modules").

TruMenu = the core src/asi/TruMenu/TruMenu.cpp + the modules TruMenu_<Topic>.cpp (interface TruMenu_Module.h). The core
tables kOpts / kItems / the bar pages / kQbHelp hold one marker row per module, TRUMENU_MODULE_OPTS / _ITEMS / _ROWS /
_HELP("<Name>"); the module's own table starts with a line holding TRUMENU_MODULE_TABLE(<Name>, OPTS | ITEMS | ROWS |
HELP) and ends with the line "};". read_sources() returns the core text with each marker row replaced by the rows of
that table (so every table parser of the checkers sees the rows where TruMenu.asi has them at run time), then the
header and the module files with those table bodies left out (no row is counted twice).

  from trumenu_sources import read_sources
  src = read_sources()                       # the working tree
  src = read_sources('/path/to/TruMenu.cpp') # a copy (negative tests): its folder's modules if it has a header,
                                             # else the modules of src/asi/TruMenu

Command line (check): ../bin/pyt -t 60 tools/trumenu_sources.py [--out FILE]  -> markers, tables, rows per table
"""
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIR = os.path.join(ROOT, 'src', 'asi', 'TruMenu')
CORE = os.path.join(DIR, 'TruMenu.cpp')
HEADER_NAME = 'TruMenu_Module.h'
KINDS = ('OPTS', 'ITEMS', 'ROWS', 'HELP')
MARKER = re.compile(r'^[ \t]*TRUMENU_MODULE_(OPTS|ITEMS|ROWS|HELP)\("(\w+)"\),?[^\n]*\n', re.M)
TABLE = re.compile(r'^[^\n]*TRUMENU_MODULE_TABLE\((\w+), (OPTS|ITEMS|ROWS|HELP)\)[^\n]*\n(.*?)^\};', re.M | re.S)


def module_folder(core_path):
    folder = os.path.dirname(os.path.abspath(core_path))
    return folder if os.path.isfile(os.path.join(folder, HEADER_NAME)) else DIR


def module_files(folder=DIR):
    """The module files of a folder, by name (as Build-TruAsi.ps1 compiles them)."""
    names = glob.glob(os.path.join(folder, 'TruMenu_*.cpp'))
    return sorted(p for p in names if 'truguard' not in os.path.basename(p).lower())


def read_text(path, newline=None):
    with open(path, encoding='utf-8', newline=newline) as f:
        return f.read()


def module_tables(texts):
    """{(name, kind): body} of every TRUMENU_MODULE_TABLE in the module texts."""
    tables = {}
    for text in texts:
        for m in TABLE.finditer(text):
            tables[(m.group(1), m.group(2))] = m.group(3)
    return tables


def strip_tables(text):
    """A module text without its table bodies (the opening and closing lines stay)."""
    return TABLE.sub(lambda m: m.group(0)[:len(m.group(0)) - len(m.group(3)) - 2] + '};', text)


_CACHE = {}


def read_sources(core=None, newline=None):
    """One text of the core and its modules; cached per file state (the checkers call it once per check)."""
    core_path = os.path.abspath(core or CORE)
    folder = module_folder(core_path)
    files = [core_path, os.path.join(folder, HEADER_NAME)] + module_files(folder)
    key = (newline,) + tuple((p, os.path.getmtime(p), os.path.getsize(p)) for p in files if os.path.isfile(p))
    if key not in _CACHE:
        _CACHE.clear()
        _CACHE[key] = splice(core_path, folder, newline)
    return _CACHE[key]


def splice(core_path, folder, newline):
    modules = [read_text(p, newline) for p in module_files(folder)]
    tables = module_tables(modules)
    text = read_text(core_path, newline)
    text = MARKER.sub(lambda m: tables.get((m.group(2), m.group(1)), ''), text)
    header = os.path.join(folder, HEADER_NAME)
    parts = [text]
    if os.path.isfile(header):
        parts.append(read_text(header, newline))
    parts.extend(strip_tables(t) for t in modules)
    return '\n'.join(parts)


def report(core=None):
    core_path = core or CORE
    folder = module_folder(core_path)
    files = module_files(folder)
    modules = [read_text(p) for p in files]
    tables = module_tables(modules)
    markers = MARKER.findall(read_text(core_path))
    lines = ['core %s: %d marker rows' % (os.path.basename(core_path), len(markers))]
    for kind, name in markers:
        body = tables.get((name, kind))
        rows = len(re.findall(r'^\s*\{"', body, re.M)) if body is not None else -1
        lines.append('  %s %s: %s' % (kind, name, '%d rows' % rows if rows >= 0 else 'NO TABLE (module not built in)'))
    lines.append('modules: %s' % (', '.join(os.path.basename(p) for p in files) or 'none'))
    for (name, kind) in sorted(tables):
        if (kind, name) not in markers:
            lines.append('  table %s %s has no marker row in the core (appended at the end at run time)' % (kind, name))
    return lines


def main(argv):
    out = argv[argv.index('--out') + 1] if '--out' in argv[:-1] else None
    lines = report()
    text = '\n'.join(lines) + '\n'
    if out:
        with open(out, 'w', encoding='utf-8') as f:
            f.write(text)
    print(text, end='')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
