"""TruGhost network protocol v0: reference implementation, test sender / listener and self test (no game needed).

TruGhost.asi (src/asi/TruGhost) shows a remote player as a "ghost" in the same level: every peer sends its own
player state as one fixed UDP datagram per tick, nothing else. This file is the reference for that datagram; the
plugin's validator must give the same verdict for every packet (checked with the vectors written by `vectors`).

Packet v0, 48 bytes, little endian:
  +0   4  magic "TRGH"
  +4   1  version = 0
  +5   1  kind = 1 (player state)
  +6   2  length = 48 (the whole datagram)
  +8   4  room (u32, both peers set the same number; not a secret, only keeps sessions apart)
  +12  4  seq (u32, +1 per packet)
  +16  4  time_ms (u32, sender clock, used for nothing but logging)
  +20  2  main_unit (u16, id of the sender's main stream unit - positions are relative to it; 0xffff = none)
  +22  2  player_unit (u16, the unit the sender's player is in; 0xffff = none)
  +24 12  x, y, z (3 x f32)
  +36  4  yaw (f32, radians)
  +40  2  anim (u16, animation id of section 0, 0xffff = unknown; a compare / log value only)
  +42  2  flags (u16, bit 0 = playing (in a level); every other bit must be 0)
  +44  4  crc32 (IEEE, over bytes 0..43)
No names, paths, account or machine data. A receiver uses no field as a pointer, an address, a copy length or an
unchecked index.

Usage (from the repository root):
  ../bin/pyt -t 110 tools/ghost_net.py selftest
  ../bin/pyt -t 110 tools/ghost_net.py vectors --out FILE
  ../bin/pyt -t 110 tools/ghost_net.py synth --out TRACE [--seconds 20] [--rate 20] [--unit N] [--centre X,Y,Z]
                                             [--radius R]
  ../bin/pyt -t 110 tools/ghost_net.py send TRACE [--to 127.0.0.1:47800] [--from 127.0.0.1:47801] [--room N]
                                            [--unit N] [--offset X,Y,Z] [--loop N] [--max-seconds S]
  ../bin/pyt -t 110 tools/ghost_net.py listen [--bind 127.0.0.1:47801] [--peer 127.0.0.1:47800] [--room N]
                                              [--seconds S] [--count N]
`send` and `listen` end by themselves and refuse every address outside 127.0.0.0/8 unless --allow-remote is given;
0.x.x.x (every network card) and 224.x.x.x and above (multicast, reserved) are refused always, as in the plugin.
A trace is a text file: one line "time_ms,main_unit,player_unit,x,y,z,yaw,anim,flags" per sample ('#' = comment);
the plugin writes the same format with [Ghost] Record=1.
Exit code: 0 ok, 1 a self-test check failed / nothing received, 2 usage error.
"""
import math
import os
import socket
import struct
import sys
import time
import zlib

MAGIC = b'TRGH'
VERSION = 0
KIND_STATE = 1
PACKET_LEN = 48
LAYOUT = '<4sBBHIIIHH3ffHHI'
FLAG_PLAYING = 1
UNIT_NONE = 0xffff
UNIT_MAX = 0x7fff
ANIM_UNKNOWN = 0xffff
ANIM_MAX = 4095
POS_LIMIT = 500000.0
YAW_LIMIT = 100.0
RATE_PER_SECOND = 60          # packets a receiver takes per second (token bucket of the same size)
SILENCE_MS = 3000             # after this silence any sequence number is taken (the peer restarted)
DEFAULT_PORT = 47800          # the plugin's default bind port; the test script uses DEFAULT_PORT + 1

# verdicts, in the order the checks run (the plugin uses the same numbers)
(OK, SHORT, LONG, BAD_MAGIC, BAD_VERSION, BAD_KIND, BAD_LENGTH, BAD_CRC, BAD_ROOM, BAD_FLAGS, BAD_UNIT, NONFINITE,
 RANGE_POS, RANGE_YAW, BAD_ANIM) = range(15)
