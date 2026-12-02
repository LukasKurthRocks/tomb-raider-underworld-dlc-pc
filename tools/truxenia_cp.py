"""TruXenia `cp` (T3b 2026-12-02, workspace package M44): the checkpoint record and the game's own "reload last
checkpoint" request on the Xbox side (TU). Address-file section `checkpoint` (optional, 42 proof words; both TU dumps
42 / 42, retail 0 / 42). PC twins: ENGINE.md 6.4 rows "Death restart request", "Checkpoint record", "Checkpoint =
copy"; TruMenu `cp.reload` (0.22.58, live in place 4 x) and `chapter.cp` (0.22.69, the record way).

Link commands (tools/truxenia_cmd.py):
  cp                         read only: stream flags (reload / pause / keep-info bits), the start unit GameTracker+0x38,
                             the record {unit, id} of the player tracker (+0x648), the live and the snapshot game block
                             (+0x10 / +0x90), block versions, word +0x1f4 (~, unproven), play time, chapter, arena checks
  cp reload                  WRITE (locked): GameTracker+0x30 |= 0x80000 - the bit the TU death code sets
                             (0x82457720); the in-game frame 0x822996ec serves it (pause bit clear) and restores the
                             snapshot checkpoint: in place 0x82298ef0 when its unit is loaded, else a full load (6)
  cp <unit> <checkpoint id>  WRITE (locked), NOT A PROVEN JUMP: the record (unit, id) into the snapshot block and the live
                             block (X2: the player tracker is left alone), read back, then `cp reload`. DLC 2 units only.
Writes need `--allow-write` and `unlock yes`; every write logs the old value first and is read back. A request the game
does not serve within SERVE_WAIT seconds is taken back (bit cleared, old records written back).

Live 2026-12-02 (X2, Xenia TU, start of DLC 2, Lara standing on checkpoint 9400): the T3b form of `cp <unit> <id>`
(record also written into the player tracker) was served after 0.03 s four times, but every time all three records were
9400 again at once and Lara reloaded on 9400 - it did NOT jump (`dlc2_treasure_room_cine 12164`, `dlc_yggdrasil_end
10036`, `dlc_yggdrasil_hall02 11258`, even `dlc_level2_start 11277` in the loaded unit). Cause (static, TU): the
checkpoint's own proximity process 0x82387048 sends itself 0x196(1) (handler 0x82387328) as soon as the tracker record
id (+0x6c8) differs from its own id and Lara stands inside its radius; the handler writes its own unit / id into the
tracker and calls SAVE_SaveGame(0) 0x821ff750, which copies the tracker record into the live block (0x821fef58) and the
live arena over the snapshot - so the written record was re-claimed before the restore. This version therefore leaves
the tracker alone (the player birth 0x82409ef8 copies the block record into it after the restore) and reports
"NOT taken" when the records right after the serve no longer name the target. Whether Lara then lands on the target is
NOT proven live. `cp reload` (the current checkpoint) is proven live. Befund: workspace Befund-X2-Xenia-Checkpoint-0212.
Not belonged / risks: the stream-flag write is a read-modify-write from outside the game thread (a game write to the
same word in between would be lost); the checkpoint id is not checked against the unit's intros (the PC placement
0x5d40c0 then puts Lara on the player intro); story stickies are those of the snapshot (no "intro played" marks).
"""
import struct
import time

import xenia_combat_sampler as S

SERVE_WAIT = 3.0                        # seconds; the in-game frame runs every ~33 ms
JUMP_NOTE = ('UNPROVEN live: a jump to another checkpoint is not shown in the game yet (02.12.: 4 x re-claimed by '
             'checkpoint 9400 while the tracker was written too); check Lara with `lara` / `cp` after the load')
