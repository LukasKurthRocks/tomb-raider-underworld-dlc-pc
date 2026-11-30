# Development log

Snapshots from development builds - what the test tools show along the way, newest first. Nothing here is needed to
install or play; the [README](../README.md) and [INSTALL](INSTALL.md) cover that. Images are development builds (debug
overlays, log lines, sometimes substitute shaders), scaled down to 1280 px. The README shows the current state; older
pictures move here.

## 2026-11-19 - One evening, many proofs

One live evening with TruMenu 0.22.65, from the chapel through the manor and the secret chamber into both DLCs. Most
of the build was evidence logging, and most of it paid off - including the answers that were "no".

- **The villa lever moves in two steps.** The manor's electric wall switches count as "on" before and after they are
  used, so a plain "switch on" did nothing. Asked the other way round first, the lever goes up; asked to switch on
  after that, it goes down, the switch is marked as used exactly as after Lara's own pull, and the secret door (or the
  front door) opens. A one-press version is next.
- **A door that is pulled out.** One manor door opens only when Lara throws the grapple onto its ring and pulls: the
  moment the door has turned past a set angle, its puzzle graph switches to "pulled out", the grapple lets go and a
  quarter of a second later the door bursts. The graph even carries a quieter variant without the burst.
- **The sinking post, caught once.** For days Lara had dropped 3.4 m into a slanted wooden post in the Beneath the
  Ashes dungeon now and then. This time the log caught it: when she turned on top, the climbing data still held the
  slanted pillar below the standing spot, and the turn put her onto the pillar's line. In about ten more tries - also
  after a fresh game start - the climb ended another way, the standing spot was held and nothing sank. Facing angle,
  stick, first climb after a load and run-up are ruled out; what makes the climb end the "wrong" way is the next
  question.
- **Thor's pillar, measured by hand.** Instead of trusting the computed floor areas, the pillar was pushed to the
  places that really work: one spot next to the cage from which Lara reaches the way out, one from which she reaches
  an artifact over a column ring. The computed areas were in the right galleries but out of the pillar's reach - the
  stones on the chamber floor turned out to be level geometry, not loose objects. The next build draws only what the
  pillar can actually be pushed to.
- **Jump arcs.** The flight arc now uses the real launch speed; a jump from the beam is the game's normal forward jump.
  The preview, though, picked a small step-down move from the beam and pointed straight down - the move the game
  keeps ready is not the move it uses when the button is pressed. Jumps back off a wall do not go through the launch
  function at all.
- **The outfit that stands still.** Switching Lara live into the doppelganger's outfit in Beneath the Ashes no longer
  freezes the game, but Lara does not move, and the following checkpoint reload crashed - the same crash as on 7 Nov:
  the game rebuilds the player from the replacement outfit, which that DLC has not loaded. A guard before every
  reload is planned.

Also seen: balancing without falling off works, the green tint in Lara's Shadow is the shadow-power look, the
fall-damage curve and the doppelganger's higher fall limits hold in game, and the rock-vein jump in the goo room turned
back five times in a row - not because of the stick.

## 2026-11-17 - Counting backwards: black loading screens and the PDA sonar crash

![The manor loading screen with its picture again (it was black before the fix)](screenshots/dev-loading-screen-manor-image-back-2026-11-17.jpg)

Seen in game on 17 Nov: the manor and chapel loading screens show their pictures again, and the PDA sonar opens in the
base game without a crash. Two long-standing faults turned out to be the same one:

- **Black loading screens** in the base game (manor, Mediterranean, Thailand, the crypts, Mexico, Jan Mayen) while the
  ship, Arctic Sea and both DLC loading screens always had their picture.
- **The PDA sonar crashed** at once in the base game and in DLC 1 with the ported PDA file.

Every UI screen script keeps a start list: the widgets the game builds and hangs on the screen when it opens. In front of
the list stands a count, and the game builds exactly that many entries. The list itself is written backwards - from the
last declared widget to the first, on Xbox and PC alike. When the title update added new widgets (among them the two
DLC loading pictures), the original base-game pictures moved to the end of the list. Our build kept all 193 entries but
an old count of 182, so the last eleven entries - six of the eight base-game pictures among them - were never built.
They were loaded, but hung on no screen, so they were never drawn. The sonar screen had the same fault with 12 instead
of 13: the map widget never became part of the screen, and selecting it read an empty focus list.

Both counts now take the Xbox value, and the pipeline has a check that compares every such count with the entries
stored behind it (no further case in the whole tree: 298 files, 17 564 scripts). Lesson kept for the next fault:
when an old, always-working UI element disappears after a port, check the counts first.

## 2026-11-17 - The box behind the DLC mission screen

![Xbox: dark translucent box behind picture, text and list | PC: no box](screenshots/dev-dlc-mission-panel-xbox-vs-pc-2026-11-17.jpg)

