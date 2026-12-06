#!/usr/bin/env python3
"""Find 32-bit words in a flat memory image (big-endian by default) and print them as floats.

Usage:
  word_find.py IMAGE BASE --find HEXWORD [HEXWORD ...] [--le] [--step N]
  word_find.py IMAGE BASE --at ADDR [ADDR ...] [--le]
BASE = address of the first image byte (hex). Only addresses, raw words and float values are printed.
"""
import argparse
import struct
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("base")
    ap.add_argument("--find", nargs="*", default=[])
    ap.add_argument("--at", nargs="*", default=[])
    ap.add_argument("--le", action="store_true")
    ap.add_argument("--step", type=int, default=4, help="alignment of --find hits (default 4, 1 = any offset)")
    a = ap.parse_args()
    base = int(a.base, 16)
    with open(a.image, "rb") as f:
        data = f.read()
    order = "<" if a.le else ">"
    for h in a.find:
        word = int(h, 16)
        needle = struct.pack(order + "I", word)
        value = struct.unpack(">f", struct.pack(">I", word))[0]
        hits = []
        pos = data.find(needle)
        while pos >= 0:
            if pos % a.step == 0:
                hits.append(base + pos)
            pos = data.find(needle, pos + 1)
        print("find 0x%08x (%.6g): %d hit(s)%s" % (word, value, len(hits), "".join(" 0x%08x" % x for x in hits[:40])))
    for h in a.at:
        addr = int(h, 16)
        off = addr - base
        if off < 0 or off + 4 > len(data):
            print("at 0x%08x: outside the image" % addr)
            continue
        word = struct.unpack_from(order + "I", data, off)[0]
        value = struct.unpack(">f", struct.pack(">I", word))[0]
        print("at 0x%08x: 0x%08x = %.6g" % (addr, word, value))
    return 0


if __name__ == "__main__":
    sys.exit(main())
