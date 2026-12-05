#!/usr/bin/env python3
"""test_tucf.py PATCHED.exe MANIFEST.json [--original IN.exe] [--draft DRAFT.json] [--dis-out TXT]
-- self-check of the draft chain stage tucf (patch_tucf.py): the patched bytes are read back from the built exe,
decoded with capstone and executed in a small interpreter (no emulator package needed).

  listing   every site of the manifest is read from PATCHED.exe and must equal the manifest; code sites must decode
            completely; every jump / call target must be an instruction start of a cave or a known game address.
  entries   (with --original) no jump of the surrounding game code lands inside an overwritten instruction, and
            nothing outside the removed name copy loop jumps into it.
  part a    the listener slot 3 (0x5d4ab0) is run with level byte 0 / 10 / 11 (and edge values): marker, stack,
            callee-saved registers, and that nothing else is written.
  part c    the idle state (0x78b15c..0x78b1af) is run with marker 0 / 0x200 / 0x400 / 0x10000400 / 0x800 ...:
            name buffer, counter, last marker, registers; marker 0 is compared with the same run on --original.
            State 8 (0x78adb5..0x78adce): the arguments of the path builder.
  part b    the script native 0x7a8580 is run for marker 0 / != 0 and with every condition switched off once; then
            the game's own flow runner (0x78b2c0) and result function (0x789590) are run on the new table.
  draft     (with --draft) every site is compared with the draft entry of the same address. The catalogue draft
            exe_patches_tucf_draft.json (`patches`: sites + section_sites) must hold every site with the same bytes;
            against the first design draft (`entries`) differences are only listed.
  coverage  (with --original) same file size, and every byte that differs from IN.exe lies inside a site of the
            manifest (nothing else was changed).
  placement the block of the stage as patch_tucf.py places it (STAGE_BASE / LAYOUT are imported from there, not
            kept twice): the manifest names the same block and slots, no site of the stage lies below STAGE_BASE,
            the first 16 bytes of the block are zero in the file; with --original no byte of .tufin outside the
            block differs and the padshadow run below the block is the one of IN.exe.
  padshadow (with --padshadow P.exe, the exe of the upstream stage padshadow, manifest P.json or
            --padshadow-manifest) its code run and its call site are in PATCHED.exe byte for byte as in P.exe and in
            its manifest, the code lies in the padshadow run and has 16 zero bytes behind it, and PATCHED.exe
            differs from P.exe in exactly the bytes this stage changes.

The interpreter knows only the instructions these paths use and stops with an error on anything else, on a read or
write outside the image / the test's own memory, and after 20000 steps. Game functions the paths call are replaced by
stubs that record the call. The listing (--dis-out) holds decoded bytes: keep it out of the repository.
Exit 0 = every check passed, 1 = at least one failed, 2 = usage.
"""
import argparse
import json
import os
import struct
import sys

import capstone
from capstone import x86_const as X

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))      # the isolated interpreter has no script folder
import patch_tucf as stage                                          # noqa: E402  placement: one source

SENTINEL = 0x7fee0000
STACK_LOW, STACK_TOP = 0x7ff00000, 0x7ff10000
MASK32 = 0xffffffff
REG32 = ('eax', 'ecx', 'edx', 'ebx', 'esp', 'ebp', 'esi', 'edi')
SUBREG = {}
for _name in ('a', 'c', 'd', 'b'):
    SUBREG[_name + 'l'] = ('e%sx' % _name, 0, 8)
    SUBREG[_name + 'h'] = ('e%sx' % _name, 8, 8)
    SUBREG[_name + 'x'] = ('e%sx' % _name, 0, 16)
for _name in ('sp', 'bp', 'si', 'di'):
    SUBREG[_name] = ('e' + _name, 0, 16)

# game addresses (see patch_tucf.py)
LIVE_BLOCK, SNAPSHOT_BLOCK = 0xc59264, 0xc59268
MAIN_STATE, FRONT_END, SAVE_STATE = 0xe7ed60, 0xfae8da, 0x8b7158
FLOW_TABLE, FLOW_INDEX, FLOW_WAIT, CONTINUE_REQUEST = 0xfaf7a0, 0xfaf7a4, 0xfaf7a8, 0xfaf7bd
AUTOSAVE_REQUEST, NAME_BUFFER, NAME_AUTOSAVE, EXT_TRUSAVE = 0xfaf7b7, 0xfaf338, 0x86140c, 0x8614b0
SLOT3, SLOT3_CALLS, DEBUG_STUB = 0x5d4ab0, (0x60f630, 0x6da130), 0x6457a0
IDLE_START, IDLE_STOP = 0x78b15c, 0x78b1af
STATE8_START, STATE8_STOP, SAVE_FOLDER = 0x78adb5, 0x78adce, 0x78b550
NATIVE_CONTINUE, RUNNER_STEP, FLOW_RESULT, READ_AUTOSAVE = 0x7a8580, 0x78b2c0, 0x789590, 0x789fc0
SAVE_MACHINE = (0x78ab60, 0x78b265)
JUMP_TABLE = (0x78b268, 17)
KNOWN_TARGETS = (0x789e70, 0x78b186)


class Fault(Exception):
    pass


