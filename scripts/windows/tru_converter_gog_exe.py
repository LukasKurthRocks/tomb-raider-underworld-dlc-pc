#!/usr/bin/env python3
"""GOG tru.exe -> the Steamless output of the Steam exe (md5 56d1ce2d...), a build step of the converter.

Uses gog_to_steamless() of scripts/install_dlc.py when that file has it (upstream main): it zeroes the DOS-stub area
0x40..0xFF and the last 16 bytes of .text (file 0x43DFF0). An install_dlc.py without it (older checkouts) gets the
same two ranges from this file. Either way the result counts only with the md5 of the Steamless output.
Never writes the input.

usage: python tru_converter_gog_exe.py GOG_TRU.exe OUT.exe
exit 0 = written and its md5 checked; 1 = not the GOG exe or a wrong result (nothing written); 2 = usage
"""
import hashlib
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))          # scripts/, where install_dlc.py is
import install_dlc  # noqa: E402

GOG_MD5 = '76b4da2fd9178299065bb83412f324ef'       # scripts/install_dlc.py GOG_EXE_MD5
STEAMLESS_MD5 = '56d1ce2dffa62f16354063da2df44d5a'


def to_steamless(data):
    """install_dlc.gog_to_steamless, or the same two zeroed ranges (its docstring) for an older install_dlc.py"""
    if hasattr(install_dlc, 'gog_to_steamless'):
        return install_dlc.gog_to_steamless(data)
    if hashlib.md5(data).hexdigest() != GOG_MD5:
        return None
    result = bytearray(data)
    result[0x40:0x100] = bytes(0xc0)
    result[0x43dff0:0x43e000] = bytes(16)
    return bytes(result)


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    source, target = argv[1], argv[2]
    if os.path.abspath(source) == os.path.abspath(target):
        print('refused: OUT.exe must not be the input file')
        return 2
    with open(source, 'rb') as handle:
        data = handle.read()
    result = to_steamless(data)
    if result is None:
        print('not the GOG tru.exe: md5 %s, expected %s' % (hashlib.md5(data).hexdigest(), GOG_MD5))
        return 1
    if hashlib.md5(result).hexdigest() != STEAMLESS_MD5:
        print('result md5 %s, expected %s: nothing written' % (hashlib.md5(result).hexdigest(), STEAMLESS_MD5))
        return 1
    with open(target, 'wb') as handle:
        handle.write(result)
    print('written %s (md5 %s)' % (target, STEAMLESS_MD5))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
