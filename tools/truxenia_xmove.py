"""TruXenia extended move log (xmove, 2026-11-30): the lines the N10 vein question needs on the Xbox side, next to the
B3 move log of tools/truxenia_moves.py (one file, one time stamp format = TruMenu's):

  [Target]  every new candidate list of the jump target search (TU 0x823fa8b0 = PC 0x70f300): the list the MarkupManager
            query fills (TU callback 0x823f5f40 = PC 0x70ea40, global {count, cap, data} 0x8301af28 = PC 0xfae35c), one
            line per candidate {box, segment}: markup id, record / item id, type, flags, owner, segment points, flat
            distance / height to Lara (computed), the per-candidate checks of the search that memory shows (record
            +0x32 == 1, box valid 0x8227b430, segment range of the vein types 21 / 22 / 23) and the result: CHOSEN =
            the box in gt+0xa64. The class filter X+0x94, the exclusion list Q+0x70 and the arc test use values on the
            search's stack - '?' (not readable from outside).
  [Markup]  all boxes of the MarkupManager ([0x829bffc4] +0x18 count, +0x20 array of 0x40-byte boxes; TU callback
            0x823f5f64..) near Lara: interpreted + raw hex of box / record / item. Written when the box set changes (a
            unit loads or unloads) and on the command 'markup [radius in m]'.
  [Pad]     action 52 bits (+ the raw 0x30-byte action record) on change, numbered A presses (rising 0x10), the stick
            vector I = [[0x829ca64c]+0xb0] (+0 x, +4 y, +0x18 magnitude; TU stick update 0x823f4870 = PC 0x6f7c10).
            The raw XInput buttons / shorts are host side in Xenia: '?' (see docs/TRUXENIA.md "Extended move log").
  [Chart]   every record change of Lara's machine in the TruRockVein 'chart:' layout, plus the transitions of the old
            record and its parents that lead to the new record (kinds, every condition {key, id, value, flags}), the
            pending transition the sample before, gt+0xa64 / gt+0xc94 with markup id and type.
  [Mark]    a marker line from the tester ('mark <text>' typed into the move log console or sent to its port).
  [Watch]   no new game frame for 30 s (Xenia paused, menu, loading) - said once per 30 s, never silent.

Read only (ReadProcessMemory). Addresses + TU proof words: docs/data/xenia_tu_combat_addresses.json sections
move_search, move_pad, move_chart (all "optional": a mismatch switches that section's lines to '?' / off).
Run through tools/truxenia.py --movelog ...; offline test: ../bin/pyt -t 120 tools/truxenia_moves.py --selftest
"""
import math
import os
import queue
import socket
import struct
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import xenia_combat_sampler as S  # noqa: E402

X_SECTIONS = ('move_search', 'move_pad', 'move_chart')
UNITS_PER_M = 290.0               # ENGINE.md R2 (fall heights 1280.03 u = 4.41 m)
MAX_CAND = 64
MAX_BOXES = 20000
DEFAULT_PORT = 47012
# the search list address is built by 'lis r11, 0x8302' (0x823fa91c) + 'addi r21, r11, -0x50d8' (0x823fa92c): the addi
# immediate is signed, so the list is 0x8301af28 (not 0x8302af28 - that slot is all zero and gave 0 [Target] lines live)
LIST_HI, LIST_LO = 0x823fa91c, 0x823fa92c


def addr_from_lis_addi(hi_word, lo_word):
    """the 32-bit address a PPC 'lis rX, hi' + 'addi rY, rX, lo' pair builds (lo sign-extended)"""
    lo = lo_word & 0xffff
    if lo & 0x8000:
        lo -= 0x10000
    return (((hi_word & 0xffff) << 16) + lo) & 0xffffffff


def hexw(b):
    if not b:
        return '-'
    n = len(b) // 4
    return ' '.join('%08x' % w for w in struct.unpack('>%dI' % n, b[:4 * n]))


def fin(*v):
    return all(x is not None and math.isfinite(x) for x in v)


def seg_dist(p, a, b):
    """flat (xy) distance from p to the segment a-b and the height of the nearest point minus p.z"""
    if not (a and fin(*a)):
        return None, None
    if not (b and fin(*b)):
        b = a
    dx, dy = b[0] - a[0], b[1] - a[1]
    ll = dx * dx + dy * dy
    t = 0.0 if ll < 1e-6 else max(0.0, min(1.0, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / ll))
    q = (a[0] + t * dx, a[1] + t * dy, a[2] + t * (b[2] - a[2]))
    return math.hypot(p[0] - q[0], p[1] - q[1]), q[2] - p[2]


