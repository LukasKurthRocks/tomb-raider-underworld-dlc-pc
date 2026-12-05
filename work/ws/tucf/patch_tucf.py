#!/usr/bin/env python3
"""patch_tucf.py IN.exe OUT.exe [--parts a,c,b] [--any-input] [--json PATH]
-- "Continue = base game" after DLC play, as the Xbox title update does it.  IN = chain stage tu616 (eee91f78) or
the stage padshadow built on it (2766ae16).

DRAFT of a new chain stage (fork proposal, built and checked offline, not played). Three parts, each selectable:

  a  DLC marker in the save (TU 0x8229ac18, translated 1:1). The unit-loaded listener slot 3 (PC 0x5d4ab0, vtable
     0x855174) ends with a call to the debug stub 0x6457a0 (= ret). That call goes to a cave:
       live game block [0xc59264] != 0 and level byte n = [[[unit+8]+0x70]+0x2b4]+0x90 != 0
         -> block +0x1a4 |= 1 << (n - 1);  n == 11 -> also |= 0x10000000 (the bit the TU added)
     Base game n = 0, DLC 1 n = 10 (0x200), DLC 2 n = 11 (0x400 + 0x10000000). The extra bit is one instruction of
     its own (or byte [edx+0x1a7], 0x10); parts b and c do not depend on it.
  c  PC fix, no Xbox twin: one autosave file per game part. The PC writes Autosave.TRUSave after every checkpoint
     (the Xbox writes no autosave in the DLCs at all). The idle state of the save state machine copies L"Autosave"
     into the name buffer 0xfaf338 (0x78b164..0x78b186); the copy becomes a call to a cave that picks the name by the
     snapshot marker m = [[0xc59268]+0x1a4] & ~0x10000000:
       m == 0 -> Autosave, m == 0x200 -> Autosave_DLC1, m == 0x400 -> Autosave_DLC2,
       anything else -> Autosave_Other and inc dword [other_count], [other_last] = the raw marker
     (other_count != 0 is a finding: it should never happen). State 8 (copy of a script autosave, 0x78adc3) takes
     the name from the buffer instead of the literal L"Autosave".
  b  Continue filter (effect of TU 0x824916b8 on the PC save model), needs c. The Continue thunk 0x7804e0
     (jmp 0x789e70 = set the request byte [0xfaf7bd]) goes to a cave: in the main menu (main state [0xe7ed60] == 10,
     front end byte [0xfae8da] 3 or 4), snapshot there with a marker != 0, save machine idle ([0x8b7158] == 0x11),
     no flow table running, no request pending -> start an own flow table {0x789fc0 = read Autosave.TRUSave into
     the snapshot, then set the request byte}; in every other case the original 0x789e70. A failed read leaves the
     snapshot as it is, so Continue then behaves as before the patch.
     Not the TU rule itself (newest file without the marker among all files): the PC save list reads file headers
     only and has no marker per file (docs/ENGINE.md 6.2 "Save list scan reads file headers only").

Code and data: ONE block .tufin +0xd80..+0xf40 (STAGE_BASE + the offsets in LAYOUT, nothing else places a byte),
inside the run 0x1242d0a..0x1243000 that work/ws/exe_chain/CATENA.md names for new stages. The run below the block,
0x1242d10..0x1242d7f, belongs to the upstream stage `padshadow` (its code ps_held, 111 B at 0x1242d10): this script
never reads a decision from it and never writes there, so the same block serves both inputs - tu616 alone and tu616 +
padshadow. The first 16 bytes of the block are the two run-time cells and padding (zero in the file): the listing
check of padshadow wants 16 zero bytes behind its code. +0xf40..+0x1000 stays free.
Order with padshadow: padshadow first, then this stage (its script asks for the input md5 of tu616 and for a zero,
unreferenced run 0x1242d0a..0x1243000, so it does not build on an exe that already holds this stage).
d_mask (+0x20) is read for the manifest and not changed. No new section, same file size. Absolute addresses are
written as they are: the exe has no relocation table. The bytes come from the small assembler below (fixed
encodings, no clang needed); test_tucf.py decodes them from the built exe and runs them.

Checks before anything is written (any failure: exit 1, OUT is not written):
  input md5 (unless --any-input), image base 0x400000 and no relocations, .tufin at 0x1242000 with FIN1, writable and
  executable, every context byte the caves rely on, every original byte of every site, the whole block of this stage
  zero and every zone unreferenced (absolute dwords at any alignment and call / jmp rel32 targets) - the block only,
  not the rest of the free run -, no site outside the block, b only together with c.
A part whose sites already hold the new bytes is reported as "already applied" and skipped; when nothing is left to
write the script ends with exit 3 and writes no OUT.

Manifest: OUT without extension + .json (or --json): per part the sites with va, len, file_off, orig, patched.
Exit: 0 = OUT written and read back, 1 = refused, 2 = usage, 3 = every selected part is already applied.
"""
import argparse
import hashlib
import json
import os
import struct
import sys

