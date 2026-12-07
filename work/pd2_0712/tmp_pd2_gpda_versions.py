"""PD2 (2026-12-07), read-only: which g_pda does the Xbox load, how do the PDA scripts differ between the Xbox base,
pack10, pack11, the PC original and our installed g_pda, and which init words our port copied from the PC that differ
from the Xbox.

Inputs (nothing from the game folder):
  Xbox base   input/xbox-game/layer1.000 (+ check that TitleUpdate.000 holds no g_pda record), big-endian
  pack10/11   input/xbox-dlc/<content id>/pack10.000 / pack11.000, big-endian
  PC original work/generic/pairs_patch.pkl ('patch:g_pda.drm', PC side = patch.000 g_pda, exported 2026-10-27)
  installed   a PC g_pda file (default local_results/snapshot_2911/pc/g_pda.drm, md5 49bae90e = the installed build)
  converted   the converted pack11 g_pda the build started from (default work/rebuild/pipeline_q94_1211/dlc2/mods/g_pda.drm)
  twins       docs/data/gpda_port.json member_twins (Xbox entry offset -> PC entry offset per ported script)

Reports:
  versions    every script section that is not the same in all Xbox versions or not the PC bytes in the installed
              file: Xbox id, PC id, size / function count / md5 per version
  pcwords     for every member / argument / local of a ported script whose installed init equals its PC twin's init
              (= copied from the PC by gpda_port port_init2): each leaf word where the installed bytes differ from
              the Xbox bytes, with the converter's word and a class (see classify):
                idmap / perm / text / sym   same meaning (converter word, byte order, text id map, Symbol map) - counted
                struct351  the menu widget struct the PC re-laid out (expected)
                TEXT       another text id than the Xbox text maps to
                SMALL      both values are small integers (< 0x400) and differ - a changed meaning (input action 13 / 14)
                FLOAT      both are plausible floats and differ (positions / sizes the PC re-authored)
                DIFF       anything else

Usage (from trudlcport):
  ../bin/pyt -t 110 work/pd2_0712/tmp_pd2_gpda_versions.py [--installed FILE] [--converted FILE] [--out DIR]
"""
import collections
import hashlib
import json
import os
import pickle
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.realpath(os.path.join(HERE, '..', '..'))
WS = os.path.realpath(os.path.join(REPO, '..'))
sys.path.insert(0, os.path.join(REPO, 'tools'))

BS = chr(92)
NAME = 'g_pda.drm'
XBOX_GAME = os.path.join(WS, 'input', 'xbox-game')
XBOX_DLC = os.path.join(WS, 'input', 'xbox-dlc')
PACK_DIRS = {'pack10': '9CA70CF0EDA43654D158C2E37470D301DFA850E753',
             'pack11': '600A12643FCDAC84003E6E0DBD0A1A8F7DAE9DD153'}
PAIRS_PATCH = os.path.join(REPO, 'work', 'generic', 'pairs_patch.pkl')
IDMAP = os.path.join(REPO, 'work', 'generic', 'idmap.json')
KNOW = os.path.join(REPO, 'docs', 'data', 'gpda_port.json')
DEFAULT_INSTALLED = os.path.join(WS, 'local_results', 'snapshot_2911', 'pc', NAME)
DEFAULT_CONVERTED = os.path.join(REPO, 'work', 'rebuild', 'pipeline_q94_1211', 'dlc2', 'mods', NAME)
LOCMAP = os.path.join(REPO, 'work', 'rebuild', 'stage1', 'locmap_xbox_to_pc.json')
PORT = (3347, 3360, 3365, 3367, 3368, 3384)
SMALL = 0x400
SAME_MEANING = ('idmap', 'perm', 'text', 'sym')


def md5(data):
    return hashlib.md5(bytes(data)).hexdigest()[:8]


def xbox_archive_sections(path):
    from archive import Archive
    from names import crc
    from drm import cdrm_decode, sections_with_data
    archive = Archive(path, 'be')
    records = [r for r in archive.find(crc('xenon-w' + BS + NAME)) if r['spec'] == 0xffffffff]
    if not records:
        return None
    return sections_with_data(cdrm_decode(archive.read(records[0]), 'be'), 'be')[1]