RECORD_LEN = 0x84                       # {char unit[0x80]; u32 id}
UNIT_CHARS = set('abcdefghijklmnopqrstuvwxyz0123456789_')
# DLC 2 units (ENGINE.md rows "DLC 2 portal graph" / "DLC sections"): `cp <unit> <id>` writes only these, and only when
# the current live record names one of them too (same game part, same player object)
DLC2_UNITS = ('dlc_level2_start', 'dlc_yggdrasil_hall01', 'dlc_yggdrasil_hall02', 'dlc_yggdrasil_end',
              'dlc2_ceremony_room', 'dlc2_hall_ceremony_goo', 'dlc2_goo_room', 'dlc2_hall_goo_machine',
              'dlc2_machine_room', 'dlc2_hall_machine_ceremony', 'dlc2_treasure_room_cine')


def u16(m, a):
    b = m.read(a, 2)
    return struct.unpack('>H', b)[0] if b else None


def fmt_hex(v, width=8):
    return '?' if v is None else '0x%0*x' % (width, v)


class Cp:
    def __init__(self, mem, A, log):
        self.mem, self.log = mem, log
        self.c = A.get('checkpoint', {})

    def a(self, key):
        return S.h(self.c[key])

    # ------------------------------------------------------------------------------------------------------ read
    def record(self, base):
        """{unit, id} at base (+0 unit[0x80], +0x80 id) or None"""
        if not base:
            return None
        unit = S.cstr(self.mem, base, self.a('record_unit_len'))
        rid = S.u32(self.mem, base + self.a('record_unit_len'))
        if rid is None:
            return None
        return {'unit': unit or '', 'id': rid}

    def state(self):
        m, c = self.mem, self.c
        st = {}
        gt = self.a('game_tracker')
        st['gt'] = gt
        st['flags'] = S.u32(m, gt + self.a('stream_flags_offset'))
        st['start_unit'] = S.cstr(m, gt + self.a('start_unit_offset'), 0x40)
        st['player'] = S.u32(m, gt + self.a('player_instance_offset'))
        la, sa = S.u32(m, self.a('live_arena_ptr')), S.u32(m, self.a('snapshot_arena_ptr'))
        gb = S.u32(m, self.a('live_block_ptr'))
        st['live_arena'], st['snap_arena'], st['live_gb'] = la, sa, gb
        chk = self.a('arena_check_offset')
        st['live_check'] = S.u32(m, la + chk) if la else None
        st['snap_check'] = S.u32(m, sa + chk) if sa else None
        size = self.a('arena_size')
        inside = bool(la and sa and gb and la <= gb < la + size - 0x400)
        st['snap_gb'] = gb - la + sa if inside else None
        st['gb_inside'] = inside
        for side, blk in (('live', gb), ('snap', st['snap_gb'])):
            st[side + '_version'] = u16(m, blk + self.a('block_version_offset')) if blk else None
            st[side + '_alt'] = u16(m, blk + S.h(c['alt_record_word']['offset'])) if blk else None
            st[side + '_record'] = self.record(blk + self.a('record_unit_offset')) if blk else None
        if gb:
            st['play_time'] = S.u32(m, gb + self.a('play_time_offset'))
            st['chapter'] = u16(m, gb + self.a('chapter_offset'))
        trk = S.u32(m, self.a('player_tracker_ptr'))
        st['tracker'] = trk
        st['tracker_record'] = self.record(trk + self.a('tracker_record_offset')) if trk else None
        return st

    def lines(self, st=None):
        st = st or self.state()
        f = st['flags']
        rb, pb, kb = self.a('reload_bit'), self.a('pause_bit'), self.a('keep_info_bit')

        def rec(r):
            return '?' if not r else '%s %d' % (r['unit'] or '(empty)', r['id'])

        out = ['checkpoint (TU, read only): stream flags %s (reload request 0x80000 %s, pause 0x1000 %s, keep info '
               '0x200000 %s), start unit GameTracker+0x38 %s, player %s' % (
                   fmt_hex(f), '?' if f is None else ('SET' if f & rb else 'clear'),
                   '?' if f is None else ('set' if f & pb else 'clear'), '?' if f is None else ('set' if f & kb else 'clear'),
                   st['start_unit'] or '?', fmt_hex(st['player']))]
        out.append('records: tracker +0x648 %s | live block +0x10/+0x90 %s | snapshot block %s' % (
            rec(st['tracker_record']), rec(st['live_record']), rec(st['snap_record'])))
        out.append('blocks: live %s (arena %s, check %s), snapshot %s (arena %s, check %s), versions %s / %s, word '
                   '+0x1f4 ~%s / ~%s (unproven), play time %s s, chapter %s' % (
                       fmt_hex(st['live_gb']), fmt_hex(st['live_arena']), fmt_hex(st['live_check']), fmt_hex(st['snap_gb']),
                       fmt_hex(st['snap_arena']), fmt_hex(st['snap_check']), fmt_hex(st['live_version'], 4),
                       fmt_hex(st['snap_version'], 4), '?' if st['live_alt'] is None else st['live_alt'],
                       '?' if st['snap_alt'] is None else st['snap_alt'],
                       '?' if st.get('play_time') is None else st['play_time'],
                       '?' if st.get('chapter') is None else st['chapter']))
        return out

    # ----------------------------------------------------------------------------------------------------- write
    def guard(self, st):
        """None = ok, else the reason to refuse a write"""
        rb, pb = self.a('reload_bit'), self.a('pause_bit')
        check, ver = self.a('arena_check'), self.a('block_version')
        if st['flags'] is None:
            return 'stream flags unreadable'
        if not st['player']:
            return 'no player instance (GameTracker+0xc) - not in a level'
        if st['flags'] & rb:
            return 'a reload request (0x80000) is already set'
        if st['flags'] & pb:
            return 'the game is paused (0x1000) - the request would wait; unpause first'
        if not st['gb_inside']:
            return 'live game block %s not inside the live arena %s' % (fmt_hex(st['live_gb']), fmt_hex(st['live_arena']))
        if st['live_check'] != check or st['snap_check'] != check:
            return 'arena check words %s / %s, not 0xdeadbeef' % (fmt_hex(st['live_check']), fmt_hex(st['snap_check']))
        if st['live_version'] != ver or st['snap_version'] != ver:
            return 'game block versions %s / %s, not 0x0c2c' % (fmt_hex(st['live_version'], 4), fmt_hex(st['snap_version'], 4))
        if st['live_alt'] or st['snap_alt']:
            return 'word +0x1f4 is %s / %s (the alternative record may be in use)' % (st['live_alt'], st['snap_alt'])
        if not st['tracker'] or not st['tracker_record']:
            return 'player tracker record unreadable'
        if not st['live_record'] or not st['snap_record']:
            return 'game block record unreadable'
        return None

    def set_bit(self, write, on):
        gt_flags = self.a('game_tracker') + self.a('stream_flags_offset')
        before = S.u32(self.mem, gt_flags)
        if before is None:
            return False, 'stream flags unreadable'
        rb = self.a('reload_bit')
        after = (before | rb) if on else (before & ~rb & 0xffffffff)
        ok, msg = write(gt_flags, struct.pack('>I', after))
        self.log.w('I', 'cp: GameTracker+0x30 %s -> %s (%s): %s %s' % (fmt_hex(before), fmt_hex(after),
                                                                        'reload bit on' if on else 'reload bit off',
                                                                        'ok' if ok else 'FAILED', msg))
        return ok, msg

    def wait_served(self, poll=None):
        gt_flags = self.a('game_tracker') + self.a('stream_flags_offset')
        t0 = time.time()
        while time.time() - t0 < SERVE_WAIT:
            if poll:
                poll()
            f = S.u32(self.mem, gt_flags)
            if f is not None and not f & self.a('reload_bit'):
                return True, time.time() - t0
            time.sleep(0.03)
        return False, SERVE_WAIT

    def reload(self, write, poll=None, why='cp reload'):
        st = self.state()
        bad = self.guard(st)
        if bad:
            self.log.w('I', '%s refused: %s' % (why, bad))
            return ['refused: %s' % bad]
        self.log.w('I', '%s: before - %s' % (why, ' || '.join(self.lines(st))))
        ok, msg = self.set_bit(write, True)
        if not ok:
            return ['FAILED: %s' % msg]
        served, dt = self.wait_served(poll)
        if not served:
            self.set_bit(write, False)
            self.log.w('I', '%s: not served within %.1f s - bit taken back' % (why, SERVE_WAIT))
            return ['not served within %.1f s (main menu, loading screen or cutscene?) - bit taken back' % SERVE_WAIT]
        after = self.state()
        self.log.w('I', '%s: served after %.2f s - %s' % (why, dt, ' || '.join(self.lines(after))))
        return ['served after %.2f s by the game (in-game frame 0x822996ec): snapshot record %s %s -> the game restores '
                'it (in place when the unit is loaded, else a full load)' % (
                    dt, st['snap_record']['unit'] if st['snap_record'] else '?',
                    st['snap_record']['id'] if st['snap_record'] else '?')] + self.lines(after)

    def jump(self, write, unit, rid, poll=None):
        if unit not in DLC2_UNITS:
            return ['refused: %s is no DLC 2 unit (allowed: %s)' % (unit, ', '.join(DLC2_UNITS))]
        if not 0 < rid <= 0xffffff:
            return ['refused: checkpoint id %d out of range 1..0xffffff' % rid]
        st = self.state()
        bad = self.guard(st)
        if bad:
            self.log.w('I', 'cp %s %d refused: %s' % (unit, rid, bad))
            return ['refused: %s' % bad]
        cur = st['live_record']
        if not cur or cur['unit'] not in DLC2_UNITS:
            return ['refused: the current record (%s) is not in DLC 2 - another game part, start DLC 2 first' % (
                cur['unit'] if cur else '?')]
        self.log.w('I', 'cp %s %d: before - %s' % (unit, rid, ' || '.join(self.lines(st))))
        roff = self.a('record_unit_offset')
        # X2 2026-12-02: not the player tracker - a tracker id other than the nearby checkpoint's own id makes that
        # checkpoint re-claim the record (0x82387048 -> 0x196(1) -> SAVE_SaveGame) before the restore (live 4 x)
        targets = (('snapshot', st['snap_gb'] + roff, st['snap_record']), ('live', st['live_gb'] + roff, st['live_record']))
        data = unit.encode('ascii').ljust(self.a('record_unit_len'), b'\0') + struct.pack('>I', rid)
        done = []
        for name, addr, old in targets:
            ok, msg = write(addr, data)
            back = self.record(addr)
            good = ok and back == {'unit': unit, 'id': rid}
            self.log.w('I', 'cp: %s record 0x%08x %s %d -> %s %d: %s (%s, read back %s)' % (
                name, addr, old['unit'], old['id'], unit, rid, 'ok' if good else 'FAILED', msg, back))
            done.append((name, addr, old))
            if not good:
                self.put_back(write, done)
                return ['FAILED: %s record did not hold (%s) - old records written back' % (name, msg)]
        out = self.reload(write, poll, why='cp %s %d' % (unit, rid))
        if not out[0].startswith('served'):
            self.put_back(write, done)
            return out + ['old records written back (snapshot / live)']
        now = self.state()
        want = {'unit': unit, 'id': rid}
        if now['live_record'] != want and now['snap_record'] != want:
            rec = now['live_record'] or {'unit': '?', 'id': 0}
            self.log.w('I', 'cp %s %d: NOT taken - right after the serve the records name %s %d' % (
                unit, rid, rec['unit'], rec['id']))
            return ['NOT taken: right after the serve the records name %s %d again - a checkpoint re-claimed the record '
                    '(proximity process 0x82387048 -> 0x196(1) -> SAVE_SaveGame), the game reloads that checkpoint'
                    % (rec['unit'], rec['id'])] + out
        return ['record %s %d written (snapshot / live; tracker left alone) - %s' % (unit, rid, JUMP_NOTE)] + out

    def put_back(self, write, done):
        for name, addr, old in reversed(done):
            data = old['unit'].encode('ascii').ljust(self.a('record_unit_len'), b'\0') + struct.pack('>I', old['id'])
            ok, msg = write(addr, data)
            self.log.w('I', 'cp: %s record 0x%08x back to %s %d: %s %s' % (name, addr, old['unit'], old['id'],
                                                                           'ok' if ok else 'FAILED', msg))


