"""OW1 (read only): disassemble functions of generalbank script 8:6 (uiloading) into a text file.

Wraps tools/script_dis.py and writes its output to a file instead of stdout (no shell redirection needed).

Usage (from the repository root):
  ../bin/pyt -t 110 work/ow1_0712/dis6.py SOURCE OUT [FUNC_INDEX,...]
"""
import sys, os, contextlib
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import script_dis


def main(argv):
    src, out = argv[0], argv[1]
    rest = [argv[2]] if len(argv) > 2 else []
    with open(out, 'w', encoding='utf-8', newline='\n') as f, contextlib.redirect_stdout(f):
        script_dis.main([src, '6'] + rest)
    print('written', out)


if __name__ == '__main__':
    main(sys.argv[1:])
