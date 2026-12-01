"""t2d_0112 (read-only proposal, nothing is written): PC markup segment step 0x6fe790 with the TU branch for the DLC 2
vein type 22 (TU 0x82400598 / retail 0x823fdc60): the neighbour segment of a box is -1 when the box flag 0x400000 is
set **or** the box's markup type (getter 0x5be340) is 22; the PC (= retail) tests only the flag.

There is no room in place (one int3 after the function), so the flag test at 0x6fe798 (8 bytes) becomes a call into a
22-byte cave in the zero tail of .text; the cave answers with ZF (1 = return -1, 0 = go on) and the old site branches
on it. Upstream has the same TU logic since B159 (stage s7, hook 0x6fe798 -> .tuext 0x123f586); this variant needs
no new section, so it fits an exe without the upstream sections (profile ours_b138).

  0x6fe798  e8 <cave>        call cave
  0x6fe79d  75 06            jne 0x6fe7a5          ZF 0: not blocked -> index step (as before)
  0x6fe79f  90               nop                   ZF 1: falls into 0x6fe7a0 or eax,-1 / pop esi / ret
  cave      f7c600004000     test esi,0x400000     esi = [box+0x28] (loaded at 0x6fe795)
            74 03            je +3
            33c0             xor eax,eax           flag set -> ZF 1
            c3               ret
            8bca             mov ecx,edx           edx = box ([esp+4] at 0x6fe790)
            e8 <0x5be340>    call 0x5be340         markup type (writes eax / ecx only)
            83f816           cmp eax,0x16          type 22 -> ZF 1
            c3               ret
Registers after the site: edx (box) and esi kept; eax / ecx are reloaded on both paths (0x6fe7a0 / 0x6fe7a5..0x6fe7ab).

Usage (from the repository root):  ../bin/pyt -t 60 work/t2d_0112/patch_segstep.py EXE [EXE ...]
Per exe: bytes at the site (retail / ours / upstream / other) and whether the cave range is zero.
Exit 0 = the proposal decodes with the listed branch targets and every exe holds the retail or our bytes at the site
and zeros (or our cave) in the cave range; 1 otherwise.
"""
import struct
import sys

import capstone

SITE = 0x6fe798
SITE_OLD = bytes.fromhex('f7c600004000' '7405')          # test esi,0x400000 ; je 0x6fe7a5
UPSTREAM = bytes.fromhex('e9e90db400' '909090')          # upstream s7: jmp 0x123f586 ; nop x3
CAVE = 0x83dee8                                           # free: lighttex cave ends 0x83dee0, soundplex counters 0x83df00
GETTYPE = 0x5be340
BLOCKED = 0x6fe7a0                                        # or eax,-1 ; pop esi ; ret
GO_ON = 0x6fe7a5


def rel32(src_next, target):
    return struct.pack('<i', target - src_next)


def site_new():
    return b'\xe8' + rel32(SITE + 5, CAVE) + bytes.fromhex('7506') + b'\x90'


def cave_new():
    head = bytes.fromhex('f7c600004000' '7403' '33c0' 'c3' '8bca')
    call_at = CAVE + len(head)
    return head + b'\xe8' + rel32(call_at + 5, GETTYPE) + bytes.fromhex('83f816' 'c3')


SITE_NEW = site_new()
CAVE_NEW = cave_new()
CAVE_OLD = bytes(len(CAVE_NEW))
TARGETS_SITE = {SITE: CAVE, SITE + 5: GO_ON}
TARGETS_CAVE = {CAVE + 6: CAVE + 0xb, CAVE + 0xd: GETTYPE}


def file_off(pe, va):
    off = struct.unpack_from('<I', pe, 0x3c)[0]
    nsec = struct.unpack_from('<H', pe, off + 6)[0]
    osz = struct.unpack_from('<H', pe, off + 20)[0]
    base = struct.unpack_from('<I', pe, off + 52)[0]
    for index in range(nsec):
        entry = off + 24 + osz + 40 * index
        vsize, rva, raw, rptr = struct.unpack_from('<IIII', pe, entry + 8)
        if base + rva <= va < base + rva + raw:
            return rptr + va - base - rva
    return -1


def branches(code, va):
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    seen, end, lines = {}, va, []
    for ins in md.disasm(code, va):
        end = ins.address + ins.size
        lines.append('  %08x  %-14s %s %s' % (ins.address, ins.bytes.hex(), ins.mnemonic, ins.op_str))
        if ins.mnemonic.startswith('j') or ins.mnemonic == 'call':
            seen[ins.address] = int(ins.op_str, 16)
    return seen, end, lines


def check_proposal():
    errs = []
    for code, va, want, name in ((SITE_NEW, SITE, TARGETS_SITE, 'site'), (CAVE_NEW, CAVE, TARGETS_CAVE, 'cave')):
        seen, end, lines = branches(code, va)
        print('== %s 0x%x (%d bytes)' % (name, va, len(code)))
        for line in lines:
            print(line)
        if end != va + len(code):
            errs.append('%s does not decode to its end' % name)
        for at, target in want.items():
            if seen.get(at) != target:
                errs.append('%s branch at 0x%x -> %s, expected 0x%x' % (name, at, hex(seen[at]) if at in seen else 'none', target))
    if len(SITE_NEW) != len(SITE_OLD):
        errs.append('site length %d != %d' % (len(SITE_NEW), len(SITE_OLD)))
    if CAVE + len(CAVE_NEW) > 0x83df00:
        errs.append('cave runs into the soundplex counters 0x83df00')
    return errs


def check_exe(path):
    pe = open(path, 'rb').read()
    errs = []
    off, coff = file_off(pe, SITE), file_off(pe, CAVE)
    have = pe[off:off + len(SITE_OLD)]
    state = {SITE_OLD: 'retail', SITE_NEW: 'ours', UPSTREAM: 'upstream s7'}.get(have, 'OTHER')
    cave = pe[coff:coff + len(CAVE_NEW)]
    cstate = 'zero' if cave == CAVE_OLD else ('ours' if cave == CAVE_NEW else 'OTHER')
    print('%s: site 0x%x %s, cave 0x%x %s' % (path, SITE, state, CAVE, cstate))
    if state == 'OTHER' or cstate == 'OTHER' or (state == 'ours') != (cstate == 'ours'):
        errs.append('%s: site %s / cave %s' % (path, state, cstate))
    return errs


def main(argv):
    errs = check_proposal()
    for path in argv:
        errs += check_exe(path)
    print('site old %s new %s' % (SITE_OLD.hex(), SITE_NEW.hex()))
    print('cave old %s new %s' % (CAVE_OLD.hex(), CAVE_NEW.hex()))
    for err in errs:
        print('ERROR %s' % err)
    print('result: %s' % ('ok' if not errs else 'NOT ok'))
    return 1 if errs else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