KNOWN_INPUTS = {'eee91f786b7d198a51de2b2d7c7cddab': 'tu616 (B274)',
                '2766ae164d0a0f240b6da2abe33d3841': 'padshadow (on tu616)'}
IMAGE_BASE = 0x400000
TUFIN = 0x1242000
EXTRA_BIT_MASK = 0xefffffff       # marker without the TU extra bit 0x10000000

# game addresses (PC, image base 0x400000)
LIVE_BLOCK = 0xc59264             # pointer to the live game block
SNAPSHOT_BLOCK = 0xc59268         # pointer to the checkpoint snapshot of the game block
MAIN_STATE = 0xe7ed60             # 10 = front end
FRONT_END = 0xfae8da              # byte: 3 = main menu, 4 = main menu after the Continue press
SAVE_STATE = 0x8b7158             # save state machine 0x78ab60, 0x11 = idle
FLOW_TABLE = 0xfaf7a0             # running flow table of the runner 0x78b2b0 (0 = none)
FLOW_INDEX = 0xfaf7a4
FLOW_WAIT = 0xfaf7a8
CONTINUE_REQUEST = 0xfaf7bd       # byte: 1 = Continue asked (idle state 0x78b1d6 restores the snapshot)
CONTINUE_ORIGINAL = 0x789e70      # mov byte [0xfaf7bd], 1; ret
READ_AUTOSAVE = 0x789fc0          # flow step: read Autosave.TRUSave into the snapshot, returns 2 (wait)
NAME_AUTOSAVE = 0x86140c          # L"Autosave"
NAME_BUFFER = 0xfaf338            # save name the writer uses
IDLE_AFTER_COPY = 0x78b186        # first instruction after the original name copy loop

# sites in the game code
SITE_A = 0x5d4ac2                 # call 0x6457a0 in the listener slot 3
SITE_B = 0x7804e0                 # Continue thunk
SITE_C_COPY = 0x78b164            # xor eax, eax; jmp 0x78b170; 8 B filler
SITE_C_STATE8 = 0x78adc3          # push L"Autosave"
GAME_SITES = (SITE_A, SITE_B, SITE_C_COPY, SITE_C_STATE8)

# placement in .tufin: ONE block. Every address of the stage is STAGE_BASE + an offset of LAYOUT; to move the stage,
# change STAGE_BASE and nothing else (test_tucf.py and the manifest take the addresses from here).
PADSHADOW_RUN = (TUFIN + 0xd10, TUFIN + 0xd80)    # upstream stage padshadow (ps_held, 111 B at +0xd10): never ours
STAGE_BASE = TUFIN + 0xd80        # first byte behind the padshadow run, 16-byte aligned
QUIET_HEAD = 0x10                 # the first bytes of the block are zero in the file (padshadow's listing check
                                  # wants 16 zero bytes behind its code, i.e. up to 0x1242d8e)
LAYOUT = (                        # (slot, offset, size, part); slots are contiguous
    ('cells', 0x000, 0x010, 'c'),         # run-time: +0 other_count, +4 other_last, 8 B padding
    ('flow', 0x010, 0x020, 'b'),          # own flow table, 2 entries of 16 B
    ('name_dlc1', 0x030, 0x020, 'c'),
    ('name_dlc2', 0x050, 0x020, 'c'),
    ('name_other', 0x070, 0x020, 'c'),
    ('cave_a', 0x090, 0x040, 'a'),
    ('set_request', 0x0d0, 0x010, 'b'),   # flow step: request byte = 1
    ('cave_b', 0x0e0, 0x070, 'b'),
    ('cave_c', 0x150, 0x070, 'c'),
)
STAGE_SIZE = LAYOUT[-1][1] + LAYOUT[-1][2]
STAGE_END = STAGE_BASE + STAGE_SIZE
SLOTS = {name: (STAGE_BASE + offset, size, part) for name, offset, size, part in LAYOUT}
OTHER_COUNT = SLOTS['cells'][0]   # run-time counter: autosaves written as Autosave_Other
OTHER_LAST = OTHER_COUNT + 4      # run-time: raw marker of the last one
FLOW = SLOTS['flow'][0]
NAME_DLC1 = SLOTS['name_dlc1'][0]
NAME_DLC2 = SLOTS['name_dlc2'][0]
NAME_OTHER = SLOTS['name_other'][0]
CAVE_A = SLOTS['cave_a'][0]
SET_REQUEST = SLOTS['set_request'][0]
CAVE_B = SLOTS['cave_b'][0]
CAVE_C = SLOTS['cave_c'][0]