Left the Xbox (title update, Xenia), right the PC before the fix. The title update added exactly one element to the DLC
mission screen: a plain rectangle without a texture, almost black at 58 % opacity, 28 x 14 UI units - 13-92 % of the
width and 16-86 % of the height, exactly the box in the Xbox picture. The PC uses the disc version of the script without
it, so the box was missing on every way into the screen. The element is now added to our UI bank.

![PC before and after: the same screen without and with the box](screenshots/dev-dlc-mission-panel-pc-before-after-2026-11-17.jpg)

Checked in game on 17 Nov (right): the box sits behind picture, title and list, the light blue title is not darkened -
the drawing order matches the Xbox.

## 2026-11-16 - The chapel puzzle, read live

![Puzzles nearby in the chapel: switches locked by the middle plate, plates, the four shadow figures and their targets](screenshots/dev-chapel-puzzles-nearby-2026-11-16.jpg)

TruMenu's "Puzzles nearby" list, built only from the objects loaded around Lara (no puzzle tables): the four wall
switches are locked while the middle plate is up, each pressure plate lists what it opens, and the shadow pillar shows
its four figures with the target and how many pulls are still needed. Read live with TruLink and checked against the
game's scripts:

- Three plates, four weights, two weights per plate - Lara alone also presses a plate, but cannot stay there. The middle
  plate lights the fire and unlocks the wall switches.
- Each wall switch turns one figure one step (a -> b -> c -> d -> a). The pictures are only checked on a switch pull while
  the fire burns; a picture finished in the dark is remembered and opens its lock at the next pull with fire.
- The great shadow door opens only while the turning pedestal is held, and closes at 3.5 degrees per second; the two door
  wings are coupled to the pedestal.

