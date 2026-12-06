# TruGhost.asi

Shows a second player as a "ghost" in the same level of the PC `tru.exe`: where the other player stands and which
way he faces. Display only - no interaction, no object of the level is changed, nothing is synchronised.
**Not yet played** - first build 2026-12-05 (0.1); 0.2 (same day) = the fixes of the second code review, no new
function (CHANGELOG, "TruGhost 0.2"). **Off by default** (`[Ghost] Enabled=0`: no hook, no socket, no thread).

## Stages

| Stage | What | State in 0.2 |
|---|---|---|
| L | the ghost's state is only logged (`TruGhost.log`) and handed out by the export `TruGhostPeer` | built (`Figure=0`, the default) |
| 0 | a marker / name tag in an overlay at the ghost's projected position (no game object at all) | not built here: the overlay and the world-to-screen projection live in TruMenu; `TruGhostPeer` is the interface for it |
| 1 | a figure (a plain game object) born at the ghost's place and moved with it every game frame | built behind `Figure=1`, never run in the game yet |
| 2 | the figure plays the other player's animation | not built: the animation id travels in the packet and is logged, nothing is played (open questions below) |

Two sources for the ghost:

- `Mode=echo` - the ghost is the own player `EchoDelayMs` ago. No socket, no thread, no network. The first test.
- `Mode=net` - the ghost is the remote player: one UDP socket, one peer, one fixed 48-byte datagram per tick.

## How it works

| Part | What it does | Game functions / memory |
|---|---|---|
| hook | only with `Enabled=1`: wraps the pad poll pointer `0x00a02b8c` (per-frame poll tru+0x84b82) by the chaining rule shared with TruMenu / TruLink / TruShadowPower: wrap once, re-wrap only when the slot holds `XInputGetState` again, thread-local re-entry guard | the pointer only |
| sample | at most every 10 ms, inside the pad poll: the own player's state. "Playing" = player instance `[0xe7f094]` != 0, main state `[0xe7ed60]` == 1, main stream unit `[0xe7f148]` and the player's unit (+0xe0) 0 .. 0x7fff, position (+0x20) and yaw (+0x38) finite and inside the protocol's ranges. Animation id of section 0 = `[[[inst+0x280]+0x14]+0x80]+0x5a` (what the game's 0x5b1fc0 reads) | reads only, no game call |
| ghost | echo: a ring of the own samples (40 s), read `EchoDelayMs` back; net: the two newest valid peer states, linear between them (yaw the short way round), gone after 3 s without a valid datagram. **Visible** only while both players are playing and have the **same main unit**: the game recentres the world at every unit change, positions of different main units do not share an origin | - |
| figure (`Figure=1`) | 1. object by name: in the object list `[0xdb94d0]`, at least 4 free tracker entries, `<name>.drm` exists (0x5bf7b0), `STREAM_GetObjectTrackerByName` 0x5c17d0 - the game's loader goes on by itself, nothing blocks. 2. status 2 (loaded), object type `[object+0x34]` < 0 (a plain object: generic init, no player / enemy / physical type), main unit in state 2 -> `INSTANCE_BirthObjectNoParent` 0x5bd0f0(main unit, &pos, &rot, 0, object, 0, 1). 3. every game frame (the game clock `[0xe7f15c]` moved): `INSTANCE_SetPosition` 0x5b4100 + `INSTANCE_SetRotation` 0x5b4040. 4. ghost gone for 1 s or `Figure=0`: `INSTANCE_ReallyRemoveInstance` 0x5bc4e0 | each call inside `__try`; before every call the instance must be inside the instance pool `[0xd98f60]`, in the game's instance list `[0xd98d54]`, carry the stamp `+0x44` of its birth and not be the player |
| guards | 34 byte checks (9 base, 25 figure) against the exe before anything runs; no level (no player instance): the figure is forgotten, the game clears a level itself; main state != 1 (pause, loading) or a waiting level change (GameTracker +0xb9): nothing is touched; the game removed the figure (unit dumped, portal into a unit that is not loaded): logged, born again after 2 s; an exception in a game call: one log line, the figure stays off until the next game start | - |

