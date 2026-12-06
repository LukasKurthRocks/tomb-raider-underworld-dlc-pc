#!/usr/bin/env python3
"""Find PowerPC code that addresses a target with `lis rD, hi` + a D-form instruction `op rX, lo(rD)` (signed lo).

The high half is adjusted for the sign of the low half (target = (hi << 16) + sign_extend(lo)), which is the rule
the lis / lfs pair follows. Scans the whole flat image at 4-byte steps (data can give false hits: read the site).

Usage: lis_disp_refs.py IMAGE BASE ADDR [ADDR ...] [--window N]
Only addresses and decoded field values are printed.
"""
import argparse
import struct
import sys

DFORM = {32: "lwz", 34: "lbz", 36: "stw", 40: "lhz", 42: "lha", 48: "lfs", 50: "lfd", 52: "stfs", 14: "addi", 24: "ori"}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("base")
    ap.add_argument("addrs", nargs="+")
    ap.add_argument("--window", type=int, default=24)
    a = ap.parse_args()
    base = int(a.base, 16)
    with open(a.image, "rb") as f:
        data = f.read()
    count = len(data) // 4
    words = struct.unpack(">%dI" % count, data[:count * 4])
    for text in a.addrs:
        target = int(text, 16)
        lo = target & 0xffff
        hi = ((target + 0x8000) >> 16) & 0xffff
        hits = []
        for i, w in enumerate(words):
            if (w >> 26) != 15 or ((w >> 16) & 31) != 0 or (w & 0xffff) != hi:
                continue
            reg = (w >> 21) & 31
            for j in range(i + 1, min(i + 1 + a.window, count)):
                x = words[j]
                op = x >> 26
                if op in DFORM and ((x >> 16) & 31) == reg and (x & 0xffff) == lo and op != 24:
                    hits.append((base + 4 * i, base + 4 * j, DFORM[op], (x >> 21) & 31))
                    break
                if op in (14, 15) and ((x >> 21) & 31) == reg:
                    break
        print("target 0x%08x (lis 0x%04x, disp 0x%04x): %d site(s)" % (target, hi, lo, len(hits)))
        for lis_at, use_at, name, rt in hits:
            print("   lis 0x%08x  %s r/f%d at 0x%08x" % (lis_at, name, rt, use_at))
    return 0


if __name__ == "__main__":
    sys.exit(main())
