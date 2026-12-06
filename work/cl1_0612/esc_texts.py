"""List the strings of locals.bin tables that hold ESC (0x1b) - the parts the font flush 0x477360 paints in the
one highlight colour (tru.exe 0x47760e). CL1 2026-12-06, read only.

Usage (from the repository root):
  ../bin/pyt -t 110 work/cl1_0612/esc_texts.py TABLE [TABLE ...] [--ids 122,123,450,451]
  TABLE = a locals.bin_<NNN> file (format: tools/locals.py - u32 language, u32 n, u32 offset[n], NUL-terminated UTF-8).
  --ids  also print these ids (with or without ESC), e.g. the main-menu texts.
Prints per table: language, count, then one line per ESC string: id, number of ESC, the text with ESC shown as '{E}'.
No text is stored in the repository; the output goes to the console only.
"""
import struct
import sys


def read_table(path):
    data = open(path, 'rb').read()
    lang, n = struct.unpack_from('<II', data, 0)
    offs = struct.unpack_from('<%dI' % n, data, 8)
    out = []
    for o in offs:
        end = data.index(b'\0', o) if o < len(data) else o
        out.append(data[o:end])
    return lang, out


def shown(raw):
    text = raw.decode('utf-8', 'replace').replace('\x1b', '{E}').replace('\n', '\\n')
    return text if len(text) <= 160 else text[:157] + '...'


def main(argv):
    ids = []
    tables = []
    i = 0
    while i < len(argv):
        if argv[i] == '--ids':
            ids = [int(x) for x in argv[i + 1].split(',') if x]
            i += 2
            continue
        tables.append(argv[i])
        i += 1
    if not tables:
        print(__doc__)
        return 2
    for path in tables:
        lang, strings = read_table(path)
        esc = [(k, s) for k, s in enumerate(strings) if b'\x1b' in s]
        print('%s: language %d, %d strings, %d with ESC' % (path, lang, len(strings), len(esc)))
        for k, s in esc:
            print('  %5d  %d ESC  %s' % (k, s.count(b'\x1b'), shown(s)))
        for k in ids:
            if 0 <= k < len(strings):
                print('  id %5d: %s' % (k, shown(strings[k])))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