def zones_of(part):
    """Address ranges of one part: its slots, neighbours merged."""
    ranges = []
    for _, offset, size, owner in LAYOUT:
        if owner != part:
            continue
        low = STAGE_BASE + offset
        if ranges and ranges[-1][1] == low:
            ranges[-1] = (ranges[-1][0], low + size)
            continue
        ranges.append((low, low + size))
    return ranges


ZONES = {part: zones_of(part) for part in 'abc'}
PART_IDS = {'a': 'tucf.a', 'b': 'tucf.b', 'c': 'tucf.c'}

# bytes of the unpatched game the caves rely on: (part, va, hex, why)
CONTEXT = [
    ('a', 0x5d4ab0, '568b74240856e875ab030056e86f56100056', 'slot 3: esi = unit, two calls, push esi before the site'),
    ('a', 0x5d4ac7, '83c40c5ec20400', 'slot 3 end: add esp, 0xc; pop esi; ret 4 (eax / ecx / edx dead)'),
    ('a', 0x6457a0, 'c3', 'the replaced callee is an empty debug stub'),
    ('a', 0x5d2281, '8b108bc88b420c57ffd0', 'caller of slot 3: result not used'),
    ('a', 0x5d32ae, '8b56088b42708b88b4020000', 'the unit info chain +8 / +0x70 / +0x2b4 on the PC'),
    ('a', 0x5ddf99, '33db', 'ebx = 0 for the write below'),
    ('a', 0x5de018, 'a16492c50051558998a4010000e8a650ffff',
     'the only game writer of live +0x1a4 stores 0 (ebx) before the call 0x5d30d0'),
    ('b', 0x7a8580, '8b4c2404e9577ffdff', 'script native: the only way into the thunk'),
    ('b', 0x789e70, 'c605bdf7fa0001c3', 'original Continue: request byte = 1'),
    ('b', 0x789fdd, '680c148600', 'read step takes the literal L"Autosave"'),
    ('b', 0x78a007, 'c70558718b0009000000b802000000', 'read step: state 9, returns 2 (wait)'),
    ('b', 0x789590, 'a1a4f7fa008b0da0f7fa00c1e00433d203c13854240474058b4008eb038b400c3dffff00008815a8f7fa00750b3bca'
                    '740d8915a0f7fa00c30105a4f7fa00c3', 'flow result: +8 on success, +0xc on failure, 0xffff ends'),
    ('b', 0x78b1d6, '381dbdf7fa007470881dbdf7fa00', 'idle state reads and clears the request byte'),
    ('c', 0x78b15c, '381db7f7fa007472', 'idle state: autosave request byte, ebx = 0'),
    ('c', 0x78b170, '0fb7880c14860066898838f3fa0083c002663bcb75ea', 'the name copy loop that is skipped'),
    ('c', 0x78b186, 'a16892c500881db7f7fa00', 'after the loop: eax reloaded, bl = 0 and esi still needed'),
    ('c', 0x78adb5, '578d8424180300005068b0148600', 'state 8: out buffer and L".TRUSave" pushed before the site'),
    ('c', 0x78adc8, 'e88307000050e89dedffff83c410', 'state 8: folder, then the path builder 0x789b70'),
    ('c', 0x78a49c, '68b01486006838f3fa00e8a510000050e8bff6ffff', 'the writer builds its path from the name buffer'),
    ('c', NAME_AUTOSAVE, '4100750074006f0073006100760065000000', 'L"Autosave"'),
]
CONTEXT_MD5 = [
    ('b', 0x78b2b0, 0x90, '16485c8dbaef14c224fa339e9685a4b6', 'flow runner: 5 x state machine, then one table step'),
]


def d32(value):
    return struct.pack('<I', value & 0xffffffff)


def wide(text, size):
    raw = text.encode('utf-16-le') + b'\0\0'
    if len(raw) > size:
        raise ValueError('name too long: %s' % text)
    return raw + b'\0' * (size - len(raw))


def item_size(item):
    kind = item[0]
    if kind == 'lab':
        return 0
    if kind == 'b':
        return len(item[1])
    if kind == 'j8':
        return len(item[1]) + 1
    if kind == 'j32':
        return len(item[1]) + 4
    return len(item[1]) + 4 + len(item[3])     # 'a32'


def assemble(base, items):
    """Tiny two-pass assembler, every size fixed: ('b', bytes) | ('lab', name) | ('j8', opcode, target) |
    ('j32', opcode, target) | ('a32', before, target, after); target = label name or absolute VA."""
    labels, position = {}, base
    for item in items:
        if item[0] == 'lab':
            labels[item[1]] = position
        position += item_size(item)
    out = b''
    for item in items:
        kind, end = item[0], base + len(out) + item_size(item)
        if kind == 'lab':
            continue
        if kind == 'b':
            out += item[1]
            continue
        target = labels[item[2]] if isinstance(item[2], str) else item[2]
        if kind == 'j8':
            if not -128 <= target - end <= 127:
                raise ValueError('rel8 out of range at 0x%x' % (end - 2))
            out += item[1] + struct.pack('<b', target - end)
        elif kind == 'j32':
            out += item[1] + d32(target - end)
        else:
            out += item[1] + d32(target) + item[3]
    return out