VERDICTS = ['ok', 'short', 'long', 'magic', 'version', 'kind', 'length', 'crc', 'room', 'flags', 'unit', 'nonfinite',
            'range_pos', 'range_yaw', 'anim']
# receiver drops on top of the packet verdicts
DROP_SENDER, DROP_RATE, DROP_OLD = 100, 101, 102
DROPS = {DROP_SENDER: 'sender', DROP_RATE: 'rate', DROP_OLD: 'old'}

assert struct.calcsize(LAYOUT) == PACKET_LEN


class State:
    """One player state as sent in a packet."""

    def __init__(self, seq=0, time_ms=0, main_unit=UNIT_NONE, player_unit=UNIT_NONE, pos=(0.0, 0.0, 0.0), yaw=0.0,
                 anim=ANIM_UNKNOWN, flags=0, room=0):
        self.seq, self.time_ms, self.main_unit, self.player_unit = seq, time_ms, main_unit, player_unit
        self.pos, self.yaw, self.anim, self.flags, self.room = tuple(pos), yaw, anim, flags, room

    def __repr__(self):
        return ('seq %u t %u unit %u/%u pos %.1f %.1f %.1f yaw %.3f anim %u flags %u' %
                (self.seq, self.time_ms, self.main_unit, self.player_unit, self.pos[0], self.pos[1], self.pos[2],
                 self.yaw, self.anim, self.flags))


def pack_raw(room, seq, time_ms, main_unit, player_unit, pos, yaw, anim, flags, magic=MAGIC, version=VERSION,
             kind=KIND_STATE, length=PACKET_LEN, crc=None):
    """Pack without any check (the self test builds broken packets with it)."""
    body = struct.pack(LAYOUT[:-1], magic, version, kind, length, room & 0xffffffff, seq & 0xffffffff,
                       time_ms & 0xffffffff, main_unit, player_unit, pos[0], pos[1], pos[2], yaw, anim, flags)
    if crc is None: crc = zlib.crc32(body) & 0xffffffff
    return body + struct.pack('<I', crc)


def pack(state):
    """Pack a state; raises ValueError if the result would not pass validate()."""
    try:
        data = pack_raw(state.room, state.seq, state.time_ms, state.main_unit, state.player_unit, state.pos, state.yaw,
                        state.anim, state.flags)
    except (struct.error, OverflowError) as e:    # a field does not fit its width (unit / anim > 16 bit, float too big)
        raise ValueError('state does not fit the protocol: %s' % e)
    verdict, _ = validate(data, state.room)
    if verdict != OK: raise ValueError('state does not fit the protocol: ' + VERDICTS[verdict])
    return data


def validate(data, room):
    """(verdict, State or None). Every check runs before any field is used; the order is part of the protocol."""
    if len(data) < PACKET_LEN: return SHORT, None
    if len(data) > PACKET_LEN: return LONG, None
    (magic, version, kind, length, proom, seq, time_ms, main_unit, player_unit, x, y, z, yaw, anim, flags,
     crc) = struct.unpack(LAYOUT, data)
    if magic != MAGIC: return BAD_MAGIC, None
    if version != VERSION: return BAD_VERSION, None
    if kind != KIND_STATE: return BAD_KIND, None
    if length != PACKET_LEN: return BAD_LENGTH, None
    if crc != (zlib.crc32(data[:PACKET_LEN - 4]) & 0xffffffff): return BAD_CRC, None
    if proom != (room & 0xffffffff): return BAD_ROOM, None
    if flags & ~FLAG_PLAYING: return BAD_FLAGS, None
    if flags & FLAG_PLAYING:
        if main_unit > UNIT_MAX or player_unit > UNIT_MAX: return BAD_UNIT, None
    else:
        if (main_unit > UNIT_MAX and main_unit != UNIT_NONE) or (player_unit > UNIT_MAX and player_unit != UNIT_NONE):
            return BAD_UNIT, None
    for v in (x, y, z, yaw):
        if not math.isfinite(v): return NONFINITE, None
    for v in (x, y, z):
        if abs(v) > POS_LIMIT: return RANGE_POS, None
    if abs(yaw) > YAW_LIMIT: return RANGE_YAW, None
    if anim > ANIM_MAX and anim != ANIM_UNKNOWN: return BAD_ANIM, None
    return OK, State(seq, time_ms, main_unit, player_unit, (x, y, z), yaw, anim, flags, proom)


