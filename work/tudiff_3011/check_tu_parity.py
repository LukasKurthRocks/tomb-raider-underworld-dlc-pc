"""tudiff_3011 (read-only, nothing is written): TU code changes that the PC tru.exe lacks - check that the exe still
holds the retail bytes at every listed place, name the title update's state and decode the in-place proposals.

Every site: PC address, the expected PC bytes (= Xbox retail logic), the TU function, and either a proposal (bytes
that give the TU logic in place; decoded here, branch targets checked, never applied) or a note why there is none
(needs a code cave / a hook, or the change is structural). Findings: docs Befund-TU-Paritaet-3011.md (workspace),
docs/ENGINE.md "TU code changes missing on PC".

Usage (from the repository root):
  ../bin/pyt -t 120 work/tudiff_3011/check_tu_parity.py EXE
Exit 0 = every site holds the listed retail bytes and every proposal decodes with the listed branch targets;
1 otherwise (a site already patched, another exe, or a broken proposal).
"""
import sys
import struct
import capstone

# (name, pc address, expected retail bytes, TU function / retail function, proposal bytes or None, expected
#  branch targets of the proposal {instruction address: target}, note)
SITES = [
    ('B274 ledge floor limit (float read by 0x7260b0 at 0x726354 / 0x7263eb)', 0x85e4ac, '213c1dc4',
     'TU 0x824201d8 loads -616.2975 / retail 0x8241d148 -628.9395', '0a131ac4', {},
     'data constant; TruMenu ledge.tu writes it per session'),
    ('markup tuning getter 0x5d5930 (types 21 / 22 / 23 -> [P+0x5c0] + 0 / 0xa0 / 0x140)', 0x5d5930,
     '56578b7c240c8bcf33f6e8018afeff83f815750ea194f0e7008b48508bb1c005000085f67508e845feffff5f5ec35f8bc65ec3',
     'TU 0x8229ed50 / retail 0x822a1ff8', None, {},
     'proposal in work/tsearch_3011/patch_getter.py (in place, ends before 0x5d5970)'),
    ('markup interaction class 0x5e7db0: type 22 -> 0x3d (part 1, tail of the 4 / 6 test)', 0x5e7e4a,
     '83f806740583f8047510b809000000c3', 'TU 0x822ac0c8 / retail 0x822af088',
     '83f816741b83c80283f806750db009c3', {0x5e7e4d: 0x5e7e6a, 0x5e7e55: 0x5e7e64},
     'type 22 -> 0x5e7e6a; or eax,2 folds 4 / 6 into 6; mov al works because the type is < 256'),
    ('markup interaction class 0x5e7db0: type 22 -> 0x3d (part 2, int3 padding after the function)', 0x5e7e6a,
     'cccccc', 'TU 0x822ac0c8 0x822ac1fc..0x822ac208', 'b03dc3', {}, 'eax = 0x16 -> al = 0x3d; ret'),
    ('markup segment step 0x6fe790 (box, index, dir): type 22 -> -1', 0x6fe790,
     '8b542404568b7228f7c6000040007405' '83c8ff5ec38b4c241085c98b44240c7d16' '83c0ff79278bc6c1e802a80174e18b42'
     '3483e8015ec37e1483c0013b42347c0c' '8bcec1e902f6c10174c533c05ec3',
     'TU 0x82400598 / retail 0x823fdc60', None, {},
     'no room in place (1 byte padding): hook / code cave - at entry: type(box) via 0x5be340 == 22 -> return -1; '
     'callers 0x5d01fb / 0x708494 / 0x709307'),
    ('markup tuning block 0x759a90: types 22 / 23 -> [P+0x214] like 1 / 4 / 6 / 9 / 15 / 16..20', 0x759b01,
     '8bcee83848e6ff83f812747e8bcee82c48e6ff83f81174728bcee82048e6ff83f81474668bcee81448e6ff83f813745a'
     '8bcee80848e6ff83f810744e8bcee8fc47e6ff83f80174308bcee8f047e6ff83f80674248bcee8e447e6ff83f8047418'
     '8bcee8d847e6ff83f809740c8bcee8cc47e6ff83f80f7525',
     'TU 0x82452198 / retail 0x8244eed0',
     '8bcee83848e6ff8d48f083f904766983f801746483f806745f83f804745a83f809745583f80f745083f816744b83f8177446'
     'eb69' + 'cc' * 0x44,
     {0x759b03: 0x5be340, 0x759b0e: 0x759b79, 0x759b13: 0x759b79, 0x759b18: 0x759b79, 0x759b1d: 0x759b79,
      0x759b22: 0x759b79, 0x759b27: 0x759b79, 0x759b2c: 0x759b79, 0x759b31: 0x759b79, 0x759b33: 0x759b9e},
     'one type call instead of ten; 0x759b79 and 0x759b8b return the same [[0xe7f094]+0x50]+0x214'),
    ('enemy damage type switch 0x637590 bound (K14: TU 0..27, PC / retail 0..16)', 0x637619, '83fe10',
     'TU 0x822f60e0 cmplwi 0x1b / retail 0x822f87d8 0x10', '83fe1b', {},
     'ported at run time by TruShadowCombat 0.6.3 [Damage] Translate (own 28-entry table); exe unchanged'),
    ('receiver list loop 0x716860: 7 entries, mask 0x71 (TU: 10 entries, mask 0x3f1) - first loop', 0x716946,
     '83fe07', 'TU 0x82406390 / retail 0x82403850 (also TU 0x823c3eb8 / 0x823c6790)', None, {},
     'structural: the TU list [0x829ca648] has 3 more entries; the PC list has 7 - no constant patch'),
    ('receiver list loop 0x716860 - second loop', 0x7169d0, '83fe07', 'TU 0x82406390', None, {}, 'structural'),
    ('receiver list loop 0x716860 - mask (first)', 0x716915, 'bd71000000', 'TU 0x82406390 li 0x3f1', None, {},
     'structural'),
    ('receiver list loop 0x716860 - mask (second)', 0x7169a2, 'bf71000000', 'TU 0x82406390 li 0x3f1', None, {},
     'structural'),
]