def hook(va, opcode, target, total):
    raw = opcode + d32(target - (va + 5))
    return raw + b'\x90' * (total - len(raw))


def cave_a():
    return assemble(CAVE_A, [
        ('a32', b'\x8b\x15', LIVE_BLOCK, b''),          # mov edx, [live game block]
        ('b', b'\x85\xd2'),                             # test edx, edx
        ('j8', b'\x74', 'done'),                        # je done            (TU: no block -> nothing)
        ('b', b'\x8b\x46\x08'),                         # mov eax, [esi+8]   unit -> level
        ('b', b'\x8b\x40\x70'),                         # mov eax, [eax+0x70]
        ('b', b'\x8b\x80\xb4\x02\x00\x00'),             # mov eax, [eax+0x2b4]  unit info
        ('b', b'\x0f\xb6\x88\x90\x00\x00\x00'),         # movzx ecx, byte [eax+0x90]  level byte n
        ('j8', b'\xe3', 'done'),                        # jecxz done         (n == 0: base game unit)
        ('b', b'\x49'),                                 # dec ecx            n - 1
        ('b', b'\x33\xc0\x40'),                         # xor eax, eax; inc eax
        ('b', b'\xd3\xe0'),                             # shl eax, cl        1 << (n - 1)
        ('b', b'\x09\x82\xa4\x01\x00\x00'),             # or [edx+0x1a4], eax
        ('b', b'\x80\xf9\x0a'),                         # cmp cl, 10         n == 11 ?
        ('j8', b'\x75', 'done'),                        # jne done
        ('b', b'\x80\x8a\xa7\x01\x00\x00\x10'),         # or byte [edx+0x1a7], 0x10   = |= 0x10000000 (TU extra bit)
        ('lab', 'done'),
        ('b', b'\xc3'),                                 # ret  (esi and the stack untouched)
    ])


def flow_table():
    # entries {function, argument, step on success, step on failure}; steps are relative, 0xffff ends the table
    return (d32(READ_AUTOSAVE) + d32(0) + d32(1) + d32(1) +
            d32(SET_REQUEST) + d32(0) + d32(0xffff) + d32(0xffff))


def cave_set_request():
    return assemble(SET_REQUEST, [
        ('a32', b'\xc6\x05', CONTINUE_REQUEST, b'\x01'),    # mov byte [request], 1
        ('b', b'\x33\xc0'),                                 # xor eax, eax       0 = success
        ('b', b'\xc3'),                                     # ret
    ])


def cave_b():
    return assemble(CAVE_B, [
        ('a32', b'\x83\x3d', MAIN_STATE, b'\x0a'),          # cmp dword [main state], 10
        ('j8', b'\x75', 'original'),
        ('a32', b'\xa0', FRONT_END, b''),                   # mov al, [front end byte]
        ('b', b'\x2c\x03'),                                 # sub al, 3
        ('b', b'\x3c\x01'),                                 # cmp al, 1          3 or 4
        ('j8', b'\x77', 'original'),                        # ja original
        ('a32', b'\xa1', SNAPSHOT_BLOCK, b''),              # mov eax, [snapshot block]
        ('b', b'\x85\xc0'),                                 # test eax, eax
        ('j8', b'\x74', 'original'),
        ('b', b'\x80\x78\x10\x00'),                         # cmp byte [eax+0x10], 0     empty snapshot
        ('j8', b'\x74', 'original'),
        ('b', b'\x83\xb8\xa4\x01\x00\x00\x00'),             # cmp dword [eax+0x1a4], 0   marker 0 = base game
        ('j8', b'\x74', 'original'),
        ('a32', b'\x83\x3d', SAVE_STATE, b'\x11'),          # cmp dword [save state], 0x11  idle
        ('j8', b'\x75', 'original'),
        ('a32', b'\x83\x3d', FLOW_TABLE, b'\x00'),          # cmp dword [flow table], 0
        ('j8', b'\x75', 'original'),
        ('a32', b'\x80\x3d', CONTINUE_REQUEST, b'\x00'),    # cmp byte [request], 0
        ('j8', b'\x75', 'original'),
        ('a32', b'\xc7\x05', FLOW_INDEX, d32(0)),           # mov dword [flow index], 0
        ('a32', b'\xc6\x05', FLOW_WAIT, b'\x00'),           # mov byte [flow wait], 0
        ('a32', b'\xc7\x05', FLOW_TABLE, d32(FLOW)),        # mov dword [flow table], own table  (last)
        ('b', b'\xc3'),                                     # ret  (to the script native's caller, as 0x789e70)
        ('lab', 'original'),
        ('j32', b'\xe9', CONTINUE_ORIGINAL),                # jmp 0x789e70
    ])