## Options (`TruGhost.ini`, section `[Ghost]`)

| Key | Default | Meaning |
|---|---|---|
| `Enabled` | 0 | 0 = load and do nothing |
| `Mode` | `echo` | `echo` / `net` |
| `EchoDelayMs` | 3000 | 500 .. 30000 |
| `Figure` | 0 | 1 = birth and move the figure; read again once a second, 0 removes it at once |
| `FigureObject` | `doppelganger` | a-z 0-9 _; `doppelganger` needs the converted DLC data, `co_doppelganger` is in the base game |
| `BindAddress` / `BindPort` | 127.0.0.1 / 47800 | the one address of this PC the socket is bound to; 0.0.0.0 is refused |
| `PeerAddress` / `PeerPort` | 127.0.0.1 / 47801 | the one peer; numbers only, no host names |
| `Room` | 0 | the same number on both sides; keeps sessions apart, not a secret |
| `SendRate` | 20 | own states per second, 1 .. 30 |
| `Record` | 0 | 1 = own states into `TruGhost.trace.txt` (a trace `tools/ghost_net.py send` plays back) |
| `LogLevel` | 1 | 2 adds animation changes and a status line every 5 s |

**Two PCs:** each PC's `PeerPort` must be the other PC's `BindPort`, because a datagram is taken only from the peer's
address **and** port. The simplest setting is 47800 for both keys on both PCs. The shipped pair 47800 / 47801 is for
one PC with the test script (`tools/ghost_net.py` binds 47801 and sends to 47800); with the shipped pair on both PCs
each side sends to a port nobody is bound to, and both logs stay at `in ok 0`. A router between the two that changes
the source port (NAT) has the same effect: the 10 s line then counts `other sender`.

## Protocol v0

One UDP datagram, 48 bytes, little endian. Reference implementation, sender, listener and test vectors:
`tools/ghost_net.py`.

| Offset | Size | Field | Rule |
|---|---|---|---|
| 0 | 4 | magic `TRGH` | exact |
| 4 | 1 | version | 0 |
| 5 | 1 | kind | 1 = player state |
| 6 | 2 | length | 48 |
| 8 | 4 | room | equals the receiver's `Room` |
| 12 | 4 | seq | newer than the last one taken (wrap-around order); any after 3 s of silence |
| 16 | 4 | time_ms | sender clock, logged only |
| 20 | 2 | main_unit | 0 .. 0x7fff when playing, else also 0xffff |
| 22 | 2 | player_unit | as main_unit |
| 24 | 12 | x, y, z (f32) | finite, absolute value <= 500000 |
| 36 | 4 | yaw (f32) | finite, absolute value <= 100 |
| 40 | 2 | anim | 0 .. 4095 or 0xffff = unknown |
| 42 | 2 | flags | bit 0 = playing; every other bit 0 |
| 44 | 4 | crc32 | IEEE crc32 of bytes 0 .. 43 |

Bandwidth at 20 packets a second: 48 bytes payload, about 1.5 kB/s per direction with headers.

## Security

The rules the network code keeps, where they are in the source, and what tests them.