# ---------------------------------------------------------------------------------------------- selftest support
def fake_setup(fm, A):
    """FakeMem: GameTracker flags, arenas with 0xdeadbeef, live / snapshot game block, tracker record (DLC 2,
    dlc2_goo_room 11433)"""
    c = A['checkpoint']
    la, sa = 0x50000000, 0x50400000
    off = 0x1000
    fm.w32(S.h(c['live_arena_ptr']), la); fm.w32(S.h(c['snapshot_arena_ptr']), sa)
    fm.w32(S.h(c['live_block_ptr']), la + off)
    for ar in (la, sa):
        fm.w32(ar + S.h(c['arena_check_offset']), S.h(c['arena_check']))
        gb = ar + off
        ver = S.h(c['block_version'])
        fm.mem[gb + S.h(c['block_version_offset'])], fm.mem[gb + S.h(c['block_version_offset']) + 1] = ver >> 8, ver & 0xff
        alt = gb + S.h(c['alt_record_word']['offset'])
        fm.mem[alt], fm.mem[alt + 1] = 0, 0
        fm.w32(gb + S.h(c['play_time_offset']), 3723)
        fm.mem[gb + S.h(c['chapter_offset'])], fm.mem[gb + S.h(c['chapter_offset']) + 1] = 0, 2
        fake_record(fm, gb + S.h(c['record_unit_offset']), 'dlc2_goo_room', 11433)
    trk = S.u32(fm, S.h(c['player_tracker_ptr']))
    fake_record(fm, trk + S.h(c['tracker_record_offset']), 'dlc2_goo_room', 11433)
    gt = S.h(c['game_tracker'])
    fm.w32(gt + S.h(c['stream_flags_offset']), 0x200000)
    fm.wstr(gt + S.h(c['start_unit_offset']), 'dlc2_goo_room')
    fm.cp_serve = True


