#!/usr/bin/env python3
"""List every `bl TARGET` in a flat Xbox 360 image with the last `li r4, imm` / `li r5, imm` set before the call.

Looks back up to --back instructions (stops at another bl / blr). Used to see which literal targeter index a caller
passes. Only addresses and immediates are printed.

Usage: ppc_call_li.py IMAGE BASE TARGET [TARGET ...] [--back N] [--min K]
"""
import argparse
import struct
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("base")
    ap.add_argument("targets", nargs="+")
    ap.add_argument("--back", type=int, default=14)
    ap.add_argument("--min", type=int, default=-1, help="only print callers whose r4 or r5 literal is >= K")
    a = ap.parse_args()
    base = int(a.base, 16)
    with open(a.image, "rb") as f:
        data = f.read()
    count = len(data) // 4
    words = struct.unpack(">%dI" % count, data[:count * 4])
    for text in a.targets:
        target = int(text, 16)
        rows = []
        for i, w in enumerate(words):
            if (w >> 26) != 18 or (w & 3) != 1:
                continue
            disp = w & 0x03fffffc
            if disp & 0x02000000:
                disp -= 0x04000000
            if base + 4 * i + disp != target:
                continue
            lit = {4: None, 5: None}
            for j in range(i - 1, max(i - 1 - a.back, -1), -1):
                x = words[j]
                op = x >> 26
                if op == 18 and (x & 1):
                    break
                if x == 0x4e800020:
                    break
                rd = (x >> 21) & 31
                if rd in lit and lit[rd] is None:
                    if op == 14 and ((x >> 16) & 31) == 0:
                        imm = x & 0xffff
                        lit[rd] = imm - 0x10000 if imm & 0x8000 else imm
                    elif op in (14, 15, 31, 32, 34, 24):
                        lit[rd] = "var"
            rows.append((base + 4 * i, lit[4], lit[5]))
        print("target 0x%08x: %d caller(s)" % (target, len(rows)))
        tally = {}
        for at, r4, r5 in rows:
            key = "r4=%s r5=%s" % (r4, r5)
            tally[key] = tally.get(key, 0) + 1
            nums = [v for v in (r4, r5) if isinstance(v, int)]
            if a.min < 0 or any(v >= a.min for v in nums):
                print("   0x%08x  r4=%s r5=%s" % (at, r4, r5))
        print("   tally: " + ", ".join("%s x%d" % (k, tally[k]) for k in sorted(tally)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
