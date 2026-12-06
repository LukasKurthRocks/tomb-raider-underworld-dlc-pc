#!/usr/bin/env python3
"""Worked example of the type-22 TNode attach point: out = position + normalize(facing) * K1, out.z -= K2.

K1 / K2 are given as raw 32-bit float words; the arithmetic runs in float32 as the game does.

Usage: tnode_example.py K1_HEX K2_HEX [K2_HEX ...]   (example position and facing are fixed in the script)
"""
import struct
import sys


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def from_bits(text):
    return struct.unpack(">f", struct.pack(">I", int(text, 16)))[0]


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    k1 = from_bits(argv[0])
    position = (1000.0, 2000.0, 3000.0)
    facing = (0.0, -3.0, 0.0)
    length = f32(sum(f32(c * c) for c in facing) ** 0.5)
    unit = tuple(f32(c / length) for c in facing)
    print("position %s, facing %s -> unit %s, K1 = %.6f" % (position, facing, unit, k1))
    results = []
    for text in argv[1:]:
        k2 = from_bits(text)
        out = [f32(p + f32(u * k1)) for p, u in zip(position, unit)]
        out[2] = f32(out[2] - k2)
        results.append(out[2])
        print("K2 0x%s = %.6f -> out = (%.4f, %.4f, %.4f)" % (text, k2, out[0], out[1], out[2]))
    if len(results) == 2:
        print("z difference = %.4f" % f32(results[1] - results[0]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
