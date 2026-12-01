# Executable patches (`tru.exe`) - catalogue

Every known change to the PC executable that the port needs, applies or considers: the upstream exe chain (crash
guards, title-update (TU) code translated by upstream, upstream's own code), TU code we translate in place, and the
state of each one. One entry per patch, one or more sites per entry. Machine-readable twin (the source of truth for
the tool): `docs/data/exe_patches.json`. Tool: `tools/exe_patches.py` (`check` / `build` / `diff` / `list`,
`--selftest`).

Addresses are PC virtual addresses (image base 0x400000; header bytes = 0x400000 + file offset) of the
Steamless-unpacked Steam `tru.exe` v1.1. TU / retail addresses are Xbox 360 (base 0x82000000). `tru+X` in older notes =
VA - 0x400000.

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
| ours_b138 | `2ce1444f1a2bded1b6a7ac5ced9b3e1e` | B138 + `B274` + `ours.k13a` + `ours.k13b` + `ours.tu5e7db0` (no upstream payload) | `ours_b138` |

All six profiles were built from the Steamless output with `tools/exe_patches.py build` on 2026-12-01; the four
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
| Stage / build | upstream chain stage and the build of its reference exe (`chain.py`); "inferred" = stage taken from the target section / CATENA stage text, not from a stage exe |
| Bytes | original / patched (hex, single short site only; else see JSON) |
| Status | test level: `offline` / `tested live (TruLink)` / `to test (exe)` / `tested in exe` |

## Catalogue

| ID | Sites | Origin | Stage / build | What | Bytes | Status |
|---|---|---|---|---|---|---|
| up.laa | 0x400116 1 B | guard | laa / <= B138 | LARGE_ADDRESS_AWARE (Characteristics 0x103 -> 0x123) | `03` / `23` | tested in exe (B138) |
| up.fmodinit | 0x582200 6, 0x83de00 14 | guard | fmodinit / B87-B90 | `tools/fmod_init_guard.py`: FMOD init failure leaves three locals 0 (AV 0x7b92fb) | JSON | tested in exe (B138) |
| up.lighttex | 0x50a645 6, 0x50a683 6, cave 0x83de60 128, counters 0x83de20 4, `.text` flags | guard | lighttex / B87-B90 | `tools/light_tex_guard.py`: light X+0x418 points at a render view (AV 0x5076fa); `.text` writable | JSON | tested in exe (B138) |
| up.soundplex | 0x5920d5 7, 0x83df00 4, 0x83df40 68 | guard | soundplex / B87-B90 | `tools/soundplex_guard.py`: SoundPlex node without data plays nothing (AV 0x592218) | JSON | tested in exe (B138) |
| up.reticle | 0x71e710 6, 0x83dfd0 44 | guard | reticle / B117 | lock-on target guard (playerDrawCombatLock, handle resolver 0x5b39d0); ours: `tools/combat_lock_guard.py` | JSON | tested in exe (B138) |
| up.nullret | 0x4d095a 1 (row 3) | guard | nullret / B139-B157 | member id path 0x4d08e0: member not found -> return 0 | `22` / `46` | offline / to test (exe) |
| up.dlc2data | 0x7ab6a3 5, 0x7b5d23 4, cave 0x83dc80 383 | upstream | dlc2data / B157 | Lara binder natives 0x46..0x49 + native class `dlc2data` | JSON | offline / to test (exe) |
| up.sections | header (8 sites), `.tuload` 0x1236000, `.tuext` 0x1237000, `.tufx` 0x1241000, `.tufin` 0x1242000 | upstream | tuload / s1 / fx / fin, B158-B245 | four new sections (code + data of every later stage; NumberOfSections, SizeOfImage, section table) | JSON (md5) | offline / to test (exe) |
| up.tuload | 0x5d4469 8, 0x5de3a3 6, 0x8abe50 4 | TU | tuload / B158 | player object `lara_doppelganger` -> `doppelganger_casual` | JSON | offline / to test (exe) |
| up.s1.tables | 0x768b82 28, 0x768bd7 16, 0x787343 4, 0x78735a 4, 0x78736b 3 | TU | s1 / B159 | Lara and doppelganger condition / action / state tables -> TU copies in `.tuext` | JSON | offline / to test (exe) |
| up.s2.frame | 0x7228af 4 | TU | s2 / B159 | per-frame player hook (shadow module) | `1d ff ff ff` / `8c b7 b1 00` | offline / to test (exe) |
| up.s2.pred | 0x7655c0 4, 0x765600 4 | TU | s2 / B159 | predicates 1046 / 1047: shadow meter bit 0 / bit 6 | JSON | offline / to test (exe) |
| up.s4.tm10 | 10 sites 0x716845 .. 0x7228a5 | TU | s4 (inferred) / B159 | targeting list 7 -> 10, mask 0x71 -> 0x3f1, array 0x1c -> 0x28 | JSON | offline / to test (exe) |
| up.s4.slot7 | 0x71d8c2, 0x765a0d, 0x765a29, 0x76d9b6 (1 each) | TU | s4 (inferred) / B159 | targeting slot `push 6` -> `push 7` (TU numbering) | `06` / `07` | offline / to test (exe) |
| up.k13a | 0x5d593f 5 (#15) | TU | s6 (inferred) / B159 | K13a getter 0x5d5930: 21 / 22 / 23 -> `[P+0x5c0]` + 0 / 0xa0 / 0x140 via `.tuext` 0x123f520; alternative to `ours.k13a` | `83 f8 15 75 0e` / `e9 dc 9b c6 00` | offline / to test (exe) |
| up.k13b | 0x759b74 5 (#60) | TU | s6 (inferred) / B159 | K13b 0x759a90: types 15 / 22 / 23 -> `[P+0x214]` via `.tuext` 0x123f74f; alternative to `ours.k13b` | `83 f8 0f 75 25` / `e9 d6 5b ae 00` | offline / to test (exe) |
| up.s6.markup | 8 sites 0x5d6e68 .. 0x782a6c | TU | s6 (inferred) / B159 | types 22 / 23: markup slots 0 / 1 / +8, type limit + table, Geo5, wall move, conditions 607 / 608 | JSON | offline / to test (exe) |
| up.s7.wallrun | 7 sites 0x6fe0e5 .. 0x7117e3 | TU | s7 (inferred) / B159 | wall run on type 22: segment range, **segment step 0x6fe798 (= TU 0x82400598, type 22 -> -1)**, TNode, corners, bone | JSON | offline / to test (exe) |
| up.s8.nullkey | 0x785dc6 9 | guard | s8 / B159 | null action key guard | JSON | offline / to test (exe) |
| up.fmodempty | 0x7c497b 6, 0x83de40 23 | guard | fmodempty / B159-B225 | empty FMOD list at boot (AV 0x7c4984) -> error 0x25 | JSON | offline / to test (exe) |
| up.cs | 0x5ee94d 6, 0x83df90 22 | guard | cs / B225 | camerashakes guard 1 | JSON | offline / to test (exe) |
| up.s8n | 0x723330 5, 0x723380 5, 0x7295a0 7 | guard | s8n / B234 | null markup filter guards (pointer < 0x10000) | JSON | offline / to test (exe) |
| up.log | 0x441fb0 6, 0x785967 7 | diag | log / B234 | animation logger + chart condition logger (rings in `.tuext`) | JSON | offline / to test (exe) |
| up.btnmap | 0x7820e0 9 (K8, #75) | TU | loge + fin / B234, B245 | input condition 150: buttons 141..147 from the PC records of the same key (we have it as TU data) | JSON | offline / to test (exe) |
| up.logf | 0x7594c0 6, 0x7595a7 5 | diag | logf / B234 | wall probe logger | JSON | offline / to test (exe) |
| up.att608 | 0x772f8a 6 | TU | att / B236 | action case 608: attach to markup type 22 | `8d 83 a7 fd ff ff` / `e9 f1 df ac 00 90` | offline / to test (exe) |
| up.g0 | 0x448100 8, `.shad` 0x10d9f00 214 | guard | g0 / B236 | native script 0 guard | JSON | offline / to test (exe) |
| up.fx.cm | 0x7227db 4, 0x722866 4 (K11) | TU | fx (inferred) / B236 | CombatManager::Update skips the adrenaline tick + bar in doppelganger mode (TU 0x823dca00) | JSON | offline / to test (exe) |
| up.fx.null | 0x625ff5 6 | guard | fx (inferred) / B236 | null pointer guard in 0x625f60 | JSON | offline / to test (exe) |
| up.fx2 | 0x5bc70e 4 | guard | fx2 / B236 | instance pointer guard before 0x597690 | `7e af fd ff` / `70 4d c8 00` | offline / to test (exe) |
| up.keep | 0x5de3b6 4 (K12) | TU | keep / B236 | current player object into the GlobalInfo +4 keep list | `a6 33 fe ff` / `46 32 c6 00` | offline / to test (exe) |
| up.gp7 | 0x773bea 5 | TU | gp7 / B245 | GlobalParams[7] + shadow sounds / meter HUD | `5f 5e 8b e5 5d` / `e9 5e de ac 00` | offline / to test (exe) |
| up.dmg | 0x63761b 1, 0x6376d5 11 (K14) | TU | dmg / B245 | enemy damage switch 0..16 -> 0..27 (TU 0x822f60e0 1:1) | JSON | offline / to test (exe) |
| up.splash | 0x6e68dc 6 (K9) | TU | fin / B245 | MeleeSplashDamage: damage type 0x1a -> 0x10, 0x10 -> 0x16 (doppelganger) | `8b 48 0c 83 ec 0c` / `e9 26 bb b5 00 90` | offline / to test (exe) |
| up.fin | 0x71dc5e, 0x7659ed, 0x85b0fc, 0x85b15c, 0x8abe54 (4 each) | upstream | fin / B245 | finisher package: targeting 9 parameters, condition 2011, message 0x11c handlers, player init wrapper | JSON | offline / to test (exe) |
| up.dtpg | 0x54df80 11, 0x54dfa0 11 | guard | dtpg / B246 | DTP id range guard in the section getters | JSON | offline / to test (exe) |
| up.chunk | 0x624d0b 7, 0x697067 8 | guard | chunk / B247 | no ChunkDoll while the physics world is locked | JSON | offline / to test (exe) |
| up.hairdt | 0x5bbec2 6 (K1) | TU | hairdt / B262 | player cloth dt / world time scale (TU 0x82278120), doppelganger mode only | `d9 05 88 f1 e7 00` / `e9 39 58 c8 00 90` | offline / to test (exe) |
| up.sap | 0x5be3a8 7, 0x5be3c7 2 (K2) | TU | sap / B265 | SweepAndPrune pool 1000 / 200 -> 3000 / 500 (TU 0x8227b9f0) | JSON | offline / to test (exe) |
| up.cs2 | 0x5ee9bc 6, 0x83dfa8 26 | guard | cs2 / B269 | camerashakes guard 2 | JSON | offline / to test (exe) |
| B274 | 0x85e4ac 4 | TU | tu616 / B274 | ledge floor limit (read by 0x7260b0 at 0x726354 / 0x7263eb): -628.9395 -> -616.2975 as the TU | `21 3c 1d c4` / `0a 13 1a c4` | tested live (TruLink) 2026-11-30 (DLC 2 `dlc2_goo_room` ledge 2580); exe: to test |
| ours.k13a | 0x5d5930 64 (in place) | TU | - | K13a getter (TU 0x8229ed50): 21 / 22 / 23 -> `[P+0x5c0]` + 0 / 0xa0 / 0x140; bytes below | below | tested live (TruLink) 2026-11-30 (ledges 2517 and 2527 -> vein 2569); exe: to test |
| ours.k13b | 0x759b01 120 (in place) | TU | - | K13b (TU 0x82452198): one type call, 16..20 / 1 / 6 / 4 / 9 / 15 / 22 / 23 -> `[P+0x214]` | JSON | offline / to test (exe) |
| ours.tu5e7db0 | 0x5e7e4a 16, 0x5e7e6a 3 | TU | - | box class 0x5e7db0 (TU 0x822ac0c8): type 22 -> 0x3d | JSON | offline / to test (exe) |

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

## Profiles and the tool

```
../bin/pyt tools/exe_patches.py check EXE [--json OUT]                 # state per entry; exit 0 = all known
../bin/pyt tools/exe_patches.py build STEAMLESS_EXE OUT_EXE --profile ours_b138
../bin/pyt tools/exe_patches.py build STEAMLESS_EXE OUT_EXE --profile ours --upstream-exe B270_EXE
../bin/pyt tools/exe_patches.py build STEAMLESS_EXE OUT_EXE --profile b138 --only B274,ours.k13a
../bin/pyt tools/exe_patches.py diff OLD_EXE NEW_EXE [--json OUT]       # changed ranges -> entry or "new (candidate)"
../bin/pyt tools/exe_patches.py --selftest                              # synthetic PE, 20 checks
```

`build` writes only over checked original bytes (or skips a site that already holds the patch), reads every entry
back and prints the md5 and the matching profile. Sites longer than 256 bytes (the four new sections, the `dlc2data`
cave) are kept as md5 only; they come from `--upstream-exe` (the B270 exe) and are checked by md5. `--only` adds
required entries (`requires`, e.g. every hook into a new section needs `up.sections`) and refuses alternatives chosen
together (`conflicts`).

## Plugin overlaps

Our plugins check the bytes of every site they write (they refuse on a mismatch). With an exe that holds upstream
entries, these checks see upstream's bytes:

| Entry | Plugin (site) | Result with the entry in the exe | Proposal |
|---|---|---|---|
| B274 | TruMenu B5 check row 0 (0x85e4ac `21 3c 1d c4`), `ledge.tu` | row 0 fails: log "B274 ledge floor limit FAILED - ledge.tu off", `ledge.tu` refused; the TU value stays (wanted) | TruMenu: accept the TU value in row 0 and report `ledge.tu` as "in the exe" |
| ours.k13a | TruMenu calls 0x5d5930 (read-only helper); live script `Apply-TruLivePatches.ps1` | harmless (call gets the TU result; script says "already patched") | - |
| up.s6.markup, up.s7.wallrun, up.att608, up.sap | TruRockVein (type mapper 0x5d70a0, slots, Geo5, wall move, segment, TNode, corners, bone, selector 0x772f8a, SAP 0x5be3a7) | plugin parts refuse, upstream code runs instead; TNode z offset differs (upstream 2.02423, TU / plugin 474.075) | leave upstream wall-run entries out (`--without`) while TruRockVein is used, or retire the plugin parts |
| up.s4.tm10, up.s4.slot7, up.dmg, up.fin, up.s1.tables, up.log | TruShadowCombat (10 list sites, state 1015 check 0x71d8c0, damage switch 0x637614, vtable slots 0x85b0fc / 0x85b15c, cond 2011 0x7659e0, table pushes, condition list 0x785964) | plugin parts refuse; **slot numbering differs** (upstream renumbers 6 -> 7, the plugin maps TU 6 to slot 7) - not mixable | do not combine; one side only |
| up.s1.tables, up.s2.frame, up.s2.pred, up.fx.cm, up.gp7, up.hairdt, up.dtpg | TruShadowPower (table pushes, per-frame 0x7228a8, predicates 0x7655c0 / 0x765600, K11 0x7227da / 0x722865, globals 0x773be1, cloth 0x5bbec2, camera trace 0x54df80) | plugin parts refuse (same TU logic from upstream), camera trace off | leave upstream entries out or retire the plugin parts |
| up.dtpg | TruDataGuard (lookup 0x54df80, exists 0x54df70) | plugin hook refused, upstream guard does the same job | - |
| up.tuload, up.keep | TruDlc2Player (spawn 0x5d4469, costume 0x5de3a3) | plugin refuses, upstream switches the player object | one side only |
| up.s1.tables | TruDoppelganger (builder pushes 0x787343 / 0x78735a / 0x78736a) | plugin refuses, upstream tables used | one side only |
| up.cs, up.s8n, up.dmg, up.sap | TruMenu (cam.shake check 0x5ee940, [Fall] check 0x723330, damage table check, SAP check accepts both) | `cam.shake` and the [Fall] log refuse; SAP fine | TruMenu: accept upstream bytes where read-only |

So `ours_b138` touches no plugin site except TruMenu's B274 check; the upstream-based `ours` needs the plugin parts
above switched off first (raw list: `work/exe_0112/hook_overlap.py`, 223 hits in 12 plugins, local).

## Open

- Stages marked "inferred" (s4, s6, s7, fx): the stage exes are not public; upstream's `PATCHES.tsv`
  (`work/ws/exe_chain`, not in the repository) names the responsible stage per range and would settle them.
- `nullret` and `fmodempty` builds are ranges (B139-B157, B159-B225): no reference exe kept upstream.
- TU 0x822ac0c8 (`ours.tu5e7db0`) and K13b: no in-game test yet. TU receiver list 7 -> 10 (`up.s4.tm10`) is applied
  by upstream as constants; the TU list has 3 more entries (ENGINE 14.1) - check which objects before trusting it.
