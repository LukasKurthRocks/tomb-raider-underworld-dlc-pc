#!/usr/bin/env python3
"""make_catalog_draft.py MANIFEST.json --out DRAFT.json
        [--on-padshadow MANIFEST2.json] [--padshadow-manifest PADSHADOW.json]
        [--catalog CATALOG.json --merged-out MERGED.json [--tufin-from STAGE.exe]]
-- catalogue DRAFT for the chain stage tucf: three entries (tucf.a / tucf.b / tucf.c) in the entry format of
docs/data/exe_patches.json, built from the manifest patch_tucf.py writes.

The stage builds on two inputs with ONE placement (patch_tucf.py): MANIFEST.json = the build on stage tu616,
--on-padshadow = the manifest of the build on the upstream stage padshadow. Both must name the same sites with the
same bytes and file offsets (else exit 1); the second build gets a profile of its own (`profile_on_padshadow`).
--padshadow-manifest = the manifest the upstream script patch_padshadow.py writes: its call site and the first 16
bytes of its code go into `other_stages` (how a reader recognises that stage; taken from its manifest, not typed
here). `block` = the run of .tufin this stage owns and the padshadow run below it.

Why a file of its own and not rows in docs/data/exe_patches.json:
  - the stage is a proposal (built and checked offline, not played, not accepted upstream);
  - src/asi/TruMenu/TruExePatches.h is generated from the catalogue and checked against its md5
    (tools/exe_patches_header.py check): every change of the catalogue needs a new header in the same step;
  - the catalogue keeps the added section .tufin as ONE site with an md5 (entry up.sections). A stage that writes
    into .tufin changes that md5, so `exe_patches.py check` calls up.sections "unknown" on the stage exe. The tool
    has no way to name a part of an added section (open question in docs/EXE_PATCHES.md).

Per entry: `sites` = the changed game code in .text (what tools/exe_patches.py can check on every exe, the same split
as up.chunk / up.dtpg); `section_sites` = the code and data in .tufin (kept for the reader and for a later tool; the
current tool ignores the key); `runtime_data` = cells the code writes while the game runs (zero in the file).

--merged-out writes catalogue + draft entries + profile `b274_tucf` for a local check run
(`tools/exe_patches.py check EXE --catalog MERGED.json`). --tufin-from STAGE.exe also puts the md5 of that exe's
.tufin into up.sections, to show that this md5 is the only thing between the stage exe and "all known".
Exit: 0 = written, 1 = the manifest does not hold all three parts as written or applied, or the two builds do not
agree, 2 = usage.
"""
import argparse
import hashlib
import json
import struct
import sys

TUFIN = 0x1242000
PROFILE = 'b274_tucf'
PROFILE_ON_PADSHADOW = 'b274_padshadow_tucf'
BASE_PROFILE = 'b274'
DETECT_HEAD = 16                  # bytes of the padshadow code a reader compares
ORDER = {'tucf.a': 60, 'tucf.c': 61, 'tucf.b': 62}
KNOWN_SINCE = '2026-12-04 (design, built as a draft); stage script 2026-12-05 (work/ws/tucf/patch_tucf.py)'

TEXTS = {
    'tucf.a': {
        'short': 'DLC marker in the save',
        'short_de': 'DLC-Marker im Spielstand',
        'title': 'unit-loaded listener slot 3 0x5d4ab0 (TU 0x8229ac18): level byte n of the unit info != 0 -> game '
                 'block +0x1a4 |= 1 << (n - 1), n == 11 also 0x10000000; the call 0x5d4ac2 (was the empty debug stub '
                 '0x6457a0) goes to a cave in .tufin',
        'origin': 'TU (own translation, hook + cave)',
        'requires': ['up.sections'],
        'needed_for_evidence': 'TU 0x8229ac18 marks every state made in a DLC (level byte 10 = DLC 1 -> 0x200, 11 = '
                               'DLC 2 -> 0x400 + 0x10000000; Xbox saves hold 0x200 / 0x10000400, base game 0). The '
                               'PC listener calls an empty stub at that place and PC saves hold 0 (ENGINE 6.2 "DLC '
                               'marker in the game block"); tucf.b and tucf.c read the marker',
    },
    'tucf.c': {
        'short': 'Autosave per game part',
        'short_de': 'Autosave je Spielteil',
        'title': 'PC fix (no Xbox twin): the idle state of the save state machine picks the autosave name by the '
                 'snapshot marker m = +0x1a4 & ~0x10000000 (0 Autosave, 0x200 Autosave_DLC1, 0x400 Autosave_DLC2, '
                 'else Autosave_Other + counter); name copy 0x78b164 -> cave in .tufin, state 8 (0x78adc3) takes '
                 'the name buffer 0xfaf338',
        'origin': 'PC fix (own, hook + cave; no TU template)',
        'requires': ['up.sections'],
        'needed_for_evidence': 'the PC writes Autosave.TRUSave after every checkpoint, in the DLCs too (the Xbox '
                               'writes no autosave there, ENGINE 6.2 "Autosave on the Xbox"); without the fix a DLC '
                               'checkpoint overwrites the base game autosave and tucf.b has no base game state to '
                               'load. Does nothing until tucf.a sets the marker',
    },
    'tucf.b': {
        'short': 'Continue = base game',
        'short_de': 'Fortsetzen = Hauptspiel',
        'title': 'Continue thunk 0x7804e0 -> cave in .tufin: in the main menu with a marked snapshot (+0x1a4 != 0) '
                 'an own flow table first reads Autosave.TRUSave (0x789fc0), then sets the request byte 0xfaf7bd; '
                 'every other case is the original 0x789e70 (effect of TU 0x824916b8 on the PC save model; requires '
                 'tucf.c)',
        'origin': 'TU (effect translated to the PC save model, hook + cave)',
        'requires': ['up.sections', 'tucf.c'],
        'needed_for_evidence': 'Xbox title update: Continue after a DLC loads the newest state without the marker '
                               '(TU 0x824916b8; seen in game 2026-12-04, Knowledge "Which save Continue takes"). The '
                               'PC Continue starts the RAM snapshot = the DLC just played. The PC save list reads '
                               'file headers only (ENGINE 6.2 "Save list scan reads file headers only"), so the '
                               'base game autosave file of tucf.c is read instead. Does nothing until tucf.a sets '
                               'the marker',
    },
}


