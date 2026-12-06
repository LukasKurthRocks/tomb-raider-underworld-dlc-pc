#!/usr/bin/env python3
"""For every `mov reg, [GLOBAL]` in a 32-bit PE, show which pointer slot of the array is read next.

Prints, per load site, the first following instruction (within N) that reads `[reg + disp]` or `[reg]` through the
loaded register, with the slot index (disp / 4). Used for the target list pointer (array of targeter pointers).

Usage: list_slot_reads.py EXE GLOBAL_VA [--next N] [--min-slot K]
Only addresses, the slot number and the decoded instruction text are printed.
"""
import argparse
import os
import sys

import capstone
from capstone import x86 as X

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import pe_callers as PE  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exe")
    ap.add_argument("global_va")
    ap.add_argument("--next", type=int, default=6)
    ap.add_argument("--min-slot", type=int, default=0)
    a = ap.parse_args()
    target = int(a.global_va, 16)
    with open(a.exe, "rb") as f:
        exe = f.read()
    base, secs = PE.sections(exe)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    needle = target.to_bytes(4, "little")
    count = {}
    for name, sva, rptr, size, flags in secs:
        blob = exe[rptr:rptr + size]
        pos = blob.find(needle)
        while pos >= 0:
            for back in (1, 2):
                start = pos - back
                if start < 0:
                    continue
                code = blob[start:start + 96]
                ins_list = list(md.disasm(code, sva + start, a.next + 1))
                if not ins_list:
                    continue
                first = ins_list[0]
                if first.mnemonic != "mov" or len(first.operands) != 2:
                    continue
                dst, src = first.operands
                if dst.type != X.X86_OP_REG or src.type != X.X86_OP_MEM or src.mem.base != 0 or src.mem.disp != target:
                    continue
                reg = dst.reg
                found = None
                for ins in ins_list[1:]:
                    for op in ins.operands:
                        if op.type == X.X86_OP_MEM and op.mem.base == reg and op.mem.index == 0:
                            found = (ins, op.mem.disp // 4, "slot")
                        elif op.type == X.X86_OP_MEM and op.mem.base == reg and op.mem.index != 0:
                            found = (ins, -1, "variable")
                    if found:
                        break
                    if ins.mnemonic in ("call", "jmp", "ret"):
                        break
                if found:
                    ins, slot, kind = found
                    key = "variable" if kind == "variable" else "slot %d" % slot
                    count[key] = count.get(key, 0) + 1
                    if kind == "variable" or slot >= a.min_slot:
                        print("0x%08x  %-9s 0x%08x %s %s" % (first.address, key, ins.address, ins.mnemonic, ins.op_str))
                else:
                    count["passed on"] = count.get("passed on", 0) + 1
                break
            pos = blob.find(needle, pos + 1)
    print("summary: " + ", ".join("%s x%d" % (k, count[k]) for k in sorted(count)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
