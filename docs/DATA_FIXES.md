# Data fixes (files the game loads) - catalogue

Every known fault in a file the game loads that the port has to correct: DLC DRMs converted from the Xbox originals,
title-update (TU) data the PC never received, and upstream data. One entry per fault family (a pipeline step or a
rule inside a tool), with the site, the origin, the rule that fixes it and its test level. Mirror of
`docs/EXE_PATCHES.md` (code and constants in the executable). Tools: the steps of `tools/dlc_struct_fixes.py`
(check gate: `dlc_struct_fixes.py check TREE`) inside the pipeline `tools/dlc_fixes_build.py`.

## What belongs here (and what does not)

A fault belongs in this catalogue when the wrong value lives in a **file the game loads**: a DLC DRM converted from the
Xbox originals, or TU data. The game takes those values from the file at load time, so a patch of the exe or of the
running game's memory does not fix them (2026-11-30: writing the corrected ring ledge word at run time had no effect).
Such a fault is a conversion fault (or missing TU data); the fix is a **rule in the pipeline** that builds the file
correctly from the player's own Xbox originals. The DLC files themselves are never shipped or patched as files.

A fault in **code** or in a constant inside the executable belongs in `docs/EXE_PATCHES.md`.

Rule of thumb: where the wrong value lives decides the catalogue (loaded file -> here; exe code / constant ->
`EXE_PATCHES.md`); the origin (conversion, TU data, upstream) is a separate column.

## Columns

