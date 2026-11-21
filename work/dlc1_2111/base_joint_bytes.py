"""DLC1 2111 helper (read-only, 2026-11-21): byte order of joint record word +0xc in the BASE game, PC against Xbox.
For every object of the PC object list that has an uber block, every record that an uber action of kind 9 (joint)
or 12 / 13 (limits / motor, argument 1) points at: the 4 bytes at record +0xc on PC and on Xbox. Counts how often the
PC keeps the Xbox bytes ('same'), reverses the two low bytes ('swap16'), or the whole word ('swap32'), only for
records whose two first bytes differ (otherwise the order cannot be told). Proves which conversion the base game used
for this field. Output (counts + up to --list examples) is game data: local only.

Usage (from the repository root):
  ../bin/pyt -t 3600 work/dlc1_2111/base_joint_bytes.py [--list N] [--max M] [--kinds 20 --arg 3 --word 1]
  --kinds / --arg / --word: other records (e.g. the joint-range records of action 20, argument 3) and another word
  (index); for word != 3 the record's first word (type) is printed next to it
Exit code: 0 = done.
"""
import sys, os, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
sys.path.insert(0, HERE)
import puzzle_switch_scan as PS
import joint_records as JR


def main(argv):
    n = 30; mx = 100000; kinds = (9, 12, 13); arg = 1; word = 3
    if '--kinds' in argv: k = argv.index('--kinds'); kinds = tuple(int(v) for v in argv[k + 1].split(',')); del argv[k:k + 2]
    if '--arg' in argv: k = argv.index('--arg'); arg = int(argv[k + 1]); del argv[k:k + 2]
    if '--word' in argv: k = argv.index('--word'); word = int(argv[k + 1]); del argv[k:k + 2]
    if '--list' in argv: k = argv.index('--list'); n = int(argv[k + 1]); del argv[k:k + 2]
    if '--max' in argv: k = argv.index('--max'); mx = int(argv[k + 1]); del argv[k:k + 2]
    pc = PS.Source('pc', None); xb = PS.Source('xbox', None)
    names = sorted(set(v for v in pc.names.values() if v)) if isinstance(pc.names, dict) else sorted(set(pc.names))
    cnt = collections.Counter(); ex = []; objs = 0
    for name in names[:mx]:
        a = pc.drm(name)
        if not a or not JR.uber_dtp(a, 'le'): continue
        b = xb.drm(name)
        if not b: continue
        A = JR.records(a, 'le', 4); B = JR.records(b, 'be', 4)
        if len(A) != len(B): cnt['record count differs'] += 1; continue
        objs += 1
        seen = set()
        for x, y in zip(A, B):
            if x[3] not in kinds or x[4] != arg or x[5] in seen: continue
            seen.add(x[5])
            if len(x[6].split()) <= word or len(y[6].split()) <= word: continue
            pw = x[6].split()[word]; xw = y[6].split()[word]
            if word != 3: pw = pw + '|' + x[6].split()[0]; xw = xw + '|' + y[6].split()[0]
            if xw[0:4] == xw[6:8] + xw[4:6] and xw[0:2] == xw[2:4]: cnt['undecidable'] += 1; continue
            if word != 3:
                c = 'same' if pw[:8] == xw[:8] else ('swap32' if pw[:8] == xw[6:8] + xw[4:6] + xw[2:4] + xw[0:2] else 'other')
                cnt[c] += 1
                if len(ex) < n: ex.append('%s link %d %s kind %d @%#06x: PC %s Xbox %s -> %s' % (
                    name, x[0], x[1], x[3], x[5], pw, xw, c))
                continue
            if pw == xw: c = 'same'
            elif pw == xw[2:4] + xw[0:2] + xw[6:8] + xw[4:6]: c = 'swap16'
            elif pw == xw[6:8] + xw[4:6] + xw[2:4] + xw[0:2]: c = 'swap32'
            else: c = 'other'
            cnt[c] += 1
            if len(ex) < n: ex.append('%s link %d %s kind %d @%#06x: PC %s Xbox %s -> %s' % (
                name, x[0], x[1], x[3], x[5], pw, xw, c))
    print('objects with an uber block on both sides: %d' % objs)
    print('record +0xc byte order (first two bytes differ): %s' % dict(cnt))
    for e in ex: print('  ' + e)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