| # | Rule | Where | Tested by |
|---|---|---|---|
| 1 | Nothing listens while `Enabled=0`: `Start` returns before any check, hook, thread or socket | `Start`, first `if (!g_enabled)` | `ghost_check.py` (order of the code), `SelfTest.exe` log line "disabled" |
| 2 | No socket in echo mode; the socket thread is started only for `Mode=net` | `Start`, `if (g_modeNet)` | `ghost_check.py` |
| 3 | Bind address and peer come from the INI only, default 127.0.0.1 both; numeric addresses only (no name lookup); 0.0.0.0, multicast and broadcast are refused; a bind address outside 127.x.x.x writes a NOTE line into the log | `ReadOptions`, `ParseIp`, `Start` | `ghost_check.py` |
| 4 | Datagrams from any other address **or port** than the peer are dropped before a byte of them is looked at | `NetThread` (`fromPeer`), `ReceiverTake` | `SelfTest.exe ... net` (10 of a stranger socket dropped), `ghost_net.py selftest` |
| 5 | Every datagram is validated completely before a field is used: exact length 48, magic, version, kind, length field, crc32, room, reserved flag bits, unit ranges, finite floats, value ranges, animation range | `Validate` | 36 vectors, the same verdict in Python and in the plugin (`SelfTest.exe <asi> <vectors>`); 384 single-bit flips and every truncation rejected |
| 6 | No value of a packet is ever a pointer, an address, a copy length or an unchecked index. The receive buffer is a fixed 128 bytes and its size is what `recvfrom` gets; a longer datagram is dropped unread. Units are only compared with the own main unit; the animation id is only logged and compared | `NetThread`, `Validate`, `Notes` | `ghost_check.py` (no packet field in an index or a copy size) |
| 7 | Receive rate limit: at most 60 datagrams a second are validated (token bucket), the rest are counted and dropped | `ReceiverTake` | both self tests (burst of 1000 -> 60) |
| 8 | Nothing personal in a packet: no names, paths, account or machine data - the fields above are all there is | `Pack` | `ghost_check.py` (field list) |
| 9 | No UPnP, no hole punching, no third-party server, no name lookup, no TCP, no connection to anything but the one peer | whole file | `ghost_check.py` (forbidden calls) |
| 10 | The socket thread never reads game memory and never calls the game; only the game thread (pad poll) places the figure, with values it checks again (`ViewSane`) | `NetThread`, `FigureTick` | `ghost_check.py` |
| 11 | The socket is non-blocking with a 5 ms `select`; `SO_EXCLUSIVEADDRUSE` keeps other processes off the port | `NetThread` | `ghost_check.py` |
| 12 | The log holds counts of dropped datagrams, never the addresses of strangers | `NetThread` | `ghost_check.py` |

What this does **not** give: the protocol is not encrypted and not authenticated. Whoever can send from the peer's
address and port with the right room number (on the same LAN / VPN, or by forging UDP source addresses) can move the
ghost - within the ranges above, and nothing else. Use it on a LAN or a private VPN between the two players; a
port forwarded from the internet is possible but exposes the port to forged packets.

**Firewall / antivirus:** binding a UDP port to a non-loopback address inside the game process is network behaviour a
firewall may ask about or block (Windows Firewall asks once per program for incoming traffic; a security suite may
have its own rule or prompt). That is the user's decision. The plugin never changes firewall rules and has no way
around a block: blocked means no ghost, the log shows `in ok 0`.

## Friends, invites and connecting (research 2026-12-06, NW2; public vendor docs only, nothing built)

The hard part between two homes is not finding a friend but the connection: without a forwarded port, a VPN or a
relay, two machines behind home routers do not reach each other. A friend list alone does not solve that.