def seq_newer(seq, last):
    """True if seq is after last in 32-bit wrap-around order."""
    diff = (seq - last) & 0xffffffff
    return diff != 0 and diff < 0x80000000


class Receiver:
    """The receive rules of the plugin: one peer, rate limit, full validation, newest sequence only."""

    def __init__(self, peer, room):
        self.peer, self.room = peer, room
        self.tokens, self.last_fill = float(RATE_PER_SECOND), None
        self.last_seq, self.last_ms = None, None
        self.counts = {}

    def _count(self, code):
        self.counts[code] = self.counts.get(code, 0) + 1
        return code

    def take(self, data, sender, now_ms):
        """(code, State or None); code OK means the state may be used."""
        if sender != self.peer: return self._count(DROP_SENDER), None
        if self.last_fill is not None:
            self.tokens = min(float(RATE_PER_SECOND), self.tokens + (now_ms - self.last_fill) * RATE_PER_SECOND / 1000.0)
        self.last_fill = now_ms
        if self.tokens < 1.0: return self._count(DROP_RATE), None
        self.tokens -= 1.0
        verdict, state = validate(data, self.room)
        if verdict != OK: return self._count(verdict), None
        silent = self.last_ms is None or now_ms - self.last_ms > SILENCE_MS
        if not silent and not seq_newer(state.seq, self.last_seq): return self._count(DROP_OLD), None
        self.last_seq, self.last_ms = state.seq, now_ms
        return self._count(OK), state

    def summary(self):
        names = []
        for code in sorted(self.counts):
            names.append('%s %d' % (VERDICTS[code] if code < len(VERDICTS) else DROPS[code], self.counts[code]))
        return ', '.join(names) if names else 'nothing received'


def lerp_state(a, b, t):
    """Position / yaw between two states (0 = a, 1 = b); yaw goes the short way round."""
    t = min(1.0, max(0.0, t))
    pos = tuple(a.pos[i] + (b.pos[i] - a.pos[i]) * t for i in range(3))
    d = math.fmod(b.yaw - a.yaw, 2.0 * math.pi)
    if d > math.pi: d -= 2.0 * math.pi
    if d < -math.pi: d += 2.0 * math.pi
    return pos, a.yaw + d * t


# ---- traces ----

def read_trace(path):
    states = []
    with open(path, 'r', encoding='ascii') as f:
        for number, line in enumerate(f, 1):
            line = line.split('#')[0].strip()
            if not line: continue
            p = line.split(',')
            if len(p) != 9: raise ValueError('%s line %d: 9 fields expected, %d found' % (path, number, len(p)))
            states.append(State(time_ms=int(p[0]), main_unit=int(p[1]), player_unit=int(p[2]),
                                pos=(float(p[3]), float(p[4]), float(p[5])), yaw=float(p[6]), anim=int(p[7]),
                                flags=int(p[8])))
    return states


def write_trace(path, states, note):
    with open(path, 'w', encoding='ascii', newline='\n') as f:
        f.write('# TruGhost trace v0: time_ms,main_unit,player_unit,x,y,z,yaw,anim,flags\n')
        f.write('# %s\n' % note)
        for s in states:
            f.write('%d,%d,%d,%.3f,%.3f,%.3f,%.5f,%d,%d\n' % (s.time_ms, s.main_unit, s.player_unit, s.pos[0],
                                                           s.pos[1], s.pos[2], s.yaw, s.anim, s.flags))


def synth_states(seconds, rate, unit, centre, radius):
    """A walk around a circle (one round in 10 s), facing along the path."""
    states = []
    for i in range(int(seconds * rate)):
        t = i / float(rate)
        a = 2.0 * math.pi * t / 10.0
        pos = (centre[0] + radius * math.cos(a), centre[1] + radius * math.sin(a), centre[2])
        yaw = math.fmod(a + math.pi / 2.0, 2.0 * math.pi)
        states.append(State(time_ms=int(t * 1000), main_unit=unit, player_unit=unit, pos=pos, yaw=yaw,
                            flags=FLAG_PLAYING))
    return states