def catalogue_site(site):
    return {'va': site['va'], 'len': site['len'], 'file_off': site['file_off'], 'orig': site['orig'],
            'patched': site['patched'], 'what': site['what']}


def in_tufin(site):
    return int(site['va'], 16) >= TUFIN


def runtime_data(part_id, manifest):
    if part_id != 'tucf.c':
        return []
    data = manifest['data']
    return [{'va': data['other_count'], 'len': 4, 'what': 'u32 counter: autosaves written as Autosave_Other '
             '(0 expected; != 0 is a finding)'},
            {'va': data['other_last_marker'], 'len': 4, 'what': 'u32: the raw marker +0x1a4 of the last such autosave'}]


def entry(part, manifest):
    part_id = part['id']
    text = TEXTS[part_id]
    return {
        'id': part_id, 'short': text['short'], 'short_de': text['short_de'], 'order': ORDER[part_id],
        'title': text['title'], 'origin': text['origin'], 'stage': 'tucf (draft, on tu616)',
        'fixed_since': '- (not upstream)', 'aliases': '', 'known_since': KNOWN_SINCE,
        'builds_on': 'tu616, or tu616 + padshadow (same sites, same bytes)',
        'where': 'work/ws/tucf/patch_tucf.py --parts %s' % part_id[-1],
        'in_game': 'no', 'status': 'draft: offline (caves executed in test_tucf.py) / to test (exe)',
        'stage_evidence': 'manifest of patch_tucf.py on the stage tu616 exe (input md5 %s)' % manifest['input_md5'],
        'requires': text['requires'], 'conflicts': [],
        'sites': [catalogue_site(site) for site in part['sites'] if not in_tufin(site)],
        'section_sites': [catalogue_site(site) for site in part['sites'] if in_tufin(site)],
        'section_zones': part['zones'], 'runtime_data': runtime_data(part_id, manifest),
        'needed_for': 'DLCs', 'needed_for_evidence': text['needed_for_evidence'],
    }


def all_sites(manifest):
    return {part['id']: [catalogue_site(site) for site in part['sites']] for part in manifest['parts'].values()}


def padshadow_stage(other):
    """How to recognise the upstream stage padshadow: its call site and the head of its code, from its manifest."""
    code = other['code']
    detect = [{'va': site['va'], 'len': site['len'], 'orig': site['old'], 'patched': site['new'],
               'what': site['what']} for site in other['sites']]
    detect.append({'va': code['va'], 'len': DETECT_HEAD, 'orig': '00' * DETECT_HEAD,
                   'patched': code['hex'][:2 * DETECT_HEAD],
                   'what': 'the first %d of its %d code bytes (ps_held)' % (DETECT_HEAD, code['len'])})
    return {'id': 'padshadow', 'owner': 'upstream (stage of its own, not part of tucf)', 'md5': other['md5'],
            'input_md5': other['input_md5'], 'code': {'va': code['va'], 'len': code['len']}, 'detect': detect}


def build_draft(manifest, second=None, other=None):
    parts = sorted(manifest['parts'].values(), key=lambda part: ORDER[part['id']])
    draft = {
        'format': 1, 'draft': True,
        'note': 'Draft entries for the chain stage tucf. Not part of docs/data/exe_patches.json (see '
                'docs/EXE_PATCHES.md "Draft: stage tucf").',
        'generated_by': 'work/ws/tucf/make_catalog_draft.py from the manifest of work/ws/tucf/patch_tucf.py',
        'image_base': '0x400000',
        'block': {key: manifest['block'][key] for key in ('base', 'end', 'size', 'quiet_head', 'padshadow_run',
                                                          'note')},
        'patches': [entry(part, manifest) for part in parts],
        'profile': {'name': PROFILE, 'base': BASE_PROFILE, 'add': [part['id'] for part in parts],
                    'md5': manifest['md5'], 'note': 'stage tu616 + tucf.a / tucf.c / tucf.b (draft, not published)'},
    }
    if second is not None:
        draft['profile_on_padshadow'] = {
            'name': PROFILE_ON_PADSHADOW, 'base': BASE_PROFILE, 'add': ['padshadow'] + [part['id'] for part in parts],
            'md5': second['md5'], 'input_md5': second['input_md5'],
            'note': 'stage tu616 + upstream stage padshadow + tucf.a / tucf.c / tucf.b (draft, not published)'}
    if other is not None:
        draft['other_stages'] = [padshadow_stage(other)]
    return draft