def sections(pe):
    off = struct.unpack_from('<I', pe, 0x3c)[0]
    nsec = struct.unpack_from('<H', pe, off + 6)[0]
    osz = struct.unpack_from('<H', pe, off + 20)[0]
    base = struct.unpack_from('<I', pe, off + 52)[0]
    out = []
    for i in range(nsec):
        s = off + 24 + osz + 40 * i
        vs, va, raw, rp = struct.unpack_from('<IIII', pe, s + 8)
        out.append((base + va, rp, max(vs, raw)))
    return out


def file_off(pe, a):
    for va, rp, sz in sections(pe):
        if va <= a < va + sz:
            return rp + a - va
    return -1


def check_proposal(md, va, old, new, targets):
    errs = []
    if len(new) != len(old):
        errs.append('proposal %d bytes, site %d bytes' % (len(new), len(old)))
    seen = {}
    end = va
    for ins in md.disasm(new, va):
        end = ins.address + ins.size
        if ins.mnemonic.startswith('j') or ins.mnemonic == 'call':
            try:
                seen[ins.address] = int(ins.op_str, 16)
            except ValueError:
                pass
    if new and end != va + len(new) and new[end - va:].strip(b'\xcc'):
        errs.append('proposal does not decode to its end (stops at 0x%x)' % end)
    for a, t in targets.items():
        if seen.get(a) != t:
            errs.append('branch at 0x%x goes to %s, expected 0x%x' % (a, hex(seen[a]) if a in seen else 'none', t))
    return errs


def main(argv):
    if len(argv) != 1:
        print(__doc__)
        return 1
    pe = open(argv[0], 'rb').read()
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    bad = 0
    for name, va, old_hex, tu, new_hex, targets, note in SITES:
        old = bytes.fromhex(old_hex)
        o = file_off(pe, va)
        have = pe[o:o + len(old)] if o >= 0 else b''
        state = 'retail (TU change missing)' if have == old else 'DIFFERENT'
        new = bytes.fromhex(new_hex) if new_hex else None
        if new is not None and have == new:
            state = 'already the proposal (TU logic)'
        errs = check_proposal(md, va, old, new, targets) if new is not None else []
        ok = have == old and not errs
        bad += 0 if ok else 1
        print('%s 0x%x %d B  %s' % ('ok  ' if ok else 'FAIL', va, len(old), name))
        print('      PC: %s; %s' % (state, tu))
        print('      %s' % ('proposal %d B decoded, %d branch targets checked' % (len(new), len(targets))
                            if new is not None else 'no in-place proposal'), '-', note)
        for e in errs:
            print('      proposal error: %s' % e)
        if have != old:
            print('      exe bytes %s' % have.hex())
    print('%d sites checked, %d not as listed' % (len(SITES), bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
