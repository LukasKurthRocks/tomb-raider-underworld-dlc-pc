"""tudiff_3011 (read-only): print the C string at an address of an Xbox image (guest address) or of the PC exe (VA).

Usage (from the repository root):
  ../bin/pyt -t 60 work/tudiff_3011/cstr.py xbox IMAGE.bin ADDR [ADDR ...]
  ../bin/pyt -t 60 work/tudiff_3011/cstr.py pc EXE ADDR [ADDR ...]
Exit 0.
"""
import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tdis as D


def main(argv):
    kind, path = argv[0], argv[1]
    d = open(path, 'rb').read()
    for x in argv[2:]:
        a = int(x, 16)
        o = a - D.BASE if kind == 'xbox' else D.pe_off(d, a)
        e = d.find(b'\0', o)
        print('0x%x %r' % (a, d[o:min(e, o + 120)].decode('latin-1')))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