![The pedestal's label: door open 144 degrees, closes in about 41 s](screenshots/dev-chapel-door-time-left-2026-11-16.jpg)

The remaining time on the pedestal's label matched the measured closing exactly (144 / 3.5 = 41 s). TruMenu can now
also hold such a door open, bring the weights to Lara or onto a plate, and set the figures to the target - always
through the game's own paths, never by moving doors or locks directly.

## 2026-11-16 - Developer buttons left in the levels

No picture. The switch scan over all level data (every switch, lever, plate and its target) found buttons named
`puzzle_cheat_button`, `is_cheat_button` and `cine_cheat_button` in several base-game units - in the Mediterranean
(kraken room, the opening cinematic), Thailand (puzzle room), Mexico (ball court) and the chapel. They are developer
shortcuts: the puzzle ones are linked to the puzzle's moving parts. The one in the chapel has no link at all and sits
about 12 m below the chapel floor - out of reach, under the map.

## 2026-11-14 - TruMenu, 10-14 Nov: what was added

No picture. In these five days TruMenu went from 0.22.13 to 0.22.50 (0.22.49 is installed on the test PC, 0.22.50 is
built). The new pages and switches, grouped by topic; "played" = used in game on the test PC, "built" = not tried in game
yet:

- **Sonar** (page "Game settings", group "PDA / sonar"; 0.22.48 / 0.22.49): full sonar map (display only), hide the
  "MAP" placeholder, floor markers, all connected areas, triangle cap, map of this unit - played (full map, all connected
  areas, triangle cap; see the sonar entry below).
- **Adrenaline on Lara's character page** (0.22.48 / 0.22.49, with TruShadowCombat 0.6.14 / 0.6.15): adrenaline mode
  without a target, vault-off strike without X, circle aim help, fill / drain percent, "stays full", "refill after use" -
  played: mode without a target, strike without X, aim help; the other options partly.
- **Sound** (0.22.45 / 0.22.47): single sounds, music tracks and ambience off or solo (`snd.mute`, `snd.solo`), a sound
  monitor (every voice incl. the paused ones, also in the main menu), the sound box as a log at the bottom right, sonar
  sound off - the monitor played, sonar sound off played (one remaining sound with the sonar open is still being traced).
  0.22.50 (all FMOD channels, log lines with the real mute state) built.
- **Test arena "Arena 1 - Kampf"** (0.22.26, spots 1d-1f in 0.22.32, from the main menu in 0.22.46): six spots, one-hit
  kill off, spawn and load enemies - played, also straight from the main menu.
- **Chapter page "Kapitel"** (0.22.31 / 0.22.35 / 0.22.48): the base game's chapters with their checkpoints in walking
  order, one click jumps there, units without data greyed - played from a running level; from the main menu built (0.22.50).
- **Photo mode** (0.22.33 / 0.22.34): `photo.on` / `photo.off` / `photo.shot` and poses `photo.pose 1-7` through the game's
  own free camera - built, not yet tested in game.
- **Device glyphs** (0.22.30, on by default since 0.22.38): button prompts follow the last used device - played (see 13 Nov).
- **Main menu and teaser** (0.22.20 - 0.22.22, 0.22.39 - 0.22.42, 0.22.48): attract video off, a teaser timer line, a
  teaser icon with 16 display styles (default 12 "small, count badge"), shown only in the main menu - video off and timer
  played on 10 Nov, the icon seen in game, style 12 chosen by the project owner.
- **Debug view** (0.22.37 / 0.22.38 / 0.22.42 / 0.22.43): labels as symbol / name / both, room names, key items, labels
  fading behind walls, "current room only", markup with "type #id" labels - played (0.22.37 / 0.22.38); the markup fix
  (see 13 Nov) installed, not yet checked again at the spots.
- **Subtitles** (0.22.14): `sub.lang` switches the subtitle lines on screen at once - played on 10 Nov.
- **Page "Tests"** ordered by the packages of the test guide (0.22.28 / 0.22.44) - played.
- **Settings reset** (0.22.25): `settings.reset` writes the whole `TruMenu.ini` again (a 16 KB buffer had cut the ~42 KB
  file) - built and installed, no reset done in game since.

Details per version: [TruMenu README](../src/asi/TruMenu/README.md) and the [CHANGELOG](../CHANGELOG.md).

## 2026-11-14 - the DLC mission screen from the pause menu: Xbox vs PC

![Left: Xbox 360 original in the Xenia emulator - the DLC mission screen ("Unter der Asche" / "Laras Schatten") opened during play, a semi-transparent grey box behind the preview picture, the description and the mission list; right: the PC at the same screen - the same picture, text and list drawn straight onto the bright waterfall behind, no box](screenshots/dev-dlc-mission-screen-xbox-vs-pc-2026-11-14.jpg)

*Left: Xbox 360 original in Xenia; right: development build (debug view label on), DLC 2 start, German game text. Both
open the DLC mission screen from the pause menu while a level runs. On the Xbox a semi-transparent grey box (about 13-92 %
of the width, 16-86 % of the height) sits behind the preview picture, the description and the mission list; on the PC
it is missing and the text lies on the scene - hard to read in front of the waterfall. Suspected, not proven: the box is
part of the title update's menu script, while the PC runs its retail script ([DLC_MENU.md](DLC_MENU.md)). Not fixed yet.*

## 2026-11-14 - the DLC 2 PDA: Xbox vs PC

![Left: Xbox 360 original in the Xenia emulator - Lara's Shadow's journal-style PDA with three entries "Ziele / Tipps", "Gebietsinfo", "Steuerung" and a picture of an open journal; right: the PC in DLC 2 - the base game's "Croft VX2" device PDA with sonar map, area info without numbers ("Relikte /", "Schätze /"), weapon selection, inventory, help, a greyed journal and revisit location, and the PC's "Spiel fortsetzen"](screenshots/dev-pda-dlc2-xbox-vs-pc-2026-11-14.jpg)

*Left: Xbox 360 original in Xenia; right: development build, DLC 2 start; German game text. Lara's Shadow has its own
PDA on the Xbox: journal look, three entries (objectives / hints, area info, controls) and no sonar. The PDA page checks
the level tag "dlc2", swaps the background art and rebuilds the menu with three entries - already so in the February 2009
prototype, so the missing sonar is a design choice, not an unfinished leftover. The PC showed the base device PDA because
the fork's own tree dropped the DLC's `g_pda.drm` and kept the PC's own PDA file, which knows no DLC - hence also no area
preview and empty relic / treasure counts in both DLCs. A rebuilt DLC `g_pda.drm` (the PC's PDA scripts with the DLC
parts ported) is ready but not yet installed and tested - in progress. Planned after that, as an option: a switch that
keeps the base PDA with its sonar in DLC 2. See [TRU-Knowledge.md](TRU-Knowledge.md) section 6, rows "PDA main menu per
level" / "PDA on the PC (fork)", and [ENGINE.md](ENGINE.md) section 8.2 "PDA main menu per level".*

## 2026-11-14 - sonar status: the whole map, every connected area, no gaps

![Development build: the PDA sonar in Helheim with TruMenu's full sonar map on - several Helheim rooms drawn completely as a cyan wire mesh, with room portals, checkpoints and thralls labelled by the debug view; on the left TruMenu's quick toggles, group "PDA / sonar"](screenshots/dev-sonar-full-map-helheim-2026-11-14.jpg)

*Development build, TruMenu 0.22.48 "Full sonar map" on, debug view labels on (`l7_helheim02`). The sonar normally shows
only what Lara's pings have revealed: points inside the ping radius and in her line of sight, remembered in the save, and
a face only when all three of its points are revealed. The full map is display only - TruMenu lets the draw function treat
every point of the loaded map rooms as revealed; nothing is written into the reveal memory or the save, and switched off
the game's own picture is back at once. (The sonar hang in both DLCs of 13 Nov - broken collision meshes in 18 of 22
converted map files - was fixed in the converted data on 14 Nov.)*

![Development build, DLC 1 water-wheel area with the full sonar map, two shots: left the map broken into floating pieces with the sound log open, right the same area complete with all nine connected rooms and the TruMenu group "PDA / sonar" showing "All connected areas" and "Full map: triangle cap 300000"](screenshots/dev-sonar-triangle-cap-dlc1-2026-11-14.jpg)