def section_md5(path, va):
    data = open(path, 'rb').read()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    count = struct.unpack_from('<H', data, pe + 6)[0]
    opt_size = struct.unpack_from('<H', data, pe + 20)[0]
    base = struct.unpack_from('<I', data, pe + 0x34)[0]
    for index in range(count):
        head = pe + 24 + opt_size + 40 * index
        _, rva, rsize, rptr = struct.unpack_from('<IIII', data, head + 8)
        if base + rva == va:
            return hashlib.md5(data[rptr:rptr + rsize]).hexdigest()
    raise SystemExit('%s has no section at 0x%x' % (path, va))


def set_tufin_md5(catalog, value):
    for patch in catalog['patches']:
        for site in patch['sites']:
            if site.get('kind') == 'section' and int(site['va'], 16) == TUFIN:
                site['patched_md5'] = value
                return patch['id']
    raise SystemExit('the catalogue has no section site at 0x%x' % TUFIN)


def merge(catalog, draft, tufin_exe):
    have = {patch['id'] for patch in catalog['patches']}
    clash = [patch['id'] for patch in draft['patches'] if patch['id'] in have]
    if clash:
        raise SystemExit('already in the catalogue: %s' % ', '.join(clash))
    profile = draft['profile']
    if profile['base'] not in catalog['profiles']:
        raise SystemExit('the catalogue has no profile %s' % profile['base'])
    catalog['patches'].extend(draft['patches'])
    catalog['profiles'][profile['name']] = {
        'ids': catalog['profiles'][profile['base']]['ids'] + profile['add'], 'md5': profile['md5'],
        'note': profile['note']}
    if tufin_exe:
        owner = set_tufin_md5(catalog, section_md5(tufin_exe, TUFIN))
        print('merged: .tufin md5 of %s taken from %s' % (owner, tufin_exe))
    return catalog


def write_json(path, value):
    with open(path, 'w', encoding='utf-8', newline='\n') as handle:
        json.dump(value, handle, indent=1, ensure_ascii=False)
        handle.write('\n')


def complete(manifest):
    return all(part['action'] in ('written', 'already applied') for part in manifest['parts'].values())


def main(argv):
    parser = argparse.ArgumentParser(description='catalogue draft for the chain stage tucf')
    parser.add_argument('manifest')
    parser.add_argument('--out', required=True, help='draft entries (JSON)')
    parser.add_argument('--on-padshadow', help='manifest of the build on the upstream stage padshadow (same sites)')
    parser.add_argument('--padshadow-manifest', help='manifest of the upstream stage padshadow (read only)')
    parser.add_argument('--catalog', help='docs/data/exe_patches.json (read only)')
    parser.add_argument('--merged-out', help='catalogue + draft, for a local check run (keep it out of docs/data)')
    parser.add_argument('--tufin-from', help='stage exe: its .tufin md5 replaces the one of up.sections in MERGED')
    args = parser.parse_args(argv)
    if bool(args.catalog) != bool(args.merged_out) or (args.tufin_from and not args.merged_out):
        parser.error('--catalog and --merged-out go together; --tufin-from needs both')
    manifest = json.load(open(args.manifest, encoding='utf-8'))
    if not complete(manifest):
        print('REFUSED: the manifest does not hold all three parts (build with --parts a,c,b)')
        return 1
    second = json.load(open(args.on_padshadow, encoding='utf-8')) if args.on_padshadow else None
    if second is not None and (not complete(second) or all_sites(second) != all_sites(manifest)):
        print('REFUSED: the build on padshadow does not hold the same sites as the build on tu616')
        return 1
    other = json.load(open(args.padshadow_manifest, encoding='utf-8')) if args.padshadow_manifest else None
    if other is not None and second is not None and second['input_md5'] != other['md5']:
        print('REFUSED: the build on padshadow has input md5 %s, the padshadow manifest names %s' % (
            second['input_md5'], other['md5']))
        return 1
    draft = build_draft(manifest, second, other)
    write_json(args.out, draft)
    print('draft: %d entries, profile %s md5 %s -> %s' % (len(draft['patches']), PROFILE, manifest['md5'], args.out))
    if args.merged_out:
        merged = merge(json.load(open(args.catalog, encoding='utf-8')), draft, args.tufin_from)
        write_json(args.merged_out, merged)
        print('merged: %d entries, %d profiles -> %s' % (len(merged['patches']), len(merged['profiles']),
                                                        args.merged_out))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
