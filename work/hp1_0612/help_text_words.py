"""HP1 2026-12-06: where do the PDA help texts come from? Read only.

Finds text-id words in one script section and tells which function (code range) or which data block they sit in.
PC (little-endian) files hold the PC text id as a u32; Xbox (big-endian) files hold the Xbox id in the high u16
(low u16 = 0). Xbox ids are matched through the in-memory Xbox -> PC text map (tools/locals.py build_map).

Usage (from trudlcport):
  ../bin/pyt -t 110 work/hp1_0612/help_text_words.py --out FILE SOURCE SCRIPT_ID PC_ID[,PC_ID-PC_ID,...]
  SOURCE = a PC DRM file or pc: / xbox: / dlc: / xtu: name (as tools/script_func_list.py)
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))


def parse_ids(text):
    ids = set()
    for part in text.split(','):
        if '-' in part:
            low, high = (int(v) for v in part.split('-'))
            ids.update(range(low, high + 1))
            continue
        ids.add(int(part))
    return ids


def xbox_to_pc_map():
    import locals as L
    import dlc_text_ids as T
    tables = T.load_tables(('xbase', 'pcpatch', L.TU_TABLE))
    mapping, _ = L.build_map(tables)
    return mapping


def function_ranges(data, rel, endian):
    import script_conv as SC
    fmt = '>I' if endian == 'be' else '<I'
    internal = dict(rel.internal)
    walk = SC.Walk(data, rel, endian).run()
    ranges = []
    for name, table, count, size in walk.arrays:
        if name == 'protos':      # op68 operand = protos + 28 * k -> function k
            ranges.append(('protos', table, table + count * size))
        if name != 'funcs':
            continue
        for index in range(count):
            code = internal.get(table + index * size + 0x18)
            if code is None:
                continue
            words = struct.unpack_from(fmt, data, code - 4)[0]
            ranges.append((index, code, code + 4 * words))
    return ranges


def function_locals(data, rel, endian):
    """[(func, local offset, userType, init words)] - local entries are 20 bytes: tag, userType, u, offset, init"""
    import script_conv as SC
    fmt = '>I' if endian == 'be' else '<I'
    half = '>H' if endian == 'be' else '<H'
    internal = dict(rel.internal)
    walk = SC.Walk(data, rel, endian).run()
    rows = []
    for name, table, count, size in walk.arrays:
        if name != 'funcs':
            continue
        for index in range(count):
            rows.extend(locals_of(data, internal, fmt, half, index, table + index * size))
    return rows


def locals_of(data, internal, fmt, half, index, entry):
    start = internal.get(entry + 12)
    if start is None:
        return []
    count = struct.unpack_from(fmt, data, start - 4)[0]
    rows = []
    for number in range(count):
        local = start + number * 20
        user_type = struct.unpack_from(half, data, local + 4)[0]
        offset = struct.unpack_from(fmt, data, local + 12)[0] & 0xffff   # high half: name symbol
        init = internal.get(local + 16)
        words = [] if init is None else [struct.unpack_from(fmt, data, init + 4 * k)[0] for k in range(2)]
        rows.append((index, offset, user_type, init, words))
    return rows


def where(offset, ranges):
    for index, start, end in ranges:
        if start <= offset < end:
            return 'f%d code +0x%x' % (index, offset - start)
    return 'data'


def mapped(mapping, xbox_id):
    if isinstance(mapping, dict):
        return mapping.get(xbox_id)
    return mapping[xbox_id] if xbox_id < len(mapping) else None


def scan(data, endian, wanted, mapping):
    fmt = '>I' if endian == 'be' else '<I'
    for offset in range(0, len(data) - 3, 4):
        word = struct.unpack_from(fmt, data, offset)[0]
        if endian == 'le':
            if word in wanted:
                yield offset, word, word
            continue
        if word & 0xffff:
            continue
        xbox_id = word >> 16
        pc_id = mapping.get(xbox_id) if isinstance(mapping, dict) else (
            mapping[xbox_id] if xbox_id < len(mapping) else None)
        if pc_id in wanted:
            yield offset, xbox_id, pc_id


def main(argv):
    if len(argv) != 5 or argv[0] != '--out':
        print(__doc__)
        return 2
    import script_func_list as FL
    import drm_reloc as R
    out_path, source, script_id, wanted = argv[1], argv[2], int(argv[3]), parse_ids(argv[4])
    sections, endian = FL.sections(source)
    data, reloc = next((s[2], s[3]) for s in sections if s[0] == 8 and s[1] == script_id and s[2])
    rel = R.parse(reloc, endian)
    every = function_ranges(data, rel, endian)
    ranges = [r for r in every if r[0] != 'protos']
    mapping = xbox_to_pc_map() if endian == 'be' else None
    rows = ['source %s script %d size %d endian %s' % (source, script_id, len(data), endian)]
    rows += ['protos 0x%x..0x%x (28 B each)' % r[1:] for r in every if r[0] == 'protos']
    rows += ['func f%d code 0x%x..0x%x' % r for r in ranges]
    for offset, raw_id, pc_id in scan(data, endian, wanted, mapping):
        rows.append('hit 0x%05x raw %d pc %d in %s' % (offset, raw_id, pc_id, where(offset, ranges)))
    for index, offset, user_type, init, words in function_locals(data, rel, endian):
        shown = ' '.join('%08x' % w for w in words)
        text_id = ''      # init block of a text local: [0xbeebbeeb marker, text id]
        if len(words) == 2 and endian == 'le':
            text_id = ' text %d' % words[1]
        if len(words) == 2 and endian == 'be':
            text_id = ' text xbox %d -> pc %s' % (words[1] >> 16, mapped(mapping, words[1] >> 16))
        rows.append('local f%d +%d ut %d init %s [%s]%s' % (
            index, offset, user_type, '-' if init is None else '0x%x' % init, shown, text_id))
    with open(out_path, 'w', encoding='utf-8', newline='\n') as handle:
        handle.write('\n'.join(rows) + '\n')
    hits = sum(1 for r in rows if r.startswith('hit'))
    print('%s: %d hit(s), written %s' % (source, hits, out_path))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