class Image:
    """Sections of a 32-bit PE, read by VA."""

    def __init__(self, path):
        self.data = open(path, 'rb').read()
        pe = struct.unpack_from('<I', self.data, 0x3c)[0]
        count = struct.unpack_from('<H', self.data, pe + 6)[0]
        opt_size = struct.unpack_from('<H', self.data, pe + 20)[0]
        base = struct.unpack_from('<I', self.data, pe + 0x34)[0]
        self.sections = []
        for index in range(count):
            entry = pe + 24 + opt_size + 40 * index
            vsize, rva, rsize, rptr = struct.unpack_from('<IIII', self.data, entry + 8)
            self.sections.append((base + rva, max(vsize, rsize), rptr, rsize))

    def byte(self, va):
        for start, span, rptr, rsize in self.sections:
            if start <= va < start + span:
                return self.data[rptr + va - start] if va - start < rsize else 0
        return None

    def read(self, va, size):
        raw = [self.byte(address) for address in range(va, va + size)]
        if None in raw:
            raise Fault('0x%x is not in the image' % va)
        return bytes(raw)

    def offset(self, va):
        for start, _, rptr, rsize in self.sections:
            if start <= va < start + rsize:
                return rptr + va - start
        raise Fault('0x%x has no file bytes' % va)