# ---- command line ----

def parse_endpoint(text, allow_remote):
    host, _, port = text.rpartition(':')
    parts = host.split('.')
    if len(parts) != 4 or not all(p.isdigit() and int(p) < 256 for p in parts) or not port.isdigit():
        raise ValueError('endpoint must be a.b.c.d:port (numbers only, no host names): ' + text)
    if not 0 < int(port) < 65536: raise ValueError('port out of range: ' + text)
    if int(parts[0]) == 0 or int(parts[0]) >= 224:   # also with --allow-remote: the plugin refuses these too
        raise ValueError('%s is not one host (0.x = every network card, 224.x and above = multicast / reserved)' % text)
    if parts[0] != '127' and not allow_remote:
        raise ValueError('%s is not a loopback address (127.x.x.x); --allow-remote is needed for anything else' % text)
    return host, int(port)


def parse_vec(text):
    p = [float(v) for v in text.split(',')]
    if len(p) != 3: raise ValueError('three numbers X,Y,Z expected: ' + text)
    return p


def options(argv, known):
    """--name value pairs into a dict (flags without a value are listed in known with None)."""
    out, rest, i = {}, [], 0
    while i < len(argv):
        a = argv[i]
        if a.startswith('--'):
            name = a[2:]
            if name not in known: raise ValueError('unknown option ' + a)
            if known[name] is None:
                out[name] = True
            else:
                if i + 1 >= len(argv): raise ValueError(a + ' needs a value')
                out[name] = argv[i + 1]
                i += 1
        else:
            rest.append(a)
        i += 1
    return out, rest


def cmd_synth(argv):
    o, _ = options(argv, {'out': '', 'seconds': '', 'rate': '', 'unit': '', 'centre': '', 'radius': ''})
    if 'out' not in o: raise ValueError('synth needs --out TRACE')
    seconds, rate = float(o.get('seconds', 20)), int(o.get('rate', 20))
    unit, radius = int(o.get('unit', 1)), float(o.get('radius', 300))
    centre = parse_vec(o.get('centre', '0,0,0'))
    states = synth_states(seconds, rate, unit, centre, radius)
    for s in states: pack(s)
    write_trace(o['out'], states, 'synthetic circle, radius %.0f, unit %d, %d samples at %d Hz' %
                (radius, unit, len(states), rate))
    print('synth: %d samples written to %s' % (len(states), o['out']))
    return 0


def cmd_send(argv):
    o, rest = options(argv, {'to': '', 'from': '', 'room': '', 'unit': '', 'offset': '', 'loop': '',
                             'max-seconds': '', 'allow-remote': None})
    if len(rest) != 1: raise ValueError('send needs one TRACE file')
    remote = 'allow-remote' in o
    to = parse_endpoint(o.get('to', '127.0.0.1:%d' % DEFAULT_PORT), remote)
    source = parse_endpoint(o.get('from', '127.0.0.1:%d' % (DEFAULT_PORT + 1)), remote)
    room, loops = int(o.get('room', '0'), 0), int(o.get('loop', 1))
    limit = float(o.get('max-seconds', 100))
    offset = parse_vec(o.get('offset', '0,0,0'))
    states = read_trace(rest[0])
    if not states: raise ValueError('the trace is empty')
    packets = []
    for s in states:
        if 'unit' in o: s.main_unit = s.player_unit = int(o['unit'])
        s.pos = tuple(s.pos[i] + offset[i] for i in range(3))
        s.room = room
        pack(s)                                   # refuse a trace that does not fit before anything is sent
        packets.append(s)
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sent, seq, start = 0, 0, time.monotonic()
    try:
        sock.bind(source)
        print('send: %d samples x %d from %s:%d to %s:%d, room %u' % (len(packets), loops, source[0], source[1],
                                                                      to[0], to[1], room))
        for _ in range(loops):
            loop_start, first = time.monotonic(), packets[0].time_ms
            for s in packets:
                due = loop_start + (s.time_ms - first) / 1000.0
                while True:
                    now = time.monotonic()
                    if now - start > limit: break
                    if now >= due: break
                    time.sleep(min(0.01, due - now))
                if time.monotonic() - start > limit: break
                seq += 1
                s.seq, sent = seq, sent + 1
                out = State(seq, int((time.monotonic() - start) * 1000), s.main_unit, s.player_unit, s.pos, s.yaw,
                            s.anim, s.flags, room)
                sock.sendto(pack(out), to)
            if time.monotonic() - start > limit:
                print('send: stopped at --max-seconds %.0f' % limit)
                break
        bye = State(seq + 1, int((time.monotonic() - start) * 1000), room=room)   # flags 0 = not playing: ghost off
        sock.sendto(pack(bye), to)
    finally:
        sock.close()
    print('send: %d packets in %.1f s (+1 "not playing" at the end)' % (sent, time.monotonic() - start))
    return 0