def file_sections(path):
    import drm_write as DW
    drm = DW.read(open(path, 'rb').read(), 'le')
    return [dict(type=s.type, id=s.id, data=s.data, reloc=s.reloc) for s in drm.sections]


def pc_original_sections():
    pairs = pickle.load(open(PAIRS_PATCH, 'rb'))
    pc_side = pairs['patch:' + NAME][1]
    return pc_side[1] if isinstance(pc_side, tuple) else pc_side


def scripts_of(sections):
    return {s['id']: s for s in sections if s['type'] == 8 and s.get('data')}


def walk(section, endian):
    import drm_reloc as R
    import script_conv as SC
    return SC.Walk(bytes(section['data']), R.parse(section['reloc'], endian), endian).run()


def function_count(section, endian):
    try:
        for name, start, count, size in walk(section, endian).arrays:
            if name == 'funcs':
                return count
    except Exception:
        return -1
    return 0


def describe(section, endian):
    if section is None:
        return '-'
    return '%6d B f%-3d %s' % (len(section['data']), function_count(section, endian), md5(section['data']))


def versions_report(xbase, packs, pc, inst, idmap):
    pc_of = {int(a): b for a, b in idmap.get('8', {}).items()}
    lines = ['# versions: script sections (type 8); "=" same bytes as the column to the left (Xbox) / as the PC original (installed)',
             '%-6s %-6s | %-24s | %-24s | %-24s | %-24s | %-24s | %s' % (
                 'xbox', 'pc', 'Xbox base', 'pack10', 'pack11', 'PC original', 'installed', 'class')]
    xids = sorted(set(xbase) | set(packs['pack10']) | set(packs['pack11']))
    seen_pc = set()
    for xid in xids:
        pid = pc_of.get(xid)
        if pid is None and xid >= 20000:
            pid = xid
        b, p10, p11 = xbase.get(xid), packs['pack10'].get(xid), packs['pack11'].get(xid)
        orig = pc.get(pid) if pid is not None else None
        mine = inst.get(pid) if pid is not None else None
        seen_pc.add(pid)
        same_x = b is not None and p10 is not None and p11 is not None and b['data'] == p10['data'] == p11['data']
        inst_pc = mine is not None and orig is not None and mine['data'] == orig['data']
        if same_x and inst_pc:
            continue
        cls = []
        if b is None:
            cls.append('pack-new')
        else:
            if p10 is not None and p10['data'] != b['data']:
                cls.append('p10!=base')
            if p11 is not None and p11['data'] != b['data']:
                cls.append('p11!=base')
            if p10 is not None and p11 is not None and p10['data'] == p11['data'] and p10['data'] != b['data']:
                cls.append('p10=p11')
        if mine is None:
            cls.append('not installed')
        elif inst_pc:
            cls.append('installed=PC')
        else:
            cls.append('installed=ported/new')
        lines.append('%-6s %-6s | %-24s | %-24s | %-24s | %-24s | %-24s | %s' % (
            xid, pid, describe(b, 'be'), describe(p10, 'be'), describe(p11, 'be'), describe(orig, 'le'),
            describe(mine, 'le'), ' '.join(cls)))
    only_pc = sorted(k for k in inst if k not in seen_pc and (k not in pc or inst[k]['data'] != pc[k]['data']))
    lines.append('# installed script sections without an Xbox counterpart that differ from the PC original: %s' % only_pc)
    return lines


def leaf_words(w, it, root, data, endian):
    import script_init_from_pc as SIP
    fmt = '>I' if endian == 'be' else '<I'
    return [(path, off, struct.unpack_from(fmt, data, off)[0]) for path, off in SIP.leaves(w, it, root)]


