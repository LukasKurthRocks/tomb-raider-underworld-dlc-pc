"""Chart records that name given ids in their state-id list (+0x18) or their activity list (+0x14), read-only
(WT1 2026-12-06: which of Lara's records run state 1512 = the weapon timer 0x7603a0, and which kind value 1..7 the
id 1701 carries there).

Records as tools/state_actlist_fix.py records() finds them. Per hit: record offset, header id, the state-id list, the
transition slot list (+0x1c, count header word 7; slots as tools/chart_transitions.py --holders names them) and
every activity whose id is in the asked set (id, type, value bytes, value as u16 low word and as u32).

Usage (from the repository root):
  ../bin/pyt -t 110 work/wt1_0612/chart_ids_in_records.py DRM ENDIAN DTP_ID ID[,ID..] [--out FILE]
"""
import sys, os, struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import state_actlist_fix as SA
import state_translist_fix as ST


def main(argv):
    outp = None
    if '--out' in argv:
        k = argv.index('--out')
        outp = argv[k + 1]
        del argv[k:k + 2]
    if len(argv) < 4:
        print(__doc__)
        return 2
    e = argv[1]
    f = '>' if e == 'be' else '<'
    want = {int(x) for x in argv[3].split(',')}
    _, s = ST.load(argv[0], e, int(argv[2]))
    d = bytes(s.data)
    lines = []
    n = 0
    for r, sid, hdr, p14, p18, p1c, p20 in SA.records(s, e):
        ids = [struct.unpack_from(f + 'H', d, p18 + 2 * k)[0] for k in range(hdr[6])]
        acts = []
        for k in range(hdr[5]):
            aid, typ = struct.unpack_from(f + 'HH', d, p14 + 8 * k)
            acts.append((aid, typ, d[p14 + 8 * k + 4:p14 + 8 * k + 8]))
        hit_states = want & set(ids)
        hit_acts = [a for a in acts if a[0] in want]
        if not hit_states and not hit_acts:
            continue
        n += 1
        trans = [struct.unpack_from(f + 'H', d, p1c + 2 * k)[0] for k in range(hdr[7])]
        lines.append('rec +0x%05x id %d parent %d states %s transition slots %s' % (
            r, sid, hdr[3] - 0x10000 if hdr[3] & 0x8000 else hdr[3], ids, trans))
        for aid, typ, v in hit_acts:
            lines.append('    act %4d type %3d value %s (u16 %d, u32 %d)' % (
                aid, typ, v.hex(), struct.unpack_from(f + 'H', v, 0)[0], struct.unpack(f + 'I', v)[0]))
    lines.append('%d record(s)' % n)
    text = '\n'.join(lines) + '\n'
    if outp:
        open(outp, 'w', encoding='utf-8', newline='\n').write(text)
        print('%s: %d lines' % (outp, len(lines)))
    else:
        print(text)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