def cmd_listen(argv):
    o, _ = options(argv, {'bind': '', 'peer': '', 'room': '', 'seconds': '', 'count': '', 'allow-remote': None})
    remote = 'allow-remote' in o
    bind = parse_endpoint(o.get('bind', '127.0.0.1:%d' % (DEFAULT_PORT + 1)), remote)
    peer = parse_endpoint(o.get('peer', '127.0.0.1:%d' % DEFAULT_PORT), remote)
    room, seconds, count = int(o.get('room', '0'), 0), float(o.get('seconds', 10)), int(o.get('count', 0))
    receiver = Receiver(peer, room)
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    good, start = 0, time.monotonic()
    try:
        sock.bind(bind)
        sock.settimeout(0.2)
        print('listen: %s:%d, packets from %s:%d only, room %u, %.0f s' % (bind[0], bind[1], peer[0], peer[1], room,
                                                                            seconds))
        while time.monotonic() - start < seconds and (count <= 0 or good < count):
            try:
                data, sender = sock.recvfrom(2048)
            except socket.timeout:
                continue
            except OSError:
                continue                          # Windows reports an ICMP "port unreachable" of an earlier send here
            code, state = receiver.take(data, sender, int((time.monotonic() - start) * 1000))
            if code == OK:
                good += 1
                if good <= 5 or good % 20 == 0: print('  %s' % state)
    finally:
        sock.close()
    print('listen: %s' % receiver.summary())
    return 0 if good else 1


# ---- self test ----

def good_state(seq=1, room=0x1234):
    return State(seq, 1000, 91, 91, (1200.5, -340.25, 88.0), 1.5, 17, FLAG_PLAYING, room)