class Maps:
    """the same-meaning checks: byte order, text id (PC prompt ids first, then the locals map), Symbol"""

    def __init__(self, know):
        import dlc_generic as DG
        self.text_pc = {int(k): v for k, v in know.get('text_id_pc', {}).items()}
        self.locmap = {int(k): v for k, v in json.load(open(LOCMAP))['map'].items()}
        self.ids = DG.DlcIds()

    def same_bytes(self, inst_bytes, xbox_bytes):
        import script_init_from_pc as SIP
        return any(SIP.perm(xbox_bytes, p) == inst_bytes for p in SIP.PERMS)

    def text(self, xbox_bytes):
        index = struct.unpack_from('>H', xbox_bytes, 0)[0]
        return self.text_pc.get(index, self.locmap.get(index))

    def symbols(self, xbox_bytes):
        out = []
        for half in (0, 2):
            value = struct.unpack_from('>H', xbox_bytes, half)[0]
            out.append(value if value in (0, 0xffff) else self.ids.sym(value))
        return struct.pack('<HH', *out)


def classify(maps, user_type, path, inst_bytes, xbox_bytes, conv_bytes):
    """idmap / perm / text / sym = same meaning; struct351 = re-laid out struct; TEXT = another text id; SMALL = two
    small integers differ (meaning changed); FLOAT = two plausible floats differ; DIFF = anything else"""
    inst_value = struct.unpack('<I', inst_bytes)[0]
    conv_value = struct.unpack('<I', conv_bytes)[0]
    if inst_bytes == conv_bytes:
        return 'idmap'
    if maps.same_bytes(inst_bytes, xbox_bytes):
        return 'perm'
    if user_type == 223 and tuple(path) == (0, 0):
        return 'text' if maps.text(xbox_bytes) == inst_value else 'TEXT'
    if maps.symbols(xbox_bytes) == inst_bytes:
        return 'sym'
    if user_type == 351:
        return 'struct351'
    if inst_value < SMALL and conv_value < SMALL:
        return 'SMALL'
    if plausible_float(inst_bytes, '<') and plausible_float(xbox_bytes, '>'):
        return 'FLOAT'
    return 'DIFF'


def plausible_float(raw, order):
    import math
    value = struct.unpack(order + 'f', raw)[0]
    return math.isfinite(value) and 1e-4 <= abs(value) <= 1e5


def pcwords_report(packs, pc, inst, conv, know):
    import drm_reloc as R
    import script_init_from_pc as SIP
    lines = ['# pcwords: init words of ported scripts copied from the PC twin that differ from the Xbox (pack11) word',
             '# columns: script, array, name Symbol (converted), #, userType, leaf path, offset, then the 4 bytes in file '
             'order: Xbox (big-endian file), converted, installed (= PC), class; same-meaning classes %s only counted' % (
                 list(SAME_MEANING),)]
    totals = collections.Counter()
    maps = Maps(know)
    for pid in PORT:
        key = '8:%d' % pid
        twins = {a: b for a, b in know['member_twins'].get(key, [])}
        x_sec = packs['pack11_by_pc'].get(pid)
        i_sec, p_sec, c_sec = inst.get(pid), pc.get(pid), conv.get(pid)
        if None in (x_sec, i_sec, p_sec, c_sec):
            lines.append('%d: missing section (xbox %s installed %s pc %s converted %s)' % (
                pid, x_sec is not None, i_sec is not None, p_sec is not None, c_sec is not None))
            continue
        wx, wi, wp, wc = walk(x_sec, 'be'), walk(i_sec, 'le'), walk(p_sec, 'le'), walk(c_sec, 'le')
        itx = dict(R.parse(x_sec['reloc'], 'be').internal)
        iti = dict(R.parse(i_sec['reloc'], 'le').internal)
        itp = dict(R.parse(p_sec['reloc'], 'le').internal)
        itc = dict(R.parse(c_sec['reloc'], 'le').internal)
        counts = collections.Counter()
        for mk, entries in SIP.members(wi, bytes(i_sec['data']), 'le').items():
            for index, entry in enumerate(entries):
                ri = iti.get(entry + 16)
                if ri is None:
                    continue
                twin = twins.get(entry)
                rp = itp.get(twin + 16) if twin is not None else None
                rx, rc = itx.get(entry + 16), itc.get(entry + 16)
                if rp is None or rx is None or rc is None:
                    counts['%s without PC twin / Xbox init' % mk[0]] += 1
                    continue
                li = leaf_words(wi, iti, ri, i_sec['data'], 'le')
                lp = leaf_words(wp, itp, rp, p_sec['data'], 'le')
                if [(p, v) for p, o, v in li] != [(p, v) for p, o, v in lp]:
                    counts['%s by rule (installed init is not the PC init)' % mk[0]] += 1
                    continue
                counts['%s copied from the PC' % mk[0]] += 1
                lx = {p: o for p, o, v in leaf_words(wx, itx, rx, x_sec['data'], 'be')}
                lc = {p: o for p, o, v in leaf_words(wc, itc, rc, c_sec['data'], 'le')}
                for path, off, value in li:
                    if path not in lx or path not in lc:
                        counts['leaf paths not in the Xbox shape (struct re-laid out)'] += 1
                        continue
                    inst_bytes = bytes(i_sec['data'][off:off + 4])
                    xbox_bytes = bytes(x_sec['data'][lx[path]:lx[path] + 4])
                    conv_bytes = bytes(c_sec['data'][lc[path]:lc[path] + 4])
                    if inst_bytes == xbox_bytes:
                        counts['leaf words = Xbox bytes'] += 1
                        continue
                    cls = classify(maps, mk[3], path, inst_bytes, xbox_bytes, conv_bytes)
                    counts['leaf words ' + cls] += 1
                    totals[cls] += 1
                    if cls in SAME_MEANING:
                        continue
                    lines.append('%d %-7s %5d #%d ut %5d %-16s +0x%05x xbox %s conv %s inst %s %s' % (
                        pid, mk[0], mk[1], index, mk[3], list(path), off, xbox_bytes.hex(), conv_bytes.hex(),
                        inst_bytes.hex(), cls))
        lines.append('%d summary: %s' % (pid, dict(sorted(counts.items()))))
    lines.append('# totals of differing leaf words: %s' % dict(totals))
    return lines


