"""Write the TruLink command files of the AL1 live plan (2026-12-05, plan only - nothing here was run in the game).

Stream unit table 0xdbab40, 32 x 0xd8 (ENGINE.md 4.1). Per entry: +0x94 fog near, +0x98 fog far, +0x9c far plane,
+0xa0..+0xa2 fog colour, +0xa3 override byte (fog getter 0x5c1f50). STREAM_FinishLoad copies the unit's own values
into the entry and clears +0xa3, so the far-plane file has to be sent again after a unit was loaded.

Files (OUTDIR, one command per line, # = comment):
  trulink_al1_1_read.txt          read only: units, slots, far plane, stream groups, the code bytes of steps 3 / 4
  trulink_al1_2_far_write.txt     far plane FAR on all 32 entries + override byte 1 (data bytes, no code)
  trulink_al1_2_far_undo.txt      override byte 0 on all 32 entries
  trulink_al1_3_sgkeep_write.txt  0x5b90c5 75 -> eb: a cell change no longer unloads stream groups (code byte)
  trulink_al1_3_sgkeep_undo.txt
  trulink_al1_4_unitkeep_write.txt  0x5d1a42 74 -> eb: a unit change no longer dumps units (code byte)
  trulink_al1_4_unitkeep_undo.txt

Usage (from the repository root):
  ../bin/pyt -t 60 work/al1_0512/make_trulink_files.py OUTDIR [FAR]      FAR default 316056 (dlc_watertunnel's own)
"""
import sys, os

TABLE, STRIDE, COUNT = 0xdbab40, 0xd8, 32


def put(outdir, name, lines):
    with open(os.path.join(outdir, name), 'w', encoding='utf-8', newline='\r\n') as f:
        f.write('\n'.join(lines) + '\n')
    print('%s: %d lines' % (name, len(lines)))


def main(argv):
    if not argv: sys.exit(__doc__)
    outdir = argv[0]
    far = argv[1] if len(argv) > 1 else '316056'
    put(outdir, 'trulink_al1_1_read.txt', [
        '# AL1 step 1 - read only. Send once per photo point (see Befund-AL1-0512.md, section 6).',
        'status',
        'player',
        'menu unit.where',
        '# main unit id (GameTracker+0xc0), needed stamp (GameTracker+0x20)',
        'read32 e7f148',
        'read32 e7f0a8',
        '# stream unit table, 32 x 0xd8 (0x1b00 bytes in two reads): +0 id, +4 state, +6 flags, +0xc name,',
        '# +0x94 fog near, +0x98 fog far, +0x9c far plane, +0xa0 rgb, +0xa3 override, +0xa8 stamp',
        'read dbab40 4096',
        'read dbbb40 2816',
        '# far plane of this frame (written by 0x5c8744), scene copy',
        'readf 8aa764',
        'readf e496fc',
        '# loaded stream groups: count, capacity, entries pointer; current cell; freeze byte',
        'read32 8aa5cc',
        'read32 8aa5d0',
        'read32 8aa5d4',
        'read32 cdcc80',
        'read d98f84 1',
        '# code bytes of steps 3 / 4 (expected: 75 5e / 74 1a / e8 e8 e7 ff ff)',
        'read 5b90c5 2',
        'read 5d1a42 2',
        'read 5d3223 5',
    ])
    w = ['# AL1 step 2 - far plane %s on every stream unit entry, override byte on. Data bytes only.' % far,
         '# Fog near (+0x94), fog far (+0x98) and the colour stay the unit\'s own (copied by FinishLoad).',
         '# A unit whose fog far is 0 (dlc_caverns) ends its fog at the far plane: there the fog thins out with',
         '# this write; to keep the old fog also write the old far plane into +0x98 of that entry.',
         '# Send again after a unit was loaded (FinishLoad 0x5d212a / 0x5d215d resets the entry).',
         'menu save.backup vor_al1_far']
    u = ['# AL1 step 2 undo - override byte off on every entry (the unit\'s own values apply again).']
    for n in range(COUNT):
        e = TABLE + n * STRIDE
        w.append('writef %x %s' % (e + 0x9c, far))
        w.append('write %x 01' % (e + 0xa3))
        u.append('write %x 00' % (e + 0xa3))
    w.append('readf 8aa764')
    put(outdir, 'trulink_al1_2_far_write.txt', w)
    put(outdir, 'trulink_al1_2_far_undo.txt', u)
    put(outdir, 'trulink_al1_3_sgkeep_write.txt', [
        '# AL1 step 3 - stream groups are no longer unloaded at a cell change (0x5b90c5 jne -> jmp).',
        '# Only after step 1 showed "read 5b90c5 2" = 75 5e. Memory only, gone at game end.',
        'menu save.backup vor_al1_sgkeep',
        'write 5b90c5 eb force',
        'read 5b90c5 2',
    ])
    put(outdir, 'trulink_al1_3_sgkeep_undo.txt', [
        '# AL1 step 3 undo',
        'write 5b90c5 75 force',
        'read 5b90c5 2',
    ])
    put(outdir, 'trulink_al1_4_unitkeep_write.txt', [
        '# AL1 step 4 - a unit change no longer dumps units (0x5d1a42 je -> jmp). EXPERIMENTAL:',
        '# kept units that are no portal neighbour of the new main unit are not moved with the world.',
        '# Only after step 1 showed "read 5d1a42 2" = 74 1a. Memory only, gone at game end.',
        'menu save.backup vor_al1_unitkeep',
        'write 5d1a42 eb force',
        'read 5d1a42 2',
    ])
    put(outdir, 'trulink_al1_4_unitkeep_undo.txt', [
        '# AL1 step 4 undo',
        'write 5d1a42 74 force',
        'read 5d1a42 2',
    ])


if __name__ == '__main__':
    main(sys.argv[1:])
