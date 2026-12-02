#!/usr/bin/env python3
"""exe_patches_header.py - TruMenu's exe patch table, generated from the exe patch catalogue.

Reads docs/data/exe_patches.json (human view docs/EXE_PATCHES.md, tool tools/exe_patches.py) and writes
src/asi/TruMenu/TruExePatches.h: one ExpEntry per catalogue entry (id, origin, Needed for, title, conflicts, whether
TruMenu may switch it live for an A/B test and why / why not) and one ExpSite per site (va, len, section kind, padding
flag, orig / patched as hex or md5 - exactly as the catalogue holds them: long sites stay md5 only, so the header
carries no more bytes than the catalogue). TruMenu 0.22.74 page "Exe patches" / exe.list / exe.set read it.

A/B switch (toggle): only the entries of TOGGLE below - in-place sites (no new section), no plugin hook over a site,
both byte strings in the catalogue, written by TruMenu on the game thread. Every other entry is display only; its
reason is the first rule of display_only() that matches.

Commands (from the repository root):
  ../bin/pyt tools/exe_patches_header.py write        writes the header (ASCII, LF)
  ../bin/pyt tools/exe_patches_header.py check        exit 0 = the header equals what the catalogue gives now,
                                                      1 = differs or missing (run write)
  ../bin/pyt tools/exe_patches_header.py --selftest   rules on a synthetic catalogue; exit 0 = pass
Only addresses, lengths, md5 values and the catalogue's own hex strings are written - no bytes read from an exe.
"""
import hashlib
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
CATALOG = os.path.join(REPO, 'docs', 'data', 'exe_patches.json')
HEADER = os.path.join(REPO, 'src', 'asi', 'TruMenu', 'TruExePatches.h')
HEADER_END = 0x401000          # sites below: PE header fields (read by the loader at start only)

# The live A/B switches: id -> (short reason, why it is safe). Checked by hand 2026-12-01 (TruMenu 0.22.74, build M1b):
# work/m1b_0112/hook_overlap.tsv (work/exe_0112/hook_overlap.py: plugin address literals within 32 bytes of a site).
TOGGLE = {
    'B274': ('A/B', 'float constant 0x85e4ac in .rdata (4 bytes), read only by fcomp at 0x726354 / 0x7263eb; no plugin '
                    'hook (TruMenu ledge.tu writes through this switch)'),
    'ours.k13a': ('A/B', 'getter 0x5d5930 rewritten in place (64 bytes, same entry, its calls keep their targets); no '
                         'plugin hook (TruMenu only calls it); written on the game thread, not inside the getter'),
    'ours.tu5e7db0': ('A/B', 'two in-place sites of 0x5e7db0 (the 0xcc padding tail first when patching, last when '
                             'restoring); no plugin literal; written on the game thread'),
    'ours.tu6fe790': ('A/B', 'hook 0x6fe798 + cave 0x83dee8 in the existing .text zero tail (no new section; the cave '
                             'first when patching, last when restoring); no plugin literal; written on the game thread'),
}


def display_only(entry):
    """(short, long) reason why an entry is shown but never written"""
    sites = entry['sites']
    if any(int(s['va'], 16) < HEADER_END for s in sites):
        return 'PE header', 'PE header field - the loader reads it at the start only; switching it live does nothing'
    if any(s.get('kind') == 'section' for s in sites) or 'up.sections' in entry.get('requires', []):
        return 'needs sections', 'code / data in the sections added by up.sections (.tuload / .tuext / .tufx / .tufin)'
    if any('orig_md5' in s or 'patched_md5' in s for s in sites):
        return 'md5 only', 'a long site is kept as md5 only in the catalogue - no bytes to write back'
    if any(s.get('patched', '')[:2] in ('e8', 'e9') for s in sites):
        return 'hook + cave', 'jump / call into a cave - not checked for a live switch (plugin hooks, caves)'
    return 'not analysed', 'upstream in-place site - not checked for a live switch (plugins port parts at run time)'


def toggle_problems(entry):
    """an A/B entry needs both byte strings at every site and no section site"""
    out = []
    for site in entry['sites']:
        if site.get('kind') == 'section' or 'orig' not in site or 'patched' not in site:
            out.append('%s site %s: A/B needs orig and patched hex (no section, no md5)' % (entry['id'], site['va']))
        elif len(site['orig']) != 2 * site['len'] or len(site['patched']) != 2 * site['len']:
            out.append('%s site %s: hex length != 2 * len' % (entry['id'], site['va']))
    if entry.get('requires'):
        out.append('%s: A/B entry must not require other entries' % entry['id'])
    return out