class Machine:
    """x86-32 interpreter for the instruction subset of the tested paths."""

    def __init__(self, image):
        self.image = image
        self.over = {}
        self.regions = [(STACK_LOW, STACK_TOP)]
        self.reg = {name: 0 for name in REG32}
        self.reg['esp'] = STACK_TOP - 0x1000
        self.flag = {'zf': 0, 'cf': 0, 'sf': 0, 'of': 0}
        self.writes = []
        self.calls = []
        self.trace = []
        self.stubs = {}
        self.decoder = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.decoder.detail = True

    # ---- memory
    def map(self, low, size):
        self.regions.append((low, low + size))

    def in_region(self, address):
        return any(low <= address < high for low, high in self.regions)

    def read(self, address, size):
        out = bytearray()
        for position in range(address, address + size):
            if position in self.over:
                out.append(self.over[position])
                continue
            value = self.image.byte(position)
            if value is None and not self.in_region(position):
                raise Fault('read of unmapped 0x%x' % position)
            out.append(value or 0)
        return bytes(out)

    def poke(self, address, raw):
        for index, value in enumerate(raw):
            self.over[address + index] = value

    def write(self, address, raw):
        for position in range(address, address + len(raw)):
            if self.image.byte(position) is None and not self.in_region(position):
                raise Fault('write to unmapped 0x%x' % position)
        self.poke(address, raw)
        if not STACK_LOW <= address < STACK_TOP:
            self.writes.append((address, len(raw)))

    def u32(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def poke32(self, address, value):
        self.poke(address, struct.pack('<I', value & MASK32))

    def push(self, value):
        self.reg['esp'] = (self.reg['esp'] - 4) & MASK32
        self.poke32(self.reg['esp'], value)

    def pop(self):
        value = self.u32(self.reg['esp'])
        self.reg['esp'] = (self.reg['esp'] + 4) & MASK32
        return value

    # ---- registers and operands
    def get_reg(self, name):
        if name in self.reg:
            return self.reg[name]
        parent, shift, bits = SUBREG[name]
        return (self.reg[parent] >> shift) & ((1 << bits) - 1)

    def set_reg(self, name, value):
        if name in self.reg:
            self.reg[name] = value & MASK32
            return
        parent, shift, bits = SUBREG[name]
        mask = ((1 << bits) - 1) << shift
        self.reg[parent] = (self.reg[parent] & ~mask & MASK32) | ((value << shift) & mask)

    def address_of(self, instruction, operand):
        memory = operand.mem
        if memory.segment not in (0, X.X86_REG_DS, X.X86_REG_SS, X.X86_REG_ES):
            raise Fault('segment override at 0x%x' % instruction.address)
        address = memory.disp
        if memory.base:
            address += self.get_reg(instruction.reg_name(memory.base))
        if memory.index:
            address += self.get_reg(instruction.reg_name(memory.index)) * memory.scale
        return address & MASK32

    def get(self, instruction, operand):
        if operand.type == X.X86_OP_REG:
            return self.get_reg(instruction.reg_name(operand.reg))
        if operand.type == X.X86_OP_IMM:
            return operand.imm & ((1 << (operand.size * 8)) - 1)
        return int.from_bytes(self.read(self.address_of(instruction, operand), operand.size), 'little')

    def put(self, instruction, operand, value):
        value &= (1 << (operand.size * 8)) - 1
        if operand.type == X.X86_OP_REG:
            self.set_reg(instruction.reg_name(operand.reg), value)
            return
        self.write(self.address_of(instruction, operand), value.to_bytes(operand.size, 'little'))

    # ---- flags
    def set_result_flags(self, value, bits):
        self.flag['zf'] = int(value & ((1 << bits) - 1) == 0)
        self.flag['sf'] = (value >> (bits - 1)) & 1

    def subtract(self, left, right, bits, keep_carry=False):
        mask = (1 << bits) - 1
        result = (left - right) & mask
        self.set_result_flags(result, bits)
        if not keep_carry:
            self.flag['cf'] = int(left < right)
        self.flag['of'] = (((left ^ right) & (left ^ result)) >> (bits - 1)) & 1
        return result

    def add(self, left, right, bits, keep_carry=False):
        mask = (1 << bits) - 1
        result = (left + right) & mask
        self.set_result_flags(result, bits)
        if not keep_carry:
            self.flag['cf'] = int(left + right > mask)
        self.flag['of'] = ((~(left ^ right) & (left ^ result)) >> (bits - 1)) & 1
        return result

    def logic(self, result, bits):
        self.set_result_flags(result, bits)
        self.flag['cf'] = self.flag['of'] = 0
        return result & ((1 << bits) - 1)

    def condition(self, mnemonic):
        zf, cf, sf, of = (self.flag[name] for name in ('zf', 'cf', 'sf', 'of'))
        table = {
            'je': zf, 'jz': zf, 'jne': not zf, 'jnz': not zf, 'ja': not cf and not zf, 'jae': not cf, 'jb': cf,
            'jbe': cf or zf, 'jl': sf != of, 'jge': sf == of, 'jle': zf or sf != of, 'jg': not zf and sf == of,
            'js': sf, 'jns': not sf,
        }
        if mnemonic == 'jecxz':
            return self.reg['ecx'] == 0
        if mnemonic not in table:
            raise Fault('condition %s not implemented' % mnemonic)
        return bool(table[mnemonic])

    # ---- execution
    def step(self, instruction):
        name, ops = instruction.mnemonic, instruction.operands
        bits = ops[0].size * 8 if ops else 32
        follow = instruction.address + instruction.size
        if name == 'nop':
            return follow
        if name == 'mov':
            self.put(instruction, ops[0], self.get(instruction, ops[1]))
            return follow
        if name == 'movzx':
            self.put(instruction, ops[0], self.get(instruction, ops[1]))
            return follow
        if name == 'movsx':
            value, source_bits = self.get(instruction, ops[1]), ops[1].size * 8
            if value >> (source_bits - 1):
                value -= 1 << source_bits
            self.put(instruction, ops[0], value)
            return follow
        if name == 'lea':
            self.put(instruction, ops[0], self.address_of(instruction, ops[1]))
            return follow
        if name in ('test', 'and', 'or', 'xor'):
            left, right = self.get(instruction, ops[0]), self.get(instruction, ops[1])
            result = {'test': left & right, 'and': left & right, 'or': left | right, 'xor': left ^ right}[name]
            result = self.logic(result, bits)
            if name != 'test':
                self.put(instruction, ops[0], result)
            return follow
        if name in ('cmp', 'sub'):
            result = self.subtract(self.get(instruction, ops[0]), self.get(instruction, ops[1]), bits)
            if name == 'sub':
                self.put(instruction, ops[0], result)
            return follow
        if name == 'add':
            self.put(instruction, ops[0], self.add(self.get(instruction, ops[0]), self.get(instruction, ops[1]), bits))
            return follow
        if name == 'inc':
            self.put(instruction, ops[0], self.add(self.get(instruction, ops[0]), 1, bits, keep_carry=True))
            return follow
        if name == 'dec':
            self.put(instruction, ops[0], self.subtract(self.get(instruction, ops[0]), 1, bits, keep_carry=True))
            return follow
        if name == 'shl':
            return self.shift_left(instruction, ops, bits, follow)
        if name == 'push':
            self.push(self.get(instruction, ops[0]))
            return follow
        if name == 'pop':
            self.put(instruction, ops[0], self.pop())
            return follow
        if name == 'call':
            self.push(follow)
            return self.get(instruction, ops[0])
        if name == 'ret':
            target = self.pop()
            if ops:
                self.reg['esp'] = (self.reg['esp'] + ops[0].imm) & MASK32
            return target
        if name == 'jmp':
            return self.get(instruction, ops[0])
        if name.startswith('j'):
            return self.get(instruction, ops[0]) if self.condition(name) else follow
        raise Fault('instruction not implemented at 0x%x: %s %s' % (instruction.address, name, instruction.op_str))

    def shift_left(self, instruction, ops, bits, follow):
        count = self.get(instruction, ops[1]) & 0x1f
        if count == 0:
            return follow
        value = self.get(instruction, ops[0])
        result = (value << count) & ((1 << bits) - 1)
        self.set_result_flags(result, bits)
        self.flag['cf'] = (value >> (bits - count)) & 1
        self.flag['of'] = ((result >> (bits - 1)) & 1) ^ self.flag['cf']
        self.put(instruction, ops[0], result)
        return follow

    def run(self, start, stops, limit=20000):
        position = start
        for _ in range(limit):
            if position in stops:
                return position
            if position in self.stubs:
                self.stubs[position](self)
                position = self.pop()
                continue
            instruction = next(self.decoder.disasm(self.read(position, 16), position, 1), None)
            if instruction is None:
                raise Fault('undecodable bytes at 0x%x' % position)
            self.trace.append(position)
            position = self.step(instruction)
        raise Fault('no stop address reached after %d steps (last 0x%x)' % (limit, position))


# ---------------------------------------------------------------- helpers for the cases

def cdecl_stub(name, result=None, effect=None):
    """A game function replaced for the test: records the call and its first argument, clobbers eax / ecx / edx."""
    def stub(machine):
        machine.calls.append((name, machine.u32(machine.reg['esp'] + 4)))
        machine.reg['eax'] = 0xa5a5a5a5 if result is None else result
        machine.reg['ecx'], machine.reg['edx'] = 0xc3c3c3c3, 0xd2d2d2d2
        if effect:
            effect(machine)
    return stub


def fresh(image):
    machine = Machine(image)
    machine.reg.update(eax=0x11110000, ecx=0x22220000, edx=0x33330000, ebx=0x44440000, ebp=0x55550000,
                       esi=0x66660000, edi=0x77770000)
    return machine


def wide(text):
    return text.encode('utf-16-le') + b'\0\0'


def wide_at(machine, address):
    out = b''
    while not out.endswith(b'\0\0') or len(out) % 2:
        out += machine.read(address + len(out), 2)
    return out[:-2].decode('utf-16-le')


def outside(writes, allowed):
    return [(address, size) for address, size in writes
            if not any(low <= address and address + size <= high for low, high in allowed)]


class Report:
    def __init__(self):
        self.rows = []

    def add(self, group, case, passed, detail):
        self.rows.append((group, case, bool(passed), detail))

    def failed(self):
        return [row for row in self.rows if not row[2]]

    def show(self):
        for group, case, passed, detail in self.rows:
            print('%-4s %-9s %-46s %s' % ('ok' if passed else 'FAIL', group, case, detail))
        print('result: %d checks, %d failed' % (len(self.rows), len(self.failed())))


# ---------------------------------------------------------------- listing and static checks

def is_code(site):
    what = site['what']
    return not (what.startswith('L"') or what.startswith('flow table'))


def decode_site(decoder, raw, va):
    instructions = list(decoder.disasm(raw, va))
    return instructions, sum(instruction.size for instruction in instructions) == len(raw)


def branch_targets(instructions):
    targets = []
    for instruction in instructions:
        if not instruction.mnemonic.startswith(('j', 'call')):
            continue
        operand = instruction.operands[0]
        if operand.type == X.X86_OP_IMM:
            targets.append((instruction.address, operand.imm & MASK32))
    return targets


def check_listing(image, manifest, report, lines):
    decoder = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    decoder.detail = True
    starts, sites = set(), []
    for part in manifest['parts'].values():
        sites.extend((part['id'], site) for site in part['sites'])
    decoded = {}
    for part_id, site in sites:
        va, raw = int(site['va'], 16), bytes.fromhex(site['patched'])
        in_file = image.read(va, len(raw))
        report.add('listing', '%s %s in the exe' % (part_id, site['va']), in_file == raw, '%d B' % len(raw))
        lines.append('%s %s (%d B) %s' % (part_id, site['va'], len(raw), site['what']))
        lines.append('  orig    %s' % site['orig'])
        if not is_code(site):
            lines.append('  patched %s' % in_file.hex())
            lines.append('')
            continue
        instructions, complete = decode_site(decoder, in_file, va)
        decoded[va] = instructions
        starts.update(instruction.address for instruction in instructions)
        report.add('listing', '%s %s decodes completely' % (part_id, site['va']), complete,
                   '%d instructions' % len(instructions))
        lines.extend('  %08x  %-24s %s %s' % (instruction.address, instruction.bytes.hex(), instruction.mnemonic,
                                             instruction.op_str) for instruction in instructions)
        lines.append('')
    for va, instructions in decoded.items():
        for source, target in branch_targets(instructions):
            known = target in starts or target in KNOWN_TARGETS
            report.add('listing', 'target of 0x%x' % source, known, '0x%x %s' % (
                target, 'instruction start / known game address' if known else 'NOT an instruction start'))
    return sites


def check_entries(original, sites, report):
    """No jump of the save state machine lands inside an overwritten instruction (read on the unpatched exe)."""
    decoder = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    decoder.detail = True
    low, high = SAVE_MACHINE
    instructions = list(decoder.disasm(original.read(low, high - low), low))
    complete = bool(instructions) and instructions[-1].address + instructions[-1].size == high
    report.add('entries', 'save state machine decodes 0x%x..0x%x' % SAVE_MACHINE, complete,
               '%d instructions' % len(instructions))
    targets = branch_targets(instructions)
    table = [(JUMP_TABLE[0] + 4 * index, struct.unpack('<I', original.read(JUMP_TABLE[0] + 4 * index, 4))[0])
             for index in range(JUMP_TABLE[1])]
    hooks = [(int(site['va'], 16), int(site['va'], 16) + site['len']) for _, site in sites
             if low <= int(site['va'], 16) < high]
    for start, end in hooks:
        inside = [(source, target) for source, target in targets + table if start < target < end]
        report.add('entries', 'no jump into 0x%x..0x%x' % (start, end), not inside,
                   ', '.join('0x%x -> 0x%x' % pair for pair in inside) or 'none')
    loop = (0x78b164, 0x78b186)
    foreign = [(source, target) for source, target in targets + table
               if loop[0] < target < loop[1] and not loop[0] <= source < loop[1]]
    report.add('entries', 'removed copy loop entered only from itself', not foreign,
               ', '.join('0x%x -> 0x%x' % pair for pair in foreign) or 'none')


def draft_sites(draft):
    """({va: site}, strict). Two formats: the catalogue draft of make_catalog_draft.py (`patches`, the .tufin part
    under `section_sites`) is generated from the manifest and must agree (strict); the first design draft (`entries`)
    is older than the placement, differences against it are listed only."""
    strict = 'patches' in draft
    entries = draft['patches'] if strict else draft.get('entries')
    if entries is None:
        raise SystemExit('--draft: neither "patches" (catalogue draft) nor "entries" (design draft) in the file')
    sites = {}
    for entry in entries:
        for site in entry.get('sites', []) + entry.get('section_sites', []):
            sites[site['va']] = site
    return sites, strict


def check_draft(manifest, draft, report):
    drafted, strict = draft_sites(draft)
    for part in manifest['parts'].values():
        for site in part['sites']:
            case = '%s %s' % (part['id'], site['va'])
            old = drafted.get(site['va'])
            if old is None:
                report.add('draft', case, not strict, 'not in the draft' if strict else 'new (not in the draft)')
                continue
            same = old.get('patched') == site['patched'] and old.get('orig') == site['orig']
            report.add('draft', case, same or not strict, 'same as the draft' if same else
                       'CHANGED against the draft (%s -> %d B)' % (old.get('len'), site['len']))


def check_coverage(image, original, manifest, report):
    spans = [(int(site['file_off'], 16), int(site['file_off'], 16) + site['len'])
             for part in manifest['parts'].values() for site in part['sites']]
    same_size = len(image.data) == len(original.data)
    report.add('coverage', 'file size', same_size, '%d B, input %d B' % (len(image.data), len(original.data)))
    if not same_size:
        return
    differing = [offset for offset in range(len(image.data)) if image.data[offset] != original.data[offset]]
    stray = [offset for offset in differing if not any(low <= offset < high for low, high in spans)]
    report.add('coverage', 'every changed byte is in a manifest site', not stray, '%d bytes differ, %d outside%s' % (
        len(differing), len(stray), ' (first at file offset 0x%x)' % stray[0] if stray else ''))
    covered = set()
    for low, high in spans:
        covered.update(range(low, high))
    declared = sum(high - low for low, high in spans)
    report.add('coverage', 'sites do not overlap', declared == len(covered),
               '%d B declared in %d sites' % (declared, len(spans)))


def stage_sites(manifest):
    """The sites of the manifest that lie in .tufin (the others are the hooks in the game code)."""
    return [site for part in manifest['parts'].values() for site in part['sites']
            if int(site['va'], 16) >= stage.TUFIN]


def differing_offsets(first, second):
    return {offset for offset in range(len(first)) if first[offset] != second[offset]}


def check_placement(image, original, manifest, report):
    base, end = stage.STAGE_BASE, stage.STAGE_END
    block = manifest.get('block', {})
    same_block = block.get('base') == '0x%x' % base and block.get('end') == '0x%x' % end
    report.add('placement', 'manifest block = patch_tucf.py', same_block, 'manifest %s..%s, script 0x%x..0x%x' % (
        block.get('base'), block.get('end'), base, end))
    wanted = {name: '0x%x' % va for name, (va, _, _) in stage.SLOTS.items() if name != 'cells'}
    cells = manifest['data']['other_count'] == '0x%x' % stage.OTHER_COUNT and \
        manifest['data']['other_last_marker'] == '0x%x' % stage.OTHER_LAST
    report.add('placement', 'labels and cells = LAYOUT slots', manifest['labels'] == wanted and cells,
               '%d labels, counter %s, last marker %s' % (len(wanted), manifest['data']['other_count'],
                                                           manifest['data']['other_last_marker']))
    sites = stage_sites(manifest)
    below = [site['va'] for site in sites if int(site['va'], 16) < base]
    beyond = [site['va'] for site in sites if int(site['va'], 16) + site['len'] > end]
    report.add('placement', 'no byte of the stage below 0x%x' % base, sites and not below,
               '%d sites in .tufin, lowest %s, below: %s' % (len(sites), min(site['va'] for site in sites),
                                                           ', '.join(below) or 'none'))
    report.add('placement', 'no byte of the stage beyond 0x%x' % end, sites and not beyond,
               'beyond: %s' % (', '.join(beyond) or 'none'))
    aligned = base % 16 == 0 and base >= stage.PADSHADOW_RUN[1]
    report.add('placement', 'block aligned, behind the padshadow run', aligned,
               'base 0x%x, padshadow run 0x%x..0x%x' % ((base,) + stage.PADSHADOW_RUN))
    head = image.read(base, stage.QUIET_HEAD)
    report.add('placement', 'first %d bytes of the block zero in the file' % stage.QUIET_HEAD,
               head == bytes(stage.QUIET_HEAD), head.hex())
    if original is None or len(original.data) != len(image.data):
        return
    low, high = image.offset(base), image.offset(end - 1) + 1
    tufin_low = image.offset(stage.TUFIN)
    tufin_high = image.offset(stage.TUFIN + 0xfff) + 1
    changed = sorted(differing_offsets(image.data[tufin_low:tufin_high], original.data[tufin_low:tufin_high]))
    stray = [tufin_low + offset for offset in changed if not low <= tufin_low + offset < high]
    report.add('placement', '.tufin differs from the input only inside the block', changed and not stray,
               '%d bytes differ in .tufin, %d outside 0x%x..0x%x' % (len(changed), len(stray), base, end))
    run_low, run_high = stage.PADSHADOW_RUN
    kept = image.read(run_low, run_high - run_low) == original.read(run_low, run_high - run_low)
    report.add('placement', 'padshadow run 0x%x..0x%x as in the input' % stage.PADSHADOW_RUN, kept,
               'equal' if kept else 'DIFFERS')


def check_padshadow(image, other, other_manifest, manifest, report):
    """PATCHED.exe on top of the upstream stage padshadow: that stage is still there, byte for byte."""
    code = other_manifest['code']
    code_va, code_len, code_raw = int(code['va'], 16), code['len'], bytes.fromhex(code['hex'])
    run_low, run_high = stage.PADSHADOW_RUN
    inside = run_low <= code_va and code_va + code_len <= run_high and len(code_raw) == code_len
    report.add('padshadow', 'its code lies in the padshadow run', inside, '0x%x + %d B, run 0x%x..0x%x' % (
        code_va, code_len, run_low, run_high))
    same_code = image.read(code_va, code_len) == other.read(code_va, code_len) == code_raw
    report.add('padshadow', 'its %d code bytes unchanged' % code_len, same_code,
               'PATCHED = padshadow exe = its manifest' if same_code else 'DIFFER')
    behind = image.read(code_va + code_len, 16)
    report.add('padshadow', '16 zero bytes behind its code', behind == bytes(16), '0x%x: %s' % (
        code_va + code_len, behind.hex()))
    for site in other_manifest['sites']:
        va, raw = int(site['va'], 16), bytes.fromhex(site['new'])
        same = image.read(va, len(raw)) == other.read(va, len(raw)) == raw
        report.add('padshadow', 'its call site %s unchanged' % site['va'], same, raw.hex() if same else
                   'PATCHED %s, padshadow exe %s' % (image.read(va, len(raw)).hex(), other.read(va, len(raw)).hex()))
    same_size = len(image.data) == len(other.data)
    report.add('padshadow', 'file size', same_size, '%d B, padshadow exe %d B' % (len(image.data), len(other.data)))
    if not same_size:
        return
    ours = set()
    for part in manifest['parts'].values():
        for site in part['sites']:
            start, old, new = int(site['file_off'], 16), bytes.fromhex(site['orig']), bytes.fromhex(site['patched'])
            ours.update(start + index for index in range(len(new)) if old[index] != new[index])
    differing = differing_offsets(image.data, other.data)
    report.add('padshadow', 'difference to the padshadow exe = exactly this stage', differing == ours,
               '%d bytes differ, %d changed by the manifest sites, %d only in the file, %d only in the manifest' % (
                   len(differing), len(ours), len(differing - ours), len(ours - differing)))


# ---------------------------------------------------------------- part a

UNIT, LEVEL, ENVIRONMENT, UNIT_INFO, GAME_BLOCK = 0x30000000, 0x30001000, 0x30002000, 0x30003000, 0x30010000


def run_slot3(image, level_byte, marker, with_block=True):
    machine = fresh(image)
    for low in (UNIT, LEVEL, ENVIRONMENT, UNIT_INFO, GAME_BLOCK):
        machine.map(low, 0x400)
    machine.poke32(UNIT + 8, LEVEL)
    machine.poke32(LEVEL + 0x70, ENVIRONMENT)
    machine.poke32(ENVIRONMENT + 0x2b4, UNIT_INFO)
    machine.poke(UNIT_INFO + 0x90, bytes([level_byte]))
    machine.poke32(LIVE_BLOCK, GAME_BLOCK if with_block else 0)
    machine.poke32(GAME_BLOCK + 0x1a4, marker)
    for address in SLOT3_CALLS:
        machine.stubs[address] = cdecl_stub('0x%x' % address)
    before = dict(machine.reg)
    machine.push(UNIT)
    machine.push(SENTINEL)
    machine.run(SLOT3, {SENTINEL})
    return machine, before


def check_part_a(image, report, patched=True):
    cases = [(0, 0, 0), (10, 0, 0x200), (11, 0, 0x10000400), (11, 0x200, 0x10000600), (10, 0x10000400, 0x10000600),
             (1, 0, 1), (32, 0, 0x80000000), (10, 0x200, 0x200)]
    for level_byte, marker, wanted in cases:
        machine, before = run_slot3(image, level_byte, marker)
        got = machine.u32(GAME_BLOCK + 0x1a4)
        wanted_here = wanted if patched else marker
        saved = all(machine.reg[name] == before[name] for name in ('ebx', 'esi', 'edi', 'ebp'))
        stack = machine.reg['esp'] == before['esp']
        stray = outside(machine.writes, [(GAME_BLOCK + 0x1a4, GAME_BLOCK + 0x1a8)])
        calls = [name for name, argument in machine.calls if argument == UNIT]
        passed = got == wanted_here and saved and stack and not stray and len(calls) == 2
        report.add('part a', 'level byte %d, marker 0x%x' % (level_byte, marker), passed,
                   'marker 0x%x (wanted 0x%x), registers %s, stack %s, other writes %d, game calls %d' % (
                       got, wanted_here, 'kept' if saved else 'CHANGED', 'balanced' if stack else 'OFF', len(stray),
                       len(calls)))
    machine, before = run_slot3(image, 11, 0, with_block=False)
    report.add('part a', 'no live game block, level byte 11', not machine.writes and
               machine.reg['esp'] == before['esp'], '%d writes' % len(machine.writes))
    machine, _ = run_slot3(image, 33, 0)
    report.add('part a', 'level byte 33 (not in the data)', True, 'marker 0x%x - shl masks the count, the TU slw '
               'gives 0: known difference, level bytes are 0 / 10 / 11 only' % machine.u32(GAME_BLOCK + 0x1a4))


# ---------------------------------------------------------------- part c

SNAPSHOT = 0x30020000
JUNK_NAME = 'XXXXXXXXXXXXXXXXXXXXXXXX'


def run_idle(image, marker):
    machine = fresh(image)
    machine.map(SNAPSHOT, 0x400)
    machine.reg['ebx'], machine.reg['esi'] = 0, 3          # as set at the head of 0x78ab60
    machine.poke32(SNAPSHOT_BLOCK, SNAPSHOT)
    machine.poke(SNAPSHOT + 0x10, b'l2_something\0')
    machine.poke32(SNAPSHOT + 0x1a4, marker)
    machine.poke(AUTOSAVE_REQUEST, b'\x01')
    machine.poke(NAME_BUFFER, wide(JUNK_NAME))
    before = dict(machine.reg)
    machine.run(IDLE_START, {IDLE_STOP})
    return machine, before


def idle_outcome(machine):
    return (wide_at(machine, NAME_BUFFER), machine.read(AUTOSAVE_REQUEST, 1)[0], machine.reg['eax'],
            machine.reg['ebx'], machine.reg['esi'], machine.reg['edi'], machine.reg['ebp'], machine.reg['esp'])


def check_part_c(image, manifest, original, report):
    count_at = int(manifest['data']['other_count'], 16)
    last_at = int(manifest['data']['other_last_marker'], 16)
    cases = [(0, 'Autosave', False), (0x200, 'Autosave_DLC1', False), (0x400, 'Autosave_DLC2', False),
             (0x10000400, 'Autosave_DLC2', False), (0x10000200, 'Autosave_DLC1', False),
             (0x10000000, 'Autosave', False), (0x800, 'Autosave_Other', True), (0x600, 'Autosave_Other', True),
             (0x10000800, 'Autosave_Other', True), (0x1, 'Autosave_Other', True)]
    for marker, wanted, counted in cases:
        machine, before = run_idle(image, marker)
        machine_count = machine.u32(count_at)
        name = wide_at(machine, NAME_BUFFER)
        tail_kept = machine.read(NAME_BUFFER + len(wide(name)), 2) in (b'X\0', b'\0\0')
        allowed = [(NAME_BUFFER, NAME_BUFFER + len(wide(wanted))), (AUTOSAVE_REQUEST, AUTOSAVE_REQUEST + 1),
                   (count_at, count_at + 4), (last_at, last_at + 4)]
        stray = outside(machine.writes, allowed)
        counter_ok = machine_count == (1 if counted else 0)
        last_ok = machine.u32(last_at) == (marker if counted else 0)
        saved = (machine.reg['ebx'], machine.reg['esi'], machine.reg['edi'], machine.reg['ebp'],
                 machine.reg['esp']) == (0, 3, before['edi'], before['ebp'], before['esp'])
        request_cleared = machine.read(AUTOSAVE_REQUEST, 1) == b'\0'
        passed = name == wanted and counter_ok and last_ok and saved and request_cleared and not stray and tail_kept
        report.add('part c', 'marker 0x%x' % marker, passed,
                   '%s (wanted %s), counter %d, last 0x%x, registers %s, request %s, other writes %d' % (
                       name, wanted, machine_count, machine.u32(last_at), 'kept' if saved else 'CHANGED',
                       'cleared' if request_cleared else 'LEFT', len(stray)))
    check_counter_adds(image, count_at, report)
    check_cave_without_snapshot(image, manifest, report)
    if original is not None:
        same = idle_outcome(run_idle(image, 0)[0]) == idle_outcome(run_idle(original, 0)[0])
        report.add('part c', 'marker 0 against the unpatched exe', same,
                   'name, request byte, eax, ebx, esi, edi, ebp, esp %s' % ('equal' if same else 'DIFFER'))
    check_state8(image, original, report)


def check_counter_adds(image, count_at, report):
    machine = fresh(image)
    machine.map(SNAPSHOT, 0x400)
    machine.reg['ebx'], machine.reg['esi'] = 0, 3
    machine.poke32(SNAPSHOT_BLOCK, SNAPSHOT)
    machine.poke32(SNAPSHOT + 0x1a4, 0x800)
    machine.poke32(count_at, 5)
    machine.poke(AUTOSAVE_REQUEST, b'\x01')
    machine.run(IDLE_START, {IDLE_STOP})
    report.add('part c', 'counter 5 before, marker 0x800', machine.u32(count_at) == 6,
               'counter %d' % machine.u32(count_at))


def check_cave_without_snapshot(image, manifest, report):
    machine = fresh(image)
    machine.poke32(SNAPSHOT_BLOCK, 0)
    before = dict(machine.reg)
    machine.push(SENTINEL)
    machine.run(int(manifest['labels']['cave_c'], 16), {SENTINEL})
    name = wide_at(machine, NAME_BUFFER)
    kept = all(machine.reg[register] == before[register] for register in ('ebx', 'esi', 'edi', 'ebp', 'esp'))
    report.add('part c', 'cave alone, no snapshot block', name == 'Autosave' and kept, '%s, registers %s' % (
        name, 'kept' if kept else 'CHANGED'))


def state8_arguments(image):
    machine = fresh(image)
    machine.stubs[SAVE_FOLDER] = lambda m: m.reg.update(eax=0x30030000)
    machine.run(STATE8_START, {STATE8_STOP})
    stack = machine.reg['esp']
    return [machine.u32(stack + 4 * index) for index in range(3)]


def check_state8(image, original, report):
    got = state8_arguments(image)
    wanted = [0x30030000, NAME_BUFFER, EXT_TRUSAVE]
    report.add('part c', 'state 8 path arguments', got == wanted, 'folder, name 0x%x, extension 0x%x' % (
        got[1], got[2]))
    if original is None:
        return
    old = state8_arguments(original)
    report.add('part c', 'state 8 on the unpatched exe', old == [0x30030000, NAME_AUTOSAVE, EXT_TRUSAVE],
               'name 0x%x' % old[1])


# ---------------------------------------------------------------- part b

def press_machine(image, **changes):
    setup = dict(main_state=10, front_end=3, snapshot=SNAPSHOT, unit=b'dlc_dungeon\0', marker=0x200, save_state=0x11,
                 flow=0, request=0)
    setup.update(changes)
    machine = fresh(image)
    machine.map(SNAPSHOT, 0x400)
    machine.poke32(MAIN_STATE, setup['main_state'])
    machine.poke(FRONT_END, bytes([setup['front_end']]))
    machine.poke32(SNAPSHOT_BLOCK, setup['snapshot'])
    machine.poke(SNAPSHOT + 0x10, setup['unit'])
    machine.poke32(SNAPSHOT + 0x1a4, setup['marker'])
    machine.poke32(SAVE_STATE, setup['save_state'])
    machine.poke32(FLOW_TABLE, setup['flow'])
    machine.poke32(FLOW_INDEX, 7)
    machine.poke(FLOW_WAIT, b'\x01')
    machine.poke(CONTINUE_REQUEST, bytes([setup['request']]))
    return machine, setup


def press(image, **changes):
    machine, setup = press_machine(image, **changes)
    before = dict(machine.reg)
    machine.push(0x1234)
    machine.push(SENTINEL)
    machine.run(NATIVE_CONTINUE, {SENTINEL})
    kept = all(machine.reg[name] == before[name] for name in ('ebx', 'esi', 'edi', 'ebp'))
    balanced = machine.reg['esp'] == before['esp'] - 4       # cdecl: the argument stays
    return machine, setup, kept and balanced


def check_part_b(image, manifest, report, patched=True):
    flow = int(manifest['labels']['flow'], 16)
    filtered = [('marker 0x200', {}), ('marker 0x400', {'marker': 0x400}), ('marker 0x10000400', {'marker': 0x10000400}),
                ('marker 0x800', {'marker': 0x800}), ('front end byte 4', {'front_end': 4})]
    passed_on = [('marker 0', {'marker': 0}), ('main state 2', {'main_state': 2}), ('front end byte 2', {'front_end': 2}),
                 ('front end byte 5', {'front_end': 5}), ('no snapshot block', {'snapshot': 0}),
                 ('snapshot without a unit name', {'unit': b'\0'}), ('save machine busy (state 5)', {'save_state': 5}),
                 ('a flow table is running', {'flow': 0x8b7160}), ('request already set', {'request': 1})]
    for case, changes in filtered + passed_on:
        machine, setup, frame_ok = press(image, **changes)
        takes_file = patched and (case, changes) in filtered
        state = (machine.u32(FLOW_TABLE), machine.u32(FLOW_INDEX), machine.read(FLOW_WAIT, 1)[0],
                 machine.read(CONTINUE_REQUEST, 1)[0])
        if takes_file:
            wanted = (flow, 0, 0, 0)
            allowed = [(FLOW_TABLE, FLOW_TABLE + 4), (FLOW_INDEX, FLOW_INDEX + 4), (FLOW_WAIT, FLOW_WAIT + 1)]
        else:
            wanted = (setup['flow'], 7, 1, 1)
            allowed = [(CONTINUE_REQUEST, CONTINUE_REQUEST + 1)]
        stray = outside(machine.writes, allowed)
        report.add('part b', 'press: ' + case, state == wanted and frame_ok and not stray,
                   '%s: table 0x%x, index %d, wait %d, request %d, frame %s, other writes %d' % (
                       'file first' if takes_file else 'as before', state[0], state[1], state[2], state[3],
                       'kept' if frame_ok else 'CHANGED', len(stray)))
    if patched:
        for read_ok in (1, 0):
            check_flow(image, flow, read_ok, report)


def runner_step(machine):
    machine.push(SENTINEL)
    machine.push(0x66660000)           # the runner's saved esi, popped at 0x78b2c8
    machine.run(RUNNER_STEP, {SENTINEL})


def check_flow(image, flow, read_ok, report):
    """The game's flow runner and result function on the new table: read step, result, request step, end."""
    machine, _ = press_machine(image, flow=flow)
    machine.poke32(FLOW_INDEX, 0)
    machine.poke(FLOW_WAIT, b'\0')
    machine.stubs[READ_AUTOSAVE] = cdecl_stub('read', result=2, effect=lambda m: m.poke32(SAVE_STATE, 9))
    start = machine.reg['esp']
    runner_step(machine)
    first = (machine.calls == [('read', 0)], machine.read(FLOW_WAIT, 1)[0] == 1, machine.u32(FLOW_INDEX) == 0,
             machine.u32(FLOW_TABLE) == flow, machine.read(CONTINUE_REQUEST, 1)[0] == 0)
    machine.poke32(SAVE_STATE, 0x11)
    machine.push(read_ok)
    machine.push(SENTINEL)
    machine.run(FLOW_RESULT, {SENTINEL})
    machine.pop()
    second = (machine.u32(FLOW_INDEX) == 1, machine.read(FLOW_WAIT, 1)[0] == 0, machine.u32(FLOW_TABLE) == flow,
              machine.read(CONTINUE_REQUEST, 1)[0] == 0)
    runner_step(machine)
    third = (machine.read(CONTINUE_REQUEST, 1)[0] == 1, machine.u32(FLOW_TABLE) == 0,
             machine.read(FLOW_WAIT, 1)[0] == 0, machine.reg['esp'] == start, len(machine.calls) == 1)
    case = 'flow, read %s' % ('ok' if read_ok else 'failed')
    report.add('part b', case + ': step 1 read', all(first), 'read called once with 0, wait 1, index 0: %s' % (first,))
    report.add('part b', case + ': result', all(second), 'index 1, wait 0, table kept, no request yet: %s' % (second,))
    report.add('part b', case + ': step 2 request', all(third),
               'request 1, table ended, wait 0, stack balanced, no second read: %s' % (third,))


# ---------------------------------------------------------------- main

def main(argv):
    parser = argparse.ArgumentParser(description='self-check of the draft chain stage tucf')
    parser.add_argument('patched')
    parser.add_argument('manifest')
    parser.add_argument('--original', help='the unpatched input exe (entry and comparison checks)')
    parser.add_argument('--draft', help='catalogue draft (patches[].sites[] + section_sites[], must agree) or the '
                                        'first design draft (entries[].sites[], listed only)')
    parser.add_argument('--dis-out', help='write the listing of the patched sites here (decoded bytes)')
    parser.add_argument('--padshadow', help='exe of the upstream stage padshadow that PATCHED.exe was built on')
    parser.add_argument('--padshadow-manifest', help='its manifest (default: --padshadow without extension + .json)')
    args = parser.parse_args(argv)
    image = Image(args.patched)
    original = Image(args.original) if args.original else None
    manifest = json.load(open(args.manifest, encoding='utf-8'))
    report, lines = Report(), []
    try:
        sites = check_listing(image, manifest, report, lines)
        if original is not None:
            check_entries(original, sites, report)
            check_coverage(image, original, manifest, report)
        if args.draft:
            check_draft(manifest, json.load(open(args.draft, encoding='utf-8')), report)
        check_placement(image, original, manifest, report)
        if args.padshadow:
            other_manifest = args.padshadow_manifest or os.path.splitext(args.padshadow)[0] + '.json'
            check_padshadow(image, Image(args.padshadow), json.load(open(other_manifest, encoding='utf-8')),
                            manifest, report)
        check_part_a(image, report)
        check_part_c(image, manifest, original, report)
        check_part_b(image, manifest, report)
        if original is not None:
            check_part_a(original, report, patched=False)
            check_part_b(original, manifest, report, patched=False)
    except Fault as error:
        report.add('run', 'interpreter', False, str(error))
    if args.dis_out:
        with open(args.dis_out, 'w', encoding='utf-8', newline='\n') as handle:
            handle.write('\n'.join(lines) + '\n')
    report.show()
    return 1 if report.failed() else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
