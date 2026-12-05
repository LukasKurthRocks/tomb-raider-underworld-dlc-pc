"""Name vtables of the PC executable through their MSVC run-time type record and print their first slots
(read-only helper of package PU1, 2026-12-06).

  vtable[-1] = CompleteObjectLocator, +0xc = TypeDescriptor, +8 = the '.?AV<Name>@@' string

Usage (from the repository root):
  ../bin/pyt -t 110 work/pu1_0612/vt_names.py EXE VTABLE[,VTABLE...] [SLOTS]
  ../bin/pyt -t 110 work/pu1_0612/vt_names.py EXE --with FUNC[,FUNC...] [SLOTS]   every vtable holding all FUNCs
                                                                                within SLOTS slots (default 10)
"""
import sys, os, struct

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
import pe_callers as PE


class Image:
    def __init__(self, path):
        self.blob = open(path, 'rb').read()
        self.base, self.secs = PE.sections(self.blob)

    def offset(self, address):
        for _, sva, rptr, size, _ in self.secs:
            if sva <= address < sva + size:
                return rptr + address - sva
        return -1

    def dword(self, address):
        position = self.offset(address)
        if position < 0:
            return None
        return struct.unpack_from('<I', self.blob, position)[0]

    def cstr(self, address, limit=120):
        position = self.offset(address)
        if position < 0:
            return '?'
        end = self.blob.find(b'\0', position, position + limit)
        return self.blob[position:end].decode('ascii', 'replace')

    def is_code(self, address):
        for _, sva, _, size, chars in self.secs:
            if sva <= address < sva + size:
                return bool(chars & 0x20000000)
        return False


def class_name(image, vtable):
    locator = image.dword(vtable - 4)
    if locator is None or image.offset(locator) < 0:
        return '?'
    descriptor = image.dword(locator + 0xc)
    if descriptor is None or image.offset(descriptor) < 0:
        return '?'
    return image.cstr(descriptor + 8)


def slots_of(image, vtable, count):
    out = []
    for index in range(count):
        value = image.dword(vtable + 4 * index)
        if value is None or not image.is_code(value):
            break
        out.append(value)
    return out


def vtables_with(image, wanted, count):
    found = []
    for name, sva, rptr, size, chars in image.secs:
        if chars & 0x20000000:
            continue
        for position in range(0, size - 4, 4):
            if struct.unpack_from('<I', image.blob, rptr + position)[0] != wanted[0]:
                continue
            address = sva + position
            for back in range(count):
                start = address - 4 * back
                if class_name(image, start) == '?':
                    continue
                slots = slots_of(image, start, count)
                if all(func in slots for func in wanted):
                    found.append(start)
                break
    return found


def main(argv):
    if len(argv) < 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    image = Image(argv[0])
    if argv[1] == '--with':
        wanted = [int(text, 16) for text in argv[2].split(',')]
        count = int(argv[3]) if len(argv) > 3 else 10
        tables = vtables_with(image, wanted, count)
    else:
        tables = [int(text, 16) for text in argv[1].split(',')]
        count = int(argv[2]) if len(argv) > 2 else 10
    for vtable in tables:
        slots = slots_of(image, vtable, count)
        print('0x%08x  %-40s %s' % (vtable, class_name(image, vtable), ' '.join('%x' % value for value in slots)))
    print('%d vtable(s)' % len(tables))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