def c_str(text):
    """C string literal, ASCII only; other characters as their UTF-8 bytes in octal (TruMenu's menu text is UTF-8)"""
    out = []
    for ch in text:
        code = ord(ch)
        if ch in '\\"':
            out.append('\\' + ch)
        elif 32 <= code < 127:
            out.append(ch)
        else:
            out.extend('\\%03o' % b for b in ch.encode('utf-8'))
    return '"%s"' % ''.join(out)


def short_problems(entry):
    """0.22.78 (M36 part 2): the page column 'what it is' needs a short name in both languages"""
    return ['%s: "short" / "short_de" missing (page Exe patches column)' % entry['id']
            for key in ('short', 'short_de') if not entry.get(key)][:1]


def c_opt(text):
    return c_str(text) if text is not None else 'nullptr'


def padding(site):
    hexval = site.get('orig') or ''
    return bool(hexval) and (set(hexval) == {'0'} or hexval == 'cc' * site['len'])


def site_line(site):
    return '    {0x%08x, %d, %s, %s, %s, %s, %s, %s},' % (
        int(site['va'], 16), site['len'], 'true' if site.get('kind') == 'section' else 'false',
        'true' if padding(site) else 'false', c_opt(site.get('orig')), c_opt(site.get('orig_md5')),
        c_opt(site.get('patched')), c_opt(site.get('patched_md5')))


def entry_lines(entry, first):
    toggle = entry['id'] in TOGGLE
    short, why = TOGGLE[entry['id']] if toggle else display_only(entry)
    return ['    {%s, %s, %s,' % (c_str(entry['id']), c_str(entry['origin']), c_str(entry['needed_for'])),
            '     %s,' % c_str(entry['title']),
            '     %s, %s,' % (c_str(entry['short']), c_str(entry['short_de'])),
            '     %s, %d, %d, %s,' %(c_str(','.join(entry.get('conflicts', []))), first, len(entry['sites']),
                                     'true' if toggle else 'false'),
            '     %s,' % c_str(short),
            '     %s},' % c_str(why)]


def render(cat, digest):
    problems = []
    for entry in cat['patches']:
        problems += short_problems(entry)
        if entry['id'] in TOGGLE:
            problems += toggle_problems(entry)
    missing = sorted(set(TOGGLE) - {e['id'] for e in cat['patches']})
    problems += ['TOGGLE id %s is not in the catalogue' % ident for ident in missing]
    if problems:
        return None, problems
    sites, entries = [], []
    for entry in cat['patches']:
        entries += entry_lines(entry, len(sites))
        sites += [site_line(site) for site in entry['sites']]
    toggles = [e['id'] for e in cat['patches'] if e['id'] in TOGGLE]
    head = [
        '// TruExePatches.h - GENERATED by tools/exe_patches_header.py from docs/data/exe_patches.json - do not edit.',
        '// Change the catalogue (or TOGGLE in the generator), then `../bin/pyt tools/exe_patches_header.py write`;',
        '// `... check` compares this file with the catalogue (exit 0 = equal). TruMenu 0.22.74 page "Exe patches"',
        '// (0.22.78: + the short names "short" / "short_de" of the page column).',
        '// catalogue md5 %s: %d entries, %d sites; A/B switches: %s' % (digest, len(cat['patches']), len(sites),
                                                                          ', '.join(toggles)),
        '#pragma once',
        '',
        'struct ExpSite {',
        '    unsigned long va, len;',
        '    bool section;                            // kind "section": absent in the original exe',
        '    bool padding;                            // orig all 00 / cc: written first when patching, restored last',
        '    const char *orig, *origMd5, *patched, *patchedMd5;   // hex without spaces, or nullptr',
        '};',
        'struct ExpEntry {',
        '    const char *id, *origin, *neededFor;',
        '    const char *title;',
        '    const char *shortEn, *shortDe;           // 0.22.78: what it is, in a few words (page column, EN / DE UTF-8)',
        '    const char *conflicts;                  // ids of alternatives, comma separated ("" = none)',
        '    int firstSite, siteN;                    // its sites in kExpSites',
        '    bool toggle;                             // TruMenu may switch it live (exe.set)',
        '    const char *whyShort;                    // "A/B", or why it is display only (page column)',
        '    const char *why;                         // the long reason (help line, exe.list)',
        '};',
        'const char kExpCatalogMd5[] = "%s";' % digest,
        'const ExpSite kExpSites[] = {',
    ]
    body = head + sites + ['};', 'const ExpEntry kExpEntries[] = {'] + entries + [
        '};',
        'const int kExpSiteN = static_cast<int>(sizeof(kExpSites) / sizeof(kExpSites[0]));',
        'const int kExpEntryN = static_cast<int>(sizeof(kExpEntries) / sizeof(kExpEntries[0]));',
        '']
    return '\n'.join(body), []