def cave_c():
    return assemble(CAVE_C, [
        ('a32', b'\xa1', SNAPSHOT_BLOCK, b''),              # mov eax, [snapshot block]
        ('a32', b'\xba', NAME_AUTOSAVE, b''),               # mov edx, L"Autosave"
        ('b', b'\x85\xc0'),                                 # test eax, eax
        ('j8', b'\x74', 'copy'),
        ('b', b'\x8b\x88\xa4\x01\x00\x00'),                 # mov ecx, [eax+0x1a4]   raw marker
        ('b', b'\x8b\xc1'),                                 # mov eax, ecx
        ('b', b'\x25' + d32(EXTRA_BIT_MASK)),               # and eax, ~0x10000000   m
        ('j8', b'\x74', 'copy'),                            # m == 0 -> Autosave
        ('a32', b'\xba', NAME_DLC1, b''),                   # mov edx, L"Autosave_DLC1"
        ('b', b'\x3d' + d32(0x200)),                        # cmp eax, 0x200
        ('j8', b'\x74', 'copy'),
        ('a32', b'\xba', NAME_DLC2, b''),                   # mov edx, L"Autosave_DLC2"
        ('b', b'\x3d' + d32(0x400)),                        # cmp eax, 0x400
        ('j8', b'\x74', 'copy'),
        ('a32', b'\xba', NAME_OTHER, b''),                  # mov edx, L"Autosave_Other"
        ('a32', b'\xff\x05', OTHER_COUNT, b''),             # inc dword [other_count]
        ('a32', b'\x89\x0d', OTHER_LAST, b''),              # mov [other_last], ecx
        ('lab', 'copy'),
        ('a32', b'\xb9', NAME_BUFFER, b''),                 # mov ecx, name buffer
        ('lab', 'next'),
        ('b', b'\x0f\xb7\x02'),                             # movzx eax, word [edx]
        ('b', b'\x66\x89\x01'),                             # mov [ecx], ax
        ('b', b'\x83\xc2\x02'),                             # add edx, 2
        ('b', b'\x83\xc1\x02'),                             # add ecx, 2
        ('b', b'\x66\x85\xc0'),                             # test ax, ax
        ('j8', b'\x75', 'next'),
        ('b', b'\xc3'),                                     # ret  (ebx, esi, edi, ebp untouched)
    ])


def site(va, orig, new, what):
    if len(orig) != len(new):
        raise ValueError('site 0x%x: %d original bytes, %d new' % (va, len(orig), len(new)))
    return {'va': va, 'orig': orig, 'new': new, 'what': what}


def cave_site(slot, new, what):
    """A site in the block of the stage: placed by its LAYOUT slot, must fit into it."""
    va, size, _ = SLOTS[slot]
    if len(new) > size:
        raise ValueError('slot %s holds 0x%x B, the bytes are 0x%x' % (slot, size, len(new)))
    return site(va, bytes(len(new)), new, what)


def build_parts():
    part_a = [
        site(SITE_A, bytes.fromhex('e8d90c0700'), hook(SITE_A, b'\xe8', CAVE_A, 5),
             'call debug stub 0x6457a0 -> call marker cave'),
        cave_site('cave_a', cave_a(), 'marker cave'),
    ]
    part_b = [
        site(SITE_B, bytes.fromhex('e98b990000'), hook(SITE_B, b'\xe9', CAVE_B, 5),
             'Continue thunk: jmp 0x789e70 -> jmp filter cave'),
        cave_site('flow', flow_table(), 'flow table {read Autosave.TRUSave, 0, +1, +1}, {set request, 0, end, end}'),
        cave_site('set_request', cave_set_request(), 'flow step: request byte = 1'),
        cave_site('cave_b', cave_b(), 'Continue filter cave'),
    ]
    part_c = [
        site(SITE_C_COPY, bytes.fromhex('33c0eb088da4240000000090'),
             hook(SITE_C_COPY, b'\xe8', CAVE_C, 5) + hook(SITE_C_COPY + 5, b'\xe9', IDLE_AFTER_COPY, 5) + b'\x90\x90',
             'idle state name copy -> call name cave; jmp 0x78b186'),
        site(SITE_C_STATE8, bytes.fromhex('680c148600'), b'\x68' + d32(NAME_BUFFER),
             'state 8: push L"Autosave" -> push the name buffer'),
        cave_site('name_dlc1', wide('Autosave_DLC1', 0x20), 'L"Autosave_DLC1"'),
        cave_site('name_dlc2', wide('Autosave_DLC2', 0x20), 'L"Autosave_DLC2"'),
        cave_site('name_other', wide('Autosave_Other', 0x20), 'L"Autosave_Other"'),
        cave_site('cave_c', cave_c(), 'autosave name cave'),
    ]
    return {'a': part_a, 'b': part_b, 'c': part_c}