def main(argv):
    installed, converted, out_dir = DEFAULT_INSTALLED, DEFAULT_CONVERTED, None
    for flag in ('--installed', '--converted', '--out'):
        if flag in argv:
            k = argv.index(flag)
            value = argv[k + 1]
            del argv[k:k + 2]
            if flag == '--installed':
                installed = value
            elif flag == '--converted':
                converted = value
            else:
                out_dir = value
    lines = ['# tmp_pd2_gpda_versions.py: installed %s (md5 %s), converted %s (md5 %s)' % (
        os.path.relpath(installed, WS), hashlib.md5(open(installed, 'rb').read()).hexdigest()[:8],
        os.path.relpath(converted, WS), hashlib.md5(open(converted, 'rb').read()).hexdigest()[:8])]
    tu = xbox_archive_sections(os.path.join(XBOX_GAME, 'TitleUpdate.000'))
    lines.append('# TitleUpdate.000 g_pda record: %s' % ('none' if tu is None else 'PRESENT (%d sections)' % len(tu)))
    base_sections = xbox_archive_sections(os.path.join(XBOX_GAME, 'layer1.000')) or xbox_archive_sections(
        os.path.join(XBOX_GAME, 'layer2.000'))
    pack_sections = {p: xbox_archive_sections(os.path.join(XBOX_DLC, d, p + '.000')) for p, d in PACK_DIRS.items()}
    for label, secs in [('Xbox base', base_sections)] + sorted(pack_sections.items()):
        lines.append('# %s g_pda: %s sections' % (label, 'none' if secs is None else len(secs)))
    idmap = json.load(open(IDMAP))
    xbase = scripts_of(base_sections)
    packs = {p: scripts_of(s) for p, s in pack_sections.items()}
    pc = scripts_of(pc_original_sections())
    inst = scripts_of(file_sections(installed))
    conv = scripts_of(file_sections(converted))
    pc_of = {int(a): b for a, b in idmap.get('8', {}).items()}
    packs['pack11_by_pc'] = {pc_of.get(xid, xid): s for xid, s in packs['pack11'].items()}
    lines += versions_report(xbase, packs, pc, inst, idmap)
    lines += pcwords_report(packs, pc, inst, conv, json.load(open(KNOW)))
    text = '\n'.join(lines) + '\n'
    print(text)
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
        with open(os.path.join(out_dir, 'gpda_versions_pcwords.txt'), 'w', encoding='utf-8', newline='\n') as handle:
            handle.write(text)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
