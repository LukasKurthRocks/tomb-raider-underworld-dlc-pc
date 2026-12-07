Title: Golden shotgun port fixes: uidebugtext init words in the converter, HUD weapon kind 5 in the exe catalogue

Branch: `lukas/golden-port-fixes` (from `main` 4be8902)

---

Golden shotgun port fixes: uidebugtext init words in the converter, HUD weapon kind 5 in the exe catalogue.
Category: `tools` + `docs`.

## Goal

Two port faults around the DLC 1 golden shotgun (reward 219), each with its evidence, so that your tree holds the same
values as the Xbox:

- **Converter (data)**: `tools/script_learn.py` gets a rule for the init blocks of the native type `uidebugtext`. The
  learned script table has no informative base word for that userType, so every init word fell back to the generic
  label prefix `('init', 10, 1[, 0])` = `id16a:100` (a Symbol in the first u16 half): flags, floats and colours came
  out as u16 halves (flag 1 -> `0x00010000`, 9.0 -> 2.4e-41, 0.1 -> `0xcccd334f`, -1.0 -> 6.9e-41). B281 holds
  **415** such words in 46 members of 24 unit DRMs: the golden shotgun's unlock screen (`dlc_dungeon` script 23339,
  member 2: 10 words) and 45 copies of the countdown digit of the "title update missing" error screen (9 words each).
- **Exe (code)**: the HUD weapon name `0x77bd80` (TU `0x8247dbc0`) knows weapon kinds 0..4 on PC 1.1; the TU adds kind
  5 = `wp_dlc_gold_shotgun`. On PC 1.1 kind 5 takes the default branch and the HUD names the pistols while the golden
  shotgun is in hand. New catalogue entry `ours.tu77bd80`: compare 4 -> 5, the sixth jump-table entry in the int3
  padding right after the table, a 10-byte case and the name in the `.text` zero tail at `0x83dc60` - no new section.

## Hypothesis

None for the values: the 415 words are compared word by word with B281 and with a build of ours that has the same rule;
the exe bytes are built from the Steamless output with `tools/exe_patches.py build` and followed instruction by
instruction. Open, marked as such in the docs:

- The exe entry was **not played in the exe form**. The same logic (compare 5, a sixth case naming
  `wp_dlc_gold_shotgun`) ran as a run-time patch in our game on 2026-12-06 and the HUD named the golden shotgun.
- Tables that pick something by weapon kind **without** a compare (holster, model) were not searched for kind 5. The
  search that was done (TU against retail: call sites of query `0x36` that read byte `+4`, compares with 5 after it,
  constants changed 4 -> 5 / 5 -> 6) finds only this function.
- None of the `uidebugtext` screens is shown on PC 1.1 (below), so the converter fix changes no picture today.

## Files touched

- `tools/script_learn.py`: `UIDEBUG_UT`, `_init_node` / `_init_leaves` (walk one member's init tree with the walker you
  already have), `uidebug_words` (offset -> class by the path in the PC layout), and in `convert` these words take
  their class before the table is asked. `TRUDLC_SCRIPT_UIDEBUG=off` restores the learned classes for A/B runs. No
  other function changes; `train`, the table file and `evaluate` are untouched.
- `docs/data/exe_patches.json`: entry `ours.tu77bd80` (4 sites, `needed_for` DLC 1 with evidence). No profile added
  (no exe of yours holds it yet).
- `docs/EXE_PATCHES.md`: counts (46 entries; DLC 1: 2), the catalogue row, a paragraph with the bytes and the reasons
  the space is free, one line under "Open".
- `docs/ENGINE.md`: 7.2 "uidebugtext init blocks", 20.2 "HUD weapon name, weapon kind 5 (golden shotgun)".
- `docs/FINDINGS.md`: section "Golden shotgun (DLC 1 reward 219, offline, Dec 2026)".
- `docs/TRU-Knowledge.md`: two rows under "Scripts", one under "The game program (exe)".
- `docs/INVESTIGATION.md`: 13 "Golden shotgun".

No `work/` file, no plugin, no game data. 7 files, 182 lines added, 6 changed.

## What is not in this PR

- **Unlocking / giving the weapon.** We found no code that gives it on either platform (the reward code sets the reward
  bit and counters; script 23339 has no opener; the weapon comes into the hand only by name). In our fork this is a
  plugin option, which stays with us.
- **The golden shotgun's loading-screen entry.** It exists only in the title-update version of generalbank script 6;
  B281 carries the PC script (byte-equal to the PC base game), which has no such entry. If you port the TU version (your
  loading-screen analysis), three words of that entry must hold PC values (label text id, label binding path, binding
  count) - listed in `docs/FINDINGS.md` "Golden shotgun". Our pipeline tools for that (`script_init_from_pc.py` with
  `--loc-fields` / `--sym-fields`, `generalbank_build.py --port-fixes`) belong to our own generalbank rebuild and are not
  part of this PR.
