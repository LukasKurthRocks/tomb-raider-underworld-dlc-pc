"""DV1 (2026-12-06), read-only: who opens the DLC "title update missing" screens, and under which condition.

The 45 uidebugtext members whose init words the converter got wrong (PF1, workspace Befund-PF1-0612.md section 6) sit in
copies of one UI screen class per unit. This scan finds those screens by a marker text in the script data (passed on
the command line, not stored here), lists every external relocation into them from any script of the same file (with
the opcode of the code word that carries it), and for every such source script every call into native script 8:118
(`uiprofilemenu`) with the code words that follow (the comparison and the branch). It also counts, per screen, the
relocations into native 8:91 (`uidebugtext`) by target offset (which uidebugtext natives the screen calls).

Usage (from the repository root):
  ../bin/pyt -t 110 work/dv1_0612/dv1_tu_screen_scan.py --marker TEXT [--profile ID] [--out FILE] SOURCE [SOURCE ...]
  SOURCE = a PC DRM file, a folder (every *.drm below it) or dlc:NAME.drm (Xbox DLC original, big endian)
  --profile  section id of uiprofilemenu (PC 118, the default; Xbox 124)
Exit code: 0 = every source script that references a screen calls uiprofilemenu (and nothing else references one); 1 = not;
2 = usage error / no screen found.
"""
import sys, os, struct, collections
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_reloc as R
import script_func_list as FL

PROFILE = [118]     # native uiprofilemenu (generalbank 8:118 on PC, 8:124 on the Xbox; --profile)
DEBUGTEXT = 91      # native uidebugtext (generalbank 8:91)
FUNC0 = 0x54        # first function entry of a native script section
FSIZE = 28          # function entry size


def word(d, off, e):
    return struct.unpack_from('>I' if e == 'be' else '<I', d, off)[0]


def op(w):
    return 'op%02x %d' % (w >> 24, w & 0xffffff)


def sources(args):
    for a in args:
        if os.path.isdir(a):
            for dp, dn, fn in os.walk(a):
                for f in sorted(fn):
                    if f.lower().endswith('.drm'):
                        yield os.path.join(dp, f)
            continue
        yield a


def screens_of(S, marker):
    return {q[1] for q in S if q[0] == 8 and q[2] and marker in bytes(q[2])}


def profile_calls(q, S, e):
    """[(code offset, function index, following words)] of the calls into uiprofilemenu in one script section"""
    out = []
    for si, so, do in R.parse(q[3], e).external:
        if si >= len(S) or S[si][0] != 8 or S[si][1] != PROFILE[0]:
            continue
        idx = (do - FUNC0) // FSIZE if (do - FUNC0) % FSIZE == 0 else None
        nxt = [op(word(q[2], so + 4 + 4 * k, e)) for k in range(4) if so + 8 + 4 * k <= len(q[2])]
        out.append((so - 4, idx, nxt))
    return out


def scan_file(src, marker, st):
    S, e = FL.sections(src)
    E = screens_of(S, marker)
    if not E:
        return
    st['files'] += 1
    st['screens'] += len(E)
    name = os.path.basename(src)
    for q in S:
        if q[0] != 8 or not q[3]:
            continue
        if q[1] in E:
            dt = collections.Counter(do for si, so, do in R.parse(q[3], e).external
                                     if si < len(S) and S[si][0] == 8 and S[si][1] == DEBUGTEXT)
            print('%s: screen %d, uidebugtext calls by target %s' % (
                name, q[1], ', '.join('+0x%x x%d' % kv for kv in sorted(dt.items()))))
        refs = [(so, S[si][1], do) for si, so, do in R.parse(q[3], e).external
                if si < len(S) and S[si][0] == 8 and S[si][1] in E and S[si][1] != q[1]]
        if not refs:
            continue
        calls = profile_calls(q, S, e)
        for so, tid, do in refs:
            w = word(q[2], so - 4, e)
            st['references'] += 1
            if w >> 24 != 0x6a:
                st['references not op6a'] += 1
            print('%s: script %d code +0x%x %s -> screen %d +0x%x' % (name, q[1], so - 4, op(w), tid, do))
        if not calls:
            st['sources without uiprofilemenu call'] += 1
            print('%s: script %d references a screen but calls no 8:%d function' % (name, q[1], PROFILE[0]))
        for at, idx, nxt in calls:
            st['8:%d f%s' % (PROFILE[0], idx)] += 1
            print('%s: script %d code +0x%x call 8:%d f%s, then %s' % (name, q[1], at, PROFILE[0], idx, ' | '.join(nxt)))


def main(argv):
    if '--marker' not in argv:
        sys.exit(__doc__)
    i = argv.index('--marker'); marker = argv[i + 1].encode('latin-1'); del argv[i:i + 2]
    if '--profile' in argv:
        i = argv.index('--profile'); PROFILE[0] = int(argv[i + 1]); del argv[i:i + 2]
    outp = None
    if '--out' in argv:
        i = argv.index('--out'); outp = argv[i + 1]; del argv[i:i + 2]
    if not argv:
        sys.exit(__doc__)
    if outp:
        sys.stdout = open(outp, 'w', encoding='utf-8', newline='\n')
    st = collections.Counter()
    for src in sources(argv):
        scan_file(src, marker, st)
    print('summary: %s' % dict(st))
    if outp:
        sys.stdout.close(); sys.stdout = sys.__stdout__
        print('summary: %s' % dict(st))
    if not st['screens']:
        return 2
    return 1 if st['sources without uiprofilemenu call'] or st['references not op6a'] else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