| Way | What it gives | What it needs | State |
|---|---|---|---|
| Steam friends + invite | friend list with state (`GetFriendCount`, `GetFriendByIndex`, `GetFriendPersonaState` "Online, Offline, In-Game", `GetFriendGamePlayed`); `InviteUserToGame` sends a connect string that Steam adds to the friend's command line; the Rich Presence key `connect` enables "join game" in the friend list [1] | `SteamAPI_Init` must succeed ("A running Steam client is required"), Steam must know the app id (`steam_appid.txt` next to the exe) and the player must own it; ship `steam_api.dll` [2]. The game itself does not load Steam's library, so a plugin would bring it. Redistribution is allowed under the SDK agreement ("reproduce and distribute ... redistributable_bin", 1.1(b)) [3]; whether a mod may use another game's app id is not stated there | ✅ docs / ⬜ never tried, open legal question |
| Steam Networking | packets "relay ... through the Valve network by default", "This prevents IP addresses from being revealed" [7]: no VPN, no open port | the Steam part above | ⬜ whether the relay works under another game's app id |
| Steam Web API | `GetFriendList`, `GetPlayerSummaries` | an own key ("key (required)"); a private friend list gives "HTTP 401 Unauthorized"; meant "if your website needs to display information about a user" [4] | ✅ docs / 🔶 "is playing" not stated |
| Discord Social SDK | "account linking, friends lists, game invites" [5]; lobbies with a secret (`CreateOrJoinLobby(lobbySecret)`) [8] | an own Discord application (app id), `discord_partner_sdk.dll`, a sign-in per player [8] | ✅ functions / 🔶 no data path for game packets described: it would make the invite easy, not the connection |
| Join code (plan) | a short text (address + port) to send in any chat and paste into TruMenu; TruGhost takes the peer from it instead of the INI | nothing from third parties; over the internet together with a VPN | design only |
| Private VPN | each machine gets a fixed address the other can reach; TruGhost only needs that address (see "Two PCs") | install once on both sides. Tailscale: "$0", "Up to 6 users", "only suitable for non-commercial use" [6]. Hamachi is still offered: "free for up to 5 computers in your network", paid from 49 $ a year; its page footer says 2003-2018 [9] | ✅ docs |
| Port forwarding / UPnP | direct connection | router access (or a router that allows UPnP) | not recommended: an unauthenticated, unencrypted UDP port open to the internet (see "Security") |

A VPN adapter often counts as a "public network" in Windows, so the Windows Firewall may refuse incoming UDP there; a
firewall rule is the user's change (see "Firewall / antivirus").

**Two game windows on one PC** (a test before two PCs): `tru.exe` references `CreateMutexW` once (🔶 possibly a
"run once" lock; the call site is not read); both windows would read the same `TruGhost.ini` and both want port 47800
(a later version could take 47801 when 47800 is busy, loopback only); TruLink listens on a fixed port, so the second
window would have none. Until then the one-window test with `tools/ghost_net.py send` stands in for the friend.

**Order proposed:** (1) one-window test with the sender script (TO TEST 0.2 row 5); (2) a join code page in TruMenu
and the port pair for two windows; (3) two windows on one PC; (4) two PCs over a VPN; (5) a Steam or Discord part only
after the questions above are decided.

Sources (read 2026-12-06): [1] https://partner.steamgames.com/doc/api/ISteamFriends ·
[2] https://partner.steamgames.com/doc/sdk/api ·
[3] https://partner.steamgames.com/documentation/sdk_access_agreement/ ·
[4] https://partner.steamgames.com/doc/webapi/ISteamUser ·
[5] https://docs.discord.com/developers/discord-social-sdk/overview ·
[6] https://tailscale.com/pricing ·
[7] https://partner.steamgames.com/doc/features/multiplayer/networking ·
[8] https://docs.discord.com/developers/discord-social-sdk/getting-started/using-c++ ·
[9] https://vpn.net/

## What the figure changes in the game (`Figure=1`)

Stage L and the planned stage 0 change nothing. The figure is a real instance, so:

| Effect | State |
|---|---|
| one more instance in the instance list, born in the main unit; its object stays loaded until the level ends (one tracker entry) | by construction (as TruMenu `instance.spawn`) |
| every new instance except the player is registered with the player's sense manager (0x5ba7f2 -> 0x716860): the own aim may lock on the figure | static, not played |
| enemies: their candidate filter takes the player and faction members only - they should ignore the figure | inferred, not played |
| the game's portal signals act on every instance: the figure changes its unit at portals; into a unit that is not loaded the game removes it. Whether other signals (triggers) fire for a non-player instance is not known | open - the log line `figure: ... changed its unit` shows the portal part |
| no physics, no ground: the figure floats exactly where the other player's position is (a plain instance has no gravity, no world collision) | static |
| save games: an instance without an intro id should not be saved | inferred, not played |
| one pose: `doppelganger` / `co_doppelganger` have one animation | static (DRM sections) |

