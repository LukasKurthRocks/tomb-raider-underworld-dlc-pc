#!/usr/bin/env python3
"""Check the float constants of the upstream exe sections against the TU image: is each value at an address the TU
code really loads (lis + signed displacement), or only 0x10000 above such an address (displacement read unsigned)?

For every float operand with an absolute address inside [SEC_LO, SEC_HI) of the PE, the 32-bit word is searched in
the TU image (big-endian, 4-byte aligned). Per hit: "ref" = some `lis rD, hi` + D-form `lo(rD)` addresses it,
"ref-64K" = the address 0x10000 below is addressed that way. A value whose only TU home is unreferenced while the
address 0x10000 below is referenced is reported as SUSPECT.

Usage: float_addr_check.py PE SEC_LO SEC_HI TU_IMAGE TU_BASE [--window N] [--out FILE]
Only addresses, raw words and float values are printed.
"""
import argparse
import os
import struct
import sys

import capstone
from capstone import x86 as X

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import pe_callers as PE  # noqa: E402

FLOAT_OPS = ("movss", "addss", "subss", "mulss", "divss", "comiss", "ucomiss", "maxss", "minss", "fld", "fmul",
             "fadd", "fsub", "fdiv", "fcomp", "fcom", "mulps", "addps", "subps", "movaps", "movups", "cvtss2sd")


def referenced_addresses(words, window):
    refs = set()
    count = len(words)
    for i, w in enumerate(words):
        if (w >> 26) != 15 or ((w >> 16) & 31) != 0:
            continue
        reg = (w >> 21) & 31
        hi = (w & 0xffff) << 16
        for j in range(i + 1, min(i + 1 + window, count)):
            x = words[j]
            op = x >> 26
            if op in (48, 49, 50, 51, 32, 14) and ((x >> 16) & 31) == reg:
                lo = x & 0xffff
                if lo & 0x8000:
                    lo -= 0x10000
                refs.add((hi + lo) & 0xffffffff)
            if op in (14, 15) and ((x >> 21) & 31) == reg:
                break
    return refs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("pe")
    ap.add_argument("sec_lo")
    ap.add_argument("sec_hi")
    ap.add_argument("tu_image")
    ap.add_argument("tu_base")
    ap.add_argument("--window", type=int, default=24)
    ap.add_argument("--out")
    a = ap.parse_args()
    lo_va, hi_va = int(a.sec_lo, 16), int(a.sec_hi, 16)
    tu_base = int(a.tu_base, 16)
    with open(a.pe, "rb") as f:
        exe = f.read()
    with open(a.tu_image, "rb") as f:
        tu = f.read()
    base, secs = PE.sections(exe)

    def file_off(va):
        for name, sva, rptr, size, flags in secs:
            if sva <= va < sva + size:
                return rptr + va - sva
        return -1

    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    md.skipdata = True
    users = {}
    start = file_off(lo_va)
    for ins in md.disasm(exe[start:start + (hi_va - lo_va)], lo_va):
        if ins.id == 0 or ins.mnemonic not in FLOAT_OPS:
            continue
        for op in ins.operands:
            if op.type == X.X86_OP_MEM and op.mem.base == 0 and op.mem.index == 0:
                addr = op.mem.disp & 0xffffffff
                if lo_va <= addr < hi_va:
                    users.setdefault(addr, []).append(ins.address)
    count = len(tu) // 4
    words = struct.unpack(">%dI" % count, tu[:count * 4])
    refs = referenced_addresses(words, a.window)
    lines = []
    tally = {"ok": 0, "SUSPECT": 0, "not in TU": 0, "unreferenced": 0, "zero": 0}
    for addr in sorted(users):
        off = file_off(addr)
        word = struct.unpack_from("<I", exe, off)[0]
        value = struct.unpack("<f", exe[off:off + 4])[0]
        if word == 0:
            tally["zero"] += 1
            continue
        needle = struct.pack(">I", word)
        hits = []
        pos = tu.find(needle)
        while pos >= 0:
            if pos % 4 == 0:
                hits.append(tu_base + pos)
            pos = tu.find(needle, pos + 1)
        direct = [h for h in hits if h in refs]
        below = [h for h in hits if (h - 0x10000) in refs]
        if not hits:
            verdict = "not in TU"
        elif direct:
            verdict = "ok"
        elif below:
            verdict = "SUSPECT"
        else:
            verdict = "unreferenced"
        tally[verdict] += 1
        detail = ""
        if verdict == "SUSPECT":
            h = below[0]
            other = struct.unpack_from(">I", tu, h - 0x10000 - tu_base)[0]
            detail = " TU 0x%08x unreferenced, 0x%08x referenced holds 0x%08x = %.6g" % (
                h, h - 0x10000, other, struct.unpack(">f", struct.pack(">I", other))[0])
        lines.append("0x%08x  0x%08x  %-12.6g  users %d  TU hits %d (ref %d, ref-64K %d)  %s%s" % (
            addr, word, value, len(users[addr]), len(hits), len(direct), len(below), verdict, detail))
    lines.append("summary: %d float operands; %s" % (len(users), ", ".join("%s %d" % (k, tally[k]) for k in tally)))
    text = "\n".join(lines) + "\n"
    if a.out:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        print(lines[-1])
        for line in lines:
            if "SUSPECT" in line:
                print(line)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