class Refused(Exception):
    pass


class Exe:
    def __init__(self, data):
        self.data = bytearray(data)
        if self.data[:2] != b'MZ':
            raise Refused('not a PE file')
        self.pe = struct.unpack_from('<I', self.data, 0x3c)[0]
        count = struct.unpack_from('<H', self.data, self.pe + 6)[0]
        opt_size = struct.unpack_from('<H', self.data, self.pe + 20)[0]
        self.base = struct.unpack_from('<I', self.data, self.pe + 0x34)[0]
        self.sections = []
        for index in range(count):
            entry = self.pe + 24 + opt_size + 40 * index
            name = bytes(self.data[entry:entry + 8]).rstrip(b'\0')
            vsize, rva, rsize, rptr = struct.unpack_from('<IIII', self.data, entry + 8)
            chars = struct.unpack_from('<I', self.data, entry + 36)[0]
            self.sections.append((name, self.base + rva, vsize, rptr, rsize, chars))

    def off(self, va, size=1):
        for _, start, _, rptr, rsize, _ in self.sections:
            if start <= va and va + size <= start + rsize:
                return rptr + va - start
        raise Refused('0x%x (+%d) is not inside the file bytes of a section' % (va, size))

    def rd(self, va, size):
        offset = self.off(va, size)
        return bytes(self.data[offset:offset + size])

    def wr(self, va, raw):
        offset = self.off(va, len(raw))
        self.data[offset:offset + len(raw)] = raw

    def section(self, name):
        found = [entry for entry in self.sections if entry[0] == name]
        return found[0] if found else None


def check_header(exe):
    file_chars = struct.unpack_from('<H', exe.data, exe.pe + 22)[0]
    reloc_rva, reloc_size = struct.unpack_from('<II', exe.data, exe.pe + 24 + 96 + 8 * 5)
    if exe.base != IMAGE_BASE:
        raise Refused('image base 0x%x, not 0x%x' % (exe.base, IMAGE_BASE))
    if not file_chars & 1 or reloc_rva or reloc_size:
        raise Refused('the exe has relocations: absolute addresses in the caves would need entries')
    tufin = exe.section(b'.tufin')
    if tufin is None or tufin[1] != TUFIN:
        raise Refused('.tufin is not at 0x%x (stage fin missing)' % TUFIN)
    if not tufin[5] & 0x80000000 or not tufin[5] & 0x20000000:
        raise Refused('.tufin is not writable and executable')
    if exe.rd(TUFIN + 0x24, 4) != b'FIN1':
        raise Refused('.tufin +0x24 is not FIN1')


def check_context(exe, part):
    for owner, va, wanted, why in CONTEXT:
        if owner != part:
            continue
        raw = bytes.fromhex(wanted)
        got = exe.rd(va, len(raw))
        if got != raw:
            raise Refused('context 0x%x (%s): %s, expected %s' % (va, why, got.hex(), wanted))
    for owner, va, size, wanted, why in CONTEXT_MD5:
        if owner != part:
            continue
        got = hashlib.md5(exe.rd(va, size)).hexdigest()
        if got != wanted:
            raise Refused('context 0x%x (%s): md5 %s, expected %s' % (va, why, got, wanted))


def part_state(exe, sites):
    """original / patched / mixed (with the first site that is not original)."""
    originals = [exe.rd(entry['va'], len(entry['orig'])) == entry['orig'] for entry in sites]
    patched = [exe.rd(entry['va'], len(entry['new'])) == entry['new'] for entry in sites]
    if all(originals):
        return 'original', None
    if all(patched):
        return 'patched', None
    return 'mixed', sites[originals.index(False)]


def first_difference(exe, entry):
    got = exe.rd(entry['va'], len(entry['orig']))
    index = next(index for index, value in enumerate(got) if value != entry['orig'][index])
    return 'site 0x%x (%d B), first byte that is not original at 0x%x: %02x, original %02x' % (
        entry['va'], len(got), entry['va'] + index, got[index], entry['orig'][index])


def dwords_in(data, low, high):
    """File offsets of dwords (any alignment) whose value lies in [low, high)."""
    found = []
    for top in range(low >> 16, ((high - 1) >> 16) + 1):
        pattern = struct.pack('<H', top)
        position = data.find(pattern, 2)
        while position != -1:
            if low <= struct.unpack_from('<I', data, position - 2)[0] < high:
                found.append(position - 2)
            position = data.find(pattern, position + 1)
    return found


def rel32_into(exe, low, high):
    """File offsets of call / jmp rel32 in executable sections whose target lies in [low, high)."""
    found = []
    data = bytes(exe.data)
    for _, start, _, rptr, rsize, chars in exe.sections:
        if not chars & 0x20000000:
            continue
        for opcode in (b'\xe8', b'\xe9'):
            position = data.find(opcode, rptr, rptr + rsize - 4)
            while position != -1:
                target = start + position - rptr + 5 + struct.unpack_from('<i', data, position + 1)[0]
                if low <= target < high:
                    found.append(position)
                position = data.find(opcode, position + 1, rptr + rsize - 4)
    return found