def vector_list(room=0x1234):
    """(expected verdict, name, bytes): one valid packet and every way a packet can be wrong."""
    s = good_state(room=room)
    ok = pack(s)
    base = dict(room=room, seq=1, time_ms=1000, main_unit=91, player_unit=91, pos=(1200.5, -340.25, 88.0), yaw=1.5,
                anim=17, flags=FLAG_PLAYING)

    def raw(**change):
        fields = dict(base)
        fields.update(change)
        return pack_raw(**fields)
    nan, inf = float('nan'), float('inf')
    flipped = bytearray(ok)
    flipped[30] ^= 0x40
    idle = pack_raw(room, 2, 1000, UNIT_NONE, UNIT_NONE, (0.0, 0.0, 0.0), 0.0, ANIM_UNKNOWN, 0)
    return [
        (OK, 'valid', ok),
        (OK, 'valid_not_playing', idle),
        (OK, 'valid_limits', raw(pos=(POS_LIMIT, -POS_LIMIT, 0.0), yaw=-YAW_LIMIT, anim=ANIM_MAX, main_unit=UNIT_MAX)),
        (OK, 'valid_anim_unknown', raw(anim=ANIM_UNKNOWN)),
        (SHORT, 'empty', b''),
        (SHORT, 'one_byte', ok[:1]),
        (SHORT, 'cut_47', ok[:47]),
        (LONG, 'plus_one', ok + b'\x00'),
        (LONG, 'two_packets', ok + ok),
        (LONG, 'big_1400', ok + b'\xff' * 1352),
        (BAD_MAGIC, 'magic', raw(magic=b'TRGX')),
        (BAD_MAGIC, 'zeros', b'\x00' * PACKET_LEN),
        (BAD_VERSION, 'version_1', raw(version=1)),
        (BAD_KIND, 'kind_0', raw(kind=0)),
        (BAD_KIND, 'kind_2', raw(kind=2)),
        (BAD_LENGTH, 'length_47', raw(length=47)),
        (BAD_LENGTH, 'length_65535', raw(length=0xffff)),
        (BAD_CRC, 'crc_zero', raw(crc=0)),
        (BAD_CRC, 'bit_flip', bytes(flipped)),
        (BAD_ROOM, 'other_room', raw(room=room + 1)),
        (BAD_FLAGS, 'flag_bit_1', raw(flags=3)),
        (BAD_FLAGS, 'flag_bit_15', raw(flags=0x8001)),
        (BAD_UNIT, 'playing_no_main_unit', raw(main_unit=UNIT_NONE)),
        (BAD_UNIT, 'playing_player_unit_8000', raw(player_unit=0x8000)),
        (BAD_UNIT, 'idle_unit_8000', raw(flags=0, main_unit=0x8000)),
        (NONFINITE, 'nan_x', raw(pos=(nan, 0.0, 0.0))),
        (NONFINITE, 'inf_z', raw(pos=(0.0, 0.0, inf))),
        (NONFINITE, 'minus_inf_y', raw(pos=(0.0, -inf, 0.0))),
        (NONFINITE, 'nan_yaw', raw(yaw=nan)),
        (RANGE_POS, 'huge_x', raw(pos=(1.0e30, 0.0, 0.0))),
        (RANGE_POS, 'just_over_y', raw(pos=(0.0, POS_LIMIT * 1.001, 0.0))),
        (RANGE_POS, 'huge_minus_z', raw(pos=(0.0, 0.0, -3.0e38))),
        (RANGE_YAW, 'yaw_1000', raw(yaw=1000.0)),
        (RANGE_YAW, 'yaw_minus_101', raw(yaw=-101.0)),
        (BAD_ANIM, 'anim_4096', raw(anim=4096)),
        (BAD_ANIM, 'anim_fffe', raw(anim=0xfffe)),
    ]


def cmd_vectors(argv):
    o, _ = options(argv, {'out': ''})
    if 'out' not in o: raise ValueError('vectors needs --out FILE')
    room = 0x1234
    rows = vector_list(room)
    with open(o['out'], 'w', encoding='ascii', newline='\n') as f:
        f.write('# TruGhost protocol v0 test vectors: verdict name room hex (hex "-" = empty packet)\n')
        for verdict, name, data in rows:
            f.write('%d %s %08x %s\n' % (verdict, name, room, data.hex() if data else '-'))
    print('vectors: %d packets written to %s' % (len(rows), o['out']))
    return 0