def build(path=CATALOG):
    with open(path, 'rb') as handle:
        raw = handle.read()
    return render(json.loads(raw.decode('utf-8')), hashlib.md5(raw).hexdigest())


def run_write():
    text, problems = build()
    for p in problems:
        print('problem: %s' % p)
    if problems:
        return 1
    with open(HEADER, 'w', encoding='ascii', newline='\n') as handle:
        handle.write(text)
    print('written %s (%d lines)' % (os.path.relpath(HEADER, REPO).replace(os.sep, '/'), text.count('\n')))
    return 0


def run_check():
    text, problems = build()
    for p in problems:
        print('problem: %s' % p)
    if problems:
        return 1
    if not os.path.exists(HEADER):
        print('header missing: %s (run write)' % HEADER)
        return 1
    with open(HEADER, 'r', encoding='ascii', newline='') as handle:
        have = handle.read().replace('\r\n', '\n')   # a checkout with core.autocrlf gives CRLF - same content
    if have != text:
        print('header differs from the catalogue (run write)')
        return 1
    head = next(line for line in text.split('\n') if line.startswith('// catalogue md5'))
    print('ok: header = catalogue (%s; A/B %s)' % (head[3:].split(':')[0], ', '.join(sorted(TOGGLE))))
    return 0


def selftest():
    fails = []

    def expect(name, cond):
        print('%s %s' % ('ok  ' if cond else 'FAIL', name))
        if not cond:
            fails.append(name)

    def entry(ident, sites, requires=()):
        return {'id': ident, 'origin': 'x', 'needed_for': 'tool', 'title': 'a "quoted" title', 'conflicts': [],
                'requires': list(requires), 'sites': sites}

    hdr = entry('h', [{'va': '0x400116', 'len': 1, 'orig': '03', 'patched': '23'}])
    sec = entry('s', [{'va': '0x900000', 'len': 4, 'orig': '00000000', 'patched': '11223344'}], ['up.sections'])
    md5e = entry('m', [{'va': '0x500000', 'len': 80, 'orig_md5': '0' * 32, 'patched': 'aa' * 80}])
    hook = entry('k', [{'va': '0x500100', 'len': 5, 'orig': '5589e583ec', 'patched': 'e912345600'}])
    plain = entry('p', [{'va': '0x500200', 'len': 1, 'orig': '07', 'patched': '0a'}])
    expect('PE header first', display_only(hdr)[0] == 'PE header')
    expect('requires up.sections -> needs sections', display_only(sec)[0] == 'needs sections')
    expect('md5 site -> md5 only', display_only(md5e)[0] == 'md5 only')
    expect('jump site -> hook + cave', display_only(hook)[0] == 'hook + cave')
    expect('else not analysed', display_only(plain)[0] == 'not analysed')
    expect('toggle needs hex at every site', toggle_problems(md5e) and not toggle_problems(plain))
    expect('padding: zeros / 0xcc only', padding({'orig': '0000', 'len': 2}) and padding({'orig': 'cccc', 'len': 2})
           and not padding({'orig': 'cc00', 'len': 2}))
    expect('C string escapes quotes', c_str('a "b" \\') == '"a \\"b\\" \\\\"')
    expect('C string: non-ASCII as UTF-8 bytes (0.22.78)', c_str('ä') == '"\\303\\244"')
    expect('missing short name is a problem (0.22.78)', short_problems(hdr) and not short_problems(
        dict(hdr, short='a', short_de='b')))
    text, problems = build()
    expect('real catalogue renders without problems', text is not None and not problems)
    expect('every TOGGLE id is in the header as toggle', text is not None and all(
        ('{"%s",' % ident) in text for ident in TOGGLE))
    expect('header is ASCII', text is not None and all(ord(ch) < 128 for ch in text))
    print('selftest: %d checks failed' % len(fails))
    return 1 if fails else 0


def main(argv):
    if argv == ['write']:
        return run_write()
    if argv == ['check']:
        return run_check()
    if argv == ['--selftest']:
        return selftest()
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
