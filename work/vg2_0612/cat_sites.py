#!/usr/bin/env python3
"""List the sites of catalogue entries (docs/data/exe_patches.json): id, va, len, orig / patched bytes.

Usage: cat_sites.py <id> [<id> ...] [--full] [--out FILE]
"""
import argparse
import json
import os
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("ids", nargs="+")
    ap.add_argument("--full", action="store_true", help="print all bytes (default: first 64)")
    ap.add_argument("--out")
    a = ap.parse_args()
    here = os.path.dirname(os.path.abspath(__file__))
    cat = os.path.join(here, "..", "..", "docs", "data", "exe_patches.json")
    with open(cat, "r", encoding="utf-8") as f:
        data = json.load(f)
    lines = []
    for p in data["patches"]:
        if p["id"] not in a.ids:
            continue
        keys = [k for k in p if k not in ("sites",)]
        lines.append("== %s (%s) stage=%s" % (p["id"], p.get("title", ""), p.get("stage", "")))
        for k in keys:
            if k in ("id", "title", "stage"):
                continue
            lines.append("   %s: %s" % (k, p[k]))
        for s in p["sites"]:
            extra = {k: v for k, v in s.items() if k not in ("va", "len", "orig", "patched", "file_off")}
            o = s.get("orig", "")
            n = s.get("patched", "")
            if not a.full:
                o, n = o[:128], n[:128]
            lines.append("   site va=%s len=%s off=%s %s" % (s.get("va"), s.get("len"), s.get("file_off"), extra if extra else ""))
            lines.append("      orig    %s" % o)
            lines.append("      patched %s" % n)
    text = "\n".join(lines) + "\n"
    if a.out:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        print("wrote %d lines to %s" % (len(lines), os.path.basename(a.out)))
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
