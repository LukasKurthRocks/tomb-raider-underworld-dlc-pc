"""Source rules of TruGhost.asi (src/asi/TruGhost): the network code's security rules, the defaults, the agreement
with the protocol reference tools/ghost_net.py and, with --exe, the plugin's byte checks against a tru.exe.
Text checks only (read-only); nothing is built or started.

Usage (from the repository root):
  ../bin/pyt -t 110 tools/ghost_check.py [--exe TRU_EXE] [--list] [--src FOLDER]
--list prints every check, --src reads the four files from another folder (a changed copy: the checks must fail).
Exit code: 0 every check ok, 1 at least one failed, 2 usage / file error.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ghost_net as GN

SRC = os.path.join(HERE, '..', 'src', 'asi', 'TruGhost')


def read(name, folder=None):
    with open(os.path.join(folder or SRC, name), 'rb') as f:
        return f.read().decode('utf-8')


def strip_comments(code):
    """Line comments and string literals out (so words in texts do not count as code)."""
    out = []
    for line in code.split('\n'):
        line = re.sub(r'"(?:\\.|[^"\\])*"', '""', line)
        out.append(line.split('//')[0])
    return '\n'.join(out)


def function_body(code, signature):
    """The text between the braces of the function whose header contains `signature`."""
    at = code.find(signature)
    if at < 0: return None
    start = code.find('{', at)
    depth, i = 0, start
    while i < len(code):
        if code[i] == '{': depth += 1
        elif code[i] == '}':
            depth -= 1
            if depth == 0: return code[start + 1:i]
        i += 1
    return None


def main(argv):
    exe_path, listing, folder = None, False, None
    i = 0
    while i < len(argv):
        if argv[i] == '--exe' and i + 1 < len(argv):
            exe_path = argv[i + 1]
            i += 1
        elif argv[i] == '--src' and i + 1 < len(argv):
            folder = argv[i + 1]
            i += 1
        elif argv[i] == '--list':
            listing = True
        else:
            print(__doc__.strip())
            return 2
        i += 1
    try:
        raw = read('TruGhost.cpp', folder)
        ini = read('TruGhost.ini', folder)
        readme = read('README.md', folder)
        selftest = read('SelfTest.cpp', folder)
    except OSError as e:
        print('error: %s' % e)
        return 2
    code = strip_comments(raw)
    results = []

    def check(name, cond):
        results.append((name, bool(cond)))

    start = function_body(code, 'void Start(HMODULE self)') or ''
    net = function_body(code, 'DWORD WINAPI NetThread(LPVOID)') or ''
    nettest = function_body(code, 'int NetSelfTest(char *report, int size, int *checks)') or ''
    validate = function_body(code, 'int Validate(const BYTE *d, int length, DWORD room, State *out)') or ''
    take = function_body(code, 'int ReceiverTake(') or ''
    pack = function_body(code, 'void Pack(const State &s, DWORD room, BYTE *d)') or ''
    figure_tick = function_body(code, 'void FigureTick(') or ''
    options = function_body(code, 'void ReadOptions()') or ''
    check('functions found (Start, NetThread, NetSelfTest, Validate, ReceiverTake, Pack, FigureTick, ReadOptions)',
          all((start, net, nettest, validate, take, pack, figure_tick, options)))

    # ---- 1. off by default, nothing before the Enabled test ----
    check('1 default in the source: g_enabled = 0', re.search(r'int g_enabled = 0;', code))
    check('1 ReadOptions: Enabled falls back to 0', 'IniInt("Enabled", 0, 0, 1)' in raw)
    check('1 shipped INI: Enabled=0', re.search(r'^Enabled=0$', ini, re.M))
    off = start.find('if (!g_enabled)')
    first = min([p for p in (start.find('CreateThread'), start.find('RunChecks'), start.find('TlsAlloc'),
                             start.find('ParseIp')) if p >= 0] or [-1])
    check('1 Start: the Enabled test returns before any check / thread / address', 0 <= off < first and
          re.search(r'if \(!g_enabled\) \{[^}]*return;', start, re.S))
    check('1 DllMain starts nothing but Start', len(re.findall(r'CreateThread\(', code)) ==
          len(re.findall(r'CreateThread\(', start)) + len(re.findall(r'CreateThread\(', nettest)))

    # ---- 2. sockets only in the net thread, the thread only for Mode=net ----
    socket_calls = r'\b(?:socket|bind|recvfrom|sendto|recv|send|WSAStartup|select|setsockopt|ioctlsocket|getsockname)\('
    outside = re.sub(re.escape(net), '', code, count=1) if net else code
    outside = outside.replace(nettest, '') if nettest else outside
    check('2 every socket call is inside NetThread (or the offline NetSelfTest)', not re.search(socket_calls, outside))
    mode_block = re.search(r'if \(g_modeNet\) \{(.*?)\n    \} else \{', start, re.S)
    check('2 Start: NetThread is created only inside if (g_modeNet)', mode_block and 'NetThread' in mode_block.group(1) and
          start.count('NetThread') == 1)
    check('2 shipped INI: Mode=echo', re.search(r'^Mode=echo$', ini, re.M))
    check('2 ReadOptions: Mode falls back to echo', '"Mode", "echo"' in raw)

    # ---- 3. addresses ----
    check('3 shipped INI: BindAddress / PeerAddress 127.0.0.1', re.search(r'^BindAddress=127\.0\.0\.1$', ini, re.M) and
          re.search(r'^PeerAddress=127\.0\.0\.1$', ini, re.M))
    check('3 ReadOptions: both addresses fall back to 127.0.0.1', '"BindAddress", "127.0.0.1"' in raw and
          '"PeerAddress", "127.0.0.1"' in raw)
    check('3 the bind / peer address is set from the INI text only', len(re.findall(r'ParseIp\(g_bindText', code)) >= 1 and
          not re.search(r'g_(?:bind|peer)Addr\.sin_addr[^;=]*=[^=]', code))
    check('3 0.0.0.0 refused', 'htonl(INADDR_ANY)' in start)
    check('3 multicast / broadcast peer refused', '(peerHost >> 24) >= 224' in start and 'peerHost == 0' in start)
    check('3 NOTE line for a bind address outside loopback', 'if (!IsLoopback(g_bindAddr))' in start)
    check('3 numeric addresses only (inet_pton, digits and dots)', 'inet_pton(AF_INET' in code and 'isdigit' in code)

    # ---- 4. one peer ----
    check('4 sender test: address and port', 'from.sin_addr.s_addr == g_peerAddr.sin_addr.s_addr' in net and
          'from.sin_port == g_peerAddr.sin_port' in net)
    check('4 ReceiverTake: the sender test comes first', take.strip().startswith('if (!fromPeer)'))
    check('4 sendto goes to the peer address only', len(re.findall(r'sendto\(', net)) == 1 and
          re.search(r'sendto\(sock,[^;]*&g_peerAddr\)', net, re.S))

    # ---- 5. full validation, same order as the reference ----
    verdicts = re.findall(r'return (k[A-Za-z]+);', validate)
    expected = ['kShort', 'kLong', 'kBadMagic', 'kBadVersion', 'kBadKind', 'kBadLength', 'kBadCrc', 'kBadRoom',
                'kBadFlags', 'kBadUnit', 'kBadUnit', 'kNonFinite', 'kRangePos', 'kRangeYaw', 'kBadAnim', 'kOk']
    check('5 Validate: the 15 checks in the protocol order', verdicts == expected)
    check('5 Validate: fields are written only after the last check', validate.find('out->seq') > validate.find('kBadAnim'))
    check('5 the state reaches the game thread only after ReceiverTake said kOk',
          re.search(r'if \(ReceiverTake\([^;]*\) != kOk\) \{[^}]*continue;', net, re.S))
    names = re.search(r'kVerdictNames\[kVerdictCount\] = \{(.*?)\};', raw, re.S)
    cpp_names = re.findall(r'"([a-z_]+)"', names.group(1)) if names else []
    check('5 verdict names = tools/ghost_net.py', cpp_names == GN.VERDICTS)

    def const(pattern):
        m = re.search(pattern, code)
        return m.group(1) if m else None
    check('5 constants = tools/ghost_net.py (length, limits, rate, silence)',
          const(r'kPacketLen = (\d+);') == str(GN.PACKET_LEN) and const(r'kUnitMax = (0x[0-9a-f]+)') == hex(GN.UNIT_MAX) and
          const(r'kAnimMax = (\d+)') == str(GN.ANIM_MAX) and const(r'kPosLimit = ([0-9.]+)f') == '%.1f' % GN.POS_LIMIT and
          const(r'kYawLimit = ([0-9.]+)f') == '%.1f' % GN.YAW_LIMIT and
          const(r'kRatePerSecond = (\d+);') == str(GN.RATE_PER_SECOND) and
          const(r'kSilenceMs = ([0-9.]+);') == '%.1f' % GN.SILENCE_MS)
    check('5 magic = tools/ghost_net.py', "kMagic[4] = {'T', 'R', 'G', 'H'}" in raw and GN.MAGIC == b'TRGH')

    # ---- 6. no packet value as pointer / length / index ----
    check('6 fixed receive buffer, its size goes to recvfrom', 'BYTE buffer[kRecvBuffer];' in net and
          re.search(r'recvfrom\(sock, reinterpret_cast<char \*>\(buffer\), sizeof\(buffer\)', net))
    sizes = re.findall(r'memcpy\(([^;]*)\);', code)
    bad_size = [s for s in sizes if re.search(r'Get16|Get32|\.seq|anim|Unit|timeMs|flags', s.rsplit(',', 1)[-1])]
    check('6 no memcpy size from a packet field (%d memcpy calls)' % len(sizes), sizes and not bad_size)
    field = r'(?:anim|mainUnit|playerUnit|seq|timeMs|flags)'
    check('6 no packet field inside an index', not re.search(r'\[[^\]\n]*\.' + field + r'\b[^\]\n]*\]', code))
    check('6 no packet field cast to a pointer', not re.search(r'reinterpret_cast<[^>]*\*>\([^)]*\.' + field, code))
    check('6 the unit of a packet is only compared', not re.search(r'(?:UnitLoaded|CallBirth)\(view\.', code) and
          'view.mainUnit == local.mainUnit' in code)
    uses = [l for l in code.split('\n') if re.search(r'\bview\.anim\b|\bv->anim\b', l)]
    check('6 the ghost\'s animation id is only copied, compared and logged (%d lines)' % len(uses),
          uses and all(re.search(r'Log\(|!=|v->anim = s\.anim|view\.anim\)?[,;]|lastPeerAnim = ', l) for l in uses))

    # ---- 7. rate limit ----
    check('7 token bucket before the validation', 0 <= take.find('r->tokens < 1.0') < take.find('Validate('))
    check('7 at most 32 datagrams per round', 'for (int i = 0; i < 32; ++i)' in net)

    # ---- 8. nothing personal in a packet ----
    puts = re.findall(r'Put(?:16|32)\(d \+ (\d+)', pack)
    check('8 Pack writes exactly the documented fields', puts == ['6', '8', '12', '16', '20', '22', '24', '36', '40', '42', '44'])
    personal = r'GetUserName|GetComputerName|gethostname|GetAdaptersInfo|GetAdaptersAddresses|getenv|GetEnvironmentVariable|GetVolumeInformation'
    check('8 no user / machine data is read anywhere', not re.search(personal, code))

    # ---- 9. no other network use ----
    forbidden = (r'getaddrinfo|gethostbyname|GetAddrInfo|\bconnect\(|\blisten\(|\baccept\(|SOCK_STREAM|WSAIoctl|'
                 r'WinHttp|InternetOpen|URLDownload|upnp|UPnP|NATUPnP|IUPnP|SO_BROADCAST|IP_ADD_MEMBERSHIP|'
                 r'ShellExecute|CreateProcess|WinExec|\bsystem\(')
    check('9 no name lookup, TCP, UPnP, broadcast, download or process start', not re.search(forbidden, code))
    check('9 one socket, UDP', len(re.findall(r'\bsocket\(', net)) == 1 and 'SOCK_DGRAM, IPPROTO_UDP' in net)

    # ---- 10. the socket thread never touches the game ----
    game = r'Read(?:Dword|Word|Byte|Bytes|Floats|String)\(|Call[A-Z][A-Za-z]+\(|SampleLocal|Figure[A-Z]|HexBytesAt|k[A-Z][A-Za-z]*Ptr|kGameTracker|kUnitId|kMainState'
    check('10 NetThread: no game read, no game call', not re.search(game, net))
    callers = [m.start() for m in re.finditer(r'reinterpret_cast<(?:DrmExistsFn|TrackerByNameFn|BirthObjectFn|SetVectorFn|RemoveFn)>', code)]
    wrappers = 0
    for name in ('CallDrmExists', 'CallTrackerByName', 'CallBirth', 'CallPlace', 'CallRemove'):
        body = function_body(code, 'bool %s(' % name) or ''
        if '__try' in body and '__except (EXCEPTION_EXECUTE_HANDLER)' in body: wrappers += len(re.findall(r'reinterpret_cast<\w+Fn>\(k', body))
    check('10 every game call sits in a __try wrapper (%d calls)' % len(callers), callers and wrappers == len(callers))
    check('10 the figure is placed only after ViewSane', 'ViewSane(view)' in figure_tick and
          re.search(r'show = g_figureOn && visible && ViewSane\(view\)', figure_tick))
    check('10 FigureTick: fault, missing checks, no level, not playing and a pending level change stop it first',
          0 <= figure_tick.find('g_fig.fault || !g_figureOk') < figure_tick.find('!g_localPlayer') <
          figure_tick.find('!(local.flags & kFlagPlaying)') < figure_tick.find('LevelChangePending()') <
          figure_tick.find('switch (g_fig.state)'))
    alive = function_body(code, 'bool FigureAlive()') or ''
    check('10 FigureAlive: pool range, not the player, instance list, stamp', 'pool + 0xbc000' in alive and
          'player == g_fig.inst' in alive and 'InstanceListed(g_fig.inst)' in alive and 'stamp == g_fig.stamp' in alive)
    check('10 remove only after FigureAlive', re.search(r'const bool alive = FigureAlive\(\);.*?if \(!alive\) \{[^}]*return;',
                                                      function_body(code, 'void FigureRemove(') or '', re.S))
    check('10 only plain objects are born (type < 0)', 'static_cast<LONG>(type) >= 0' in code)

    # ---- 11. non-blocking, exclusive port ----
    check('11 non-blocking socket + select with a timeout', 'ioctlsocket(sock, FIONBIO' in net and 'select(0, &readable' in net)
    check('11 SO_EXCLUSIVEADDRUSE before bind', 0 <= net.find('SO_EXCLUSIVEADDRUSE') < net.find('bind(sock'))
    check('11 a failed select waits instead of spinning (0.2)', 'const int ready = select(0, &readable' in net and
          re.search(r'if \(ready < 0\) \{.*?Sleep\(5\);', net, re.S) and 'if (ready > 0) {' in net)
    check('11 new send errors are a reason for the status line (0.2)', 'txErrors != statTxErrors' in net and
          'statTxErrors = txErrors;' in net)

    # ---- 12. log: no stranger addresses ----
    logs = re.findall(r'Log\([^;]*;', net, re.S)
    check('12 NetThread log lines carry no sender address (%d lines)' % len(logs),
          logs and not any(re.search(r'from\.|inet_ntop|inet_ntoa', l) for l in logs) and
          not re.search(r'inet_ntop|inet_ntoa', code))

    # ---- byte check tables ----
    rows = re.findall(r'\{(0x[0-9a-f]{8}),\s*((?:"[0-9a-f ]*"\s*)+),', raw)
    table = [(int(a, 16), ''.join(re.findall(r'"([0-9a-f ]*)"', h)).replace(' ', '')) for a, h in rows]
    base_rows = raw[raw.find('kBaseChecks[] = {'):raw.find('kFigureChecks[] = {')].count('{0x')
    figure_rows = raw[raw.find('kFigureChecks[] = {'):raw.find('bool RunChecks(')].count('{0x')
    check('byte checks: %d base + %d figure rows parsed' % (base_rows, figure_rows), base_rows >= 9 and figure_rows >= 25 and
          len(table) == base_rows + figure_rows)
    check('byte checks: every row fits the 64-byte compare buffer', table and all(0 < len(h) // 2 <= 64 and len(h) % 2 == 0
                                                                               for _, h in table))
    for address in ('0x005bd0f0', '0x005b4100', '0x005b4040', '0x005bc4e0', '0x005c17d0', '0x005bf7b0'):
        check('byte checks: the called function %s has a row' % address, any(a == int(address, 16) for a, _ in table))
    check('README names the row counts', ('%d byte checks (%d base, %d figure)' % (len(table), base_rows, figure_rows)) in readme)

    # ---- README / self test / repository rules ----
    security = readme[readme.find('## Security'):]
    check('README has the section Security with 12 rules', '## Security' in readme and
          all(('| %d |' % n) in security for n in range(1, 13)))
    check('README says what the protocol does not give', 'not encrypted and not authenticated' in security)
    check('README: firewall / antivirus is the user\'s decision', 'never changes firewall rules' in security)
    check('SelfTest.cpp compares with the vectors and runs the loopback test', 'TruGhostValidate' in selftest and
          'TruGhostNetSelfTest' in selftest)
    check('NetSelfTest refuses while enabled', re.search(r'if \(g_enabled \|\| g_baseOk\) \{', nettest))
    check('NetSelfTest refuses inside the game also with Enabled=0, before any socket call (0.2)',
          0 < nettest.find('if (g_enabled || g_baseOk) {') <
          nettest.find('if (HexBytesAt(kBaseChecks[0].at, kBaseChecks[0].hex)) {') < nettest.find('WSAStartup('))
    nettest_raw = function_body(raw, 'int NetSelfTest(char *report, int size, int *checks)') or ''
    check('NetSelfTest uses 127.0.0.1 only', nettest_raw.count('"127.0.0.1"') >= 3 and
          not re.search(r'"\d+\.\d+\.\d+\.\d+"', nettest_raw.replace('"127.0.0.1"', '')))
    for name, text in (('TruGhost.cpp', raw), ('TruGhost.ini', ini), ('README.md', readme), ('SelfTest.cpp', selftest)):
        check('%s: ASCII, no tabs, no drive path' % name, all(ord(c) < 128 for c in text) and '\t' not in text and
              not re.search(r'\b[A-Za-z]:[\\/][A-Za-z]', text))

    # ---- optional: the byte checks against an exe ----
    if exe_path:
        try:
            import pe_callers as PE
            exe = open(exe_path, 'rb').read()
            _, secs = PE.sections(exe)
        except OSError as e:
            print('error: %s' % e)
            return 2

        def offset(va):
            for _, sva, rptr, size, _ in secs:
                if sva <= va < sva + size: return rptr + va - sva
            return None
        bad = []
        for address, hexbytes in table:
            want = bytes.fromhex(hexbytes)
            o = offset(address)
            if o is None or exe[o:o + len(want)] != want: bad.append('0x%08x' % address)
        check('exe: %d of %d byte checks match%s' % (len(table) - len(bad), len(table), (' - differs at ' + ', '.join(bad)) if bad else ''),
              not bad)

    failed = [name for name, ok in results if not ok]
    for name, ok in results:
        if listing or not ok: print('%s %s' % ('ok  ' if ok else 'FAIL', name))
    print('ghost_check: %d checks, %d failed' % (len(results), len(failed)))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