| Column | Meaning |
|---|---|
| ID | `D.<step>` = pipeline step of `tools/dlc_struct_fixes.py` / `tools/dlc_fixes_build.py`; `D.<step>.<rule>` = one rule of a step; `K8` etc. = the numbering of the 2026-11-06 exe compare |
| Site | DRM / DTP / offset, or the record family the rule covers |
| Origin | `conversion` = the Xbox -> PC converter wrote a wrong word; `TU data` = data the Xbox title update has and the PC never received; `upstream` = a value the upstream build introduced |
| What | the fault and its effect |
| Rule / tool | step name and tool (base proof of the rule in the tool's docstring) |
| Known since / Fixed since | date of the finding / date the rule exists in the pipeline |
| Needed for | `DLC 1` / `DLC 2` / `DLCs` / `base game` / `unknown` - where a wrong word was found (the proof is named in the step's docstring / ENGINE.md), never guessed |
| Test level | `offline` (gates and data compares only) / `installed <date>, test open` / `tested in game <date> (place)` |

## Catalogue - single faults found in game tests

| ID | Site | Origin | What | Rule / tool | Known since | Fixed since | Needed for | Test level |
|---|---|---|---|---|---|---|---|---|
| D.markuppoly | `dlc2_uo_gooconverter` DTP 22645 +0x938 (markup 2207 poly line, point 24 z) | conversion | ring z 3273.258 written as a u16 pair (-0.0): the upper goo ring ledge ends at the seam, last piece slanted | `markuppoly`, `tools/markup_poly_fix.py` (every poly-line word u32) | 2026-11-30 | 2026-12-01 | DLC 2 | installed 2026-12-01, test open |
| D.uberorder.R8 | `dlc2_uo_machine_column` DTP 25548 +0x4c0, +0x44c .. +0x460 (object command table) | conversion | command value 2 written as a u16 pair (0x20000) and 4 words kept in Xbox order: the third column stage stays in `idle_two` | `uberorder` rule R8, `tools/uber_record_order_fix.py` | 2026-11-30 | 2026-12-01 | DLC 2 | offline, test open |
| D.castmember | DLC 2 machine room script 25417 +0x1b0 (cast to class 25894, 10 DRMs) | conversion | member operand 108 kept from the Xbox layout (PC 120): crash tru+0x3b35de after "Machine power turned off" | `castmember`, `tools/script_cast_member_fix.py` (commit da20735) | 2026-12-01 | 2026-12-01 | DLC 2 | installed 2026-12-01, test open |
| D.castmember.all | every member op of the DLC scripts: own ops op0c .. op10, other-object ops op11 .. op15 after a cast / own member / op13 / op15 (296 DRMs) | conversion (latent) | `script_rebase` shifts own ops op0c / op0f / op10 only, not op0d / op0e; the cast check covered op13 .. op15 only, not op11 / op12 and not the self / chain paths. Today 0 wrong words (47 767 accesses, 224 moved, all right) | `castmember` (same step, extended; base proof 21148 accesses, 53 moved, 0 wrong; mutation test 4 / 4) | 2026-12-01 | 2026-12-01 (check) | DLC 1 + 2 (guard for every converted script; evidence ENGINE §7.1 "Member access paths") | offline, nothing to install |
| D.halfswap | `yeti_thrall_dlc2_` DTP 24577 (7 words), `yeti_thrall_armored_dlc2_` DTP 24890 (10 words) | conversion | f32 values (60.0, -1.0, 10.0, 50.0, 90.0, 99.89, 199.78) written as u16 pairs while the same value is a u32 elsewhere in the DTP (60.0 read as 1.2e-41) | `halfswap`, `tools/halfswap_value_fix.py` (rule VF) | 2026-12-01 | 2026-12-01 | DLC 2 | offline |
| K8 | PC `generalbank.drm` input action map (PC DTP 47 = Xbox DTP 48), set 17 | TU data | the 6 TU bindings of actions 141 / 142 / 143 / 145 / 146 / 147 are missing on the PC: the DLC 2 chart's attack requests and the TU shadow-power buttons stay at their default | `tools/input_map_tu_fix.py` (rule `docs/data/input_map_tu.json`) | 2026-11-04 | 2026-11-05 | DLC 2 | offline |

## Catalogue - pipeline steps (record families)

All steps below have the origin `conversion` and run in `tools/dlc_fixes_build.py` after `statechart`; each changes
only words whose PC bytes are another byte order of the wanted word unless noted. Dates and cases from the step list in
`tools/dlc_struct_fixes.py` (docstring). "Needed for" names the DLC where the step found wrong words.

| ID | Site | What | Rule / tool | Known since | Fixed since | Needed for | Test level |
|---|---|---|---|---|---|---|---|
| D.twins | DLC 2 player objects (`doppelganger_casual`, `player_tru_dlc2_extension`) | same-size sections: base-twin byte order | `twins`, `tools/dlc_structure_audit.py` | 2026-11-01 | 2026-11-01 | DLC 2 | offline |
| D.translist | player chart DTP 20212 | u16 transition-index lists of the state records | `translist`, `tools/state_translist_fix.py` | 2026-11-01 | 2026-11-01 | DLC 2 | offline |
| D.actlist | player chart DTP 20212 | state record headers, activity entries, u16 lists | `actlist`, `tools/state_actlist_fix.py` | 2026-11-01 | 2026-11-01 | DLC 2 | offline |
| D.condlist | player chart DTP 20212 | condition records left u32-swapped (134 records) | `condlist`, `tools/chart_condlist_fix.py` | 2026-11-02 | 2026-11-02 | DLC 2 | offline |
| D.eventlist | object event list (type-11 object +4) of every object | event list words | `eventlist`, `tools/obj_eventlist_fix.py` | 2026-11-01 | 2026-11-01 | unknown | offline |
| D.reclist | model DTP record lists | stride 36 -> 40 bytes where the PC kept the Xbox stride | `reclist`, `tools/model_reclist_fix.py` | 2026-11-01 | 2026-11-01 | DLC 2 | offline |
| D.animfx | anim event lists of every DRM | u32 0 head, ledge crash of test 48g | `animfx`, `tools/animfx_list_fix.py` | 2026-11-01 | 2026-11-03 | unknown | offline |
| D.childids | object child id list (chart +0x48) | ids remapped by name | `childids`, `tools/dlc2_player_fix.py ids` | 2026-11-01 | 2026-11-01 | DLC 2 | offline |
| D.fadeslots | TU-drawn player objects | own fade pixel-shader libraries, material PS slots | `fadeslots`, `tools/fade_slots_translate.py` | 2026-11-01 | 2026-11-01 | DLC 2 | offline |
| D.markup | object markup records (0x5c B) | markup ids of the machine column | `markup`, `tools/markup_fix.py` | 2026-11-01 | 2026-11-01 | DLC 2 | offline |
| D.vmliteral | VM literals after opcode 2 | one u32 (test 48l crash) | `vmliteral`, `tools/vm_literal_fix.py` | 2026-11-01 | 2026-11-01 | unknown | offline |
| D.objtex | object data DTP texture group counts D+0x68 | raw count 0x03000000 / 0x04000000: AND 0x1fff over 50 M dwords, load crash | `objtex`, `tools/objdata_fx_fix.py` | 2026-11-04 | 2026-11-04 | DLC 2 | offline |
| D.objrec | 0x17c particle records | 66 byte classes; anim byte 0x41 crash tru+0x42e62 | `objrec`, `tools/objdata_fx_fix.py` | 2026-11-04 | 2026-11-04 | unknown | offline |
| D.objid | player data block +0x94 / +0x98 | breath-sound section ids written as two u16 | `objid`, `tools/objdata_idword_fix.py` | 2026-11-04 | 2026-11-04 | DLC 2 | offline |
| D.chunkrec | chunkdoll piece records | model byte swapped = model 0 | `chunkrec`, `tools/chunkdoll_record_fix.py` | 2026-11-07 | 2026-11-08 | DLC 2 | offline |
| D.exttuning | player tuning DTP 22497 | 46 targeter words + K9 splash pair table | `exttuning`, `tools/player_ext_tuning_fix.py` | 2026-11-07 | 2026-11-08 | DLC 2 | offline |
| D.thrallext | thrall extension objects (data type 0x3d) | fields typed by their TU readers | `thrallext`, `tools/thrall_extension_fix.py` | 2026-11-07 | 2026-11-08 | DLC 2 | offline |
| D.meleelink | melee records incl. the follow-up link +0x1c8 | per-field byte order; melee combo freeze | `meleelink`, `tools/melee_link_record_fix.py` | 2026-11-07 | 2026-11-08 | unknown | offline |
| D.genintro | pool generator intro data | header and spawn list; hall02 softlock, DLC 1 58 words | `genintro`, `tools/generator_intro_fix.py` | 2026-11-07 | 2026-11-08 | DLCs | offline |
| D.costumedtp | `dlc_costume_*` model u16 arrays, list counts | count remapped like an id | `costumedtp`, `tools/costume_dtp_fix.py` | 2026-11-07 | 2026-11-08 | DLCs | offline |
| D.dspkind | `dlc_caverns_hall` DTP 23469 +0x74 | SoundPlex DSP kind u16 copied raw (no DSP) | `dspkind`, `tools/soundplex_dsp_kind_fix.py` | 2026-11-07 | 2026-11-08 | DLC 1 | offline |
| D.playerblock | player data block (0x1034 B) | LT lock time u32-swapped = no lock-on | `playerblock`, `tools/player_block_fix.py` | 2026-11-10 | 2026-11-10 | DLC 2 | offline |
| D.waveid | SoundPlex Wave leaves | wave id from the DTP-id map: silent / wrong body sounds | `waveid`, `tools/soundplex_wave_id_fix.py` | 2026-11-11 | 2026-11-11 | DLC 2 | in game (Steam; data step `waveid` in every build since 2026-11-11: shadow-power swish and DLC handgun audible, DLC 2 played up to 2026-12-10; GOG confirmed by upstream #67) |
| D.objfield | unit gear lists, chunkdoll D+8 | u16 object ids left as Xbox ids | `objfield`, `tools/object_id_field_fix.py` | 2026-11-12 | 2026-11-12 | DLC 2 | offline |
| D.fadecard | fade-record DTPs (cards, flash, key glow) | header + records {s16, s16, raw} | `fadecard`, `tools/typed_family_fix.py` | 2026-11-08 | 2026-11-08 | DLC 2 | offline |
| D.uberanim | uber play-anim words | u16 pair (crash goo cannonball DTP 25328) | `uberanim`, `tools/typed_family_fix.py` | 2026-11-08 | 2026-11-08 | DLC 2 | offline |
| D.uberact | other uber action argument words | firm base rule per (kind, word) | `uberact`, `tools/typed_family_fix.py` | 2026-11-30 | 2026-11-30 | DLC 2 | offline |
| D.plexswitch | SoundPlex node type 9 record +0 | s16 of the Xbox word (dragon slider) | `plexswitch`, `tools/typed_family_fix.py` | 2026-11-30 | 2026-11-30 | DLC 1 | offline |
| D.fxrec | FX particle records +0x18 / +0x38 | raw byte words (DTP 22819 in 13 DRMs) | `fxrec`, `tools/typed_family_fix.py` | 2026-11-08 | 2026-11-08 | DLC 2 | offline |
| D.sgmesh | streamgroup mesh-list DTPs | all u32 (machine room DTP 25512) | `sgmesh`, `tools/typed_family_fix.py` | 2026-11-08 | 2026-11-08 | DLC 2 | offline |
| D.introtyped | unit DTP intro data, pointer-path table | intro +0x7c u32, blocks by (object, size) | `introtyped`, `tools/typed_family_fix.py` | 2026-11-08 | 2026-11-08 | DLCs | offline |
| D.leveltwin | Level section without a same-size twin | the l7 twin's byte order (`dlc_yggdrasil_end`) | `leveltwin`, `tools/typed_family_fix.py` | 2026-11-08 | 2026-11-08 | DLC 2 | offline |
| D.basecopy | DTPs equal to a base Xbox DTP | the PC base copy (colour LUT 18577 etc.) | `basecopy`, `tools/typed_family_fix.py` | 2026-11-08 | 2026-11-08 | DLC 2 | offline |
| D.fxrecread | 0x17c particle records, 12 offsets | widths of the reader 0x543f70 | `fxrecread`, `tools/typed_family_fix.py` | 2026-11-08 | 2026-11-08 | DLC 2 | tested in game 2026-11-08 (`dlc_yggdrasil_end`, goo dripping from the slanted pillar: soft blobs instead of square dots) |
| D.idpair | thrall sound records | DTP id = u32 PC id | `idpair`, `tools/dlc_idpair_fix.py` | 2026-11-11 | 2026-11-11 | DLC 2 | offline |
| D.fxrelayout | table-record DTPs (head +0x34 / +0x38) | Xbox stride 0x24 -> PC 0x28 | `fxrelayout`, `tools/fxrec_relayout_fix.py` | 2026-11-11 | 2026-11-11 | unknown | offline |
| D.lv90dtp | DTP at [Level+0x90] +0x1c | every word s32 (ceremony room 107 floats left raw) | `lv90dtp`, `tools/typed_family_fix.py` | 2026-11-08 | 2026-11-11 | DLC 2 | offline |
| D.odtwin | thrall object data copies | aligned base enemy object data | `odtwin`, `tools/typed_family_fix.py` | 2026-11-08 | 2026-11-11 | DLCs | offline |
| D.fpkeys | dtp_audit keys with >= 20 unanimous base samples | structure fingerprint byte order | `fpkeys`, `tools/typed_family_fix.py` | 2026-11-11 | 2026-11-11 | DLCs | offline |
| D.unitcurve | unit-DTP curve records (u16[64]) | s16 curve words | `unitcurve`, `tools/unit_curve_fix.py` | 2026-11-11 | 2026-11-11 | DLCs | offline |
| D.seqrepeat | SoundPlex Sequence nodes data +0xc | repeat byte u32-swapped = endless (doppelganger groan) | `seqrepeat`, `tools/soundplex_sequence_fix.py` | 2026-11-05 | 2026-11-05 | DLCs | offline |
| D.navraw | NavGraph image (Level+0x60) | Xbox bytes, count word u32 | `navraw`, `tools/navgraph_raw_fix.py` | 2026-11-05 | 2026-11-06 | DLC 2 | offline |
| D.indirect | SoundPlex Indirect node data +0 | PC id of the paired DTP (crash into `dlc_costume_a`) | `indirect`, `tools/soundplex_indirect_fix.py` | 2026-11-29 | 2026-11-29 | unknown | offline |
| D.markup2 | markup2 item flag bytes +0x50 .. +0x53 | Xbox bytes (goo room ledgegrab items) | `markup2`, `tools/markup2_item_fix.py` | 2026-11-29 | 2026-11-29 | DLC 2 | offline |
| D.uberorder | uber record byte order R1 - R7 | dragon slider, raft bridge, machine column | `uberorder`, `tools/uber_record_order_fix.py` | 2026-11-21 | 2026-11-29 | DLCs | offline |
| D.unitrec | unit light record byte fields | Xbox bytes (11 DLC units) | `unitrec`, `tools/unit_light_fix.py` | 2026-11-28 | 2026-11-29 | unknown | offline |
| D.symplace | Symbol placeholders (script 72 copies) | B138 calibration placeholder -> PC Symbol | `symplace`, `tools/script_symbol_rules.py` | 2026-11-30 | 2026-11-30 | DLC 1 | offline |
| D.uireauth | UI init words of base-script copies | the PC base word | `uireauth`, `tools/ui_init_fix.py` | 2026-11-30 | 2026-11-30 | DLC 1 | offline |
| D.gbsym | `generalbank.drm` ported TU scripts | Symbol halves naming another Symbol | `gbsym`, `tools/script_symbol_rules.py` | 2026-11-30 | 2026-11-30 | unknown | offline |
| D.thrallmove | move records reached from the thrall extension | meleelink type table | `thrallmove`, `tools/thrall_extension_fix.py --move` | 2026-11-30 | 2026-11-30 | DLC 2 | offline |
| D.uidebug | `uidebugtext` script member init words (upstream #48, B289) | PC layout of the Xbox word (the converter's own rule since PF1; repairs older trees; uireauth's +0x10b8 and g_pda LAYOUT scripts are never written; DFX2: g_pda never, inline u16 array words / Symbol paths never - the swapped g_pda paths crashed the game) | `uidebug`, `tools/uidebugtext_fix.py` (upstream, unchanged) | 2026-12-06 | 2026-12-11 | DLCs (installed tree: g_pda 5 words; 145 in 24 DRMs installed with PFX 06.12.) | offline |
| D.unitid | UnderWaterRay record +0 / intro record +0x70 of unit DRMs (upstream B286 / B287) | DLC intro id, intro +0x70 raw | `unitintro`, `tools/unit_intro_id_fix.py` (upstream, unchanged) | 2026-12-10 | 2026-12-11 | DLCs (11 words in 11 units) | offline |
| D.jumpflags | DLC 2 player jump record +0x2c (upstream #68) | Xbox word as u32 | `jumpflags`, `tools/jump_flags_fix.py` (upstream PR tool, unchanged) | 2026-12-10 | 2026-12-11 | DLC 2 (jump 115) | offline |

## Open (found, no rule yet)

| Site | What | State |
|---|---|---|
| integer words (not a plausible f32) held as a u16 pair while the same Xbox value is a u32 in the same section | 175 such DLC words within 0x10 bytes, 76 035 anywhere in the section (type 7) | no general rule: the base game holds the same small value both ways in one section 7 233 times; only structure rules (such as `uberorder` R8) can decide - `work/t2f_0112/halfswap_value.py` |
| mesh sections (type 12) | 4 f32-shaped and ~2 200 integer words of the same kind | no base pairs for type 12 in the pair cache; not ruled |