def check_layout(parts):
    """The placement itself: contiguous slots, an aligned block behind the padshadow run, every site inside its
    part's zones (so no byte of the stage can land below STAGE_BASE)."""
    position = 0
    for name, offset, size, _ in LAYOUT:
        if offset != position:
            raise Refused('internal: slot %s starts at +0x%x, expected +0x%x' % (name, offset, position))
        position += size
    if STAGE_BASE % 16 or STAGE_BASE < PADSHADOW_RUN[1] or LAYOUT[0][2] < QUIET_HEAD:
        raise Refused('internal: block 0x%x..0x%x is not aligned, reaches into the padshadow run 0x%x..0x%x or has '
                      'no quiet head' % ((STAGE_BASE, STAGE_END) + PADSHADOW_RUN))
    for part, sites in parts.items():
        for entry in sites:
            if entry['va'] in GAME_SITES:
                continue
            end = entry['va'] + len(entry['new'])
            if not any(low <= entry['va'] and end <= high for low, high in ZONES[part]):
                raise Refused('internal: 0x%x..0x%x is outside the zones of part %s' % (entry['va'], end, part))


def check_block(exe, states):
    """The block belongs to this stage and to nothing else: the quiet head is zero in every state, and where a part
    is not applied yet its zones are zero - selected or not. Only the block is looked at, not the rest of the free
    run (the padshadow run below it may be in use)."""
    exe.off(STAGE_BASE, STAGE_SIZE)
    if exe.rd(STAGE_BASE, QUIET_HEAD) != bytes(QUIET_HEAD):
        raise Refused('block 0x%x..0x%x: the first %d bytes (run-time cells) are not zero in the file' % (
            STAGE_BASE, STAGE_END, QUIET_HEAD))
    for part, state in states.items():
        if state != 'original':
            continue
        for low, high in ZONES[part]:
            if exe.rd(low, high - low) != bytes(high - low):
                raise Refused('block 0x%x..0x%x: zone 0x%x..0x%x (part %s) is not free (not all zero)' % (
                    STAGE_BASE, STAGE_END, low, high, part))


def check_zones(exe, part):
    data = bytes(exe.data)
    for low, high in ZONES[part]:
        absolute = dwords_in(data, low, high)
        if absolute:
            raise Refused('zone 0x%x..0x%x is referenced: dword at file offset 0x%x' % (low, high, absolute[0]))
        relative = rel32_into(exe, low, high)
        if relative:
            raise Refused('zone 0x%x..0x%x is referenced: call / jmp at file offset 0x%x' % (low, high, relative[0]))


def check_no_overlap(parts):
    spans = [(entry['va'], entry['va'] + len(entry['new']), part) for part, sites in parts.items() for entry in sites]
    spans.append((OTHER_COUNT, OTHER_LAST + 4, 'c'))
    spans.sort()
    for (_, first_end, first_part), (second_start, _, second_part) in zip(spans, spans[1:]):
        if second_start < first_end:
            raise Refused('internal: parts %s and %s overlap at 0x%x' % (first_part, second_part, second_start))


def parse_parts(text):
    wanted = [name.strip().lower() for name in text.split(',') if name.strip()]
    unknown = [name for name in wanted if name not in PART_IDS]
    if unknown or not wanted:
        raise Refused('--parts takes a, b, c (comma separated), got %r' % text)
    return [name for name in 'acb' if name in wanted]


def site_row(exe, entry):
    return {'va': '0x%x' % entry['va'], 'len': len(entry['new']), 'file_off': '0x%x' % exe.off(entry['va']),
            'orig': entry['orig'].hex(), 'patched': entry['new'].hex(), 'what': entry['what']}


def part_action(part, wanted, todo):
    if part in todo:
        return 'written'
    return 'already applied' if part in wanted else 'not selected'


def apply(exe, wanted):
    """Checks everything, then writes the selected parts into exe.data. Returns the manifest rows and what was
    written."""
    parts = build_parts()
    check_header(exe)
    check_layout(parts)
    check_no_overlap(parts)
    states = {}
    for part, sites in parts.items():
        states[part], odd = part_state(exe, sites)
        if states[part] == 'mixed' and part in wanted:
            raise Refused('part %s is changed or only partly applied: %s' % (part, first_difference(exe, odd)))
    if 'b' in wanted and 'c' not in wanted and states['c'] != 'patched':
        raise Refused('part b needs part c (the base game autosave must stay a base game state)')
    check_block(exe, states)
    todo = [part for part in wanted if states[part] == 'original']
    for part in todo:
        check_context(exe, part)
        check_zones(exe, part)
    rows = {}
    for part, sites in parts.items():
        rows[part] = {'id': PART_IDS[part], 'state_before': states[part], 'action': part_action(part, wanted, todo),
                      'zones': ['0x%x..0x%x' % zone for zone in ZONES[part]],
                      'sites': [site_row(exe, entry) for entry in sites]}
    for part in todo:
        for entry in parts[part]:
            exe.wr(entry['va'], entry['new'])
    for part in todo:
        for entry in parts[part]:
            if exe.rd(entry['va'], len(entry['new'])) != entry['new']:
                raise Refused('internal: 0x%x did not take the new bytes' % entry['va'])
    return rows, todo