def fake_record(fm, base, unit, rid):
    for i, b in enumerate(unit.encode('ascii').ljust(0x80, b'\0')):
        fm.mem[base + i] = b
    fm.w32(base + 0x80, rid)


def fake_frame(fm, A):
    """FakeMem stand-in for the TU in-game frame 0x822996ec: a set reload bit with the pause bit clear is cleared and
    the snapshot record's unit becomes GameTracker+0x38 (SAVE_RestoreGame + game block restore)"""
    if not getattr(fm, 'cp_serve', False):
        return
    c = A['checkpoint']
    gt = S.h(c['game_tracker'])
    fa = gt + S.h(c['stream_flags_offset'])
    f = S.u32(fm, fa)
    if f is None or not f & S.h(c['reload_bit']) or f & S.h(c['pause_bit']):
        return
    la, sa = S.u32(fm, S.h(c['live_arena_ptr'])), S.u32(fm, S.h(c['snapshot_arena_ptr']))
    gb = S.u32(fm, S.h(c['live_block_ptr']))
    reclaim = getattr(fm, 'cp_reclaim', None)              # X2: a nearby checkpoint sets itself again (0x196(1))
    if reclaim:
        trk = S.u32(fm, S.h(c['player_tracker_ptr'])) + S.h(c['tracker_record_offset'])
        for base in (trk, gb + S.h(c['record_unit_offset']), gb - la + sa + S.h(c['record_unit_offset'])):
            fake_record(fm, base, reclaim[0], reclaim[1])
    fm.w32(fa, f & ~S.h(c['reload_bit']))
    rec = gb - la + sa + S.h(c['record_unit_offset'])
    unit = S.cstr(fm, rec, 0x80) or ''
    fake_record(fm, gb + S.h(c['record_unit_offset']), unit, S.u32(fm, rec + 0x80))
    fm.wstr(gt + S.h(c['start_unit_offset']), unit)
