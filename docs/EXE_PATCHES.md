# Executable patches (`tru.exe`) - catalogue

Every known change to the PC executable that the port needs, applies or considers: the upstream exe chain (crash
guards, title-update (TU) code translated by upstream, upstream's own code), TU code we translate in place, and the
state of each one. One entry per patch, one or more sites per entry. Machine-readable twin (the source of truth for
the tool): `docs/data/exe_patches.json`. Tool: `tools/exe_patches.py` (`check` / `build` / `diff` / `list`,
`--selftest`). Which entries started as a TruMenu memory patch or a live patch, and what the menu does now:
[MENU_TO_EXE.md](MENU_TO_EXE.md).

Addresses are PC virtual addresses (image base 0x400000; header bytes = 0x400000 + file offset) of the
Steamless-unpacked Steam `tru.exe` v1.1. TU / retail addresses are Xbox 360 (base 0x82000000). `tru+X` in older notes =
VA - 0x400000.

## Overview

TU code the PC exe never received is patched into the exe; DLC data are rebuilt by the converter (see
`docs/DATA_FIXES.md`).

45 entries (2026-12-01; `tools/exe_patches.py list` prints the counts):

| Needed for \ Origin | guard | TU | upstream | diag | all |
|---|---|---|---|---|---|
| base game | 2 | - | - | - | 2 |
| DLC 1 | 1 | - | - | - | 1 |
| DLC 2 | 10 | 24 | 3 | - | 37 |
| tool | - | - | - | 2 | 2 |
| unknown | 3 | - | - | - | 3 |
| all | 16 | 24 | 3 | 2 | 45 |

TU = 19 upstream translations + B274 + 4 own translations (`ours.*`). No entry is needed by both DLCs (`DLCs`) on the
evidence at hand.

## What belongs here (and what does not)

A fault belongs in this catalogue when it lives in **code** (or in constants inside the executable): the PC exe
never received the Xbox title update, so TU logic and TU constants are missing and can only be added by patching the
exe (in place or in a new section). Upstream crash guards and upstream code fixes are exe changes for the same reason.
The fix is a byte patch of the player's own Steam exe, applied by `tools/exe_patches.py build` after checking the
original bytes.

A fault in a **file the game loads** (DLC DRMs converted from the Xbox originals, TU data files) does not belong here,
even when the symptom looks the same in game: the game takes those values from the file at load time, so patching
memory or the exe does not fix them (2026-11-30: writing the corrected ledge word at run time had no effect). Those
faults are conversion faults; the fix is a rule in the converter pipeline that rebuilds the file correctly from the
player's Xbox originals. They are catalogued in `docs/DATA_FIXES.md`. The DLC files themselves are never shipped or
patched as files.

Rule of thumb: where the wrong value lives decides the catalogue (exe code / constant -> here; loaded file -> data
fixes); the origin (TU, conversion, upstream) is a separate column.

## Reference executables

| Name | md5 | What | Catalogue profile |
|---|---|---|---|
| Steam v1.1 | `b36da327a320eab8b5c8464b27685840` | encrypted Steam exe (kept as `tru.exe.steam_original`) | - |
| Steamless | `56d1ce2dffa62f16354063da2df44d5a` | Steamless `--realign` output; input of every build | `steamless` (no entry patched) |
| build_exe.sh | `f47814ff116a4a33842bdb846bf97982` | upstream `scripts/build_exe.sh`: LAA + 3 guards | `build_exe_sh` |
| B138 | `5560abacbc6968cdc17871c3ec8ca21c` | upstream chain stage `reticle` (B117) = B138 kit exe = the exe the fork plays | `b138` |
| B270 | `2b7ee74c37394be208195efd0952cd5f` | upstream B269 / B270 exe (`tools/win_diag/fix_exe.py`, chain stage `cs2`) | `b270` |
| B274 | `eee91f786b7d198a51de2b2d7c7cddab` | upstream chain stage `tu616` (`work/ws/exe_chain/tools/chain.py`); not published as an exe | `b274` |
| ours | `6f795ed40271b3d91a45e654486b3de8` | B274 state, K13 as our in-place translation (`ours.k13a` / `ours.k13b`) + `ours.tu5e7db0` | `ours` |
| ours_b138 (first) | `2ce1444f1a2bded1b6a7ac5ced9b3e1e` | B138 + `B274` + `ours.k13a` + `ours.k13b` + `ours.tu5e7db0` (no upstream payload), 2026-12-01 | `ours_b138_0112` |
| ours_b138 | `a077a515b3d674faab281e8651a0d065` | the first ours_b138 + `ours.tu6fe790` (hook + cave in the `.text` zero tail, no new section) | `ours_b138` |

All profiles were built from the Steamless output with `tools/exe_patches.py build` on 2026-12-01; the four
upstream md5 values (build_exe.sh, B138, B270, B274) came out exactly, so the catalogue covers every byte upstream
changes. The upstream chain itself (35 stages + `tu616`, stage -> md5 -> script) is in upstream's
`work/ws/exe_chain/CATENA.md` / `tools/chain.py`; most stage scripts are not in the public repository, so the
catalogue takes those bytes from the exe compare (Steamless -> B270, 1306 changed bytes outside the new sections, every
one assigned to exactly one entry; `diff` Steamless -> B270: 106 ranges, all catalogued).

## Columns

| Column | Meaning |
|---|---|
| ID | `up.<stage>` = upstream chain stage (or part of one); `B274` = TU constant (upstream B274); `ours.*` = own in-place TU translation; aliases K1 - K14 / `#n` = the numbering of the 2026-11-06 exe compare |
| Sites | PC address and length of each site (full list with bytes in the JSON) |
| Origin | `guard` = crash guard without TU template; `TU` = title-update logic (translated by upstream or by us); `upstream` = upstream's own code / data; `diag` = upstream diagnostics |
| Needed for (evidence) | `base game` = a gap or fault of the main game, visible without a DLC; `DLC 1` / `DLC 2` / `DLCs` = without the patch the DLC does not work or not as on the Xbox; `tool` = diagnostics; `unknown` = no evidence. Every value names its evidence (game test, DLC data, code, upstream CHANGELOG); never guessed. **ELIM** = elimination for upstream crash guards added after B138: upstream added them while it converted DLC 2 (B139 - B269, CHANGELOG B269 "crash guards"), the base game runs on the retail exe, and DLC 1 was played from start to end credits on B132, whose exe is chain stage `reticle` (= B138) - so neither needs the guard. JSON fields `needed_for` / `needed_for_evidence` |
| Stage / build | upstream chain stage and the build of its reference exe (`chain.py`); "inferred" = stage taken from the target section / CATENA stage text, not from a stage exe |
| Bytes | original / patched (hex, single short site only; else see JSON) |
| Status | test level: `offline` / `tested live (TruLink)` / `to test (exe)` / `tested in exe` |

## Catalogue

| ID | Sites | Origin | Needed for (evidence) | Stage / build | What | Bytes | Status |
|---|---|---|---|---|---|---|---|
| up.laa | 0x400116 1 B | guard | unknown: no record why upstream set the flag (no crash or memory figure in CHANGELOG / ENGINE) | laa / <= B138 | LARGE_ADDRESS_AWARE (Characteristics 0x103 -> 0x123) | `03` / `23` | tested in exe (B138) |
| up.fmodinit | 0x582200 6, 0x83de00 14 | guard | base game: boot crash before any DLC content (FMOD System::init fails, AV 0x7b92fb); upstream B138 CHANGELOG "Rare crash right at game start" | fmodinit / B87-B90 | `tools/fmod_init_guard.py`: FMOD init failure leaves three locals 0 (AV 0x7b92fb) | JSON | tested in exe (B138) |
| up.lighttex | 0x50a645 6, 0x50a683 6, cave 0x83de60 128, counters 0x83de20 4, `.text` flags | guard | unknown: AV 0x5076fa seen in PC dumps (2 of 36 lights); level / data of the light not recorded (ENGINE 16) | lighttex / B87-B90 | `tools/light_tex_guard.py`: light X+0x418 points at a render view (AV 0x5076fa); `.text` writable | JSON | tested in exe (B138) |
| up.soundplex | 0x5920d5 7, 0x83df00 4, 0x83df40 68 | guard | DLC 1: AV 0x592218 in the upstream user test of B89 (2026-10-17), a DLC 1 build (DLC 2 converted from B139); the file of the null node is not named (tools/soundplex_guard.py) | soundplex / B87-B90 | `tools/soundplex_guard.py`: SoundPlex node without data plays nothing (AV 0x592218) | JSON | tested in exe (B138) |
| up.reticle | 0x71e710 6, 0x83dfd0 44 | guard | unknown: B117 guard; what triggered it is not recorded (Befund-Kit-Unabhaengigkeit-1011 section 3) | reticle / B117 | lock-on target guard (playerDrawCombatLock, handle resolver 0x5b39d0); ours: `tools/combat_lock_guard.py` | JSON | tested in exe (B138) |
| up.nullret | 0x4d095a 1 (row 3) | guard | DLC 2: ELIM B139-B157 | nullret / B139-B157 | member id path 0x4d08e0: member not found -> return 0 | `22` / `46` | offline / to test (exe) |
| up.dlc2data | 0x7ab6a3 5, 0x7b5d23 4, cave 0x83dc80 383 | upstream | DLC 2: natives 0x46..0x49 of the native class `dlc2data`, upstream B157 (DLC 2 work) | dlc2data / B157 | Lara binder natives 0x46..0x49 + native class `dlc2data` | JSON | offline / to test (exe) |
| up.sections | header (8 sites), `.tuload` 0x1236000, `.tuext` 0x1237000, `.tufx` 0x1241000, `.tufin` 0x1242000 | upstream | DLC 2: carries the code of the DLC 2 TU entries (every entry with requires up.sections) | tuload / s1 / fx / fin, B158-B245 | four new sections (code + data of every later stage; NumberOfSections, SizeOfImage, section table) | JSON (md5) | offline / to test (exe) |
| up.tuload | 0x5d4469 8, 0x5de3a3 6, 0x8abe50 4 | TU | DLC 2: player object 857 doppelganger_casual = the DLC 2 player (ENGINE 19, Knowledge 2.3) | tuload / B158 | player object `lara_doppelganger` -> `doppelganger_casual` | JSON | offline / to test (exe) |
| up.s1.tables | 0x768b82 28, 0x768bd7 16, 0x787343 4, 0x78735a 4, 0x78736b 3 | TU | DLC 2: doppelganger condition / action / state tables = the DLC 2 player (Knowledge 2.3) | s1 / B159 | Lara and doppelganger condition / action / state tables -> TU copies in `.tuext` | JSON | offline / to test (exe) |
| up.s2.frame | 0x7228af 4 | TU | DLC 2: shadow power module = DLC 2 (Knowledge 4) | s2 / B159 | per-frame player hook (shadow module) | `1d ff ff ff` / `8c b7 b1 00` | offline / to test (exe) |
| up.s2.pred | 0x7655c0 4, 0x765600 4 | TU | DLC 2: shadow meter predicates 1046 / 1047 = DLC 2 shadow power (Knowledge 4) | s2 / B159 | predicates 1046 / 1047: shadow meter bit 0 / bit 6 | JSON | offline / to test (exe) |
| up.s4.tm10 | 10 sites 0x716845 .. 0x7228a5 | TU | DLC 2: upstream CHANGELOG B269: TU code "needed by DLC2 (wall-run, attacks)"; TruShadowCombat ports the same list for the DLC 2 combat | s4 (inferred) / B159 | targeting list 7 -> 10, mask 0x71 -> 0x3f1, array 0x1c -> 0x28 | JSON | offline / to test (exe) |
| up.s4.slot7 | 0x71d8c2, 0x765a0d, 0x765a29, 0x76d9b6 (1 each) | TU | DLC 2: upstream CHANGELOG B269 "attacks"; TruShadowCombat maps TU slot 6 for the DLC 2 combat | s4 (inferred) / B159 | targeting slot `push 6` -> `push 7` (TU numbering) | `06` / `07` | offline / to test (exe) |
| up.k13a | 0x5d593f 5 (#15) | TU | DLC 2: same logic as ours.k13a: live 2026-11-30 DLC 2 ledges 2517 / 2527 -> vein 2569 | s6 (inferred) / B159 | K13a getter 0x5d5930: 21 / 22 / 23 -> `[P+0x5c0]` + 0 / 0xa0 / 0x140 via `.tuext` 0x123f520; alternative to `ours.k13a` | `83 f8 15 75 0e` / `e9 dc 9b c6 00` | offline / to test (exe) |
| up.k13b | 0x759b74 5 (#60) | TU | DLC 2: markup types 22 / 23 = DLC 2 rock veins (TU-new types; the TU changes no base-game data, Knowledge 13) | s6 (inferred) / B159 | K13b 0x759a90: types 15 / 22 / 23 -> `[P+0x214]` via `.tuext` 0x123f74f; alternative to `ours.k13b` | `83 f8 0f 75 25` / `e9 d6 5b ae 00` | offline / to test (exe) |
| up.s6.markup | 8 sites 0x5d6e68 .. 0x782a6c | TU | DLC 2: markup types 22 / 23 = DLC 2 rock veins (TU-new types; the TU changes no base-game data, Knowledge 13) | s6 (inferred) / B159 | types 22 / 23: markup slots 0 / 1 / +8, type limit + table, Geo5, wall move, conditions 607 / 608 | JSON | offline / to test (exe) |
| up.s7.wallrun | 7 sites 0x6fe0e5 .. 0x7117e3 | TU | DLC 2: wall run on veins (Knowledge 3 "Wall run (DLC 2)"); upstream CHANGELOG B269 "wall-run" | s7 (inferred) / B159 | wall run on type 22: segment range, **segment step 0x6fe798 (= TU 0x82400598, type 22 -> -1)**, TNode, corners, bone | JSON | offline / to test (exe) |
| up.s8.nullkey | 0x785dc6 9 | guard | DLC 2: ELIM B159 | s8 / B159 | null action key guard | JSON | offline / to test (exe) |
| up.fmodempty | 0x7c497b 6, 0x83de40 23 | guard | base game: boot crash before any DLC content (empty FMOD list, AV 0x7c4984); B269 still lists "Rare FMOD crash at start-up" | fmodempty / B159-B225 | empty FMOD list at boot (AV 0x7c4984) -> error 0x25 | JSON | offline / to test (exe) |
| up.cs | 0x5ee94d 6, 0x83df90 22 | guard | DLC 2: ELIM B225; DLC 2 pack11 ships its own camerashakes.drm (+ shake 26087, ENGINE 22) | cs / B225 | camerashakes guard 1 | JSON | offline / to test (exe) |
| up.s8n | 0x723330 5, 0x723380 5, 0x7295a0 7 | guard | DLC 2: ELIM B234 | s8n / B234 | null markup filter guards (pointer < 0x10000) | JSON | offline / to test (exe) |
| up.log | 0x441fb0 6, 0x785967 7 | diag | tool: diagnostics: animation / chart condition logger | log / B234 | animation logger + chart condition logger (rings in `.tuext`) | JSON | offline / to test (exe) |
| up.btnmap | 0x7820e0 9 (K8, #75) | TU | DLC 2: K8: TU buttons 141..147 of the DLC 2 chart attacks and shadow power (DATA_FIXES K8) | loge + fin / B234, B245 | input condition 150: buttons 141..147 from the PC records of the same key (we have it as TU data) | JSON | offline / to test (exe) |
| up.logf | 0x7594c0 6, 0x7595a7 5 | diag | tool: diagnostics: wall probe logger | logf / B234 | wall probe logger | JSON | offline / to test (exe) |
| up.att608 | 0x772f8a 6 | TU | DLC 2: action 608 attaches to a type 22 vein; live 2026-11-19 dlc2_goo_room (ENGINE 14 N10) | att / B236 | action case 608: attach to markup type 22 | `8d 83 a7 fd ff ff` / `e9 f1 df ac 00 90` | offline / to test (exe) |
| up.g0 | 0x448100 8, `.shad` 0x10d9f00 214 | guard | DLC 2: ELIM B236 | g0 / B236 | native script 0 guard | JSON | offline / to test (exe) |
| up.fx.cm | 0x7227db 4, 0x722866 4 (K11) | TU | DLC 2: K11 doppelganger mode only (Knowledge 3: no adrenaline in the DLC 2 doppelganger mode) | fx (inferred) / B236 | CombatManager::Update skips the adrenaline tick + bar in doppelganger mode (TU 0x823dca00) | JSON | offline / to test (exe) |
| up.fx.null | 0x625ff5 6 | guard | DLC 2: ELIM B236 | fx (inferred) / B236 | null pointer guard in 0x625f60 | JSON | offline / to test (exe) |
| up.fx2 | 0x5bc70e 4 | guard | DLC 2: ELIM B236 | fx2 / B236 | instance pointer guard before 0x597690 | `7e af fd ff` / `70 4d c8 00` | offline / to test (exe) |
| up.keep | 0x5de3b6 4 (K12) | TU | DLC 2: K12: object 857 (DLC 2 player) must be in the keep list, else camera crash 0x5ff851 (ENGINE 20.1) | keep / B236 | current player object into the GlobalInfo +4 keep list | `a6 33 fe ff` / `46 32 c6 00` | offline / to test (exe) |
| up.gp7 | 0x773bea 5 | TU | DLC 2: shadow sounds / shadow meter HUD (Knowledge 4) | gp7 / B245 | GlobalParams[7] + shadow sounds / meter HUD | `5f 5e 8b e5 5d` / `e9 5e de ac 00` | offline / to test (exe) |
| up.dmg | 0x63761b 1, 0x6376d5 11 (K14) | TU | DLC 2: K14: DLC 2 damage types 17..27; on PC 1.1 DLC 2 hits do nothing (Knowledge 13, live) | dmg / B245 | enemy damage switch 0..16 -> 0..27 (TU 0x822f60e0 1:1) | JSON | offline / to test (exe) |
| up.splash | 0x6e68dc 6 (K9) | TU | DLC 2: K9: doppelganger damage types 0x10 / 0x16 (ENGINE 13.7) | fin / B245 | MeleeSplashDamage: damage type 0x1a -> 0x10, 0x10 -> 0x16 (doppelganger) | `8b 48 0c 83 ec 0c` / `e9 26 bb b5 00 90` | offline / to test (exe) |
| up.fin | 0x71dc5e, 0x7659ed, 0x85b0fc, 0x85b15c, 0x8abe54 (4 each) | upstream | DLC 2: finisher on thralls (DLC 2 enemies, Knowledge 3 / 13); upstream CHANGELOG B269 "attacks" | fin / B245 | finisher package: targeting 9 parameters, condition 2011, message 0x11c handlers, player init wrapper | JSON | offline / to test (exe) |
| up.dtpg | 0x54df80 11, 0x54dfa0 11 | guard | DLC 2: ELIM B246 | dtpg / B246 | DTP id range guard in the section getters | JSON | offline / to test (exe) |
| up.chunk | 0x624d0b 7, 0x697067 8 | guard | DLC 2: ChunkDoll "failed to create geom" live 2026-11-07 hall02 (DLC 2), first thrall shatter (CHANGELOG 2026-11-07) | chunk / B247 | no ChunkDoll while the physics world is locked | JSON | offline / to test (exe) |
| up.hairdt | 0x5bbec2 6 (K1) | TU | DLC 2: K1 doppelganger mode only; upstream CHANGELOG B269 "cloth time step for the doppelganger's hair" | hairdt / B262 | player cloth dt / world time scale (TU 0x82278120), doppelganger mode only | `d9 05 88 f1 e7 00` / `e9 39 58 c8 00 90` | offline / to test (exe) |
| up.sap | 0x5be3a8 7, 0x5be3c7 2 (K2) | TU | DLC 2: ELIM B265; upstream CHANGELOG B269 "larger SweepAndPrune pool" | sap / B265 | SweepAndPrune pool 1000 / 200 -> 3000 / 500 (TU 0x8227b9f0) | JSON | offline / to test (exe) |
| up.cs2 | 0x5ee9bc 6, 0x83dfa8 26 | guard | DLC 2: ELIM B269; DLC 2 pack11 ships its own camerashakes.drm (ENGINE 22) | cs2 / B269 | camerashakes guard 2 | JSON | offline / to test (exe) |
| B274 | 0x85e4ac 4 | TU | DLC 2: live 2026-11-30 dlc2_goo_room ledge 2580 (TruLink); base-game ledges 616 - 629 deep not checked | tu616 / B274 | ledge floor limit (read by 0x7260b0 at 0x726354 / 0x7263eb): -628.9395 -> -616.2975 as the TU | `21 3c 1d c4` / `0a 13 1a c4` | tested live (TruLink) 2026-11-30 (DLC 2 `dlc2_goo_room` ledge 2580); exe: to test |
| ours.k13a | 0x5d5930 64 (in place) | TU | DLC 2: live 2026-11-30 dlc2_uo_piston_a ledge 2517, dlc2_goo_room ledge 2527 -> vein 2569 (TruLink) | - | K13a getter (TU 0x8229ed50): 21 / 22 / 23 -> `[P+0x5c0]` + 0 / 0xa0 / 0x140; bytes below | below | tested live (TruLink) 2026-11-30 (ledges 2517 and 2527 -> vein 2569); exe: to test |
| ours.k13b | 0x759b01 120 (in place) | TU | DLC 2: markup types 22 / 23 = DLC 2 rock veins (TU-new types; the TU changes no base-game data, Knowledge 13) | - | K13b (TU 0x82452198): one type call, 16..20 / 1 / 6 / 4 / 9 / 15 / 22 / 23 -> `[P+0x214]` | JSON | offline / to test (exe) |
| ours.tu5e7db0 | 0x5e7e4a 16, 0x5e7e6a 3 | TU | DLC 2: type 22 -> camera mode 61, a TU climb mode of the doppelganger camera settings (DTP 21237, ENGINE 22); markup types 22 / 23 = DLC 2 rock veins (TU-new types; the TU changes no base-game data, Knowledge 13) | - | box class 0x5e7db0 (TU 0x822ac0c8): type 22 -> 0x3d (camera mode 61, caller 0x5e8295 -> camera manager +0x58) | JSON | offline / to test (exe) |
| ours.tu6fe790 | 0x6fe798 8, cave 0x83dee8 22 | TU | DLC 2: type 22 vein boxes get no neighbour segment (TU 0x82400598); markup types 22 / 23 = DLC 2 rock veins (TU-new types; the TU changes no base-game data, Knowledge 13) | - | segment step 0x6fe790 (TU 0x82400598): -1 for flag 0x400000 **or type 22**; alternative to the segment-step part of `up.s7.wallrun` | `f7 c6 00 00 40 00 74 05` / `e8 4b f7 13 00 75 06 90` | offline / to test (exe) |

`ours.k13a` bytes (64 B at 0x5d5930; source `work/tsearch_3011/patch_getter.py`, identical to the live patch
`$GetterOriginal` / `$GetterPatched` the TruLink script writes; the catalogue builder checks both):

```
original 56578b7c240c8bcf33f6e8018afeff83f815750ea194f0e7008b48508bb1c005000085f67508e845feffff5f5ec35f8bc65ec3cccccccccccccccccccccccccc
patched  56578b7c240c8bcf33f6e8018afeff83e81583f80277208b0d94f0e7008b49508bb1c005000085f6740d69c0a000000003f08bc65f5ec3e834feffff5f5ec3cc
```

**K13 upstream vs ours** (B270 code read with capstone, 2026-12-01): upstream hooks 0x5d593f (`cmp eax,0x15; jne` ->
`jmp 0x123f520`); its `.tuext` code picks 0 / 0xa0 / 0x140 for 21 / 22 / 23, else back to 0x5d5952 (flag switch), and
adds `[P+0x5c0]` - the same result as the TU and as `ours.k13a`. Difference: upstream also tests `[0xe7f094]` and
`[[0xe7f094]+0x50]` for null (then the flag switch); ours, like the retail type-21 path, does not. Same effect in play.
K13b: upstream 0x759b74 -> `.tuext` 0x123f74f: 15 / 22 / 23 -> 0x759b79, else 0x759b9e - same types and targets as
`ours.k13b`. The two pairs are alternatives (`conflicts` in the JSON); `check` reports the unused one as `replaced`.

**Segment step 0x6fe790 (`ours.tu6fe790`, 2026-12-01)**: TU 0x82400598 returns -1 (no neighbour segment) when the box
flag 0x400000 is set or the box's markup type (getter 0x5be340) is 22; the PC tests only the flag. Upstream has this
since B159 inside `up.s7.wallrun` (hook 0x6fe798 -> `.tuext` 0x123f586, code read 2026-12-01: `test esi,0x400000; jne
0x6fe7a0; mov ecx,edx; call 0x5be340; cmp eax,0x16; je 0x6fe7a0; jmp 0x6fe7a5` - the TU logic). Taking that stage into
`ours_b138` would bring the whole `up.sections` payload, so `ours.tu6fe790` is our own variant without a new section:
the 8 bytes `test esi,0x400000; je 0x6fe7a5` at 0x6fe798 become `call 0x83dee8; jne 0x6fe7a5; nop`, and a 22-byte cave
in the zero tail of `.text` (0x83dee8, between the `lighttex` cave ending 0x83dee0 and the `soundplex` counters at
0x83df00; zero in the Steamless, B138 and B270 exes, no plugin address there) sets ZF: flag set -> `xor eax,eax; ret`,
else `mov ecx,edx; call 0x5be340; cmp eax,0x16; ret`; ZF 1 falls into 0x6fe7a0 (`or eax,-1`). edx (box) and esi are
kept, eax / ecx are reloaded on both paths. Source and checks: `work/t2d_0112/patch_segstep.py` (decodes both parts,
checks the branch targets and the bytes of any exe given). Same hook site as `up.s7.wallrun`, so the two are
alternatives (`conflicts`). The two inlined copies of the step (0x7097cb / 0x709894, TU 0x82400bc0) are TruRockVein's
corner sites (type 22 skips the angle) and stay there.

**Box class 0x5e7db0 (`ours.tu5e7db0`)**: its only caller 0x5e8295 (in 0x5e8210, thiscall) stores the result at
`[this+0x58]` and sets byte `+0x7d`; +0x58 is the camera mode of the camera manager 0xe804f0 (ENGINE 22: TU mode +0x54
= PC +0x58), read by offset match, not live. TU type 22 -> 0x3d = camera mode 61, one of the TU climb modes 60..63 of
the doppelganger camera settings (TU DTP 21237; the PC settings DTP 20 has no entry for 58..63).

## Profiles and the tool

```
../bin/pyt tools/exe_patches.py check EXE [--json OUT]                 # state per entry; exit 0 = all known
../bin/pyt tools/exe_patches.py build STEAMLESS_EXE OUT_EXE --profile ours_b138
../bin/pyt tools/exe_patches.py build STEAMLESS_EXE OUT_EXE --profile ours --upstream-exe B270_EXE
../bin/pyt tools/exe_patches.py build STEAMLESS_EXE OUT_EXE --profile b138 --only B274,ours.k13a
../bin/pyt tools/exe_patches.py diff OLD_EXE NEW_EXE [--json OUT]       # changed ranges -> entry or "new (candidate)"
../bin/pyt tools/exe_patches.py list                                    # entries, profiles, Needed for / origin counts; exit 1 = Needed for missing
../bin/pyt tools/exe_patches.py --selftest                              # synthetic PE, 22 checks
```

The JSON is generated: `../bin/pyt -t 300 work/exe_0112/make_catalog.py STEAMLESS_EXE B270_EXE --out
docs/data/exe_patches.json` (Needed for values and candidates are tables in that script).

`build` writes only over checked original bytes (or skips a site that already holds the patch), reads every entry
back and prints the md5 and the matching profile. Sites longer than 256 bytes (the four new sections, the `dlc2data`
cave) are kept as md5 only; they come from `--upstream-exe` (the B270 exe) and are checked by md5. `--only` adds
required entries (`requires`, e.g. every hook into a new section needs `up.sections`) and refuses alternatives chosen
together (`conflicts`).

Fixed 2026-12-06: five entries lacked `requires up.sections` although their sites are jumps into the new sections
(`up.s2.frame` 0x7228af -> 0x123e03f, `up.s2.pred` 0x7655c0 -> 0x123e049, `up.fx.cm` 0x7227db / 0x722866 ->
0x1241356 / 0x124137d, `up.fx2` 0x5bc70e -> 0x1241482, `up.keep` 0x5de3b6 -> 0x1241600). Each site is only the
4-byte rel32 of a call / jmp whose opcode byte did not change, and the generator's rule looked for the opcode inside
the site. `refs_new_sections` in `work/exe_0112/make_catalog.py` now also reads every e8 / e9 of the patched exe that
overlaps a site; with it all 39 upstream entries agree with their `requires` (0 differ). `--only up.keep` alone
therefore adds `up.sections` now; before, it wrote a jump into a section the exe did not have. TruMenu's table
`TruExePatches.h` was generated again (page "Exe patches": these five show "needs sections").

## Plugin overlaps

Our plugins check the bytes of every site they write (they refuse on a mismatch). With an exe that holds upstream
entries, these checks see upstream's bytes:

| Entry | Plugin (site) | Result with the entry in the exe | Proposal |
|---|---|---|---|
| B274 | TruMenu B5 check row 0 (0x85e4ac `21 3c 1d c4`), `ledge.tu` | row 0 fails: log "B274 ledge floor limit FAILED - ledge.tu off", `ledge.tu` refused; the TU value stays (wanted) | TruMenu: accept the TU value in row 0 and report `ledge.tu` as "in the exe" |
| ours.k13a | TruMenu calls 0x5d5930 (read-only helper); live script `Apply-TruLivePatches.ps1` | harmless (call gets the TU result; script says "already patched") | - |
| ours.tu77bd80 (prepared for upstream, not in our catalogue JSON yet) | TruMenu module Golden `golden.hud` / `[Golden] HudName` (compare 0x77be4c, table 0x77bfb8, case + name in the `.text` zero tail 0x83dc60) | up to TruMenu 0.23.25 the memory patch refuses: log "[Golden] HUD name kind 5: patch refused - bytes at 0x... are neither the original nor ours", row greyed; the icon comes from the exe (in game 2026-12-07) | done in TruMenu 0.23.26: the exe form is recognised by shape (compare 5, five original targets, sixth entry = push "wp_dlc_gold_shotgun"; jmp 0x77bf6a), `golden.hud` reports "in exe" and writes nothing, like `ledge.tu` with B274 |
| up.s6.markup, up.s7.wallrun, up.att608, up.sap | TruRockVein (type mapper 0x5d70a0, slots, Geo5, wall move, segment, TNode, corners, bone, selector 0x772f8a, SAP 0x5be3a7) | plugin parts refuse, upstream code runs instead. **TNode z offset: upstream's value is not the TU's** (measured 2026-12-06): same formula on both sides, the TU loads `[0x8207e5ac]` = 474.075 (`lis r9, -0x7df8` / `lfs f0, -0x1a54(r9)` at 0x823fddc4), upstream's `[0x123d9b4]` = 2.02423 is the word at 0x8208e5ac (displacement read unsigned, 0x10000 too high); its attach point lies 472.05 units higher. The PC exe has 474.075 at 0x85e640. ENGINE 14.2 (3a) | leave upstream wall-run entries out (`--without`) while TruRockVein is used; do not take `up.s7.wallrun` into an own profile before its constant is 474.075 |
| up.s4.tm10, up.s4.slot7, up.dmg, up.fin, up.s1.tables, up.log | TruShadowCombat (10 list sites, state 1015 check 0x71d8c0, damage switch 0x637614, vtable slots 0x85b0fc / 0x85b15c, cond 2011 0x7659e0, table pushes, condition list 0x785964) | plugin parts refuse; **slot layout differs, result is the same** (measured 2026-12-06): TU table 0x824022a8 gives 6 -> +0x468 (new) and 7 -> +0x478 (the old 6); upstream keeps slot = TU index (four pushes 6 -> 7, function 0x123e421), the plugin keeps PC slot 6 and puts TU 6 on slot 7 (`SlotOf`) - permutations of each other, hence not mixable. Real difference: slot 8 has no parameters in upstream's exe (its override table `[0x123d900]` is never written) and slot 9 a static copy (0x1242040); the plugin reads both from the DLC 2 tuning table as the TU does. ENGINE 14.2 (3b) | do not combine; one side only. For an own exe entry take upstream's layout (slot = TU index) with the tuning table read for every index |
| up.s1.tables, up.s2.frame, up.s2.pred, up.fx.cm, up.gp7, up.hairdt, up.dtpg | TruShadowPower (table pushes, per-frame 0x7228a8, predicates 0x7655c0 / 0x765600, K11 0x7227da / 0x722865, globals 0x773be1, cloth 0x5bbec2, camera trace 0x54df80) | plugin parts refuse (same TU logic from upstream), camera trace off | leave upstream entries out or retire the plugin parts |
| up.dtpg | TruDataGuard (lookup 0x54df80, exists 0x54df70) | plugin hook refused, upstream guard does the same job | - |
| up.tuload, up.keep | TruDlc2Player (spawn 0x5d4469, costume 0x5de3a3) | plugin refuses, upstream switches the player object | one side only |
| up.s1.tables | TruDoppelganger (builder pushes 0x787343 / 0x78735a / 0x78736a) | plugin refuses, upstream tables used | one side only |
| up.cs, up.s8n, up.dmg, up.sap | TruMenu (cam.shake check 0x5ee940, [Fall] check 0x723330, damage table check, SAP check accepts both) | `cam.shake` and the [Fall] log refuse; SAP fine | TruMenu: accept upstream bytes where read-only |

So `ours_b138` touches no plugin site except TruMenu's B274 check (`ours.tu6fe790` and `ours.tu5e7db0`: 0 plugin hits);
the upstream-based `ours` needs the plugin parts above switched off first (raw list: `work/exe_0112/hook_overlap.py`,
223 hits in 12 plugins, local; same count with the 45-entry catalogue).

## Draft: stage `tucf` ("Continue" = base game after DLC play; not in the catalogue yet)

A proposal for one more chain stage on top of `tu616`: built and checked offline on 2026-12-05, **not played, not
part of the catalogue JSON, not sent upstream**. What it does and why: ENGINE 6.2 "Draft exe stage tucf", Knowledge
"The Continue fix as an exe stage - draft".

**Place in `.tufin` (moved on 2026-12-05, TU-CF-3):** the stage owns ONE block, 0x1242d80 .. 0x1242f40 (448 bytes;
`STAGE_BASE` + the offsets of `LAYOUT` in `patch_tucf.py`, nothing else places a byte). **The run 0x1242d10 ..
0x1242d7f belongs to the upstream stage `padshadow`** (its code `ps_held`, 111 bytes at 0x1242d10, call site
0x123df5c; a stage of its own on upstream's branch, not part of this draft), **and this stage lies behind it, from
0x1242d80.** The first draft of the stage (0x1242d20 .. 0x1242ee0) overlapped that run; it was never installed and is
no longer supported (no switch for it). The same block serves both inputs: `tu616` alone (md5 `eee91f78`) and
`tu616` + `padshadow` (md5 `2766ae16`) - same sites, same bytes, same file offsets (`make_catalog_draft.py
--on-padshadow` refuses anything else). The first 16 bytes of the block are the two run-time cells and padding, zero
in the file: the listing check of `padshadow` wants 16 zero bytes behind its code (0x1242d7f .. 0x1242d8e). Order when
both are wanted: `padshadow` first, then `tucf` (the `padshadow` script asks for the md5 of `tu616` and for a zero,
unreferenced run 0x1242d0a .. 0x1243000). 0x1242f40 .. 0x1243000 (192 bytes) stays free.

```
../bin/pyt work/ws/tucf/patch_tucf.py IN_EXE OUT_EXE [--parts a,c,b]         # IN = tu616 or tu616 + padshadow;
                                                                             # checks every byte first; manifest OUT.json
../bin/pyt work/ws/tucf/test_tucf.py OUT_EXE OUT.json --original IN_EXE \
    --draft work/ws/tucf/exe_patches_tucf_draft.json   # decode + run the new code; exit 0 = "137 checks, 0 failed"
                                                       # (125 without --draft, 90 without --original and --draft)
    [--padshadow PADSHADOW_EXE]                        # on tu616 + padshadow: + 6 = "143 checks, 0 failed"
../bin/pyt work/ws/tucf/make_catalog_draft.py OUT.json --out work/ws/tucf/exe_patches_tucf_draft.json \
    [--on-padshadow OUT2.json] [--padshadow-manifest PADSHADOW.json] \
    --catalog docs/data/exe_patches.json --merged-out MERGED.json [--tufin-from OUT_EXE]
../bin/pyt tools/exe_patches.py --catalog MERGED.json check OUT_EXE
```

`test_tucf.py` takes the placement from `patch_tucf.py` (import, not a second list). Its groups `placement` (no site
of the stage below 0x1242d80, `.tufin` differs from the input only inside the block, the `padshadow` run as in the
input, 16 quiet bytes) and `padshadow` (its 111 code bytes and its call site byte for byte as in the `padshadow` exe
and in its manifest; the stage exe differs from the `padshadow` exe in exactly the 291 bytes this stage changes) are
the proof that the two stages do not touch each other.

| ID | Sites | Origin | Needed for (evidence) | Stage / build | What | Bytes | Status |
|---|---|---|---|---|---|---|---|
| tucf.a | 0x5d4ac2 5; `.tufin` 0x1242e10 56 | TU | DLCs: TU 0x8229ac18 marks every state made in a DLC (level byte 10 = DLC 1 -> 0x200, 11 = DLC 2 -> 0x400 + 0x10000000; Xbox saves hold 0x200 / 0x10000400); the PC listener calls an empty stub there and PC saves hold 0 (ENGINE 6.2 "DLC marker in the game block") | tucf (draft) on tu616 | DLC marker in the save: unit-loaded listener slot 3 sets the level bit in game block +0x1a4 | `e8 d9 0c 07 00` / `e8 49 e3 c6 00` | draft: offline (run in `test_tucf.py`) / to test (exe) |
| tucf.c | 0x78b164 12, 0x78adc3 5; `.tufin` 0x1242db0 32, 0x1242dd0 32, 0x1242df0 32, 0x1242ed0 93; run-time cells 0x1242d80 / 0x1242d84 | PC fix | DLCs: the PC writes `Autosave.TRUSave` after every checkpoint, in the DLCs too (the Xbox writes no autosave there, ENGINE 6.2 "Autosave on the Xbox"); a DLC checkpoint overwrites the base game autosave and `tucf.b` would have no base game state to read | tucf (draft) on tu616 | **PC fix** (no Xbox twin): autosave name by the snapshot marker - `Autosave`, `Autosave_DLC1`, `Autosave_DLC2`, anything else `Autosave_Other` + counter 0x1242d80 (should stay 0) | JSON | draft: offline (run in `test_tucf.py`) / to test (exe) |
| tucf.b | 0x7804e0 5; `.tufin` 0x1242d90 32, 0x1242e50 10, 0x1242e60 104 | TU | DLCs: Xbox title update - "Continue" after a DLC loads the newest state without the marker (TU 0x824916b8; seen in game 2026-12-04); the PC "Continue" starts the RAM snapshot = the DLC just played | tucf (draft) on tu616 | "Continue" in the main menu with a marked snapshot first reads `Autosave.TRUSave`, then continues; **requires tucf.c** (and does nothing without `tucf.a`) | `e9 8b 99 00 00` / `e9 7b 29 ac 00` | draft: offline (run in `test_tucf.py`) / to test (exe) |

All three need the section `.tufin` (`up.sections`, stage `fin`). Draft entries in the catalogue format:
`work/ws/tucf/exe_patches_tucf_draft.json` (generated; `sites` = the `.text` sites, `section_sites` = the `.tufin`
code and data, the same split as `up.chunk` / `up.dtpg`; `block` = the run of the stage and the `padshadow` run
below it; proposed profile `b274_tucf` = `b274` + the three, md5 `37ac742e9ffd704cc4546a5c14040ea5`;
`profile_on_padshadow` = the same on `tu616` + `padshadow`, md5 `e1aa5b3f47423414547bc91d2695c012`; `other_stages` =
how to recognise `padshadow` - its call site 0x123df5c and the first 16 bytes of its code, taken from the manifest
its own script writes). The first draft exe (md5 `fb730965`, block at 0x1242d20) is obsolete.

**Why the entries are not in `docs/data/exe_patches.json`:**

1. The catalogue keeps `.tufin` as one section site with an md5 (`up.sections`). The stage writes 391 bytes into
   `.tufin` (0x1242d90 .. 0x1242f2d), so `exe_patches.py check` on the stage exe reports `up.sections` **unknown** (11 / 12 sites patched) and
   exits 1 - with the catalogue as it is and with the three entries merged in (then: `tucf.a` / `tucf.c` / `tucf.b`
   patched, 43 patched, 1 unknown). With the `.tufin` md5 of the stage exe put into `up.sections` (`--tufin-from`) the
   same exe is "all known", profile `b274_tucf`, exit 0 - and then `tu616` / B270 are the ones with `up.sections`
   unknown. The tool cannot name a part of an added section; one md5 per section fits one exe only.
2. `src/asi/TruMenu/TruExePatches.h` is generated from the catalogue and tied to its md5
   (`tools/exe_patches_header.py check`): catalogue rows need a new header in the same step.

Checked 2026-12-05 with the merged catalogue (not kept in the repository): `tu616` exit 0, profile `b274`, the three
entries original; B270 (`cs2`) exit 0, profile `b270`; Steamless exit 0, 48 original; `diff TU616_EXE OUT_EXE`: 5
ranges, all catalogued (4 in `.text` = the three entries, 1 in `.tufin` = `up.sections`). Run again with the moved
block (TU-CF-3): the stage exe on `tu616` exit 1 with 43 patched, 1 unknown (`up.sections`), exit 0 and profile
`b274_tucf` with `--tufin-from`; the stage exe on `tu616` + `padshadow` exit 1 with 43 patched, 1 unknown; `tu616`
exit 0, profile `b274`, the three entries original. B270 and Steamless were not run again (the `.text` sites and
their original bytes are the same). The `padshadow` exe alone is `up.sections` unknown with the catalogue as it is
(10 / 12 sites: its call site is in `.tuext`, its code in `.tufin`).

**Plugin overlaps of the draft** (TruMenu 0.22.89 source, read only; 1173 byte-check rows and 22 rel32 patch rows of
`TruMenu.cpp` compared on both exes; the other plugin sources searched do not name the four `.text` sites):

| Entry | Plugin (site) | Result with the entry in the exe | Proposal |
|---|---|---|---|
| tucf.c | TruMenu `kAsChecks` row 0x78adbe (state 8: `... 68 0c 14 86 00 ...`) | the row fails -> all autosave gates stay off: W / C (`[Saves] AutosavePerPart`) and S / K (`AutosaveSkipEndScene`, `AutosaveSkipEndSceneDlc1`). The per-part names then come from the exe (same file names); **the end-scene skips are gone** | TruMenu: accept the stage bytes in that row, keep S / K, leave W / C to the exe |
| tucf.b | TruMenu `kAs2Checks` row 0x7804e0 (`e9 8b 99 00 00`) and gate F patch row 0x7804e0 | the row fails -> Continue gates R / F stay off (`ContinuePicksFile`, `ContinueLastPlayed`); "Continue" is the exe's | TruMenu: report "in the exe", or chain behind the cave if the choice of another autosave is wanted |
| tucf.a | - | no plugin site; TruMenu `save.dlcmark` (read only) shows the marker | - |

**TruMenu 0.22.90 (M44e-4)** recognises the three entries at start (`save.stage`: original / stage / unknown per
part; its table `kTucfSites` is checked against the draft JSON byte for byte) and no longer loses anything with them:
the end-scene gates K / S have their own byte checks (none on a stage site), W / C step aside for `tucf.c`
("fixed by the exe"), and with `tucf.b` the Continue gate sits on the native's jump 0x7a8584 instead of the thunk
0x7804e0 and is set only while a DLC autosave is picked. No stage byte is written. Details: ENGINE 6.2 "Stage tucf and
TruMenu".

**The upstream stage `padshadow` against this draft and this fork's plugins** (TU-CF-3, 2026-12-05; the stage
changes the rel32 of the call 0x123df5c in `.tuext` and writes 0x1242d10 .. 0x1242d7e in `.tufin`; it reads
`sh_held` 0x123dc2d and its API block 0x123d820, the control byte 0x8ab4e6, the controller pointer 0xa02b68 and one
import slot):

| Against | Result | Evidence |
|---|---|---|
| stage `tucf` (12 sites) | no conflict since the move | `test_tucf.py` groups `placement` and `padshadow` on the combined exe, 143 checks, 0 failed |
| TruShadowPower, TruShadowCombat, TruShadowHud | no conflict | their sources name neither 0x123df5c nor 0x123dc2d / `sh_held` nor an address 0x1242dxx (search, no hit) |
| every other plugin source under `src/asi` | no conflict | the same search hits `TruMenu.cpp` only |
| TruMenu byte checks and patch sites | no conflict | no row or site of `TruMenu.cpp` lies in 0x123dxxx; in `.tufin` 0x1242d00 .. 0x1242fff only the table `kTucfSites` (0.22.90: the first draft's block, which is why that table is moved with 0.22.91). TruMenu writes the control byte 0x8ab4e6 (`player.control`, photo mode) - `ps_held` reads it as the same gate `sh_held` already uses, so the pad route follows the Shift route |
| `tools/trumenu_ini_check.py` | no conflict | it names no address of either range; the stage table comes from the draft JSON |

**Proposed rows for upstream's chain** (`work/ws/exe_chain/CATENA.md` and `tools/chain.py` are not on this branch, so
nothing was added there):

| # | stage | script | in | out | purpose | reproduced |
|---|---|---|---|---|---|---|
| 37 | tucf | `work/ws/tucf/patch_tucf.py` | `eee91f78` (tu616) | `37ac742e` | DLC marker at unit load (TU 0x8229ac18), autosave per game part (PC fix), "Continue" reads the base game autosave when the snapshot is a DLC state (effect of TU 0x824916b8) | yes: one build with all parts and a -> c -> b one part at a time give the same md5 |
| 38 | tucf (behind upstream's own 37 `padshadow`) | `work/ws/tucf/patch_tucf.py` | `2766ae16` (padshadow) | `e1aa5b3f` | the same sites and bytes; `padshadow` untouched | yes: one build with all parts and a -> c -> b one part at a time give the same md5 |

`('tucf', '37ac742e9ffd704cc4546a5c14040ea5', 'ws/tucf/tru_s8n_sap_cs2_tu616_tucf_cs.exe', 'work/ws/tucf/patch_tucf.py', [])`
(behind `padshadow`: md5 `e1aa5b3f47423414547bc91d2695c012`). The `padshadow` exe was built here from upstream's
script on `tu616` and has the md5 its chain names (`2766ae16`).

**Where the draft leaves upstream's rules for a new stage** (`CATENA.md` "Adding a NEW stage"), each an open point:

- Place: `.tufin` 0x1242d80 .. 0x1242f40 inside the run 0x1242d0a .. 0x1243000 named there (as asked), behind the
  run of `padshadow` (0x1242d10 .. 0x1242d7f); the `.text` tail is not used. **Asked of upstream:** keep a list of
  the owners of that run in the chain notes (`padshadow` 0x1242d10 + 111, `tucf` 0x1242d80 + 448, free from
  0x1242f40) - two stages picked the start of the same run on the same day.
- Assembler: fixed encodings from a small assembler inside the script, not `asmx` / clang (`asmx.py` is not on this
  branch). The bytes are decoded again and run by `test_tucf.py`.
- Switch: no bit of the fin mask 0x1242020 (bit 6 is free); the three parts are chosen at build time (`--parts`).
- Emulation gate: no unicorn here; `test_tucf.py` runs the patched and the unpatched exe in its own small
  interpreter (compares marker, name buffer, registers, stack, written memory, calls) and checks that only the
  declared sites changed. Not added to `tools/run_gates.py`. For the same reason the emulation gate of `padshadow`
  (`emu_padshadow.py`) was **not run** on the combined exe; what stands in for it is the byte proof above (its code,
  its call site and everything else outside this stage's 291 bytes are identical to the `padshadow` exe).
- Manifest: sites with orig / patched, labels and data as in the stage manifests; the md5 is written, the output
  name is the caller's.

**Open (owner / upstream):** sub-sites inside an added section for `exe_patches.py` (for example sites that are
reverted before the section md5 is taken; a missing section = original); a run-time switch on the fin mask;
asmx source instead of fixed encodings; whether the stage goes upstream as one stage or as three.

## Candidates (no evidence yet, not patched)

TU functions next to the DLC areas (ranking `work/tudiff_3011/tu_weight.py`) that no entry and no plugin covers. Kept
in the JSON as `candidates`; one moves into the catalogue only with evidence that DLC data or a game test need it.

| TU | Retail / PC | Kind | What | Needed for | State |
|---|---|---|---|---|---|
| 0x823e0568 | - / - | new function (124 B), TU callers 0x823e0758, 0x823e07d8, 0x823eca24 | bool predicate: doppelganger flag `[[0x829892b0]+0x1244]` -> bit 1 of `[[tracker+0x508]+4]`, else CM +0x1fc bit 20; then bit 7 of the u16 `[[obj]+0x40]` | DLC 2 by code (doppelganger branch) | what it gates not identified; no PC twin |
| 0x82451de0 | - / - | new function (132 B), TU callers 0x8246dd8c, 0x8246dda0 | object `[r3+0]` passes 0x8227b430, then a timer test (GameTracker word +0xcc scaled minus obj +0x34 below a limit) | unknown | callers not identified |
| 0x823a3d20 | 0x823a4098 / - | changed, open (markup / navigation) | two new blocks (68 / 76 B) with GameTracker and player tracker reads | unknown | PC twin not determined |
| 0x824a28c0 | 0x8249ced0 / - | changed, partial (player / chart) | 2028 B rewritten block | unknown | not read |
| 0x8240a430 | 0x824077e0 / 0x716f30 | changed, partial (player / chart) | 220 B new block | unknown | not read |
| 0x8225de30 | 0x8225fbc8 / - | changed, open (enemy / combat) | 1716 B changed block | unknown | not read |
| 0x8233b580 | - / - | new function (1452 B, enemy / combat) | enemy jump animation alignment | unknown | callers not identified |
| 0x82406390, 0x823c3eb8, 0x823c6790 | 0x82403850 / 0x716860 | list 7 -> 10 | receiver list `[0x829ca648]` (in `up.s4.tm10` as constants; TruShadowCombat at run time) | DLC 2 via `up.s4.tm10` | the 3 extra TU objects unidentified |

Settled on 2026-12-01: the "index 6 -> 7" of ENGINE 14.1 (TU 0x8245fde8 / 0x8246f280, PC candidates 0x765a00 /
0x76d9a0) is `up.s4.slot7` (sites 0x765a0d / 0x765a29 / 0x76d9b6 / 0x71d8c2), handled at run time by TruShadowCombat.

## Open

- Stages marked "inferred" (s4, s6, s7, fx): the stage exes are not public; upstream's `PATCHES.tsv`
  (`work/ws/exe_chain`, not in the repository) names the responsible stage per range and would settle them.
- `nullret` and `fmodempty` builds are ranges (B139-B157, B159-B225): no reference exe kept upstream.
- TU 0x822ac0c8 (`ours.tu5e7db0`), TU 0x82400598 (`ours.tu6fe790`) and K13b: no in-game test yet. TU receiver list
  7 -> 10 (`up.s4.tm10`) is applied by upstream as constants; the TU list has 3 more entries (ENGINE 14.1) - check which
  objects before trusting it.
- Needed for `unknown` (`up.laa`, `up.lighttex`, `up.reticle`) and the single DLC 1 entry (`up.soundplex`, file of the
  null node not named): an exe without the entry and a play test of the matching DLC would decide.
