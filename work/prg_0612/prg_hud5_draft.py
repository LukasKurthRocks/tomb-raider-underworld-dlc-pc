"""PR-G (2026-12-07): draft catalogue with the HUD weapon-kind-5 entry, and an offline proof of its bytes.

  draft CAT_IN ENTRY_JSON CAT_OUT
      CAT_IN + the entry (appended to "patches") + profiles "ours_b138_hud5" (= ours_b138 ids + the entry) and
      "b274_hud5" (= b274 ids + the entry), md5 left empty (unknown until built) -> CAT_OUT.
  prove EXE ENTRY_JSON
      reads the patched exe (read-only) and follows the patched path the way the CPU would:
      compare imm at 0x77be4c, jump table entry 5 at 0x77bfa4 + 5 * 4, the case code there (decoded with capstone),
      the pushed address -> NUL-terminated name, the jmp target = 0x77bf6a (common tail of the five original cases),
      stack effect of the case = one push (like the original cases: push edx; jmp 0x77bf6a).
      Exit 0 = all checks hold.
Usage (from trudlcport): ../bin/pyt -t 110 work/prg_0612/prg_hud5_draft.py draft|prove ...
Prints addresses, the checked bytes of the entry's own sites and the instruction text of the new case only.
"""
import sys, os, json, struct
import capstone
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import exe_patches as EP

TAIL = 0x77bf6a
NAME = b'wp_dlc_gold_shotgun'


def draft(cat_in, entry_path, cat_out):
    cat = json.load(open(cat_in, encoding='utf-8'))
    entry = json.load(open(entry_path, encoding='utf-8'))
    if any(e['id'] == entry['id'] for e in cat['patches']):
        print('entry already in the catalogue:', entry['id']); return 1
    cat['patches'].append(entry)
    for base in ('ours_b138', 'b274'):
        p = cat['profiles'].get(base)
        if p is None: print('no profile', base); return 1
        cat['profiles'][base + '_hud5'] = {'ids': list(p['ids']) + [entry['id']], 'md5': '',
                                           'note': 'PR-G draft: %s + %s (md5 from the build)' % (base, entry['id'])}
    json.dump(cat, open(cat_out, 'w', encoding='utf-8', newline='\n'), indent=1, ensure_ascii=False)
    print('draft written: %d entries, profiles %s' % (len(cat['patches']), ', '.join(sorted(cat['profiles']))))
    return 0


def prove(exe_path, entry_path):
    data = open(exe_path, 'rb').read()
    pe = EP.Pe(data)
    entry = json.load(open(entry_path, encoding='utf-8'))
    bad = 0

    def ok(cond, text):
        nonlocal bad
        print('  %-4s %s' % ('ok' if cond else 'FAIL', text)); bad += not cond
    for s in entry['sites']:
        have = pe.read(int(s['va'], 16), s['len'])
        ok(have == bytes.fromhex(s['patched']), 'site %s len %d = patched bytes' % (s['va'], s['len']))
    head = pe.read(0x77be4a, 16)
    ok(head[:3] == bytes.fromhex('83f805'), 'cmp eax,5 at 0x77be4a')
    ok(head[3:9] == bytes.fromhex('0f87e2000000'), 'ja 0x77bf35 (default branch) unchanged')
    ok(head[9:16] == bytes.fromhex('ff2485a4bf7700'), 'jmp [eax*4+0x77bfa4] unchanged (table in place)')
    tab = struct.unpack('<6I', pe.read(0x77bfa4, 24))
    ok(list(tab[:5]) == [0x77be5a, 0x77be83, 0x77beb6, 0x77beed, 0x77bf11], 'entries 0..4 unchanged')
    case5 = tab[5]
    print('  info entry 5 -> 0x%x' % case5)
    code = pe.read(case5, 10)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    ins = list(md.disasm(code, case5))
    for i in ins: print('       0x%x  %-22s %s %s' % (i.address, i.bytes.hex(), i.mnemonic, i.op_str))
    ok(len(ins) == 2 and ins[0].mnemonic == 'push' and ins[1].mnemonic == 'jmp', 'case 5 = push imm32; jmp rel32')
    if len(ins) == 2:
        ptr = int(ins[0].op_str, 16); tgt = int(ins[1].op_str, 16)
        name = pe.read(ptr, len(NAME) + 1)
        ok(name == NAME + b'\0', 'pushed 0x%x -> %r + NUL' % (ptr, NAME.decode()))
        ok(tgt == TAIL, 'jmp target 0x%x = common tail 0x%x' % (tgt, TAIL))
    print('checks failed: %d' % bad)
    return 1 if bad else 0


def main(argv):
    if argv[:1] == ['draft'] and len(argv) == 4: return draft(*argv[1:])
    if argv[:1] == ['prove'] and len(argv) == 3: return prove(*argv[1:])
    print(__doc__); return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