- **Text 5174** (the unlock screen's heading, a developer placeholder): the Xbox has the same placeholder in every
  language, so it is not a port fault; we changed it only in our own tree.
- **Ammunition shown for the sixth PDA weapon entry**: the Xbox PDA script has the same values; not a port fault.

## How to check

**Converter** (your converter, the Xbox originals of the 24 DRMs):

    TRUDLC_SCRIPT_UIDEBUG=off  -> convert the 24 unit DRMs as today: output = B281 in these words
    (default)                  -> convert again: only type-8 sections of 19 script ids change, 415 words

Script ids and words per id (B281 -> fixed): 22782 18, 22899 9, 22901 9, 22902 36, 23339 10, 24261 9, 24363 9, 24693
9, 24710 9, 25561 18, 25594 18, 25657 45, 25658 90, 26109 9, 26178 9, 26179 9, 26613 18, 26614 9, 26635 36, 26655 36.
Example `dlc_dungeon` 23339: `+0x544` `00010000` -> `00000001`, `+0x578` `000042f0` -> `41100000` (9.0), `+0x5bc`
`0000c160` -> `bf800000` (-1.0); 22902: `+0x1054` `00010000` -> `1`, `+0x1088` / `+0x108c` `cccd334f` -> `3dcccccd`
(0.1).

**Exe catalogue**:

    python -I tools/exe_patches.py list          # 46 entries, DLC 1: 2, exit 0
    python -I tools/exe_patches.py check EXE     # your exe today: ours.tu77bd80 "original"
    python -I tools/exe_patches.py diff OLD NEW  # after adding the 4 sites: 3 ranges, all "catalogued"

**In game** (needs the weapon in hand; in B281 it cannot be chosen - see above): DLC 1, golden shotgun drawn -> the HUD
names the golden shotgun instead of the pistols.

## How it was checked

**Offline** (our fork; your `main` 4be8902 as base; the patch applies there with `git apply --check`):
- Converter, your `script_learn.py` and the patched one side by side on the Xbox originals of the 24 DRMs (same table,
  same id map): 46 scripts with `uidebugtext` init, 2 540 leaves, **415 words change, all 415 inside these leaves**; at
  each of them B281 holds the unpatched output, and our build with the same rule holds the patched output (= the Xbox
  word in PC order). 0 violations.
- The PC layout comes from the PC's own pair, PC generalbank script 9 member 1 against Xbox retail generalbank script
  10 member 1 (53 leaves: all `s32` except the text node and the byte field (0, 108)).
- Who shows these screens: the error screen opens at 37 places in 18 level / start scripts, each in the "not found"
  branch of the profile menu's title-update query (`uiprofilemenu` native 18); on PC 1.1 that native is
  `0x7a4130 -> 0x798580` `mov eax, 2; ret`, and all three compare forms take the "found" branch. 206 game logs of ours:
  0 "not found" lines. Script 23339: no reference in any DLC DRM.
- Exe: the switch head `0x77be4a`, the table `0x77bfa4` and the int3 padding `0x77bfb8` are the same in the Steamless,
  build_exe.sh, B138, B270, B274, `ours`, `ours_b138` exes, the stage 37 (`padshadow`) exe and the normalized GOG exe.
  `0x83dc60 .. 0x83dc7f` is zero in all of them and no code references it (absolute-operand scan); no branch lands in
  the patched bytes (rel32 scan + decode of the function); the table address has one reference (the `jmp`).
- `exe_patches.py build` with the new entry on profile `ours_b138` -> md5 `ba0568fb46a6c9f9b6ef1f5bfb7b53a3`, on
  profile `b274` -> md5 `746e02d9da5cb2237d45f9ce26681fbd`; read-back 46 entries, 0 mixed / unknown; `diff` against the
  profile exe: 3 ranges, all `ours.tu77bd80`; `check` of the b274 build against the new catalogue: 42 patched, 3
  replaced, 1 original, exit 0. The new case decoded: `push 0x83dc6c; jmp 0x77bf6a`, `0x83dc6c` = the name + NUL,
  `0x77bf6a` = the common tail of the five original cases (each pushes the address of its name and jumps there).

**In game 2026-12-06** (our tree, Steam): the run-time form of the exe entry (same logic, the table copied into plugin
memory) - golden shotgun in hand, the HUD named it. The exe form and the converter fix were not played.

## Questions

1. Loading screen: when you port the TU version of generalbank script 6, do you want the three words of the golden
   shotgun's entry from us as a rule (or as a check) in your pipeline? Then the weapon can be chosen there and the HUD
   entry matters in your build too.
2. Exe: in place (`.text` zero tail, like `ours.tu6fe790`), or would you rather have kind 5 as a stage of your chain
   (e.g. after stage 37 `padshadow`, in `.tufin`)? We can send either.
3. `docs/STATUS.md` says the golden shotgun is "unlocked after all treasures". We found no such rule in the data we read
   (reward 219 is the relic in `dlc_dungeon`). Do you know where that line comes from?
4. `script_learn.py eval` on the base pairs was not run with the rule (it touches only `uidebugtext` members). Should
   we run it before you merge?

## Game build

Offline on the Steam exe 1.1 (Steamless `--realign`) and the B281 tree; in game on our tree (Steam PC), run-time form
only. Not tested on GOG (the normalized GOG exe has the same bytes at every site).

🤖 Generated with [Claude Code](https://claude.com/claude-code) - reviewed and approved by me before posting.
