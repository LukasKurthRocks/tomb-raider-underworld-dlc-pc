"""DLC1 2111 helper (read-only, 2026-11-21): joint record word +0xc (two u8 indices, kept byte for byte by the base
game's own PC conversion - work/dlc1_2111/base_joint_bytes.py: 94 same, 0 swapped) in every DLC object DRM of a tree
against the decoded Xbox original (work/generic/dlc_drms.pkl). Lists every record (uber action kind 9, or 12 / 13
argument 1) whose PC bytes differ from the Xbox bytes although both first bytes are integers (record kind word < 0x100).
Also every joint-range record (action 20, argument 3) whose word +4 is not the u32-swapped Xbox word (base game rule,
work/dlc1_2111/base_joint_bytes.py --kinds 20 --arg 3 --word 1: 90 swapped, 0 kept).

Usage (from the repository root):
  ../bin/pyt -t 3600 work/dlc1_2111/dlc_joint_bytes.py MODS_DIR [--pack ack10.000,ack11.000]
Exit code: 0 = no wrong record, 1 = wrong records listed, 2 = usage.
"""
import sys, os, pickle
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
sys.path.insert(0, HERE)
import puzzle_switch_scan as PS
import joint_records as JR

GEN = os.path.join(HERE, '..', 'generic')


def main(argv):
    packs = ['ack10.000', 'ack11.000']
    if '--pack' in argv: k = argv.index('--pack'); packs = argv[k + 1].split(','); del argv[k:k + 2]
    if len(argv) != 1:
        print(__doc__); return 2
    S = PS.Source('dlc', argv[0])
    C = pickle.load(open(os.path.join(GEN, 'dlc_drms.pkl'), 'rb'))
    base = lambda n: os.path.splitext(n.replace('\\', '/').split('/')[-1])[0].lower()
    seen_names = set(); objs = 0; bad = 0; checked = 0; ranges = [0]
    for key, v in C.items():
        if key[0] not in packs: continue
        name = base(key[1])
        if name in seen_names: continue
        xb = v[1]
        if not JR.uber_dtp(xb, 'be'): continue
        if not os.path.isfile(os.path.join(argv[0], name + '.drm')): continue
        seen_names.add(name)
        pc = S.drm(name)
        if not pc: continue
        A = JR.records(pc, 'le', 4); B = JR.records(xb, 'be', 4)
        if len(A) != len(B):
            print('%s: record count PC %d Xbox %d' % (name, len(A), len(B))); continue
        objs += 1; done = set()
        for x, y in zip(A, B):
            if x[3] == 20 and x[4] == 3 and x[5] not in done:
                # joint-range record (action 20, argument 3): word +4 is a u32 in the base game (type 7 record of
                # ca_pu_thor_pillar: Xbox 00000002 -> PC 02000000; types 0 / 2: float min, also u32-swapped)
                done.add(x[5])
                pw = x[6].split(); xw = y[6].split()
                if len(pw) > 1 and len(xw) > 1 and xw[1] != xw[1][6:8] + xw[1][4:6] + xw[1][2:4] + xw[1][0:2]:
                    ranges[0] += 1
                    if pw[1] != xw[1][6:8] + xw[1][4:6] + xw[1][2:4] + xw[1][0:2]:
                        bad += 1
                        print('WRONG %s (%s) link %d %s range record @%#06x type %s +4: PC %s Xbox %s (base: u32 swap)' % (
                            name, key[0], x[0], x[1], x[5], xw[0], pw[1], xw[1]))
                continue
            if x[3] not in (9, 12, 13) or x[4] != 1 or x[5] in done: continue
            done.add(x[5])
            pw = x[6].split(); xw = y[6].split()
            if len(pw) < 4 or len(xw) < 4 or xw[0][2:] != '000000': continue
            checked += 1
            x3 = xw[3]
            if pw[3] == x3[6:8] + x3[4:6] + x3[2:4] + x3[0:2] and x3[0:4] != '0000':
                continue  # a float at +0xc (record kind 0x0b): u32-swapped like the base game
            if pw[3] != xw[3]:
                bad += 1
                print('WRONG %s (%s) link %d %s kind %d record @%#06x +0xc: PC %s Xbox %s' % (
                    name, key[0], x[0], x[1], x[3], x[5], pw[3], xw[3]))
    print('objects %d, joint / limit records with an integer kind %d, range records with a decidable +4 %d, wrong %d'
          % (objs, checked, ranges[0], bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
