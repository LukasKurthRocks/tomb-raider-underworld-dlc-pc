"""PR-G (2026-12-07): free space for the HUD weapon-kind-5 exe entry (PC 0x77bd80, TU 0x8247dbc0) - read-only.

For every exe given as NAME=PATH:
  - md5, section table (name, VA, VirtualSize, SizeOfRawData, characteristics);
  - the bytes of the switch head 0x77be4a (16 B), the jump table 0x77bfa4 (5 dwords) and the padding 0x77bfb8 (8 B);
  - zero runs (>= MIN bytes) inside the raw part of .text from LO to the end of .text.
Then: the zero runs common to all exes, and every catalogue site (docs/data/exe_patches.json of the working tree and of
origin/main, entries + drafts) that overlaps a range given with --range.

Usage (from trudlcport):
  ../bin/pyt -t 110 work/prg_0612/prg_hud5_space.py [--min 24] [--lo 0x83d000] [--range 0x83e000:0x40 ..] NAME=EXE ..
Prints addresses, lengths and the bytes of the checked sites only (no other game bytes). Exit 1 if a checked site
differs from the expected original bytes in any exe.
"""
import sys, os, struct, hashlib, json, subprocess

HEAD_VA, HEAD = 0x77be4a, bytes.fromhex('83f8040f87e2000000ff2485a4bf7700')
TABLE_VA, TABLE = 0x77bfa4, [0x77be5a, 0x77be83, 0x77beb6, 0x77beed, 0x77bf11]
PAD_VA, PAD = 0x77bfb8, b'\xcc' * 8


def sections(pe):
    e = struct.unpack_from('<I', pe, 0x3c)[0]
    n = struct.unpack_from('<H', pe, e + 6)[0]
    opt = struct.unpack_from('<H', pe, e + 20)[0]
    base = struct.unpack_from('<I', pe, e + 24 + 28)[0]
    out = []
    for k in range(n):
        o = e + 24 + opt + 40 * k
        name = pe[o:o + 8].rstrip(b'\0').decode('latin-1')
        vs, va, rs, rp = struct.unpack_from('<IIII', pe, o + 8)
        ch = struct.unpack_from('<I', pe, o + 36)[0]
        out.append((name, base + va, vs, rs, rp, ch))
    return out


def read_va(pe, secs, va, n):
    for name, sva, vs, rs, rp, ch in secs:
        if sva <= va and va + n <= sva + rs: return pe[rp + va - sva:rp + va - sva + n]
    return None


def zero_runs(pe, secs, lo, mn):
    for name, sva, vs, rs, rp, ch in secs:
        if name != '.text': continue
        end = sva + rs
        a = max(lo, sva)
        blob = pe[rp + a - sva:rp + rs]
        runs, start = [], None
        for i, b in enumerate(blob + b'\x01'):
            if b == 0 and start is None: start = i
            elif b != 0 and start is not None:
                if i - start >= mn: runs.append((a + start, i - start))
                start = None
        return runs, (sva, vs, rs, end)
    return [], None


def catalogue_sites(text, tag):
    try: js = json.loads(text)
    except ValueError: return []
    out = []
    for key in ('patches', 'entries', 'drafts'):
        for e in js.get(key, []) or []:
            for s in e.get('sites', []) or []:
                try: out.append((tag, e.get('id'), int(s['va'], 16), int(s.get('len', 0))))
                except (KeyError, ValueError, TypeError): pass
    return out


def main(argv):
    mn, lo, ranges, exes = 24, 0x83d000, [], []
    k = 0
    while k < len(argv):
        a = argv[k]
        if a == '--min': mn = int(argv[k + 1]); k += 2; continue
        if a == '--lo': lo = int(argv[k + 1], 16); k += 2; continue
        if a == '--range':
            x, n = argv[k + 1].split(':'); ranges.append((int(x, 16), int(n, 16))); k += 2; continue
        name, path = a.split('=', 1); exes.append((name, path)); k += 1
    bad, common = 0, None
    for name, path in exes:
        pe = open(path, 'rb').read()
        secs = sections(pe)
        print(f'== {name}  md5 {hashlib.md5(pe).hexdigest()}  {len(pe)} bytes')
        for s in secs:
            print(f'   section {s[0]:8s} va 0x{s[1]:x} vsize 0x{s[2]:x} rawsize 0x{s[3]:x} raw 0x{s[4]:x} ch 0x{s[5]:08x}')
        head = read_va(pe, secs, HEAD_VA, 16)
        tab = read_va(pe, secs, TABLE_VA, 20)
        pad = read_va(pe, secs, PAD_VA, 8)
        tv = list(struct.unpack('<5I', tab)) if tab else None
        ok = head == HEAD and tv == TABLE and pad == PAD
        print(f'   head 0x{HEAD_VA:x} {head.hex() if head else None}  table {[hex(x) for x in tv] if tv else None}'
              f'  pad 0x{PAD_VA:x} {pad.hex() if pad else None}  -> {"ok" if ok else "DIFFERS"}')
        bad += not ok
        runs, tx = zero_runs(pe, secs, lo, mn)
        if tx: print(f'   .text va 0x{tx[0]:x} vsize 0x{tx[1]:x} rawsize 0x{tx[2]:x} raw end 0x{tx[3]:x}')
        for a, n in runs: print(f'   zero run 0x{a:x} len {n} (0x{n:x}) .. 0x{a + n:x}')
        z = set()
        for a, n in runs: z.update(range(a, a + n))
        common = z if common is None else common & z
    if common:
        lst = sorted(common); runs, s = [], lst[0]
        for p, q in zip(lst, lst[1:] + [None]):
            if q != p + 1: runs.append((s, p + 1 - s)); s = q
        print('== zero in every exe (from --lo):')
        for a, n in runs:
            if n >= mn: print(f'   0x{a:x} len {n} .. 0x{a + n:x}')
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.normpath(os.path.join(here, '..', '..'))
    sites = []
    p = os.path.join(root, 'docs', 'data', 'exe_patches.json')
    if os.path.exists(p): sites += catalogue_sites(open(p, encoding='utf-8').read(), 'working tree')
    r = subprocess.run(['git', 'show', 'origin/main:docs/data/exe_patches.json'], cwd=root, capture_output=True)
    if r.returncode == 0: sites += catalogue_sites(r.stdout.decode('utf-8'), 'origin/main')
    print(f'== catalogue sites read: {len(sites)}')
    for a, n in ranges:
        hits = [s for s in sites if s[2] < a + n and a < s[2] + max(s[3], 1)]
        print(f'   range 0x{a:x}+0x{n:x}: {len(hits)} overlapping site(s)')
        for t, i, va, ln in hits: print(f'      {t}: {i} 0x{va:x} len {ln}')
        nb = [s for s in sites if abs(s[2] - a) < 0x100 and s not in hits]
        for t, i, va, ln in sorted(nb, key=lambda s: s[2]): print(f'      near: {t}: {i} 0x{va:x} len {ln} .. 0x{va + ln:x}')
    print(f'checked {len(exes)} exe(s), head/table/pad differs in {bad}')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
