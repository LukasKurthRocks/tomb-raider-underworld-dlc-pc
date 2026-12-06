"""PD1 (2026-12-06): input-action locals (userType 518 on PC) of PDA scripts, Xbox title update vs a PC g_pda, read-only.

The PDA screens compare the pressed input action with a local of userType 518 (`inputaction` f0, PC script 8:80 =
Xbox 8:81); its init block is {0xbeebbeeb, action id}. This prints every local with a two-word init block of the
given scripts, from the Xbox base g_pda (big-endian, `input/xbox-game/` title update, else layer1 / layer2) and from a PC
g_pda file, side by side by function index and local offset.

Usage (from trudlcport):
  ../bin/pyt -t 110 work/pd1_0612/xbox_input_locals.py PC_G_PDA XBOX_ID:PC_ID[,XBOX_ID:PC_ID ...] [--out FILE]
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
sys.path.insert(0, os.path.join(HERE, '..', 'hp1_0612'))

XBOX_DIR = os.path.join(HERE, '..', '..', '..', 'input', 'xbox-game')
BS = chr(92)


def xbox_sections():
    from archive import Archive
    from names import crc
    from drm import cdrm_decode, sections_with_data
    for name in ('TitleUpdate.000', 'layer1.000', 'layer2.000'):     # title update first, like tools/dtp_word_classes
        path = os.path.realpath(os.path.join(XBOX_DIR, name))
        archive = Archive(path, 'be')
        records = [r for r in archive.find(crc('xenon-w' + BS + 'g_pda.drm')) if r['spec'] == 0xffffffff]
        if not records:
            continue
        print('Xbox g_pda.drm from %s' % name)
        return sections_with_data(cdrm_decode(archive.read(records[0]), 'be'), 'be')[1]
    sys.exit('g_pda.drm not in ' + XBOX_DIR)


def pc_sections(path):
    import drm_write as DW
    drm = DW.read(open(path, 'rb').read(), 'le')
    return [dict(type=s.type, id=s.id, data=s.data, reloc=s.reloc) for s in drm.sections]


def script(sections, script_id):
    for section in sections:
        if section['type'] == 8 and section['id'] == script_id and section['data']:
            return bytes(section['data']), section['reloc']
    return None, None


def init_locals(data, reloc, endian):
    import drm_reloc as R
    import help_text_words as H
    # keyed by (function, n-th local with an init block) in declaration order: the Xbox local entry keeps the offset
    # in the other u16 half than the PC one, so offsets are not comparable, the declaration order is
    rows = {}
    seen = {}
    for index, offset, user_type, init, words in H.function_locals(data, R.parse(reloc, endian), endian):
        if len(words) != 2:
            continue
        ordinal = seen.get(index, 0)
        seen[index] = ordinal + 1
        rows[(index, ordinal)] = (user_type, words)
    return rows


def describe(row):
    if row is None:
        return '-'
    user_type, words = row
    return 'ut %5d [%08x %08x]' % (user_type, words[0], words[1])


def compare(xbox, pc_path_sections, xbox_id, pc_id):
    x_data, x_reloc = script(xbox, xbox_id)
    p_data, p_reloc = script(pc_path_sections, pc_id)
    lines = ['== Xbox TU 8:%d vs PC 8:%d' % (xbox_id, pc_id)]
    if x_data is None or p_data is None:
        lines.append('   missing: xbox %s pc %s' % (x_data is not None, p_data is not None))
        return lines
    x_rows = init_locals(x_data, x_reloc, 'be')
    p_rows = init_locals(p_data, p_reloc, 'le')
    for key in sorted(set(x_rows) | set(p_rows)):
        lines.append('   f%-3d #%-3d xbox %-32s pc %s' % (key[0], key[1], describe(x_rows.get(key)), describe(p_rows.get(key))))
    return lines


def main(argv):
    out = None
    if '--out' in argv:
        index = argv.index('--out')
        out = argv[index + 1]
        del argv[index:index + 2]
    if len(argv) != 2:
        print(__doc__)
        return 2
    xbox = xbox_sections()
    pc = pc_sections(argv[0])
    lines = []
    for pair in argv[1].split(','):
        xbox_id, pc_id = (int(v) for v in pair.split(':'))
        lines.extend(compare(xbox, pc, xbox_id, pc_id))
    text = '\n'.join(lines) + '\n'
    print(text)
    if out:
        with open(out, 'w', encoding='utf-8', newline='\n') as handle:
            handle.write(text)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