## Open questions the first runs answer (each has its log line)

| # | Question | Log line |
|---|---|---|
| 1 | Is main state 1 "playing" in every situation that should show a ghost (cinematic, pause, death)? | `local: playing / not playing ...` at every change |
| 2 | Is the pad poll always on one thread? | `tick: pad poll on thread ...` (one line per thread) |
| 3 | Does section 0's animation id say what the player does (walk / run / climb), or is it a blend tree's root? | `local anim: section 0 id a -> b` (`LogLevel=2`) |
| 4 | Does the object load without blocking and how long does it take? | `figure: ... requested` -> `figure: ... born` (time between the two lines) |
| 5 | Object type of the figure object | `figure: ... has the object type n` (refusal) or the birth line |
| 6 | Portals / unit dumps | `figure: ... changed its unit`, `figure: instance ... is gone` |

## Exports

`TruGhostVersion()`; `TruGhostPeer(float pos[3], float *yaw, int *mainUnit, int *ageMs)` -> 1 while a ghost is visible
(for an overlay marker); offline only: `TruGhostValidate(data, length, room)` (the validator's verdict),
`TruGhostSelfTest(report, size, &checks)`, `TruGhostNetSelfTest(report, size, &checks)` (refused while enabled and, since 0.2, in every case inside the game:
with `Enabled=0` the plugin has not checked the exe, so the test looks at the game's pad poll site itself).

## Build and tests

```
scripts\windows\Build-TruAsi.ps1 -Name TruGhost -OutDir <out>
cl /nologo /O2 /MT /W4 src\asi\TruGhost\SelfTest.cpp /Fe<out>\SelfTest.exe          (x86 tool prompt)
../bin/pyt -t 110 tools/ghost_net.py selftest                                        83 checks
../bin/pyt -t 110 tools/ghost_net.py vectors --out <out>/vectors_v0.txt              36 packets
<out>\SelfTest.exe <out>\TruGhost.asi <out>\vectors_v0.txt net                       23 + 36 + 9 checks
../bin/pyt -t 110 tools/ghost_check.py [--exe <tru.exe>]                             source rules (+ the 34 byte checks)
```

## TO TEST 0.2 (nothing of this has run in the game)

| # | Setup | Expected |
|---|---|---|
| 1 | install with the shipped INI (`Enabled=0`), start the game | `TruGhost.log`: one line `loaded - disabled`; nothing else |
| 2 | `Enabled=1`, `Mode=echo`, `Figure=0`, `LogLevel=2`; load a level, walk | `base checks: 9 of 9 ok`, `figure checks: 25 of 25 ok`, `pad pointer ... hooked`, `local: playing, main unit n ...`, after 3 s `ghost: VISIBLE (same main unit)`; `local anim` lines while moving |
| 3 | as 2 with `Figure=1` (back up the saves first) | `figure: doppelganger (id n) requested`, then `born as instance ...`; the figure follows the own path 3 s behind; set `Figure=0` in the INI: gone within a second |
| 4 | as 3 with `Record=1`, walk a minute, quit | `TruGhost.trace.txt` next to `tru.exe` |
| 5 | `Mode=net`, addresses as shipped (127.0.0.1); in the same level: `../bin/pyt -t 110 tools/ghost_net.py send <trace> --loop 3` | `net: UDP socket bound to 127.0.0.1:47800`, `first valid packet from the peer`, the figure walks the recorded path; `ghost_net.py listen` shows the own states |
| 6 | two PCs on one LAN / VPN, on each PC: `BindAddress` = its own address, `PeerAddress` = the other PC's address, `BindPort=47800` and `PeerPort=47800` (see "Two PCs"), the same `Room` | both logs: `net: UDP socket bound to <own address>:47800`, `first valid packet from the peer`, in the 10 s line `in ok` grows and `other sender` stays 0; each sees the other's figure while both are in the same main unit (`ghost: VISIBLE (same main unit)`) |
