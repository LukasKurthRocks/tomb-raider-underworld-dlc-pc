"""OW1 (read only): the exe side of the outfit / weapon choice on the loading screen.

Writes into OUTDIR:
  natives_uigamedata.txt  - the uigamedata natives (binder 0x7af0c0) via tools/pe_option_table.py --natives
  dis_<from>_<to>.txt     - tools/pe_dis.py ranges given as FROM-TO (hex VAs)
  callers_<addrs>.txt     - tools/pe_callers.py for an argument callers:ADDR[,ADDR...] (calls, jumps, imm32 / disp32)

Usage (from anywhere):
  ../bin/pyt -t 110 work/ow1_0712/exe_reads.py EXE OUTDIR [FROM-TO ...]
"""
import sys, os, contextlib
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import pe_option_table
import pe_dis
import pe_callers


def to_file(path, fn, args):
    with open(path, 'w', encoding='utf-8', newline='\n') as f, contextlib.redirect_stdout(f):
        fn(args)
    print('written', path)


def main(argv):
    exe, outdir = argv[0], argv[1]
    os.makedirs(outdir, exist_ok=True)
    to_file(os.path.join(outdir, 'natives_uigamedata.txt'), pe_option_table.main, [exe, '--natives', '7af0c0'])
    for rng in argv[2:]:
        if rng.startswith('callers:'):
            addrs = rng[len('callers:'):]
            to_file(os.path.join(outdir, 'callers_%s.txt' % addrs.replace(',', '_')), pe_callers.main, [exe, addrs])
            continue
        a, b = rng.split('-')
        to_file(os.path.join(outdir, 'dis_%s_%s.txt' % (a, b)), pe_dis.main, [exe, a, b])


if __name__ == '__main__':
    main(sys.argv[1:])