def manifest(args, exe, rows, input_md5, output_md5):
    labels = {name: va for name, (va, _, _) in SLOTS.items() if name != 'cells'}
    return {
        'stage': 'tucf (draft)', 'input': args.src, 'input_md5': input_md5,
        'input_known': KNOWN_INPUTS.get(input_md5), 'output': args.dst, 'md5': output_md5,
        'block': {'base': '0x%x' % STAGE_BASE, 'end': '0x%x' % STAGE_END, 'size': STAGE_SIZE,
                  'quiet_head': QUIET_HEAD, 'file_offset': '0x%x' % exe.off(STAGE_BASE),
                  'padshadow_run': '0x%x..0x%x' % PADSHADOW_RUN,
                  'note': 'the padshadow run is the upstream stage padshadow, not part of this stage'},
        'parts': rows, 'labels': {name: '0x%x' % va for name, va in labels.items()},
        'data': {'other_count': '0x%x' % OTHER_COUNT, 'other_last_marker': '0x%x' % OTHER_LAST,
                 'file_offset': '0x%x' % exe.off(OTHER_COUNT), 'note': 'run-time values, zero in the file'},
        'd_mask': {'va': '0x%x' % (TUFIN + 0x20), 'value': '0x%x' % struct.unpack('<I', exe.rd(TUFIN + 0x20, 4))[0],
                   'changed': False},
    }


def same_file(one, two):
    """True if both paths name one file - also in another spelling (case, short name) or through a link."""
    if os.path.normcase(os.path.realpath(one)) == os.path.normcase(os.path.realpath(two)):
        return True
    try:
        return os.path.samefile(one, two)
    except OSError:
        return False   # at least one of the two does not exist (yet)


def run(args):
    if same_file(args.src, args.dst):
        raise Refused('OUT must not be IN')
    target = args.json or os.path.splitext(args.dst)[0] + '.json'
    if same_file(args.src, target) or same_file(args.dst, target):
        raise Refused('the manifest must not be IN or OUT')
    raw = open(args.src, 'rb').read()
    input_md5 = hashlib.md5(raw).hexdigest()
    if input_md5 not in KNOWN_INPUTS and not args.any_input:
        raise Refused('IN md5 %s is not a known input (%s); --any-input checks the bytes only' % (
            input_md5, ', '.join('%s = %s' % (name, md5) for md5, name in KNOWN_INPUTS.items())))
    exe = Exe(raw)
    rows, todo = apply(exe, parse_parts(args.parts))
    if not todo:
        print('already applied: %s - nothing written' % ', '.join(
            row['id'] for row in rows.values() if row['action'] == 'already applied'))
        return 3
    with open(args.dst, 'wb') as handle:
        handle.write(exe.data)
    output_md5 = hashlib.md5(open(args.dst, 'rb').read()).hexdigest()
    if output_md5 != hashlib.md5(exe.data).hexdigest():
        raise Refused('OUT read back with another md5')
    with open(target, 'w', encoding='utf-8', newline='\n') as handle:
        json.dump(manifest(args, exe, rows, input_md5, output_md5), handle, indent=1)
        handle.write('\n')
    for row in rows.values():
        written = ' '.join('%s+%d' % (entry['va'], entry['len']) for entry in row['sites'])
        print('%s %-15s %s' % (row['id'], row['action'], written if row['action'] == 'written' else ''))
    print('ok', args.dst, output_md5, 'parts', ','.join(todo), 'manifest', target)
    return 0


def main(argv):
    parser = argparse.ArgumentParser(description='Continue = base game after DLC play (draft chain stage tucf)')
    parser.add_argument('src', metavar='IN.exe')
    parser.add_argument('dst', metavar='OUT.exe')
    parser.add_argument('--parts', default='a,c,b', help='a = marker, c = autosave per part, b = Continue filter')
    parser.add_argument('--any-input', action='store_true', help='skip the input md5 check (bytes are still checked)')
    parser.add_argument('--json', help='manifest path (default: OUT without extension + .json)')
    args = parser.parse_args(argv)
    try:
        return run(args)
    except Refused as error:
        print('REFUSED: %s' % error)
        return 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