*Left (TruMenu 0.22.48): gaps and floating pieces - the log reported every 10 s "triangle cap hit: 93 572 drawn, 28 709
refused", about 23 % missing (the end of the water tunnel and all of the caverns). The game refuses every map triangle
past 93 571 per frame. That number is only a counter, not a buffer size - the map goes out in batches of 2000 into a
vertex pool that grows on the PC - so TruMenu 0.22.49 raises it to 300 000 (`[Sonar] TriangleCap`), and only while the
full map is on; without it the game's value stays. The Xbox title update has the very same limit (93 571), so a big DLC 1
area would be cut there too if that much were revealed (read from the code, not seen on an Xbox). Right (0.22.49): "All
connected areas" on - the sonar also draws the rooms of other floors that it had loaded anyway (no extra loading, the
level streaming is not touched): all 9 rooms, 250 909 triangles, no cap line.*

![Development build: the DLC 1 sonar full map seen from above - the rooms near the view bright, the rooms further away fading to dark](screenshots/dev-sonar-distance-fade-dlc1-2026-11-14.jpg)

*TruMenu 0.22.49, DLC 1 water wheel: the sonar fades the far rooms out. Where the fade comes from is still being looked
for; a TruMenu value for it (default = the game's, smaller or larger possible) is in the works. See
[TRU-Knowledge.md](TRU-Knowledge.md) section 6, rows "Sonar memory and limits", "Sonar triangle budget", "Sonar on the
Xbox", "Sonar and loading zones", "Sonar map sizes, DLC 1 water-wheel area", and [ENGINE.md](ENGINE.md) section 14,
rows "PDA sonar draw + full-map patch", "PDA sonar floors, load scope", "PDA sonar TU twins".*

## 2026-11-14 - the sonar in Lara's Shadow says "MAP"

![Development build: the PDA sonar at the start of Lara's Shadow with TruMenu's full map on - instead of a map of the room it shows huge 3D block letters "MAP", with checkpoint flags and the portal to Yggdrasil hall 1 drawn by the debug view](screenshots/dev-sonar-map-placeholder-dlc2-2026-11-14.jpg)

*Development build, TruMenu 0.22.48 "full sonar map" on (draw every vertex as revealed, display only) with the
placeholder filter off, debug view labels on. At the foot of the Eitr fall (checkpoint 9400) the sonar map file of the
DLC 2 start unit holds no map of the room - only the developers' placeholder: the word "MAP" as a 100-face block mesh.
The same placeholder sits in base-game units that never got a sonar map (e.g. `l7_monastery`) and in every new
`dlc2_*` room; the Xbox 360 source and the DLC 2 prototype hold the identical mesh, so this is not a port error. Only
the three Yggdrasil units DLC 2 reuses from the main game have real maps. In normal play the letters are rarely seen
(the sonar reveals only what is near and in sight); with the full map TruMenu hides them by default (`[Sonar]
HidePlaceholder=1`). See [TRU-Knowledge.md](TRU-Knowledge.md) section 6, rows "Sonar maps DLC 2" / "Sonar maps DLC 1 /
base".*

## 2026-11-13 - floating lines: object markup drawn at the world origin

![Four development-build shots with TruMenu's markup view on: top left the DLC 1 dungeon - a yellow coil of three stacked rings floating in the air in front of a wall above a door, Lara below; top right and bottom: the first caverns of DLC 1 - straight yellow lines across the rock walls, through the room and diagonally through a waterfall, with no edge under them](screenshots/dev-markup-floating-lines-dlc1-2026-11-13.jpg)

*Development build, TruMenu 0.22.37 debug view with markup on (`Debug: 16 on`). Top left: `dlc_dungeon` - a yellow
"coil" in mid-air. Top right and bottom: `dlc_caverns`, the first room of DLC 1 after the start warp - straight yellow
lines across the rock and through the waterfall. Markup is the climbing and interaction geometry (ledges, poles, jump
targets). The edges of a unit are stored in world coordinates, but the markup of an object lies in the object's own
frame: the game moves every point with its owner's bone matrix before use, TruMenu's markup view drew the points raw - so
every object's edges ended up around the world origin. The coil is the ledge markup of the two
`dlc1_uo_pillar_of_doom` objects; projected with the logged camera it lands on the picture within 1-13 pixels. The first
suspect, the briefly loaded start unit `dlc_level1_start`, was ruled out (its edges lie 130-150 m away), and the markup
data are the Xbox's word for word. Fixed in TruMenu 0.22.43 (points through the owner's matrix as the game does it,
labels "type #id"), installed, not yet checked again at these spots; the three lines in the caverns fit the edges of the
cavern hall gates, but not exactly - the new labels will tell. See [ENGINE.md](ENGINE.md) section 14, row "Markup point
frame (W5)".*

## 2026-11-13 - button prompts follow the device

![Development build, the same DLC 2 ledge hint twice: left with keyboard and mouse as the last device - "Halten Sie UMSCHALT oder FESTSTELL gedrückt und bewegen Sie sich mit (L-stick symbol) auf einem Sims rasch weiter. Drücken Sie LEER, um fortzufahren."; right with the pad - LB / RB symbols, the same L-stick symbol and the A button](screenshots/dev-device-glyphs-keyboard-vs-pad-2026-11-13.jpg)

*Development build, TruMenu `[Input] DeviceGlyphs` (0.22.30, on by default since 0.22.38), DLC 2, German game text, two
shots seven seconds apart. Left: last input from keyboard / mouse - the prompt names the bound keys (UMSCHALT /
FESTSTELL = Shift / Caps Lock, LEER = Space). Right: last input from the pad - the pad symbols. TruMenu answers the
game's own glyph pass with the last used device, and the prompts switch live (confirmed 14 Nov). The stick symbol in the
keyboard version is strictly wrong: the DLC hint texts carry stick characters that the game's glyph pass never replaces,
so DeviceGlyphs never sees them. The PC rewrote its base-game hints without sticks, only the DLC texts kept them. On a
keyboard "W A S D" would be right - planned. See [ENGINE.md](ENGINE.md) section 16, rows "Button glyphs in text (Q9)" /
"Stick glyphs in DLC hints (W7)", and [TRU-Knowledge.md](TRU-Knowledge.md) section 10, row "Button prompts".*

## 2026-11-13 - a thrall in red light: the vault-off strike

![Development build: Lara in mid-air at the upper right after vaulting off a viking thrall in the first Yggdrasil hall, the picture tinted red during the slow motion, the headshot circle on the thrall, the debug view's trigger boxes around](screenshots/dev-vault-strike-thrall-yggdrasil-2026-11-13.jpg)

*Development build, TruShadowCombat 0.6.14, debug view trigger boxes on; base game, `l7_yggdrasil_hall01`. With a full
adrenaline meter, LT locked on the thrall and X held, Lara vaults off it (state 1014): the meter empties, the thrall is
knocked into "Vaulted", the headshot circle comes up and Lara's time ramps down to 0.2 for about 3.5 s - the shot falls
inside that slow motion. Nothing in the game had to be changed for this. Two days earlier vaults gave no slow motion, and an earlier
reading of the player chart had looked at the wrong record; on 12 Nov the chart showed the only way into the strike: a
**full** meter, a hard lock with a target and X **held** - without a full meter Lara only vaults. TruShadowCombat 0.6.13 /
0.6.14 log every step of it (strike prompt, strike, Vaulted, circle, slow motion), which is how this shot is matched to
its log lines. See [TRU-Knowledge.md](TRU-Knowledge.md) section 3, rows "Vault-off strike" / "Adrenaline mode", and
[ENGINE.md](ENGINE.md) section 13.7, row "Vault-off strike entry (group L)".*

## 2026-11-13 - "I am a rock": a hidden developer object in the Mediterranean

![Development build: Lara floating with TruMenu's flight cheat below the Mediterranean sea floor; under her a dark flat plane labelled "co_rock - I am a rock", behind her the sonar eye puzzle gate of the first underwater puzzle](screenshots/dev-co-rock-seafloor-2026-11-14.jpg)

*Development build, TruMenu flight cheat and debug view labels on (object names, checkpoints, portals, trigger volumes). Below the
playable geometry of `l1_seafloor`, near the eye puzzle gate of the first underwater puzzle, lies an object called
`co_rock` - in game a dark flat plane, its start state named "I am a rock". The data show a leftover developer cheat
object: its class script reads controller input (north / south / east / west and two diagonal moves), answers a wrong
step with "Nope", and its sub-objects print lines such as "activate cheeet", "ragdoll" and "game completed". No
script, cutscene or trigger of the game ever uses it, and floating through it does nothing - the input sequence is
still unknown. See [ENGINE.md](ENGINE.md) row "`co_rock` cheat object" and [TRU-Knowledge.md](TRU-Knowledge.md) row
"Cheats".*

## 2026-11-11 - start-up crash on PCs with more than 31 CPU threads

No picture. The original PC game does not start on a PC with more than 31 logical CPU threads. Its CPU count loop shifts
a bit through the process affinity mask, but the shift works modulo 32: with bit 31 set the loop never ends and writes
past a 256-byte stack array. The known work-around is a Steam launch option that starts the game on 16 CPUs
(`cmd /c start "" /affinity FFFF %command%`). `TruQoL` caps the mask at that single call instead (`[Startup] ThreadCap`).
The live test on a 36-thread PC (8 Nov) showed a second limit: a cap of 31 ends the count loop, but the game then hangs at
the first load; caps of 8 / 16 / 24 run, 25 / 26 / 28 / 31 hang - above 24 worker threads the pool loses workers (cause
still open). More threads also load no faster (the same unit load times with 8 and 24). So the cap is 8 by default since
TruQoL 0.1.3 - the count the launch-option path gives as well - and on 11 Nov README and
[TROUBLESHOOTING](TROUBLESHOOTING.md) named the crash as fixed; the launch option is only the fallback without TruQoL. See
[ENGINE.md](ENGINE.md) section 3, row "CPU count / > 31-thread start-up crash", and [TRU-Knowledge.md](TRU-Knowledge.md)
section 14, row "> 31 CPU threads".

## 2026-11-10 - ring menu: QUIT GAME on the free bottom position

![Development build, the ring menu twice: left a close-up of the lower left of the ring - load, audio / video, extras, the download arrow (DLC) on slot 7 and the door (QUIT GAME) below it at the bottom; right the whole ring around "Spiel fortsetzen" with all eight icons, the door at the very bottom](screenshots/dev-ring-menu-quit-position14-2026-11-10.jpg)

*Development build, test trees of the menu script (10 Nov), German game text. The game's ring menu has 7 slots plus the
centre. The PC version put QUIT GAME (the door) on slot 7, the Xbox title update puts downloadable content there. The
fork's main menu already had the DLC on slot 7, as on the Xbox - and therefore no exit: the DLC entry had replaced QUIT
GAME. The ring is laid out on 14
positions: slots 1-7 on the left half, the sub-ring positions 8-14 on the right, and position 14 - straight down - is
used on the Xbox only for the storage device and by no PC menu at all. The door now sits there with its own click area:
DLC on slot 7 in both menus (as on the Xbox), QUIT GAME on position 14, also while a sub-ring is open. Left: tree 5 up
close; right: tree 6. See [ENGINE.md](ENGINE.md) section 8.2, rows "Ring geometry: 14 positions (script 7)" / "Ring
layout "V3 P14, stage light"", and [TRU-Knowledge.md](TRU-Knowledge.md) section 12, row "Ring menu".*

![Development build: 32 frames of the pause menu opening, left to right and top to bottom - the ring icons appear one after the other from the top, the door at the bottom comes last](screenshots/dev-ring-menu-ring-in-frames-2026-11-10.jpg)

*Frames of the pause menu opening (tree 6). The ring comes in slot by slot; the door appears as step 8, right after
slot 7, so the last item also comes in last. In tree 6 it still popped in; tree 7 the same evening gave it the slots' own
fade and grow (copies of slot 7's animation set). Since 11 Nov this layout is built by the pipeline (step Generalbank).*

## 2026-11-10 - steam in the end room: Xbox vs PC

![The same spot in the DLC 2 end level three times, Lara on a rock ledge above the depths: left Xbox 360 original in Xenia with a bright bluish haze over the stones and a blurred cave wall; middle the PC without full-screen effects, clear and dark, with debug labels; right the PC with full-screen effects and depth of field on, a little brighter and softer](screenshots/dev-end-room-steam-xbox-vs-pc-2026-11-10.jpg)

*Left: Xbox 360 original in Xenia; middle: development build without full-screen effects (debug labels on); right:
development build with the game's own full-screen effects and depth of field switched on (`Set-TruDisplay.ps1`). In
`dlc_yggdrasil_end` the Xbox shows a bright bluish haze over the stone, and the far cave wall blurs. The data are not the
difference: fog block, post-effect parameters and all particle records of the goo effects are the same on both sides
(measured). Part of it is a setting - on the test PC the registry had full-screen effects and depth of field off, and
then the game creates no post effect at all. Switched on, the PC comes closer, but the milky haze stays weaker. The rest
is most likely the PC's light limit per drawn object (3 shadow + 3 plain lights + the sun; the Xbox takes 7 of any kind),
which drops some of the blue goo lights - inferred, not measured in this room. See [ENGINE.md](ENGINE.md) section 16,
rows "Post-effect settings gate (2026-11-10)" / "Post-effect parameter DTP of a unit", and
[TRU-Knowledge.md](TRU-Knowledge.md) section 13, row "Rendering".*

## 2026-11-09 (evening) - thralls stop falling at every punch

No picture, the proof is in the logs: with TruShadowCombat 0.6.8 the tutorial thrall in hall02 takes three single
punches as on the Xbox 360 - attack, **Hit** (-20), back to waiting - instead of falling down, getting up and attacking
again and again. The cause was one check the Xbox title update added to Lara's contact hit: after the hit message the
game sends a short push (message 0x91); the title update skips it for enemies (flag 0x400000 on the thrall, now
measured), the PC - built from the code before that update - pushed every enemy into a fall. The plugin translates
that check 1:1 (`[Hit] TranslateImpulseGate`); switched off live, the old falling came straight back. Still open: the
punch combo does not chain yet (every press is punch 1), and a melee kill with the check on still has to be watched
([ENGINE.md](ENGINE.md) section 1, rows "Impulse 0x91" and "Lara's punch combo").

## 2026-11-09 (evening) - the light choice, frame by frame

![The throne in the held end-room cutscene, six frames 0.1 s apart: top row the game's own light order (the dropped shadow light changes every frame), bottom row TruMenu's fixed order (always the same light dropped)](screenshots/dev-throne-light-choice-2026-11-09.png)

*Development build, TruMenu's `light.cutlabels` on: every light the PC had to drop for an object in that frame gets a
label. Top row, the game's own order: the dropped shadow light alternates between #90 and #93 from frame to frame (first misread as #98) -
the throne's brightness jumps between 65 and 74 (of 255). Bottom row, `light.stable` (the default fix): always #94 is
dropped, the brightness stays at 65-69. The flicker explained in the entry below, now seen at work.*

## 2026-11-09 - the throne flicker explained: three lights too many

![Natla in the throne cutscene: top PC (lit warm, then cool, alternating), bottom Xbox 360 original in an emulator (warm hair and cool face at once)](screenshots/dev-natla-pc-vs-xbox-2026-11-09.png)

*Top: PC, six frames of the held cutscene (8 Nov) - Natla's face switches between a warm and a cool light. Bottom:
the same scene on the Xbox 360 original in the Xenia emulator (9 Nov), three frames - no flicker, and she is lit by
both lights at once. The cause, read from the code: a PC material shader takes at most 3 shadow lights + 3 plain
lights + the sun per drawn object, the Xbox shaders take 7 lights of any kind. The PC's light-set builder keeps the
first lights that fit, in the order of a light list that changes from frame to frame - so Natla gets a different
light every frame ([ENGINE.md](ENGINE.md) section 16, "Per-draw light limit" / "Light set builder"). Worked around
with TruMenu's `[Light] Stable` (a fixed order: no flicker, but only the warm light), a finer per-object order is in
test (`light.stablecut`); the full Xbox look would need different PC shaders.*

The README's title picture until 9 Nov, the same flicker up close:

![The throne in the end-room cutscene of Lara's Shadow, held with TruMenu's cutscene pause - its shadow light still flickers](screenshots/dev-throne-flicker-closeup-2026-11-08.gif)

## 2026-11-08 - the flicker at the throne, with the cutscene held

![The throne in the DLC 2 end-room cutscene flickering while the cutscene stands still](screenshots/dev-flicker-throne-2026-11-08.gif)

*Development build, test overlays on (object names, sound list). The end-room cutscene of Lara's Shadow is held with
TruMenu's new cutscene pause (`cine.pause`, 0.22): time, actors and camera stand still, the world runs on - and the
throne still switches between lit and dark, the figures on the stairs with it. So the flicker is not the cutscene's
timeline but something that exists only while the cutscene runs (in normal play the throne does not flicker). Ruled
out so far: a doubled pod model (`dlc2_uo_natlapod`, an exact runtime copy on top of the placed one - removed live,
the flicker stayed) and the black fade card. The walls with baked light stay steady, so the next suspect is the
dynamic light per model (the cutscene brings its own lights around the figures). Recorded 4 s of the game window, 12
frames per second. (Explained on 9 Nov, see above.)*

## 2026-11-08 - the README's former status block (state 2026-11-05, updated 2026-11-08)

On 2026-11-08 the README got a short status table instead; the plugin details moved to [PLUGINS.md](PLUGINS.md). The
former text is kept here as it was (links adjusted to this folder).

The former introduction: *For Lara's Shadow this fork takes its own route: its own conversion of the DLC 2 data, and
the Doppelgänger's shadow power - which came to the Xbox with a game update, not with the DLC files - rebuilt as small
add-ons for the PC game, together with tools that repair converted data and help testing in the game.*

**Current state (2026-11-05, tested on one PC, not a release)**

- DLC 1 (B138): fixes found while testing - the "display driver" box on entering the DLC (shader constants), the
  grapple ring's look, cinematic speech in all five languages. Rebuilt reproducibly by the pipeline step `Repair`.
  DLC 1 starts correctly after playing DLC 2 in the same session (played).
- DLC 2 (*Lara's Shadow*), played in our test builds through the Yggdrasil halls: intro, loading-screen title and
  hint boxes like on the Xbox; the Doppelgänger's original look (title-update shaders translated); the shadow power
  (slow motion, meter and its HUD); the wall run on the rock veins with its camera; the shadow combat moves; the
  waterfall. The crash when thralls were unloaded is fixed, dying around the wall run no longer crashes. The end area
  was reached by a level change, not yet played through in one go. Test evening 8 Nov 2026: the end cutscene is
  visible (it was black), the ceremony room no longer crashes while the goo cannonballs fly, the end-room floor is
  textured and the goo particles look right (soft drips instead of square dots).
- Both DLC: the data fixes found through crash dumps are pipeline steps (WINDOWS_REBUILD.md findings 44-48); our
  `generalbank` (the title update's loading-screen and hint-box scripts ported to PC) is built by the pipeline step
  `Generalbank`.
- Testing: test runs from profiles with automatic log checks (`Invoke-TruTestRun.ps1`, `tests/profiles/`), an
  in-game controller menu with a radial menu and a guided test flow (`TruMenu`), a local link for scripted checks
  (`TruLink`) and a log-only trace of sounds, state changes, spawns and level loads (`TruTrace`).

The README picture's former caption: *Current development build (7 Nov 2026): the start of Lara's Shadow with the test
menu's quick bar, page "Kostueme" (TruMenu 0.21.6) - every outfit of the game's cycle list, here the DLC costume f
"Casual Explorer".*

**Still missing (short list)**

- DLC 2, **where manual play stops now (8 Nov 2026):** jumping from a ledge to a rock vein - Lara reaches the vein's
  attach state, then turns back to the ledge within half a second (state-chart log taken, analysis pending). Getting
  further needs the test menu's teleports.
- DLC 2: the shadow finisher never starts (its target list stays empty); thralls now take damage and die with the
  translated damage switch (`TruShadowCombat` `[Damage] Translate`, live test 07.11.), a full playthrough of the first
  thrall fight is being tested; a moaning sound loops; Lara's ponytail stretches during the slow motion (the title
  update's cloth time step is translated behind a switch, off by default); some title-update shaders are still drawn
  with substitutes; the achievement fix is untested in game.
- DLC 1: a crash while loading the dungeon in our current test builds (under investigation).
- Costume packs: converted and checked offline (pipeline step `Costumes`), not played yet.
- What we check after every change: [Regression-DLC2.md](Regression-DLC2.md) (DLC 2) and
  [Regression-DLC1.md](Regression-DLC1.md).

## 2026-11-07 - the enemy navmesh, drawn by the game itself

The PC `tru.exe` still contains the complete debug drawing of the pathfinding middleware (NavPower). The switches are
plain bytes in the executable and are off in the retail build. TruMenu 0.21 turns them on from the quick bar (page
*Render-Details*, group *Navmesh*); this evening they were seen on screen for the first time.

![Development build: navmesh outlines in the corridor between Yggdrasil hall 02 and the end area](screenshots/dev-navmesh-hall02-corridor-2026-11-07.jpg)
*Lara's Shadow, corridor from the second Yggdrasil hall to the end area. Green: the outlines of the navmesh areas -
the floor the thralls may walk on. It only appears with two quick bar rows on: "Navmesh Flaechen" (the game's
`planner_areas` switch) and "Alle Ebenen" (the layer mask; the navgraphs of this unit sit on layers 11 and 12, which
the game leaves out of the mask). Bottom left: TruMenu's log overlay with exactly these two switches.*

![Development build: navmesh on the towers and platforms of the end area, seen from above](screenshots/dev-navmesh-end-towers-2026-11-07.jpg)
*The end area from above (TruMenu's flight mode; key line bottom right). The outlines lie on the tower tops, ledges and
platforms; large areas also reach across the water, and one group floats without floor near the waterfall - possibly
left over from the base-game level this area was built from (not checked yet). The hint at the top is the title
update's finisher hint, which our port shows but does not close yet (the closing messages 34 / 38 are still to be
translated).*

Edge colours, read from the game's draw function (`0x40c3a0`, colours at `0x88e484` ff.): green = plain edge,
red = one side has area flag bit 27, blue / magenta = area flag bit 26 differs / is set, yellow / orange = two 4-bit
area values compared. What the flags mean is not known yet. The installed navgraphs are byte-identical to the Xbox
data, so none of this is a conversion artefact.

## 2026-11-07 - quick bar pages: plugin switches, costumes, a borrowed outfit

![Development build: quick bar page Fixes in the DLC 2 mission menu](screenshots/dev-quickbar-fixes-2026-11-07.jpg)
*TruMenu 0.21.5, page "Fixes": all 113 INI switches of our plugins in one place, one group open at a time, "live" or
"Neustart" (takes effect after a restart) per row. Here the shadow power group, over the DLC 2 mission menu.*

![Development build: Lara in the doppelganger outfit with the DLC 2 shadow meter](screenshots/dev-doppelganger-costume-hud-2026-11-07.jpg)
*Costume test in TruMenu 0.21.6 at the start of Lara's Shadow: switched back from costume f to `doppelganger_casual`, the
outfit that loads the DLC 2 player extension with it - the game then treats Lara as the doppelganger again and shows
the shadow meter (top left, red and yellow).*

## 2026-11-06 - debug view at Croft Manor

![Development build: TruMenu debug view, Croft Manor forecourt](../assets/dev-debugview-manor-forecourt-2026-11-06.jpg)
*The test menu's debug view (TruMenu 0.15) in the base game, on the forecourt at Croft Manor's entrance during the
end-of-chapter cutscene. Trigger volumes by kind (red: fire that kills, yellow: plain, cyan: planes), the loading area
between the main hall and the exterior, the active checkpoint and object names. The main hall's triggers hang beside
the cutscene's facade set - the walkable interior is not behind it.*

## 2026-11-02 - thralls in the second Yggdrasil hall

![Development build: Lara's Shadow, Yggdrasil hall 02](../assets/dev-dlc2-hall02-thralls-2026-11-02.jpg)
*DLC 2 in the second Yggdrasil hall with the test menu's log overlay. The thralls still use substitute shaders here
(translated since).*