class XMove:
    def __init__(self, ml, radius_m=15.0):
        self.ml, self.A = ml, ml.A
        self.radius_m = radius_m
        self.ok = {s: bool(ml.ok_all.get(s)) for s in X_SECTIONS}
        for s in X_SECTIONS:
            if not self.ok[s]:
                ml.w('[Moves] section %s: proof words differ or not checked - its lines are ? / off' % s)
        self.t_sig, self.t_a64, self.t_n = None, None, 0
        self.mk_at, self.mk_sig, self.mk_count = 0.0, None, None
        self.pd_bits, self.pd_stick, self.pd_at, self.pd_presses = None, None, 0.0, 0
        self.ch_idx, self.ch_rec, self.ch_pend = None, None, None
        self.cnt = {'target': 0, 'markup': 0, 'pad': 0, 'chart': 0}
        self.list_addr = self.search_list(ml)

    def search_list(self, ml):
        """list address from the address file, checked against the lis / addi pair of the TU search; on a mismatch the
        code value is used and said once"""
        lst = S.h(self.A['move_search']['list'])
        if not self.ok['move_search']:
            return lst
        hi, lo = ml.u32(LIST_HI), ml.u32(LIST_LO)
        if hi is None or lo is None or hi >> 16 != 0x3d60 or lo >> 16 != 0x3aab:
            return lst
        code = addr_from_lis_addi(hi, lo)
        if code != lst:
            ml.w('[Moves] move_search list: address file 0x%08x, code (lis 0x%04x / addi %d) 0x%08x - the code value is '
                 'used' % (lst, hi & 0xffff, code - ((hi & 0xffff) << 16), code))
        return code

    def lim(self, key, cap):
        self.cnt[key] += 1
        return self.cnt[key] <= cap

    # -- helpers
    def u16(self, a):
        b = self.ml.mem.read(a, 2) if a else None
        return struct.unpack('>H', b)[0] if b and len(b) == 2 else None

    def s32(self, a):
        v = self.ml.u32(a)
        return None if v is None else (v - (1 << 32) if v & 0x80000000 else v)

    def player_data(self):
        gt = S.h(self.A['game_tracker']['address'])
        lara = self.ml.u32(gt + S.h(self.A['game_tracker']['player_instance']))
        return self.ml.u32(lara + 0x50) if lara else None

    def box_ids(self, box):
        """markup id as TU 0x82148870 reads it (record s16 +0x2e, else item u16 +0x48), record id, item id, type"""
        mk, ms = self.A['move_markup'], self.A['move_search']
        rec = self.ml.u32(box + S.h(mk['record'])) if box else None
        item = self.ml.u32(box + S.h(mk['item'])) if box else None
        rid = self.ml.s16(rec + S.h(mk['record_id'])) if rec else None
        iid = self.u16(item + S.h(ms['item_id'])) if item else None
        mid = rid if rec else iid
        ty = self.ml.s8(item + S.h(mk['item_type'])) if item else (self.ml.s8(rec + S.h(mk['record_type'])) if rec else None)
        return rec, item, mid, rid, iid, ty

    def points(self, rec, cap=16):
        """line points of a record (line [rec+0x58], points +0x10 stride 0x10); the count line+0 is unproven on the TU
        (raw value shown), so at most `cap` points and 2 when the raw count looks wrong"""
        mk = self.A['move_markup']
        line = self.ml.u32(rec + S.h(mk['record_line'])) if rec else None
        if not line:
            return None, []
        n = self.ml.u32(line)
        k = n if n is not None and 1 <= n <= 64 else 2
        pts = []
        for i in range(min(k, cap)):
            p = self.ml.vec(line + S.h(mk['line_point0']) + S.h(mk['point_stride']) * i)
            pts.append(p if p and fin(*p) else None)
        return n, pts

    def box_valid(self, box):
        """TU 0x8227b430 (= PC 0x5be2f0): flags bit 31 -> invalid; owner [box+0xc]: owner+0x18 & 2 or & 0x20000000 ->
        invalid; with a record and owner+0x2d8 != 0: owner+0x14 & 0x800 -> invalid"""
        fl = self.ml.u32(box + 0x28)
        if fl is None:
            return None, '?'
        if fl & 0x80000000:
            return False, 'flags bit 31'
        owner = self.ml.u32(box + 0xc)
        if not owner:
            return True, 'ok'
        o18 = self.ml.u32(owner + 0x18)
        if o18 is None:
            return None, 'owner +0x18 ?'
        if o18 & 0x2 or o18 & 0x20000000:
            return False, 'owner +0x18 0x%x' % o18
        rec = self.ml.u32(box + 0x20)
        if rec and self.ml.u32(owner + 0x2d8):
            o14 = self.ml.u32(owner + 0x14)
            if o14 is None:
                return None, 'owner +0x14 ?'
            if o14 & 0x800:
                return False, 'owner +0x14 0x800'
        return True, 'ok'

    def seg_range(self, box, ty, seg):
        """segment range of the search (0x823faab8..0x823faaf4) for the TU vein types 21 / 22 / 23 (tuning block
        [P+0x5c0] + 0 / 0xa0 / 0x140, P = player data); other types go through the flag switch 0x8229eb78 - '?'"""
        ms = self.A['move_search']
        if ty not in (21, 22, 23):
            return None, '? (type %s: flag switch 0x8229eb78 not decoded)' % ty
        P = self.player_data()
        base = self.ml.u32(P + S.h(ms['type_tuning_ptr'])) if P else None
        if not base:
            return None, '? (no tuning block)'
        tb = base + {21: 0, 22: S.h(ms['type_tuning_22']), 23: S.h(ms['type_tuning_23'])}[ty]
        mn, mx = self.s32(tb + S.h(ms['tuning_seg_min'])), self.s32(tb + S.h(ms['tuning_seg_max']))
        cnt = self.ml.u32(tb + S.h(ms['tuning_count']))
        if mn is None or mx is None or cnt is None:
            return None, '?'
        good = (mn < 0 or seg >= mn) and (mx < 0 or seg <= mx) and cnt > 0
        return good, '%s (seg %d in [%d, %d], +0x2c %d)' % ('ok' if good else 'OUT', seg, mn, mx, cnt)

    def box_short(self, box):
        if not box:
            return '0'
        if not (self.ok['move_search'] and self.ml.ok['move_markup']):
            return '0x%08x #? type ?' % box
        rec, item, mid, rid, iid, ty = self.box_ids(box)
        return '0x%08x #%s type %s' % (box, '?' if mid is None else mid, '?' if ty is None else ty)

    def lara_text(self, pos, yaw):
        return 'Lara %.1f %.1f %.1f yaw %.3f' % (pos[0], pos[1], pos[2], yaw if yaw is not None else 0.0)

    # -- every sample (the pad, the search list and the box array live outside the blocks that decide a "changed" sample)
    def poll(self, now, tb, lb):
        pos = (lb.f32(0x20), lb.f32(0x24), lb.f32(0x28))
        if not fin(*pos):
            return
        yaw = lb.f32(S.h(self.A['camera']['lara_yaw']))
        self.ml.last_pos = pos
        for fn in (lambda: self.pad(now), lambda: self.target(now, tb, pos, yaw)):
            try:
                fn()
            except Exception as ex:                      # a bad read must not stop the log
                self.ml.w('[Watch] read error %s: %s' % (type(ex).__name__, ex), now)
        if now - self.mk_at >= 1.0:
            self.mk_at = now
            try:
                self.markup_watch(now, pos)
            except Exception as ex:
                self.ml.w('[Watch] markup read error %s: %s' % (type(ex).__name__, ex), now)

    # -- per changed sample
    def tick(self, now, tb, mb, pos, yaw, m, rec):
        try:
            self.chart(now, tb, mb, m, rec, pos, yaw)
        except Exception as ex:
            self.ml.w('[Watch] chart read error %s: %s' % (type(ex).__name__, ex), now)

    # -- [Target]
    def target(self, now, tb, pos, yaw):
        if not (self.ok['move_search'] and self.ml.ok['move_markup']):
            return
        mt = self.A['move_tracker']
        lst = self.list_addr
        hdr = self.ml.mem.read(lst, 12)
        if not hdr or len(hdr) < 12:
            return
        count, cap, data = struct.unpack('>III', hdr)
        n = min(count, MAX_CAND) if count < 0x10000 else 0
        raw = self.ml.mem.read(data, n * 8) if n and data else b''
        raw = raw if raw and len(raw) == n * 8 else b''
        a64, c94 = tb.u32(S.h(mt['jump_target_box'])), tb.u32(S.h(mt['attach_box']))
        sig = (count, raw)
        if sig == self.t_sig and a64 == self.t_a64:
            return
        self.t_sig, self.t_a64 = sig, a64
        if not count:                                    # empty list: no search with candidates (or reset to 0)
            return
        self.t_n += 1
        if not self.lim('target', 20000):
            return
        cands = [struct.unpack_from('>II', raw, 8 * k) for k in range(len(raw) // 8)]
        rows, ids = [], []
        for k, (box, seg) in enumerate(cands):
            rec, item, mid, rid, iid, ty = self.box_ids(box)
            ids.append('?' if mid is None else str(mid))
            fl = self.ml.u32(box + 0x28)
            owner = self.ml.u32(box + 0xc)
            npts, pts = self.points(rec, cap=seg + 2 if seg < 64 else 2)
            p0 = pts[seg] if seg < len(pts) else None
            p1 = pts[seg + 1] if seg + 1 < len(pts) else None
            flat, dz = seg_dist(pos, p0, p1) if not owner else (None, None)
            skip32 = self.ml.u8(rec + 0x32) if rec else None
            valid, vtxt = self.box_valid(box)
            sr, srtxt = self.seg_range(box, ty, seg)
            if box == a64:
                res = 'CHOSEN (gt+0xa64)'
            elif box == c94:
                res = 'attach box gt+0xc94 (in the exclusion list Q+0x70 unless X+0x2c & 0x10, PC row R11)'
            elif skip32 == 1:
                res = 'dropped: record +0x32 == 1'
            elif valid is False:
                res = 'dropped: not valid (%s)' % vtxt
            elif sr is False:
                res = 'dropped: segment out of range'
            else:
                res = 'not chosen (class filter X+0x94 / exclusion list / arc test: search stack values ?)'
            pt = lambda p: '%.1f %.1f %.1f' % p if p else '?'
            rows.append('[Target]   cand %d/%d: box 0x%08x #%s (rec #%s item #%s) type %s flags 0x%08x owner %s seg %d '
                        'p0 %s p1 %s (point count raw %s) | flat %s dz %s (computed) | rec+0x32 %s, valid %s, seg range %s '
                        '| %s' % (
                            k + 1, len(cands), box, '?' if mid is None else mid, '?' if rid is None else rid,
                            '?' if iid is None else iid, '?' if ty is None else ty, fl or 0,
                            ("0x%08x '%s'" % (owner, self.ml.obj_name(owner))) if owner else '-', seg, pt(p0), pt(p1),
                            '?' if npts is None else npts, '?' if flat is None else '%.1f' % flat,
                            '?' if dz is None else '%+.1f' % dz, '?' if skip32 is None else skip32, vtxt, srtxt, res))
        mtb = self.A['move_tracker']
        self.ml.w('[Target] search #%d in %s: %d candidate(s)%s (list 0x%08x cap %d), ids {%s}, result gt+0xa64 %s, attach '
                  'gt+0xc94 %s, T+0xb00 %s T+0xc90 %s, %s (xbox: last search of any caller, TU 0x823fb314 / 0x8241e79c)' % (
                      self.t_n, self.ml.p_txt, count, '' if count <= MAX_CAND else ' (first %d shown)' % MAX_CAND, lst, cap,
                      ' '.join(ids), self.box_short(a64), self.box_short(c94), tb.u32(S.h(mtb['kind_a_id'])),
                      tb.u32(S.h(mtb['kind_b_id'])), self.lara_text(pos, yaw)), now)
        for r in rows:
            self.ml.w(r, now)

    # -- [Markup]
    def boxes(self):
        ms = self.A['move_search']
        mgr = self.ml.u32(S.h(ms['markup_manager_ptr']))
        n = self.ml.u32(mgr + S.h(ms['box_count'])) if mgr else None
        arr = self.ml.u32(mgr + S.h(ms['box_array'])) if mgr else None
        if not n or not arr or n > MAX_BOXES:
            return mgr, n, arr, b''
        st = S.h(ms['box_stride'])
        raw = b''
        while len(raw) < n * st:
            part = self.ml.mem.read(arr + len(raw), min(0x10000, n * st - len(raw)))
            if not part:
                break
            raw += part
        return mgr, n, arr, raw

    def markup_watch(self, now, pos):
        if not (self.ok['move_search'] and self.ml.ok['move_markup']):
            return
        mgr, n, arr, raw = self.boxes()
        st = S.h(self.A['move_search']['box_stride'])
        live = set()
        for i in range(len(raw) // st):
            r, it = struct.unpack_from('>II', raw, i * st + 0x20)
            if r or it:
                live.add((i, r, it))
        sig = frozenset(live)
        if self.mk_sig is None:
            self.mk_sig, self.mk_count = sig, len(live)
            self.ml.w('[Markup] start: %d box slot(s), %d in use (manager 0x%08x, array 0x%08x)' % (
                n or 0, len(live), mgr or 0, arr or 0), now)
            self.dump(now, pos, self.radius_m, 'start')
            return
        if sig == self.mk_sig:
            return
        add, gone = len(sig - self.mk_sig), len(self.mk_sig - sig)
        self.ml.w('[Markup] box set changed: %d -> %d in use (+%d / -%d) = a unit loaded / unloaded; unit name ? (TU box '
                  '+0x3c stream unit not proven)' % (self.mk_count, len(live), add, gone), now)
        self.mk_sig, self.mk_count = sig, len(live)
        self.dump(now, pos, self.radius_m, 'unit change')

    def dump(self, now, pos, radius_m, why):
        if not (self.ok['move_search'] and self.ml.ok['move_markup']):
            self.ml.w('[Markup] dump %s: move_search / move_markup not proven - no dump' % why, now)
            return 0
        mgr, n, arr, raw = self.boxes()
        st = S.h(self.A['move_search']['box_stride'])
        ru = radius_m * UNITS_PER_M
        near = []
        for i in range(len(raw) // st):
            box = arr + i * st
            r, it = struct.unpack_from('>II', raw, i * st + 0x20)
            if not (r or it):
                continue
            owner = struct.unpack_from('>I', raw, i * st + 0xc)[0]
            d = None
            if owner:
                op = self.ml.vec(owner + 0x20)
                if op and fin(*op):
                    d = math.dist(op, pos)
            else:
                _, pts = self.points(r)
                ds = [seg_dist(pos, pts[k], pts[k + 1] if k + 1 < len(pts) else None) for k in range(len(pts))]
                ds = [math.hypot(a, b) for a, b in ds if a is not None]
                d = min(ds) if ds else None
            if d is not None and d <= ru:
                near.append((d, i, box))
        near.sort()
        self.ml.w('[Markup] dump %s: %d box(es) within %.0f m (%.0f u, %.0f u/m) of Lara %.1f %.1f %.1f, of %d slot(s)' % (
            why, len(near), radius_m, ru, UNITS_PER_M, pos[0], pos[1], pos[2], n or 0), now)
        for d, i, box in near[:200]:
            self.box_dump(now, i, box, d)
        if len(near) > 200:
            self.ml.w('[Markup]   ... %d more not shown (cap 200)' % (len(near) - 200), now)
        return len(near)

    def box_dump(self, now, i, box, d):
        mk = self.A['move_markup']
        rec, item, mid, rid, iid, ty = self.box_ids(box)
        fl = self.ml.u32(box + 0x28) or 0
        owner = self.ml.u32(box + 0xc)
        npts, pts = self.points(rec)
        b50 = self.ml.u8(item + 0x50) if item else None
        bone = self.ml.s16(rec + S.h(mk['record_bone'])) if rec else None
        ptxt = ' '.join('(%.1f %.1f %.1f)' % p if p else '(?)' for p in pts)
        self.ml.w("[Markup]   box %d 0x%08x #%s rec #%s item #%s type %s flags 0x%08x%s%s owner %s bone %s dist %.0f | item "
                  "+0x50 %s | points (count raw %s%s) %s" % (
                      i, box, '?' if mid is None else mid, '?' if rid is None else rid, '?' if iid is None else iid,
                      '?' if ty is None else ty, fl, ' PERCH' if fl & 0x20000 else '', ' PILLAR' if fl & 0x10 else '',
                      ("0x%08x '%s' (points in the owner frame)" % (owner, self.ml.obj_name(owner))) if owner else '-',
                      '?' if bone is None else bone, d, '?' if b50 is None else '0x%02x' % b50,
                      '?' if npts is None else npts, '' if npts is not None and 1 <= npts <= 64 else ', 2 read', ptxt), now)
        self.ml.w('[Markup]     raw box +0x00 %s' % hexw(self.ml.mem.read(box, 0x40)), now)
        if rec:
            self.ml.w('[Markup]     raw rec 0x%08x +0x00 %s' % (rec, hexw(self.ml.mem.read(rec, 0x5c))), now)
        if item:
            self.ml.w('[Markup]     raw item 0x%08x +0x00 %s' % (item, hexw(self.ml.mem.read(item, 0xb0))), now)

    # -- [Pad]
    def stick(self):
        if not self.ok['move_pad']:
            return None
        mp = self.A['move_pad']
        own = self.ml.u32(S.h(mp['stick_owner_ptr']))
        inp = self.ml.u32(own + S.h(mp['stick_input_offset'])) if own else None
        if not inp:
            return None
        x, y, mg = (self.ml.f32(inp + S.h(mp[k])) for k in ('stick_x', 'stick_y', 'stick_magnitude'))
        return (x, y, mg) if fin(x, y, mg) else None

    def pad(self, now):
        bits = self.ml.action52()
        st = self.stick()
        rise = bits is not None and bits & 0x10 and not (self.pd_bits is not None and self.pd_bits & 0x10)
        if rise:
            self.pd_presses += 1
        moved = st is not None and (self.pd_stick is None or abs(st[0] - self.pd_stick[0]) > 0.05 or
                                    abs(st[1] - self.pd_stick[1]) > 0.05 or (st[2] > 0.1) != (self.pd_stick[2] > 0.1))
        if bits == self.pd_bits and not (moved and now - self.pd_at >= 0.1):
            return
        if not self.lim('pad', 30000):
            return
        rec52 = None
        if bits != self.pd_bits and self.ml.ok['move_input']:
            mi = self.A['move_input']
            mgr = self.ml.u32(S.h(mi['manager_ptr']))
            sset = self.ml.u32(mgr + S.h(mi['action_set_offset'])) if mgr else None
            base = self.ml.u32(sset) if sset else None
            rec52 = self.ml.mem.read(base + mi['jump_action'] * S.h(mi['action_stride']), 0x30) if base else None
        self.pd_bits, self.pd_at = bits, now
        if st is not None:
            self.pd_stick = st
        stx = ('stick x %.3f y %.3f mag %.3f dir %.0f deg' % (st[0], st[1], st[2], math.degrees(math.atan2(st[0], st[1])))
               if st else 'stick ?')
        self.ml.w('[Pad] action 52 %s%s | %s (I = [[0x829ca64c]+0xb0] +0 / +4 / +0x18) | raw XInput A ? stick ? (host '
                  'pad)%s in %s' % (
                      self.ml.bits_text(bits), ' A press #%d' % self.pd_presses if rise else '', stx,
                      (' | action 52 record %s' % hexw(rec52)) if rec52 else '', self.ml.p_txt), now)

    # -- [Chart]
    def transitions_to(self, m, rec, target, depth=8):
        mc = self.A['move_chart']
        chart = self.ml.u32(m + 4)
        tarr = self.ml.u32(chart + S.h(mc['chart_transitions_offset'])) if chart else None
        rarr = self.ml.u32(chart + S.h(self.A['lara_record']['record_array_offset'])) if chart else None
        out, r, lvl = [], rec, 0
        while r and lvl < depth and tarr:
            n = self.u16(r + S.h(mc['record_transition_count'])) or 0
            lst = self.ml.u32(r + S.h(mc['record_transition_list']))
            for k in range(min(n, 64)):
                ti = self.ml.s16(lst + 2 * k) if lst else None
                if ti is None or ti < 0:
                    continue
                t = self.ml.u32(tarr + 4 * ti)
                tg = self.ml.s16(t) if t else None
                if tg is None or (tg & 0xffff) != target:
                    continue
                out.append('%s slot %d: %s' % ('own' if lvl == 0 else 'parent %d' % lvl, ti, self.trans_text(t)))
            par = self.ml.s16(r + S.h(mc['record_parent']))
            r = self.ml.u32(rarr + 4 * par) if par is not None and par >= 0 and rarr else None
            lvl += 1
        return out

    def trans_text(self, t):
        mc, mm = self.A['move_chart'], self.A['move_machine']
        nk = self.u16(t + S.h(mm['pending_kind_count'])) or 0
        kl = self.ml.u32(t + S.h(mm['pending_kind_list']))
        kinds = [self.u16(kl + 2 * i) for i in range(min(nk, 8))] if kl else []
        nc = self.u16(t + S.h(mc['transition_condition_count'])) or 0
        cl = self.ml.u32(t + S.h(mc['transition_condition_list']))
        cs = S.h(mc['condition_size'])
        conds = []
        for i in range(min(nc, 12)):
            b = self.ml.mem.read(cl + cs * i, cs) if cl else None
            if not b or len(b) < 8:
                break
            k, cid, v, f = struct.unpack('>HHHB', b[:7])
            conds.append('{%d,%d,%d%s}' % (k, cid, v, ',NOT' if f & 1 else '' if not f else ',f%d' % f))
        return 'kinds [%s] conds %s' % (' '.join(str(k) for k in kinds), ' '.join(conds) if conds else '-')

    def chart(self, now, tb, mb, m, rec, pos, yaw):
        idx = self.ml.p_idx
        pend = mb.u32(S.h(self.A['move_machine']['pending']))
        if self.ch_idx is None or rec == self.ch_rec:
            self.ch_idx, self.ch_rec, self.ch_pend = idx, rec, pend
            return
        mt = self.A['move_tracker']
        a64, c94 = tb.u32(S.h(mt['jump_target_box'])), tb.u32(S.h(mt['attach_box']))
        lr = self.A['lara_record']
        n = self.ml.s16(rec + S.h(lr['record_state_count_offset'])) if rec else None
        lst = self.ml.u32(rec + S.h(lr['record_state_list_offset'])) if rec else None
        sids = [str((self.ml.s16(lst + 2 * i) or 0) & 0xffff) for i in range(min(n, 8))] if n and lst and n > 0 else []
        via = 'transition ?'
        if self.ok['move_chart'] and idx is not None:
            tr = self.transitions_to(m, self.ch_rec, idx)
            buf = ''
            if self.ch_pend:
                tg = self.ml.s16(self.ch_pend)
                if tg is not None and (tg & 0xffff) == idx:
                    buf = 'FROM THE BUFFER %s; ' % self.ml.pend_text(self.ch_pend)
            via = buf + ('; '.join(tr[:6]) if tr else 'no transition of the old record or its parents leads here '
                         '(script / forced set)') + (' (+%d more)' % (len(tr) - 6) if len(tr) > 6 else '')
        if self.lim('chart', 20000):
            self.ml.w('[Chart] machine 0x%08x record %s -> %s (Lara states [%s]; +0xa64 0x%08x, attach box +0xc94 0x%08x) | '
                      'xbox: %s, gt+0xa64 %s, gt+0xc94 %s, pending before %s, %s | via %s' % (
                          m, self.ch_idx if self.ch_idx is not None else -1, idx if idx is not None else -1,
                          ' '.join(sids), a64 or 0, c94 or 0, self.ml.p_txt, self.box_short(a64), self.box_short(c94),
                          self.ml.pend_text(self.ch_pend), self.lara_text(pos, yaw), via), now)
        self.ch_idx, self.ch_rec, self.ch_pend = idx, rec, pend

    # -- tester commands (run on the sampling thread)
    def command(self, line, pos=None):
        parts = line.strip().split(None, 1)
        if not parts:
            return ['empty command']
        cmd, rest = parts[0].lower(), (parts[1] if len(parts) > 1 else '')
        if cmd == 'mark':
            self.marks = getattr(self, 'marks', 0) + 1
            text = rest or '#%d' % self.marks
            self.ml.w('[Mark] %s | mark %d, %s in %s' % (text, self.marks, self.lara_text(pos, None) if pos else 'Lara ?',
                                                          self.ml.p_txt))
            return ['marked: %s' % text]
        if cmd == 'markup':
            try:
                r = float(rest) if rest else self.radius_m
            except ValueError:
                return ['markup [radius in m]: %r is no number' % rest]
            if pos is None:
                return ['markup: Lara position not readable']
            k = self.dump(time.time(), pos, r, 'command')
            return ['markup: %d box(es) within %.0f m written to the move log' % (k, r)]
        if cmd == 'status':
            return ['moves: %d changed sample(s), %d line(s), record %s, file %s' % (
                self.ml.samples, self.ml.nlines, self.ml.p_txt, self.ml.path)]
        return ['unknown command %r (mark <text> | markup [m] | status)' % cmd]


class Commands:
    """tester input: lines typed into the console (stdin) and lines sent to 127.0.0.1:<port> (truxenia_cmd.py --port);
    both go into one queue that the sampling loop works off - so all reads and writes stay on one thread"""

    def __init__(self, log, port=DEFAULT_PORT, use_stdin=True):
        self.q = queue.Queue()
        self.log = log
        self.port = port
        self.stop = threading.Event()
        if port:
            threading.Thread(target=self.serve, daemon=True).start()
        if use_stdin:
            threading.Thread(target=self.read_stdin, daemon=True).start()

    def read_stdin(self):
        while not self.stop.is_set():
            try:
                ln = sys.stdin.readline()
            except Exception:
                return
            if not ln:
                return
            if ln.strip():
                self.q.put((ln.strip(), None))

    def serve(self):
        try:
            srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            srv.bind(('127.0.0.1', self.port))
            srv.listen(4)
            srv.settimeout(0.5)
        except OSError as ex:
            self.log.w('E', 'move log command port %d: %s (commands only from the console)' % (self.port, ex))
            return
        self.log.w('I', 'move log commands on 127.0.0.1:%d (mark <text> | markup [m] | status)' % self.port)
        while not self.stop.is_set():
            try:
                c, _ = srv.accept()
            except socket.timeout:
                continue
            except OSError:
                break
            threading.Thread(target=self.client, args=(c,), daemon=True).start()
        srv.close()

    def client(self, c):
        try:
            c.settimeout(10.0)
            data = b''
            while not data.endswith(b'\n'):
                chunk = c.recv(4096)
                if not chunk:
                    break
                data += chunk
            box = queue.Queue()
            self.q.put((data.decode('utf-8', 'replace').strip(), box))
            try:
                ans = box.get(timeout=8.0)
            except queue.Empty:
                ans = ['no answer within 8 s (move log busy?)']
            c.sendall(('\n'.join(ans) + '\n.\n').encode('utf-8'))
        except OSError:
            pass
        finally:
            c.close()

    def pending(self):
        out = []
        while True:
            try:
                out.append(self.q.get_nowait())
            except queue.Empty:
                return out


# ------------------------------------------------------------------------------------------------------------- selftest
def fake_setup(fm, A):
    """adds to tools/truxenia_moves.FakeMem: the search list with two candidates (a vein box and a ledge box of the
    goo room), the MarkupManager box array, items with ids, the player data tuning block of type 22, the stick
    object, transitions of record 311 -> 1477 with kinds and conditions. Invented test values."""
    ms, mp, mc = A['move_search'], A['move_pad'], A['move_chart']
    mgr, arr = 0x4c000000, 0x4c100000
    fm.zero(mgr, 0x40); fm.zero(arr, 4 * 0x40)
    fm.w32(S.h(ms['markup_manager_ptr']), mgr); fm.w32(mgr + 0x18, 4); fm.w32(mgr + 0x20, arr)
    boxes = []
    specs = [(2528, 22, 0x00400000, ((23337.1, -4671.7, -11586.8), (23180.0, -4671.7, -12228.6), (23021.0, -4671.7, -12870.4))),
             (2527, 1, 0x40000009, ((23580.7, -4671.7, -10971.8), (22889.7, -4671.7, -10971.8))),
             (2566, 1, 0x40000009, ((21228.4, -4671.7, -8127.4), (20183.1, -4039.6, -8127.4)))]
    for k, (iid, ty, fl, pts) in enumerate(specs):
        box, rec, item, line = arr + k * 0x40, 0x4c200000 + k * 0x100, 0x4c300000 + k * 0x100, 0x4c400000 + k * 0x100
        fm.zero(rec, 0x60); fm.zero(item, 0xb0); fm.zero(line, 0x10 + 0x10 * len(pts))
        fm.w32(box + 0x20, rec); fm.w32(box + 0x24, item); fm.w32(box + 0x28, fl)
        fm.w16(rec + 0x2e, iid); fm.m[rec + 0x33] = ty; fm.w32(rec + 0x58, line)
        fm.w16(item + 0x48, iid); fm.m[item + 0x4d] = ty; fm.m[item + 0x50] = 2 if iid == 2566 else 0
        fm.w32(line, len(pts))
        for i, p in enumerate(pts):
            for j, v in enumerate(p):
                fm.wf(line + 0x10 + 0x10 * i + 4 * j, v)
        boxes.append(box)
    lst, data = S.h(ms['list']), 0x4c500000
    fm.zero(lst, 12); fm.zero(data, 0x40)
    fm.w32(lst + 8, data); fm.w32(lst + 4, 8)
    # player data P = [Lara+0x50], tuning [P+0x5c0] + 0xa0 (type 22): segment range [0, 1], +0x2c 1
    P, tun = 0x4c600000, 0x4c700000
    fm.zero(P, 0x600); fm.zero(tun, 0x200)
    fm.w32(fm.lara + 0x50, P); fm.w32(P + 0x5c0, tun)
    fm.w32(tun + 0xa0 + 0x78, 0); fm.w32(tun + 0xa0 + 0x7c, 1); fm.w32(tun + 0xa0 + 0x2c, 1)
    # stick object: [[0x829ca64c]+0xb0] -> I
    own, inp = 0x4c800000, 0x4c900000
    fm.zero(own, 0x100); fm.zero(inp, 0x40)
    fm.w32(S.h(mp['stick_owner_ptr']), own); fm.w32(own + 0xb0, inp)
    # chart: transitions array [chart+0x10]; record 311 -> slot 5 (target 1477, kinds [7], conds {150,152,52}
    # {2000,1046,1}); record 1477 -> slot 6 (target 1486, kinds [], {400,405,450})
    tarr = 0x4ca00000
    fm.zero(tarr, 0x40); fm.w32(fm.chart + 0x10, tarr)
    for slot, src, tgt, kinds, conds in ((5, 311, 1477, (7,), ((150, 152, 52, 0), (2000, 1046, 1, 0))),
                                         (6, 1477, 1486, (), ((400, 405, 450, 0),))):
        t, kl, cl = 0x4cb00000 + slot * 0x100, 0x4cb00000 + slot * 0x100 + 0x20, 0x4cb00000 + slot * 0x100 + 0x40
        fm.zero(t, 0x100)
        fm.w32(tarr + 4 * slot, t); fm.w16(t, tgt); fm.w16(t + 2, len(kinds)); fm.w16(t + 4, len(conds))
        fm.w32(t + 8, kl); fm.w32(t + 0xc, cl)
        for i, kd in enumerate(kinds):
            fm.w16(kl + 2 * i, kd)
        for i, (ck, cid, cv, cf) in enumerate(conds):
            fm.w16(cl + 8 * i, ck); fm.w16(cl + 8 * i + 2, cid); fm.w16(cl + 8 * i + 4, cv); fm.m[cl + 8 * i + 6] = cf
        r = fm.rec[src]
        fm.w16(r + 0xe, 1); fm.w32(r + 0x1c, r + 0x38); fm.w16(r + 0x38, slot); fm.w16(r + 6, 0xffff)
    if 1486 not in fm.rec:
        r = 0x46000000 + 1486 * 0x40
        fm.zero(r, 0x40); fm.w32(fm.arr + 4 * 1486, r); fm.w16(r + 6, 0xffff); fm.rec[1486] = r
    return {'boxes': boxes, 'list': lst, 'data': data, 'stick': inp}


def selftest_x(fm, A, log, path, ml_class):
    """the xmove lines on the B3 FakeMem: returns 0 if every expected line came"""
    import truxenia_moves as MV
    env = fake_setup(fm, A)
    ok_all = {s: True for s in MV.MOVE_SECTIONS + X_SECTIONS}
    ml = ml_class(fm, A, MV.NullLog(), path, ok_all, rotate_bytes=32768)
    t = [2000.0]
    trk, mac = fm.trk, fm.mac
    acts = 0x4a002000 + 52 * 0x30
    vein, ledge = env['boxes'][0], env['boxes'][1]

    def step(fn=None, dt=0.033):
        if fn:
            fn()
        t[0] += dt
        ml.tick(t[0])

    step(lambda: (fm.set_rec(311), fm.set_pos(23337.0, -4600.0, -11466.0), fm.w32(acts, 0), fm.w32(trk + 0xa64, 0),
                  fm.w32(trk + 0xc94, ledge)))
    step()
    # search with two candidates: the vein (segment 0) and the ledge (segment 0)
    step(lambda: (fm.w32(env['list'], 2), fm.w32(env['data'], vein), fm.w32(env['data'] + 4, 0),
                  fm.w32(env['data'] + 8, ledge), fm.w32(env['data'] + 12, 0), fm.w32(trk + 0xa64, vein)))
    # A pressed (two presses), stick up / right
    step(lambda: (fm.w32(acts, 0x14), fm.wf(env['stick'], 0.30), fm.wf(env['stick'] + 4, 0.95), fm.wf(env['stick'] + 0x18, 1.0)))
    step(lambda: fm.w32(acts, 0x4), dt=0.2)
    step(lambda: fm.w32(acts, 0x0), dt=0.2)
    step(lambda: fm.w32(acts, 0x14), dt=0.2)
    # docking 311 -> 1477 through the buffered transition slot 5
    step(lambda: (fm.w32(mac + 0x524, 0x4cb00000 + 5 * 0x100), fm.w32(acts, 0x4)))
    step(lambda: (fm.set_rec(1477), fm.w32(trk + 0xc94, vein), fm.w32(trk + 0xa64, 0), fm.w32(mac + 0x524, 0)))
    step(lambda: fm.set_rec(1486))
    # a unit load: a fourth box slot becomes used
    step(lambda: (fm.zero(env['boxes'][0] + 3 * 0x40, 0x40), fm.w32(env['boxes'][0] + 3 * 0x40 + 0x20,
                                                                      fm.u32m(env['boxes'][2] + 0x20))), dt=1.1)
    ans_mark = ml.x.command('mark jetzt Sprung nach rechts', (23337.0, -4600.0, -11466.0))
    ans_markup = ml.x.command('markup 40', (23337.0, -4600.0, -11466.0))
    ans_bad = ml.x.command('markup abc', (23337.0, -4600.0, -11466.0))
    import truxenia_cmd as C                              # the port path: truxenia_cmd.py --port N mark <text>
    cm = Commands(MV.NullLog(), port=47019, use_stdin=False)
    time.sleep(0.3)
    res = {}
    th = threading.Thread(target=lambda: res.setdefault('a', C.send('mark ueber den Port', 47019)), daemon=True)
    th.start()
    t_end = time.time() + 6.0
    while th.is_alive() and time.time() < t_end:
        for line, box in cm.pending():
            ans = ml.x.command(line, (23337.0, -4600.0, -11466.0))
            if box is not None:
                box.put(ans)
        time.sleep(0.05)
    cm.stop.set()
    for k in range(300):                                  # enough lines to force a rotation (32 KiB per part)
        ml.w('[Mark] filler %d %s' % (k, 'x' * 100))
    ml.close()
    text = '\n'.join(ml.lines)
    ok = True

    def need(cond, what):
        nonlocal ok
        if not cond:
            ok = False
            log.w('E', 'xmove selftest: %s' % what)

    need('[Target] search #1 in 311 []: 2 candidate(s)' in text and 'ids {2528 2527}' in text, 'target header with ids')
    need('result gt+0xa64 0x%08x #2528 type 22' % vein in text, 'target result = vein box')
    need('cand 1/2: box 0x%08x #2528 (rec #2528 item #2528) type 22' % vein in text and 'CHOSEN (gt+0xa64)' in text,
         'candidate 1 chosen')
    need('seg range ok (seg 0 in [0, 1], +0x2c 1)' in text, 'vein segment range from the type-22 tuning block')
    need('cand 2/2: box 0x%08x #2527' % ledge in text and 'attach box gt+0xc94' in text, 'candidate 2 = attach box')
    need('flat 71.7 dz -121.2 (computed)' in text, 'flat distance / height to the vein segment')
    need('[Pad] action 52 0x14 held PRESSED A press #1 | stick x 0.300 y 0.950 mag 1.000' in text, 'pad press #1 + stick')
    need('A press #2' in text, 'second A press counted')
    need('| action 52 record 00000014' in text, 'raw action record')
    need('[Chart] machine 0x%08x record 311 -> 1477 (Lara states [2102]' % mac in text, 'chart line in the TruRockVein layout')
    need('via FROM THE BUFFER 0x4cb00500 -> 1477 kinds [7]; own slot 5: kinds [7] conds {150,152,52} {2000,1046,1}' in text,
         'chart transition with kinds and conditions')
    need('record 1477 -> 1486' in text and 'own slot 6: kinds [] conds {400,405,450}' in text, 'second chart line')
    need('[Markup] start: 4 box slot(s), 3 in use' in text, 'markup start')
    need('[Markup] box set changed: 3 -> 4 in use (+1 / -0)' in text, 'markup unit change')
    need("box 0 0x%08x #2528 rec #2528 item #2528 type 22 flags 0x00400000 owner - bone 0" % vein in text,
         'markup interpreted line')
    need('item +0x50 0x02' in text and 'raw item 0x4c300200 +0x00' in text, 'item +0x50 and raw item hex')
    ans_mark2 = ml.x.command('mark', (23337.0, -4600.0, -11466.0))
    text = '\n'.join(ml.lines)
    need(ans_mark == ['marked: jetzt Sprung nach rechts'] and '[Mark] jetzt Sprung nach rechts | mark 1, Lara 23337.0' in text
         and ans_mark2 == ['marked: #3'], 'mark command (with text, numbered without)')
    need(res.get('a') == ['marked: ueber den Port'] and '[Mark] ueber den Port | mark 2' in text,
         'mark over the command port: %r' % res.get('a'))
    need(ans_markup[0].startswith('markup: 4 box(es) within 40 m') and 'dump command: 4 box(es)' in text, 'markup command')
    need(ans_bad[0].startswith('markup [radius in m]'), 'markup with a bad radius refused')
    need(ml.parts >= 2 and os.path.exists(ml.path), 'log rotation (%d part(s), %s)' % (ml.parts, ml.path))
    ml2 = ml_class(fm, A, MV.NullLog(), None, {s: True for s in MV.MOVE_SECTIONS})
    need(any('section move_search: proof words differ' in x for x in ml2.lines) and ml2.x.stick() is None,
         'unproven xmove sections reported and off')
    # the list address: lis 0x8302 + addi -0x50d8 = 0x8301af28 (signed immediate); a wrong file value is replaced
    need(addr_from_lis_addi(0x3d608302, 0x3aabaf28) == 0x8301af28 == S.h(A['move_search']['list']),
         'search list address = lis / addi with a signed immediate (0x8301af28)')
    import copy
    A3 = copy.deepcopy(A)
    A3['move_search']['list'] = '0x8302af28'
    ml3 = ml_class(fm, A3, MV.NullLog(), None, ok_all)
    need(ml3.x.list_addr == 0x8301af28 and any('address file 0x8302af28, code (lis 0x8302 / addi -20696) 0x8301af28'
                                               in x for x in ml3.lines), 'wrong list address in the file corrected')
    log.w('I', 'xmove selftest %s (%d lines, %d part(s), %s)' % ('PASSED' if ok else 'FAILED', len(ml.lines), ml.parts, path))
    return 0 if ok else 1