def cmd_selftest(argv):
    checks, failed = [0], []

    def check(name, cond):
        checks[0] += 1
        if not cond:
            failed.append(name)
            print('FAIL %s' % name)
    room = 0x1234
    # 1. packet layout and round trip
    s = good_state(room=room)
    data = pack(s)
    check('length 48', len(data) == PACKET_LEN)
    check('magic at 0', data[:4] == b'TRGH')
    check('version / kind / length', data[4] == 0 and data[5] == 1 and data[6:8] == b'\x30\x00')
    verdict, back = validate(data, room)
    check('round trip ok', verdict == OK)
    check('round trip fields', back is not None and back.seq == s.seq and back.main_unit == 91 and back.anim == 17 and
          back.flags == 1 and abs(back.pos[0] - 1200.5) < 1e-3 and abs(back.yaw - 1.5) < 1e-6)
    check('crc is IEEE crc32 of bytes 0..43', struct.unpack('<I', data[44:])[0] == (zlib.crc32(data[:44]) & 0xffffffff))
    check('crc32 known value', (zlib.crc32(b'123456789') & 0xffffffff) == 0xcbf43926)
    # 2. every vector gets its verdict
    for expected, name, packet in vector_list(room):
        got, state = validate(packet, room)
        check('vector %s -> %s' % (name, VERDICTS[expected]), got == expected and (state is not None) == (expected == OK))
    # 3. pack refuses states outside the protocol
    for name, bad in (('nan', State(1, 0, 1, 1, (float('nan'), 0, 0), 0, 0, 1, room)),
                      ('huge', State(1, 0, 1, 1, (1e9, 0, 0), 0, 0, 1, room)),
                      ('flags', State(1, 0, 1, 1, (0, 0, 0), 0, 0, 2, room)),
                      ('unit wider than 16 bit', State(1, 0, 70000, 1, (0, 0, 0), 0, 0, 1, room)),
                      ('float wider than 32 bit', State(1, 0, 1, 1, (1e39, 0, 0), 0, 0, 1, room))):
        try:
            pack(bad)
            check('pack refuses ' + name, False)
        except ValueError:
            check('pack refuses ' + name, True)
    # 4. every single bit flip of a valid packet is rejected (crc), every truncation too
    survivors = 0
    for bit in range(PACKET_LEN * 8):
        b = bytearray(data)
        b[bit // 8] ^= 1 << (bit % 8)
        if validate(bytes(b), room)[0] == OK: survivors += 1
    check('384 single bit flips all rejected', survivors == 0)
    check('every truncation rejected', all(validate(data[:n], room)[0] == SHORT for n in range(PACKET_LEN)))
    # 5. sequence order
    check('seq newer simple', seq_newer(2, 1) and not seq_newer(1, 1) and not seq_newer(1, 2))
    check('seq newer wraps', seq_newer(0, 0xffffffff) and not seq_newer(0xffffffff, 0))
    # 6. receiver rules
    peer, other = ('127.0.0.1', 5000), ('127.0.0.1', 5001)
    r = Receiver(peer, room)
    check('receiver takes the peer', r.take(pack(good_state(1, room)), peer, 0)[0] == OK)
    check('receiver drops another port', r.take(pack(good_state(2, room)), other, 10)[0] == DROP_SENDER)
    check('receiver drops another address', r.take(pack(good_state(2, room)), ('127.0.0.2', 5000), 10)[0] == DROP_SENDER)
    check('receiver drops a repeat', r.take(pack(good_state(1, room)), peer, 20)[0] == DROP_OLD)
    check('receiver drops an older one', r.take(pack(good_state(0, room)), peer, 30)[0] == DROP_OLD)
    check('receiver takes the next', r.take(pack(good_state(2, room)), peer, 40)[0] == OK)
    check('receiver drops a broken one', r.take(b'junk', peer, 50)[0] == SHORT)
    check('receiver: restart after silence', r.take(pack(good_state(1, room)), peer, 40 + SILENCE_MS + 1)[0] == OK)
    r = Receiver(peer, room)
    taken = sum(1 for i in range(1000) if r.take(pack(good_state(i + 1, room)), peer, 0)[0] == OK)
    check('rate limit: burst of 1000 in one ms -> %d' % RATE_PER_SECOND, taken == RATE_PER_SECOND)
    check('rate limit counted', r.counts.get(DROP_RATE) == 1000 - RATE_PER_SECOND)
    more = sum(1 for i in range(1000) if r.take(pack(good_state(2000 + i, room)), peer, 500)[0] == OK)
    check('rate limit: half a second later -> %d' % (RATE_PER_SECOND // 2), more == RATE_PER_SECOND // 2)
    # 7. interpolation
    a, b = State(pos=(0, 0, 0), yaw=3.0), State(pos=(10, 20, -30), yaw=-3.0)
    pos, yaw = lerp_state(a, b, 0.5)
    check('lerp position', abs(pos[0] - 5) < 1e-9 and abs(pos[1] - 10) < 1e-9 and abs(pos[2] + 15) < 1e-9)
    check('lerp yaw takes the short way', abs(yaw - (3.0 + (2 * math.pi - 6.0) / 2)) < 1e-9)
    check('lerp clamps', lerp_state(a, b, 7.0)[0] == (10.0, 20.0, -30.0) and lerp_state(a, b, -1.0)[0] == (0.0, 0.0, 0.0))
    # 8. trace round trip
    states = synth_states(2.0, 20, 91, (100.0, 200.0, 50.0), 300.0)
    check('synth 40 samples', len(states) == 40)
    here = os.path.dirname(os.path.abspath(__file__))
    trace = os.path.join(here, '..', 'work', 'ghost_net_selftest.trace.txt')
    try:
        os.makedirs(os.path.dirname(trace), exist_ok=True)
        write_trace(trace, states, 'self test')
        back = read_trace(trace)
        check('trace round trip', len(back) == 40 and back[7].time_ms == states[7].time_ms and
              abs(back[7].pos[0] - states[7].pos[0]) < 1e-3 and back[7].flags == FLAG_PLAYING)
    finally:
        if os.path.exists(trace): os.remove(trace)
    # 9. endpoints: loopback only
    for text, good in (('127.0.0.1:47800', True), ('127.5.6.7:1', True), ('192.168.1.5:47800', False),
                       ('example.org:47800', False), ('127.0.0.1:0', False), ('127.0.0.1:70000', False),
                       ('0.0.0.0:47800', False)):
        try:
            parse_endpoint(text, False)
            check('endpoint ' + text, good)
        except ValueError:
            check('endpoint ' + text, not good)
    # 9b. --allow-remote opens other hosts, never "every network card" or multicast (parsed only, nothing is bound)
    for text, good in (('192.168.1.5:47800', True), ('0.0.0.0:47800', False), ('224.0.0.1:47800', False),
                       ('255.255.255.255:47800', False)):
        try:
            parse_endpoint(text, True)
            check('endpoint with --allow-remote ' + text, good)
        except ValueError:
            check('endpoint with --allow-remote ' + text, not good)
    # 10. real UDP on 127.0.0.1 (ephemeral ports): the peer's valid packets arrive, everything else is dropped
    a_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    b_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    c_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        for sock in (a_sock, b_sock, c_sock):
            sock.bind(('127.0.0.1', 0))
            sock.settimeout(2.0)
        target = b_sock.getsockname()
        r = Receiver(a_sock.getsockname(), room)
        broken = [v for v in vector_list(room) if v[0] != OK and v[2]]
        sent = 0
        for i in range(30):
            a_sock.sendto(pack(good_state(i + 1, room)), target)
            sent += 1
        for _, _, packet in broken:
            a_sock.sendto(packet, target)
            sent += 1
        for i in range(10):
            c_sock.sendto(pack(good_state(100 + i, room)), target)
            sent += 1
        got = 0
        for _ in range(sent):
            try:
                packet, sender = b_sock.recvfrom(2048)
            except (socket.timeout, OSError):
                break
            got += 1
            r.take(packet, sender, got)
        check('udp loopback: all %d datagrams arrived' % sent, got == sent)
        check('udp loopback: 30 valid from the peer taken', r.counts.get(OK) == 30)
        check('udp loopback: 10 from another port dropped', r.counts.get(DROP_SENDER) == 10)
        check('udp loopback: %d broken dropped' % len(broken),
              sum(n for code, n in r.counts.items() if 0 < code < len(VERDICTS)) == len(broken))
    finally:
        for sock in (a_sock, b_sock, c_sock): sock.close()
    print('selftest: %d checks, %d failed' % (checks[0], len(failed)))
    return 1 if failed else 0


def main(argv):
    commands = {'selftest': cmd_selftest, 'vectors': cmd_vectors, 'synth': cmd_synth, 'send': cmd_send,
                'listen': cmd_listen}
    if not argv or argv[0] not in commands:
        print(__doc__.strip())
        return 2
    try:
        return commands[argv[0]](argv[1:])
    except ValueError as e:
        print('error: %s' % e)
        return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
