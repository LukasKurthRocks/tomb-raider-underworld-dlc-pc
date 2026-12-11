"""Proven structure fixes of converted DLC DRMs as tree steps (2026-11-01, Befund-Felsrinne.md "Structure audit of the
DLC 2 player and pipeline steps"; pipeline: tools/dlc_fixes_build.py fixes after `statechart`). Each step uses the
layout proven on the base Xbox / PC pairs by its own tool and changes only the words that tool proves wrong:

  translist  tools/state_translist_fix.py   u16 transition-index lists of the player chart's state records
  actlist    tools/state_actlist_fix.py     state record headers, activity entries, u16 lists +0x18 / +0x20 (test 48)
  eventlist  tools/obj_eventlist_fix.py     the object event list (type-11 object +4) of every object (test 48c)
  reclist    tools/model_reclist_fix.py     model DTP record list 36 -> 40 bytes where the PC kept the Xbox stride (48d)
  animfx     tools/animfx_list_fix.py       anim event lists (u32 0 head) of every DRM (test 48g ledge crash); lists of
             renumbered base DTPs (Xbox partner by position has another id) are skipped (2026-11-03, finding 44)
  childids   tools/dlc2_player_fix.py ids   object child id list (chart +0x48) remapped by name (DLC 2 objects)
  fadeslots  tools/fade_slots_translate.py  own fade (odd-slot) pixel-shader libraries for the TU-drawn player
             objects FADE_OBJECTS (test 48e-48g): build from the file's libraries with empty odd slots, new ids from
             FADE_FIRST_ID in library order, then apply (materials' PS slots old -> new)
  markup     tools/markup_fix.py            object markup records (0x5c bytes; DLC 2 machine column ids, 2026-11-01)
  vmliteral  tools/vm_literal_fix.py        VM literals after opcode 2 = one u32 (test 48l crash, 48m)
  objtex     tools/objdata_fx_fix.py        object data DTP (object +8) texture group counts {u32 n, ids} at D+0x68 =
             the Xbox u32 (F16 2026-11-04: a raw 0x03000000 made tru+0x12b360 AND 0x1fff over 50 M dwords)
  objrec     tools/objdata_fx_fix.py        0x17c particle records of the object data DTP by the 66 byte classes
             proven on the base pairs (F3 / B24 2026-11-04: +0x148 anim byte 0x41 = 65 -> crash tru+0x42e62); every
             copy of the DTP; only words whose PC bytes are another byte order of the Xbox word
  objid      tools/objdata_idword_fix.py    player data block (DTP +0xc8 pointer) +0x94 / +0x98 breath-sound section ids
             = one u32 where the converter wrote two u16 and the Xbox u32 names a section of the same file (N8
             2026-11-04: doppelganger_casual DTP 20212 0x68f40000 -> 26868, TruDataGuard 'invalid id' at tru+0x194cad);
             the generic u16-pair candidates of objdata_idword_fix scan are NOT repaired
  chunkrec   tools/chunkdoll_record_fix.py  chunkdoll piece records {u8, u8, s16 | s16, s16 | f32 | ptr | u32} of every
             chunkdoll DRM (name + structure; base proof 2 pairs / 108 words; DLC 2 viking / armored yeti: model byte of
             record #0 / #2 swapped = model 0; 2026-11-07, docs Befund-Datenfixes-0711.md 1)
  exttuning  tools/player_ext_tuning_fix.py DLC 2 player tuning DTP 22497 (player_tru_dlc2_extension.drm): the 46
             targeter words + the K9 splash pair table typed by their TU / PC readers (2026-11-07, Befund-Datenfixes 5 / 6)
  thrallext  tools/thrall_extension_fix.py  thrall extension objects (data type 0x3d: 870 / 932 / 944) typed by their TU
             readers and the hit reaction struct by 209 base pairs (N4b 2026-11-07, docs Befund-N4b-Extensions-0711.md);
             an unpaired / other-layout extension section fails the check
  meleelink  tools/melee_link_record_fix.py every melee record of an enemy data block incl. the ones reached only through
             the follow-up link +0x1c8, by the per-field byte-order table of 22 base pairs (melee combo freeze 2026-11-07,
             docs Befund-Melee-Kombo-Datenfix-0711.md); an UNEXPECTED / AMBIGUOUS word stops the step (SystemExit)
  genintro   tools/generator_intro_fix.py   pool generator intro data (header +0x00..+0x6f, spawn list) by the table of
             22 retail pairs (hall02 softlock 2026-11-07, docs Befund-Generator-Datenfix-0711.md; DLC 1 too: our own
             route had 58 wrong words in 15 generators); the Xbox object list label = the pack raw_dlc took the DRM from;
             a unit whose generator-named intros cannot be paired fails the check
  costumedtp tools/costume_dtp_fix.py       dlc_costume_*.drm: model DTP u16 arrays (MESH16) and costume list counts
             (LISTCOUNT) from the Xbox bytes (P4a 2026-11-07, docs Befund-P4a-Kostueme-0711.md: DLC 1 b c e f j o
             2 023 words, costume packs a h k l m)
  dspkind    tools/soundplex_dsp_kind_fix.py SoundPlex DSP node (type 12) kind u16 of dlc_caverns_hall DTP 23469 +0x74
             (P4c 2026-11-07, docs Befund-P4c-Caverns-0711.md: Xbox word copied raw = kind 1792, no DSP)
  playerblock tools/player_block_fix.py    player data block (player object DTP +0xc8, 0x1034 B = PC `[0xfad764]`) in
             the byte order of five base player pairs (lara, lara_casual, lara_bikini, lara_wetsuit_cold,
             lara_snow_light), code-proven READERS where they are ambiguous; ids / pointers left alone (K-5b
             2026-11-10, docs Befund-Lock-Tuning-1011.md: doppelganger_casual DTP 20212 block +0x294 u8 LT lock time
             u32-swapped to 0 = no lock-on, +0x25c u16 pair swapped)
  waveid     tools/soundplex_wave_id_fix.py SoundPlex Wave leaves (node type 2) of every SoundPlex DTP: data +0 wave id =
             ids(6, Xbox id) (the converter wrote the DTP-id map ids(7, x) or kept the Xbox id: doppelganger_casual 164
             words in 11 group-78 DTPs = silent / wrong body sounds), data +4 {u8 priority, u8, u16} = u8u8u16 of the
             Xbox word (pipeline 1011: DTP 22707 x9 u32-swapped); base proof 750 pairs / 4718 leaves, 0 contradicting
             (Q4 2026-11-11, docs Befund-Doppelgaenger-Wellen-1111.md); UNEXPECTED leaves are left and fail the check;
             since 2026-11-12 (E2, E1-1) also the trees EMBEDDED in anim event-list DTPs (root = kind-0 sound record
             payload +4, not DTP +0; base proof 4 leaves, 0 contradicting): pipeline_check_1111c DLC 2 13 words in 6
             DRMs (goo cannon / goo converter, viking / yeti thrall anim sounds unresolved), DLC 1 0
  objfield   tools/object_id_field_fix.py   object ids (u16) the converter left as the Xbox id, by record class: unit
             default gear lists (level env +0x2b4 -> list DTPs {u16* weapons, n, u16* gear, n}) and the chunkdoll data
             D+8 creature id; := PC id of the Xbox object name (base proof: 1466 gear entries / 81 units, 3 chunkdolls,
             0 contradicting; Q110 2026-11-12: DLC 2 list DTP 25270 gear 51 = Xbox g_pda was PC g_tanks -> 48, in 11
             units, + yeti chunkdolls 363 -> 705); a PC value that is neither the Xbox id nor the PC id fails the check
  fadecard tools/typed_family_fix.py      fade-record DTPs of the cine cards / flash / key-glow objects: header +0x44 and
             records {s16, s16, raw} (17h-B 2026-11-08: co_dlc_black_card 22651 / co_dlc_white_card 26832)
  uberanim   tools/typed_family_fix.py      uber play-anim words (action kind 2 argument, transition +0x28) = u16 pair
             of the Xbox word (17h-C crash 2026-11-08 00:27, goo cannonball DTP 25328 +0x6d4); since 2026-11-30 also
             action kind 3 +4 (D13 2026-11-29: pillar of doom a / b DTP 20471 / 20477 +0x5e4, AV 0x4370c4; base ok 388)
  uberact    tools/typed_family_fix.py      (2026-11-30, night 6 2911) the other uber action argument words with a firm
             base rule per (kind, word) (>= 3 informative base samples of one byte order, 0 contradicting): kind 6 +4
             raw, kind 11 / 20 +4 s32 (base 195 DTPs, ok 46 / 0; dlc2_uo_capsuleadren_switch DTP 25839 +0x6c4)
  plexswitch tools/typed_family_fix.py      (2026-11-30, night 6 2911) SoundPlex node type 9 record +0 = s16 of the Xbox
             word (base 138 DTPs, ok 934 / 0; dlc1_uo_dragon_slider 3 words, B281 section 3)
  fxrec      tools/typed_family_fix.py      FX particle records (anchor bf800000 x3, c04a468e x2) +0x18 / +0x38 with an
             Xbox word XX000000 raw (17j-b: DTP 22819 in 13 DLC 2 DRMs)
  sgmesh     tools/typed_family_fix.py      streamgroup mesh-list DTPs {n, n x {mesh id, u32, u32, u32}} all u32 (17j-b:
             dlc2_machine_room_machine_room_all DTP 25512)
  introtyped tools/typed_family_fix.py      unit DTP intro data: intro +0x7c u32, intro data blocks by (object, size)
             from the intros of four base units, name strings raw (17j-b / 17l); since 18e (2026-11-08) also the
             unit-DTP pointer-path table of 77 base units (17o: tiers K1 exact / KS stride / KA alias / K3 last-wild,
             >= 10 votes of the word's byte shape, no contradicting sample; 17o's size-only tier not used) where those
             rules do not speak; not DTP 23100 +0x6268 (TABLE_EXCLUDE; decided 2026-11-11 Q32: s16, a curve word,
             written by unitcurve)
  leveltwin  tools/typed_family_fix.py      Level section of a unit without a same-size base twin: words whose Xbox word
             equals the l7 twin's Xbox word at the same offset = the twin's PC word (byte permutations only; the
             NavGraph image stays navraw's) (17j-b: dlc_yggdrasil_end)
  basecopy   tools/typed_family_fix.py      DTPs whose Xbox payload equals the base Xbox DTP of the same id = the PC base
             copy (payload relocations equal; DLC trailer kept) (17j-b / 17l: colour LUT 18577, 19397, 4190)
  fxrecread  tools/typed_family_fix.py      0x17c particle records of the object data DTP at the 12 offsets objrec does
             not rule, by the reads of tru.exe 0x543f70: u8 fields in place (raw), +0x58 b2s16, +0x5c s16b2, +0x160
             s16 (17o / 18e 2026-11-08: 11 032 base records)
             The eight typed_family_fix rules re-derive their truth from the base pairs once per process
             (typed_family_fix.proven: pinned counts, 0 contradicting words) and refuse to write or check without it.
  Q5 steps (2026-11-11, workspace docs Befund-Datenwoerter-Schritt-1111.md: the R4 / R5 data words that only the played
  test trees b270cmp / dlc_test51i_ids / crash17m / dopp17m / treecer / 51v_fix26_15f had), after fxrecread, before
  seqrepeat, in this order:
  idpair     tools/dlc_idpair_fix.py        rule R1 only: thrall sound records {0x50.., 0, 03000000, DTP id, n, 0, 0}: the
             id = u32 PC id of the Xbox id's position partner where the converter wrote a u16 pair / kept the Xbox
             bytes (base proof: Crystal's viking_thrall / yeti_thrall 13 / 13 u32; 51i: 26514 / 26803 / 26804)
  fxrelayout tools/fxrec_relayout_fix.py    table-record DTPs (head +0x34 n, +0x38 records): Xbox stride 0x24 -> PC
             0x28, fields u16u16 / u32 / u8u8u16 / u16u16 / u16u16 / u32 PC id (base proof: 21 fx DTPs / 42 records
             rebuilt = Crystal's PC bytes; 51i: torches 25815 / 24851 / 25126, cine object 26644, cannonball 25326,
             upcolumn pit 26484)
  lv90dtp    tools/typed_family_fix.py      the DTP named at [Level+0x90] +0x1c: every word s32 (81 base units, 0
             contradicting; 17q: ceremony_room 25696 107 BE floats left raw, machine_room 25390 6)
  odtwin     tools/typed_family_fix.py      thrall object data COPIES (record-shaped DTPs that are not object +8 data of
             their DRM: viking_thrall_tutorial_dlc2_ 24424, yeti_thrall_armored_dlc2_ 24575) by the difflib-aligned
             base enemy object data (17l align_twin; base proof viking vs yeti 4165 / 4165 agree)
  fpkeys     tools/typed_family_fix.py      dtp_audit structure keys with >= 20 (P4.4 K-1; was 100) unanimous base samples;
             not the unit DTP (introtyped), the lv90 DTP, table-record DTPs or base-content DTPs; DLC 1 / DLC 2 packs
             only (costume packs: never played, left to the owner); held-out proof pinned; since 2026-11-30 not the
             HInfo / target-point words tools/model_point_fix.py rules (e.g. ('HB', 48), DTP 20626)
             The three typed_family_fix rules prove themselves like the other typed rules; idpair / fxrelayout run
             their base proof once per process (dlc_idpair_fix.proven / fxrec_relayout_fix.proven, SystemExit when
             it fails). None of them writes a word another step rules (fpkeys skips the sections the others own;
             check mode of every step on the result: 0).
  unitcurve  tools/unit_curve_fix.py       unit-DTP curve records (Q32 2026-11-11, decision 7): regions below root
             +0x6c / +0x1fc whose records all end in beebbeeb (stride 0xc0: u16[64] at +0x34; stride 0xb0: at +0x24),
             paired Xbox / PC by pointer-path label + size (so also dlc2_machine_room, whose PC unit DTP has another
             layout): the 32 curve words = s16 (base proof: 20 units, 556 records, 12 893 informative words s16, 0
             contradicting; the learned type-7 table had swapped float-looking pairs as s32 - non-monotone ramps);
             agrees with introtyped's path table wherever both speak; after the Q5 steps, before seqrepeat; in the
             default check gate (CHECK_STEPS) since 2026-11-11 (Q32 follow-up) - a tree built before 7cef8ab (e.g.
             work/rebuild/pipeline_check_1111b, 421 words in 7 DRMs) fails it: check it with --skip unitcurve
             (or an explicit --steps list without unitcurve), or rebuild it (Fixes)
  seqrepeat  tools/soundplex_sequence_fix.py SoundPlex Sequence nodes (type 10): the word data +0xc (s8 repeat + 3 bytes)
             raw = the Xbox bytes, as on every informative base pair (`soundplex_sequence_fix.py proof`; F5 2026-11-05:
             the converter u32-swapped `01 00 00 00` to `00 00 00 01` = repeat 0 = endless, the doppelganger's
             groan); only PC words that are a byte order of the Xbox word, sections paired by position (renumbered
             base DTPs left alone); a word that is no byte order of it stops the step (SystemExit)
  navraw    tools/navgraph_raw_fix.py      NavPower NavGraph image of every unit (Level+0x60) = the Xbox bytes, the
             count word after resource 1 u32-swapped, as on every base pair (`navgraph_raw_fix.py proof`, 82 pairs, 0
             byte-order words; 2026-11-05, docs Befund-Navmesh-Kombi-0511.md: the converter u16-pair / u32-swapped
             words of the image, DLC 2 dlc_yggdrasil_end 3201 words); the base proof runs once per process, a word that
             is no byte order of the wanted word stops the step (SystemExit), an unpaired unit fails the check
  twins     tools/dlc_structure_audit.py   base-twin truth for every same-size section of TWIN_FILES (the DLC 2
             player objects): only byte-order errors, re-authored words are left alone; runs first (before the
             layout steps, so a proven layout always has the last word - e.g. the u16 transition list word +0x4c550
             of DTP 20212, where the twins' raw block disagrees with state_translist_fix / state_actlist_fix)
  condlist   tools/chart_condlist_fix.py    every condition record a transition of the player chart lists, by the
             proven transition / record layouts (2026-11-02: 134 records such as {800,501}, {500,1} left u32-swapped
             by the id-based statechart_cond_fix; = tree dlc_test50a_chart); since 2026-12-02 (F2) also every
             transition header (+0 / +4 u16 x4, +0x10 u32 unless relocated - the costume charts name each transition
             there): costume packs a / h / k / l / m / p 1844 headers each, DTP 20212 0
  REPAIR29_STEPS (2026-11-29, workspace docs Befund-Pipeline-Fixes-2911.md: the repaired copies of 28./29.11. as
  steps; in tools/dlc_fixes_build.py after the converter fault steps, before uirecord; in the default check gate):
  indirect   tools/soundplex_indirect_fix.py SoundPlex Indirect node data +0 = PC id of the paired DTP when that DTP is in
             the DRM (base proof 975 pairs: 132 360 words, 0 wrong; the converter wrote the wave map / Xbox id: 320
             words in 13 DRMs, pillar_of_doom 21176 +0xc0 1174 -> 3634 = the crash into dlc_costume_a DTP 1174)
  markup2    tools/markup2_item_fix.py      markup2 item (Level+0x74 -> unit DTP +0x2c / +0x30) flag bytes +0x50 .. +0x53
             = the Xbox bytes (base proof 49 units / 1779 pairs, 0 other; dlc2_goo_room 18 ledgegrab items u32-swapped)
  uberorder  tools/uber_record_order_fix.py uber record byte order R1 - R6 (--selftest on 207 base objects: 0 words;
             dragon slider 10, raft bridge 1, machine column 4 words); R7 (2026-11-29, D6) transition +0x10 kept
             (base 1145 informative / 0; machine column DTP 25548 +0x11e0); R8 (2026-12-01, T2b) object command
             table words (uber block +0x10 count, entries {+0, +4 count}, records {link, kind, value}) are u32 (base
             1214 informative / 0; machine column DTP 25548 5 words: command 2 never reached link 2)
  D5_STEPS (2026-11-29, workspace docs Befund-Werkzeuge-D5-D9-2911.md; after REPAIR29_STEPS, in the default check gate):
  unitrec    tools/unit_light_fix.py        unit light records (Level+0x74 -> unit DTP {+0 count, +4 list, +8 records
             0xe0 B}): the byte fields +0x50 .. +0xb4 / +0xd4 (read as single bytes by 0x5c6530, tools/reader_width.py)
             = the Xbox bytes, the colour word +0x50 also when its value was changed (base proof 79 units / 573
             records, 0 byte order, 1 re-authored value pinned; Audit 2811 / 2911: 82 + 96 words in 11 DLC units)
  D2_STEPS (2026-11-30, workspace docs Befund-D2-Regeln-3011.md; after D5_STEPS, in the default check gate):
  symplace   tools/script_symbol_rules.py   Symbol halves still holding a B138 calibration placeholder whose PC Symbol
             the generalbank base pairs prove (docs/data/symbol_placeholder_evidence.json: Xbox 2047 / 2048 = PC 2108 /
             2109, 2 + 2 votes, 0 other; 12 DLC 1 level copies of script 72 +0x6a40 / +0x6a5c, 24 words)
  uireauth   tools/ui_init_fix.py           UI init words of a DLC copy of a base script (same name, same size) that
             the DLC kept and the PC base re-authored = the PC base word (text id / id leaves never; 72 +0x3774 1 -> 2)
  gbsym      tools/script_symbol_rules.py   generalbank.drm only: Symbol halves of the ported TU scripts 6 / 9 / 37 /
             213 naming ANOTHER Xbox Symbol -> DlcIds.sym (script 6 +0xb414 3181 -> 42932); the converter's guess
             never takes a calibration / evidence name (dlc_generic.DlcIds, D2 rule 3)
  D7_STEPS (2026-11-30, workspace docs Befund-D7-Bewegungsdatensatz-3011.md; after D2_STEPS, in the default check gate):
  thrallmove tools/thrall_extension_fix.py  (--move) enemy move records (melee record 0x21c B + s16 list) that a thrall
             extension reaches through header h+48 / hit record r+08 (+ melee links): every word by the meleelink type
             table (base proof `proof --move`: 22 pairs, 0 contradicting, 94 / 94 base records with the anchor);
             records no extension pointer reaches are not touched (night-6 moverec stays out); yeti extensions +0x21c
             / +0x220 list entries s16 (old trees: 5 words in 2 DRMs; B281 33)
  T2A_STEPS (2026-12-01, workspace docs Befund-Absturz-Maschinenraum-0112.md; after D7_STEPS, in the default check gate):
  castmember tools/script_cast_member_fix.py member operand of `op7e <script T>; op13 / op14 / op15 X` (cast, then a
             member of the cast object) = the offset of the same member (chain level + index, or name Symbol in a
             re-authored class) in T's PC class chain; script_rebase moves the members of a DLC class but not the
             cast accesses of other scripts (base proof 2156 pairs, 23 moved, 0 wrong; DLC 2 room script 25417 +0x1b0
             cast 25894 108 -> 120 in 10 DRMs, crash tru+0x3b35de after "Machine power turned off"). Since T2e
             (2026-12-01, Befund-Cast-Member-2-0112.md) every member path: other-object ops op11 / op12 / op13 /
             op14 / op15 after a cast, an own member push or op13 / op15, and the own ops op0c .. op10 (script_rebase
             skips op0d / op0e); base proof 21148 accesses, 53 moved, 0 wrong, 0 untyped; an untyped access is NOT
             PAIRED; an op00 in the PC word (call neutralised by step achievement) is skipped
  T2C_STEPS (2026-12-01, workspace docs Befund-Kantenlinien-Objekte-0112.md; after T2A_STEPS, in the default check gate):
  markuppoly tools/markup_poly_fix.py      object markup poly lines (DTP +0x58 records -> record +0x58 {s32 count, 3 zero
             words, points {f32 x, y, z, w}}): every word u32 = the Xbox word byte-reversed (base proof 79 object DTPs /
             265 poly lines / 3876 words, 2311 informative ok, 0 other); the type-7 table wrote poly offsets no base poly
             line reached as u16 pairs and float_fix kept the last point (dlc2_uo_gooconverter DTP 22645 +0x938 ring z
             3273.258 -> -0.0, the ledge seam of the upper goo ring)
  T2F_STEPS (2026-12-01, workspace docs Befund-16Bit-Haelften-0112.md; after T2C_STEPS, in the default check gate):
  halfswap   tools/halfswap_value_fix.py   rule VF: a plausible f32 (low 24 bits non-zero, not name text, not a byte-pair
             run) that the PC holds as a u16 pair while the same Xbox value is a u32 elsewhere in the same section
             (types 0 / 2 / 7 / 13) = u32 (base proof: 990 retail pairs, 115 980 such f32 u16-pair words tested, 0
             would change); the learned type-7 table's coarse keys; DLC 2 yeti thrall data DTP 24577 / 24890 17 words
             (60.0 read as 1.2e-41 etc.)
  DFX1_STEPS (2026-12-11, workspace docs Befund-DFX1-1112.md; after T2F_STEPS, in the default check gate): rules of the
  upstream chain our pipeline lacked (tools taken over from upstream unchanged; their library functions only):
  uidebug    tools/uidebugtext_fix.py      init words of `uidebugtext` script members = the PC layout of the Xbox word
             (script_learn.uidebug_words; the converter applies it since PF1, this step repairs older trees); only the
             words the tool plans as `fix` are written, UNEXPECTED / LAYOUT words never (uireauth owns +0x10b8 = the PC
             base word 0x100 in 45 copies; g_pda's ported scripts are LAYOUT); DFX2: g_pda is never written (owner
             tools/gpda_port.py; the rule's u32 swap of 2 u16 Symbol paths in script 26427 crashed the game, tru.exe
             0x4c94ac) and inline u16 array words (Symbol paths) are kept in every DRM
  unitintro  tools/unit_intro_id_fix.py    UnderWaterRay record +0 = the DLC intro id (not the u32-swapped word) and
             intro record +0x70 raw (base proof `unit_intro_id_fix.py proof`, PC base; once per process, SystemExit when
             it fails); a DRM with an UNEXPECTED / AMBIGUOUS word is left and logged NOT PAIRED
  jumpflags  tools/jump_flags_fix.py       jump record flag word +0x2c of the DLC 2 player block = the Xbox word as u32
             (base proof `jump_flags_fix.py proof`; issue #68; our tree: jump 115 of doppelganger_casual)
Order in the pipeline (tools/dlc_fixes_build.py, after `statechart`): twins, childids, translist, actlist, condlist,
eventlist, reclist, fadeslots, animfx, markup, objtex, objrec, objid, chunkrec, exttuning, thrallext, meleelink, genintro,
costumedtp, dspkind, playerblock, waveid, objfield, fadecard, uberanim, fxrec, sgmesh, introtyped, leveltwin, basecopy,
fxrecread, seqrepeat, navraw, vmliteral (objtex / objrec / objid
since 2026-11-04, agent N11: they touch only the object data DTP / its player data block, no other step does; the trees
dlc_test51c_objfx / dlc_test51e_dgids were built with the stand-alone tools on finished DRMs and are reproduced by these
steps, docs Befund-Pipeline-Integration-0411.md; seqrepeat since 2026-11-05, WINDOWS_REBUILD finding 49: it touches
only the word +0xc of SoundPlex Sequence nodes, no other step writes it; it reproduces the test tree dlc_test51p_moan;
navraw since 2026-11-06, finding 50: only the NavGraph image of a unit, no other step writes it;
chunkrec / exttuning / thrallext / meleelink / genintro / costumedtp / dspkind since 2026-11-08 (agent P2 / N8): the data
fixes of 2026-11-07, after objid and the base-twin / statechart steps (a proven typed rule has the last word), before
seqrepeat; each touches only its own records - chunkdoll piece records, DTP 22497 tuning words, type-0x3d extension data,
melee records, generator intro data, costume model u16 arrays / list counts, one SoundPlex DSP kind word - which no later
structure step writes; they reproduce the test trees work/datafix_0711 (chunkdoll / exttuning p0711), extfix_0711,
meleefix_0711 p0711, genfix_0711 p0711, costumefix_0711, caverns74_0711 word for word);
fadecard / uberanim / fxrec / sgmesh / introtyped / leveltwin / basecopy since 2026-11-08 (17n, the typed families of the
night 07./08.11.): after dspkind (the earlier data fixes keep their words; none of the seven writes a chunkdoll, tuning,
extension, melee, generator, costume or DSP word - checked: those steps change 0 words on the outputs), before
seqrepeat / navraw (they do not write SoundPlex nodes; leveltwin leaves the NavGraph image to navraw); basecopy last of
the seven (the PC base copy is the game's own byte image of that DTP id, so it has the last word); they reproduce the
test trees work/endcine_0811, crash_0811, endb270_0811 and the 17l family words of work/b270cmp_0811/tree);
fxrecread since 2026-11-08 (18e) after basecopy, before seqrepeat: it writes only particle record words at offsets that
objrec does not rule (proof: objrec_overlap 0) and no other typed step reads them.
uberact / plexswitch since 2026-11-30 (night 6 2911, workspace docs Befund-Nacht6-Pipeline-2911.md) right after
uberanim: uberact writes only uber action argument words of the kinds uberanim does not rule (kind 2 / 3 +4 excluded),
plexswitch only the record +0 words of SoundPlex type-9 nodes (seqrepeat: type 10 +0xc, waveid: Wave leaves, indirect:
Indirect +0); on the deployed tree of 29.11. (repairs in) both 0 words, together with every later step.
playerblock since 2026-11-10 (K-5b) after dspkind: it writes only words of the player data block (DTP +0xc8 target,
0x1034 B) whose base pairs prove a pure byte order; objid's +0x94 / +0x98 ids are no byte order there (left to objid),
no later step writes the block (uberanim needs the 0x8080b00b uber magic at that target).
waveid since 2026-11-11 (Q4) after playerblock (and after twins; pipeline 1011 still had 9 u32-swapped +4 words in DTP
22707 there): it writes only the two data
words of SoundPlex Wave leaves; no later step writes them (seqrepeat: Sequence +0xc only; basecopy's PC base copy holds
the same words by the base proof). It reproduces work/q4_waves_1111/tree on top of the installed file word for word.
objfield since 2026-11-12 (Q110) after waveid: it writes only u16 object id fields of the unit gear-list DTPs and the
chunkdoll data D+8 (DLC-only DTPs: basecopy does not cover them); the new value is no byte order of the Xbox word, so the
later byte-order steps (typed families, fpkeys) leave it alone; on pipeline_check_1111c DLC 2 13 words (11 x DTP 25270
+0x28 51 -> 48, yeti chunkdolls 24572 +0x118 / 26190 +0x128 363 -> 705), DLC 1 0 (its gear lists are PC base copies).
Diagnostic builds (e.g. 48i_tex MaterialParams[1] = 0 of material 25521) are never steps.
Check mode (objtex / objrec / objid / chunkrec / exttuning / thrallext / meleelink / genintro / costumedtp / dspkind /
playerblock / waveid / objfield / fadecard / uberanim / uberact / plexswitch / fxrec / sgmesh / introtyped / leveltwin /
basecopy / fxrecread /
idpair / fxrelayout / lv90dtp / odtwin / fpkeys / unitcurve / seqrepeat / navraw by default; tools/Invoke-TruPipeline.ps1 after
Fixes and per costume pack):
  ../bin/pyt -t 3600 tools/dlc_struct_fixes.py check TREE [--steps objtex,objrec,objid,seqrepeat,navraw] [--skip unitcurve] [--pack pack11] [--report R.json]
        nothing is written; exit 1 when any DRM would still change (counts of DRMs / words per step), 0 = ok;
        --skip a,b drops steps from the default list (or from --steps): for a tree built before a step was added,
        e.g. --skip unitcurve for work/rebuild/pipeline_check_1111b (built before 7cef8ab);
        TREE may be 'A,B' (overlay, the later folder wins - e.g. a pipeline tree with a fix tree on top);
        objtex also runs the pack-independent structural check of tools/objdata_texlist_check.py on every DRM (a DTP
        whose Xbox copy of the chosen pack has another layout is skipped by the comparison, 2026-11-05 dlc_dungeon)

translist / actlist / condlist run only on player charts (>= statechart_fix_tree.MIN_COND condition records of the title update's
ids; DLC 2 doppelganger_casual DTP 20212) with the base pair lara.drm (Xbox layer2 12647 / PC 850, extracted on demand).
The Xbox source of a DRM: convert_dlc.raw_dlc (TRUDLC_PACK_FIRST honoured, as statechart_fix_tree).

Usage (from the repository root; read-only on SRC, writes changed DRMs to OUT):
  ../bin/pyt -t 5400 tools/dlc_struct_fixes.py SRC_TREE OUT_TREE --steps animfx[,eventlist,...] [--names a.drm,b.drm]
        [--pack pack11]          (twins: ~20 min for the corpus pass, the other steps a few minutes per tree)
Library: Steps(tmp).process(rel, path, steps, log, st) -> new raw bytes or None.
"""
import sys, os, io, contextlib, collections, shutil, tempfile, struct
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import drm_write as DW, drm_reloc as R

W = os.path.join(HERE, '..', 'work')
ALL = ('twins', 'translist', 'actlist', 'condlist', 'eventlist', 'reclist', 'animfx', 'childids', 'fadeslots', 'markup',
       'objtex', 'objrec', 'objid', 'chunkrec', 'exttuning', 'thrallext', 'meleelink', 'genintro', 'costumedtp', 'dspkind',
       'playerblock', 'waveid', 'objfield', 'fadecard', 'uberanim', 'fxrec', 'sgmesh', 'introtyped', 'leveltwin',
       'basecopy', 'fxrecread', 'seqrepeat', 'navraw', 'vmliteral')
DATAFIX_STEPS = ('chunkrec', 'exttuning', 'thrallext', 'meleelink', 'genintro', 'costumedtp', 'dspkind',
                 'playerblock', 'waveid', 'objfield')   # 2026-11-08; playerblock 2026-11-10 (K-5b); waveid 2026-11-11
                                                        # (Q4); objfield 2026-11-12 (Q110)
TYPED_STEPS = ('fadecard', 'uberanim', 'fxrec', 'sgmesh', 'introtyped', 'leveltwin', 'basecopy',
               'fxrecread')   # 2026-11-08 (17n; fxrecread 18e)
# 2026-11-30 (night 6 2911, workspace docs Befund-Nacht6-Pipeline-2911.md): uberact / plexswitch, typed rules of
# tools/typed_family_fix.py, right after uberanim; in the default check gate with the other typed steps
N6_STEPS = ('uberact', 'plexswitch')
TYPED_STEPS = TYPED_STEPS + N6_STEPS
ALL = ALL[:ALL.index('uberanim') + 1] + N6_STEPS + ALL[ALL.index('uberanim') + 1:]
TWIN_FILES = ('doppelganger_casual.drm', 'player_tru_dlc2_extension.drm')
MARKUP_TYPES = {1, 22, 23}    # markup type chars of the DLC 2 object markup (markup_level.py --objects; 23 = TU type)
FADE_OBJECTS = ('doppelganger_casual.drm', 'player_tru_dlc2_extension.drm')
FADE_FIRST_ID = 2494          # section_id_free.py 9 2494 45 ... (test 48g): 2494-2531 free; 2491-2493 = test 46
XOBJLIST = os.path.join(W, 'generic', 'lists', 'dlc_pack11_objectlist.txt')
# Q5 (2026-11-11): the R4 / R5 data words of the played test trees as steps, after fxrecread, before seqrepeat
Q5_STEPS = ('idpair', 'fxrelayout', 'lv90dtp', 'odtwin', 'fpkeys')
ALL = ALL[:ALL.index('seqrepeat')] + Q5_STEPS + ALL[ALL.index('seqrepeat'):]
# Q32 (2026-11-11): unit-DTP curve records (decision 7), after the Q5 steps, before seqrepeat
Q32_STEPS = ('unitcurve',)
ALL = ALL[:ALL.index('seqrepeat')] + Q32_STEPS + ALL[ALL.index('seqrepeat'):]
# 2026-11-29 (workspace docs Befund-Pipeline-Fixes-2911.md): the repairs of 28./29.11. as steps, last in this module;
# the pipeline (tools/dlc_fixes_build.py) runs them after the converter fault steps, before uirecord
REPAIR29_STEPS = ('indirect', 'markup2', 'uberorder')
ALL = ALL + REPAIR29_STEPS
# 2026-11-29 (D5, workspace docs Befund-Werkzeuge-D5-D9-2911.md): unit light record byte fields, after the repairs
D5_STEPS = ('unitrec',)
ALL = ALL + D5_STEPS
# 2026-11-30 (D2, workspace docs Befund-D2-Regeln-3011.md): the script word repairs of 30.11. as steps, after unitrec:
# Symbol placeholders of the B138 calibration (rule 1), UI init words of base-script copies re-authored on the PC
# (rule 2), ported generalbank Symbol halves naming another Xbox Symbol (rule 3, generalbank.drm only)
D2_STEPS = ('symplace', 'uireauth', 'gbsym')
GB_STEPS = ('gbsym',)          # run on generalbank.drm (no DLC Xbox original; the TU generalbank is its source)
ALL = ALL + D2_STEPS
# 2026-11-30 (D7, workspace docs Befund-D7-Bewegungsdatensatz-3011.md): move records reached from the thrall extension
# data (h+48 / r+08), typed by the meleelink table; only the extension sections (meleelink: enemy data sections)
D7_STEPS = ('thrallmove',)
ALL = ALL + D7_STEPS
# 2026-12-01 (T2a, workspace docs Befund-Absturz-Maschinenraum-0112.md): member operands of cast accesses to script
# classes the PC lays out differently (tools/script_cast_member_fix.py), after thrallmove
T2A_STEPS = ('castmember',)
ALL = ALL + T2A_STEPS
# 2026-12-01 (T2c, workspace docs Befund-Kantenlinien-Objekte-0112.md): object markup poly line words (u32), after
# castmember (tools/markup_poly_fix.py); `markup` owns the record words, no other step writes the poly lines
T2C_STEPS = ('markuppoly',)
ALL = ALL + T2C_STEPS
# 2026-12-01 (T2f, workspace docs Befund-16Bit-Haelften-0112.md): f32 words written as u16 pairs while the same Xbox
# value is a u32 in the same section (tools/halfswap_value_fix.py), after markuppoly; only words whose PC bytes are the
# u16-pair form of the Xbox word
T2F_STEPS = ('halfswap',)
ALL = ALL + T2F_STEPS
# 2026-12-11 (DFX1, workspace docs Befund-DFX1-1112.md): upstream rules taken over (uidebugtext #48, unit / intro ids
# B286 / B287, jump flags #68), after halfswap; each writes only its own words (uidebugtext init leaves, UnderWaterRay
# record +0 / intro +0x70, jump record +0x2c), which no earlier step rules
DFX1_STEPS = ('uidebug', 'unitintro', 'jumpflags')
ALL = ALL + DFX1_STEPS
# 2026-12-11 (DFX2, workspace docs Befund-DFX2-1112.md): the uidebug step crashed the game. Its rule wrote 5 words of
# g_pda script 26427 (the PDA port, tools/gpda_port.py `new93`); 2 of them are inline u16 Symbol paths {u32 n, u16 *,
# u16[n]} that tru.exe resolves by name (0x4c9410 -> 0x4d08e0, script_learn.path_words): the rule byte-swapped them as
# u32 (element 0 of {0x14f6} became 0) - 0x4d08e0 returned its zeroed local, 0x4c94ac read slot 2 of a NULL vtable
# (live 2026-12-11 04:37, the crash of 2026-11-14 that gpda_port.u16_paths fixed). So: g_pda belongs to
# tools/gpda_port.py (its gates own every init word and path of the ported scripts) and is never written here, and in
# every other DRM the words of an inline u16 array (count + data, tools/script_u16array_check.arrays) are kept.
UIDEBUG_SKIP = {'g_pda.drm'}


def quiet(fn, *a):
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        r = fn(*a)
    return r, buf.getvalue()


def encode(PD, like):
    raw = PD.write('le')
    return DW.cdrm_encode(raw, 'le') if like[:4] == b'CDRM' else raw


class Steps:
    def __init__(self, tmp, objlist=None):
        self.tmp = tmp; self._oe = self._af = None; self._refs = None; self._ids = None
        self.objlist = objlist; self._objrules = None
        self.xpack = None             # pack label of the current DRM's Xbox source (process; genintro's object list)

    # ---- shared inputs, built once per run
    def oe_table(self):
        if self._oe is None:
            import obj_eventlist_fix as OE
            self._oe = quiet(OE.proof_table, 'all', 'x')[0][0]
        return self._oe

    def af_table(self):
        if self._af is None:
            import animfx_list_fix as AF
            self._af = quiet(AF.proof_table, 'all', 'x')[0][0]
        return self._af

    def lara_refs(self):
        if self._refs is None:
            import bigfile_extract as BE
            xl, pl = os.path.join(self.tmp, 'x_lara.drm'), os.path.join(self.tmp, 'pc_lara.drm')
            quiet(BE.main, ['xbase2', 'lara.drm', xl]); quiet(BE.main, ['pcbig', 'lara.drm', pl])
            self._refs = (xl, pl)
        return self._refs

    def tu_ids(self):
        if self._ids is None:
            import statechart_fix_tree as SF, statechart_cond_fix as SC
            self._ids = SC.tu_ids(open(SF.TU_IMAGE, 'rb').read()) if os.path.exists(SF.TU_IMAGE) else False
        return self._ids

    def player_charts(self, XD):
        import statechart_corpus as CO, statechart_cond_fix as SC, statechart_fix_tree as SF
        ids = self.tu_ids()
        if not ids: return None
        out = []
        for s in XD.sections:
            if s.type != 7 or s.id < 20000 or CO.fam_be(bytes(s.data), s.id) != 'chart': continue
            r = R.parse(bytes(s.reloc), 'be')
            if len(SC.records(bytes(s.data), '>', ids, set(r.pointer_offsets()) | set(r.id_offsets()))) >= SF.MIN_COND:
                out.append(s.id)
        return out

    # ---- steps: each returns (new raw or None, log line or None)
    def s_translist(self, rel, xf, XD, cur):
        import state_translist_fix as TL
        return self._chart_step(rel, xf, XD, cur, 'translist', lambda a: TL.main(a))

    def s_actlist(self, rel, xf, XD, cur):
        import state_actlist_fix as AL
        return self._chart_step(rel, xf, XD, cur, 'actlist', lambda a: AL.check_main(a))

    def s_condlist(self, rel, xf, XD, cur):
        import chart_condlist_fix as CL
        return self._chart_step(rel, xf, XD, cur, 'condlist', lambda a: CL.main(a))

    def _chart_step(self, rel, xf, XD, cur, name, fn):
        pcs = self.player_charts(XD)
        if pcs is None: return None, '%s %s: no title-update image - player charts not identified, step skipped' % (name, rel)
        if not pcs: return None, None
        # only a PC section of the same id and size (e.g. lara_doppelganger 25048 is the PC base chart, 550 112 bytes)
        PD = DW.read(cur, 'le'); xsz = {s.id: len(s.data) for s in XD.sections if s.type == 7}
        same = {s.id for s in PD.sections if s.type == 7 and xsz.get(s.id) == len(s.data)}
        skipped = [sid for sid in pcs if sid not in same]
        pcs = [sid for sid in pcs if sid in same]
        if not pcs: return None, '%s %s: player chart(s) %s with a PC section of another size - not this layout, skipped' % (
            name, rel, skipped)
        xl, pl = self.lara_refs()
        raw = None; notes = []
        for sid in pcs:
            src = os.path.join(self.tmp, 'in_%s.drm' % name); dst = os.path.join(self.tmp, 'out_%s.drm' % name)
            open(src, 'wb').write(cur if raw is None else raw)
            if os.path.exists(dst): os.remove(dst)
            try:
                _, txt = quiet(fn, [xl, pl, '12647', '850', xf, src, str(sid), '--out', dst])
            except SystemExit as e:
                notes.append('DTP %d: tool stopped (%s), nothing changed' % (sid, e)); continue
            if os.path.exists(dst):
                new = open(dst, 'rb').read()
                raw = new
            notes.append('DTP %d: %s' % (sid, ' / '.join(l.strip() for l in txt.splitlines()
                                                          if 'wrong' in l or l.startswith('written') or 'differ' in l)[:600]))
        if raw is not None and DW.read(raw, 'le').write('le') == DW.read(cur, 'le').write('le'): raw = None
        return raw, '%s %s: %s' % (name, rel, '; '.join(notes))

    def s_eventlist(self, rel, xf, XD, cur):
        import obj_eventlist_fix as OE
        T = self.oe_table(); PD = DW.read(cur, 'le')
        res = quiet(OE.check_lists, T, XD, PD, False)[0]
        n = 0
        for oid, xl, pl, wk, diffs, unk in res:
            if not diffs: continue
            b = bytearray(pl.data)
            for o, kk, x4, p4, want in diffs: b[o:o + 4] = want; n += 1
            pl.data = bytes(b)
            fw = OE.walk(pl.data, 'le')
            assert [(a, h) for a, h, _ in fw[0]] == [(a, struct.unpack_from('>H', xl.data, a)[0]) for a, _, _ in wk[1]]
        if not n: return None, None
        new = encode(PD, cur)
        again = quiet(OE.check_lists, T, XD, DW.read(new, 'le'), False)[0]
        return new, 'eventlist %s: %d words in %d lists set; re-check %d words differ' % (
            rel, n, sum(1 for r in res if r[4]), sum(len(r[4]) for r in again))

    def s_animfx(self, rel, xf, XD, cur):
        import animfx_list_fix as AF
        import converter_faults_fix as CF
        T = self.af_table(); PD = DW.read(cur, 'le')
        res = AF.check_lists(T, XD, PD)
        # check_lists pairs the lists by DTP id; a PC list whose Xbox partner by position (the converter keeps the
        # section order, CF.pairs_by_position) has another id is a renumbered base DTP, and the Xbox list of the same
        # id is an unrelated one (id coincidence: dlc_costume_* / lara_doppelganger DTPs 1183, 1444, 1799, 2012 got
        # foreign frames, 2026-11-03 finding 44) - skipped; tools/converter_faults_fix.py animlist checks them
        own = {id(p) for k, x, p in CF.pairs_by_position(XD, PD) if x.id == p.id}
        skipped = sum(1 for r in res if r[2] is not None and r[3] and id(r[1]) not in own)
        res = [r for r in res if id(r[1]) in own]
        n = nl = 0
        for xl, pl, wk, diffs, unk in res:
            if wk is None or not diffs: continue
            b = bytearray(pl.data)
            for o, kk, x4, p4, want in diffs: b[o:o + 4] = want; n += 1
            pl.data = bytes(b); nl += 1
        note = ('; %d base-mapped list(s) with an id-coincident Xbox list skipped' % skipped) if skipped else ''
        if not n: return None, (('animfx %s: 0 words set' % rel) + note) if skipped else None
        new = encode(PD, cur)
        ND = DW.read(new, 'le')
        own2 = {id(p) for k, x, p in CF.pairs_by_position(XD, ND) if x.id == p.id}
        again = [r for r in AF.check_lists(T, XD, ND) if id(r[1]) in own2]
        crash = 0
        for xl, pl, wk, diffs, unk in again:
            if wk is None: continue
            crash += sum(1 for b in AF.branch_report(xl.data, pl.data, wk[1]) if b[3] == 1 and b[1] < 3)
        return new, 'animfx %s: %d words in %d lists set; re-check %d words differ, %d effect records with < 3 words%s' % (
            rel, n, nl, sum(len(r[3]) for r in again), crash, note)

    def s_reclist(self, rel, xf, XD, cur):
        import model_reclist_fix as MR
        PD = DW.read(cur, 'le')
        todo = []
        for oid, s in MR.model_dtps(PD, 'le'):
            m = MR.model_list(s, 'le')
            if m is not None and MR.stride(*m) == MR.XS: todo.append(s.id)
        # P4.4 K-3 (2026-11-14): second model copies that no object +8 reaches (DLC 2 DTP 24392 in doppelganger_casual,
        # the 4 thralls, the clone dlc_doppel_costume_a) are found by their head (model_list: +0x34 count, +0x38 list)
        # with the Xbox stride 36; base: 26 lists 36 -> 40, 0 kept at 36 (work/p43_1411/k3_proof.py)
        if MR.SHAPE_ALL:
            for s in PD.sections:
                if s.type != 7 or s.id in todo: continue
                m = MR.model_list(s, 'le')
                if m is not None and MR.stride(*m) == MR.XS: todo.append(s.id)
        if not todo: return None, None
        raw = cur; notes = []
        for sid in todo:
            src = os.path.join(self.tmp, 'in_reclist.drm'); dst = os.path.join(self.tmp, 'out_reclist.drm')
            open(src, 'wb').write(raw)
            _, txt = quiet(MR.fix, [src, dst, str(sid), '--words', xf])
            raw = open(dst, 'rb').read()
            notes.append('DTP %d: %s' % (sid, ' / '.join(l.strip() for l in txt.splitlines())))
        if cur[:4] != b'CDRM': raw = DW.read(raw, 'le').write('le')
        return raw, 'reclist %s: %s' % (rel, '; '.join(notes))

    def s_childids(self, rel, xf, XD, cur):
        import dlc2_player_fix as PF, objlists as OL
        if not self.objlist or not os.path.exists(self.objlist) or not os.path.exists(XOBJLIST): return None, None
        PD = DW.read(cur, 'le')
        if not any(s.type == 11 for s in PD.sections): return None, None
        try:
            _, xa, xids = PF.child_list(XD, '>'); ps, pa, pids = PF.child_list(PD, '<')
        except StopIteration:
            return None, None
        if xa is None or pa is None or xa != pa or len(xids) != len(pids): return None, None
        xo = OL.read_objectlist(open(XOBJLIST, 'rb').read()); po = OL.read_objectlist(open(self.objlist, 'rb').read())
        byname = {v: k for k, v in po.items()}
        want = [byname.get(xo.get(i), i) for i in xids]
        bad = [k for k in range(len(want)) if want[k] != pids[k]]
        if not bad: return None, None
        d = bytearray(ps.data)
        for k in bad: struct.pack_into('<H', d, pa + 2 * k, want[k])
        ps.data = bytes(d)
        return encode(PD, cur), 'childids %s: DTP %d child list %s -> %s' % (rel, ps.id, pids, want)

    def s_fadeslots(self, rel, xf, XD, cur):
        import fade_slots_translate as FS, shaderlib as SL
        if os.path.basename(rel).lower() not in FADE_OBJECTS: return None, None
        PD = DW.read(cur, 'le')
        if any(s.type == 9 and FADE_FIRST_ID <= s.id < FADE_FIRST_ID + 45 for s in PD.sections):
            return None, 'fadeslots %s: own fade libs already present - skipped' % rel
        used = set()
        for s in PD.sections:
            if s.type != 10: continue
            refs = set(R.parse(s.reloc, 'le').idref)
            for k in range(3):
                if (9, 0x28 + 4 * k) in refs: used.add(struct.unpack_from('<I', s.data, 0x28 + 4 * k)[0])
        libs = []
        for s in PD.sections:
            if s.type != 9 or s.id not in used: continue
            lib = SL.parse(s.data, 'le')
            if lib['kind'] != 1: continue
            if any(lib['slots'][k] == FS.NONE and lib['slots'][k - 1] != FS.NONE for k in range(1, len(lib['slots']), 2)):
                libs.append(s.id)
        if not libs: return None, None
        libs = sorted(set(libs))
        outd = os.path.join(self.tmp, 'fade_' + os.path.basename(rel)[:-4])
        src = os.path.join(self.tmp, 'in_fade.drm'); dst = os.path.join(self.tmp, 'out_fade.drm')
        open(src, 'wb').write(cur)
        _, t1 = quiet(FS.cmd_build, src, xf, outd, FADE_FIRST_ID, libs)
        _, t2 = quiet(FS.cmd_apply, src, dst, outd, None)
        new = open(dst, 'rb').read()
        if cur[:4] != b'CDRM': new = DW.read(new, 'le').write('le')
        last = [l for l in t2.splitlines() if l.startswith('readback') or l.startswith('wrote')]
        return new, 'fadeslots %s: libs %s -> own ids from %d; %s' % (rel, libs, FADE_FIRST_ID, ' / '.join(last))

    def s_markup(self, rel, xf, XD, cur):
        """object markup records (tools/markup_fix.py layout, proven on ar_uo_valgrind_column_floor{a,b}_ringa): only
        DTPs with a markup array (+0x54 count, +0x58 records) whose Xbox records carry a markup type char seen in the
        DLC 2 markup scan (MARKUP_TYPES) - the 0xe0-byte look-alike arrays (types 0 / 97 / 112 / 191) are not markup"""
        import markup_fix as MF
        PD = DW.read(cur, 'le'); n_all = 0; notes = []
        xby = collections.defaultdict(list)
        for x in XD.sections:
            if x.type == 7: xby[x.id].append(x)
        for s in PD.sections:
            d = bytearray(s.data)
            if s.type != 7 or len(d) < 0x5c: continue
            r = R.parse(bytes(s.reloc), 'le')
            relocated = set(o for o, _ in r.internal) | set(o for _, o, _ in r.external)
            ro = dict(r.internal).get(0x58); n = struct.unpack_from('<I', d, 0x54)[0]
            if ro is None or not 1 <= n <= 1000 or ro + n * MF.STRIDE > len(d): continue
            if not all(struct.unpack_from('<I', d, ro + k * MF.STRIDE + 0x28)[0] == 0 for k in range(n)): continue
            xs = xby.get(s.id, [])
            if len(xs) != 1 or len(xs[0].data) != len(d): continue
            xd = bytes(xs[0].data)
            if struct.unpack_from('>I', xd, 0x54)[0] != n: continue
            types = {xd[ro + k * MF.STRIDE + 0x33] for k in range(n)}
            if not types <= MARKUP_TYPES:
                notes.append('DTP %d skipped (record types %s: not markup)' % (s.id, sorted(types))); continue
            # every markup record points at its poly line (+0x58 relocated, on both platforms)
            xin = dict(R.parse(bytes(xs[0].reloc), 'be').internal); pin = dict(r.internal)
            if not all(ro + k * MF.STRIDE + 0x58 in xin and ro + k * MF.STRIDE + 0x58 in pin for k in range(n)):
                notes.append('DTP %d skipped (records without a poly-line pointer at +0x58: not markup)' % s.id); continue
            ch = 0
            for k in range(n):
                o = ro + k * MF.STRIDE
                for w in range(0, 0x58, 4):
                    if o + w in relocated: continue
                    new = MF.conv(xd[o + w:o + w + 4], w)
                    if bytes(d[o + w:o + w + 4]) != new: d[o + w:o + w + 4] = new; ch += 1
            if ch:
                s.data = bytes(d); n_all += ch; notes.append('DTP %d: %d records, %d words' % (s.id, n, ch))
        if not n_all: return None, ('markup %s: %s' % (rel, '; '.join(notes))) if notes else None
        return encode(PD, cur), 'markup %s: %s' % (rel, '; '.join(notes))

    def s_objtex(self, rel, xf, XD, cur):
        return self._objdata(rel, XD, cur, 'objtex', 'texcount')

    def s_objrec(self, rel, xf, XD, cur):
        return self._objdata(rel, XD, cur, 'objrec', 'rec')

    def _objdata(self, rel, XD, cur, name, step):
        """tools/objdata_fx_fix.py step on one DRM; the written bytes are proven (decoded DRM differs only in the planned
        bytes, headers / relocations identical, re-check 0) - a failed proof leaves the DRM unchanged"""
        import objdata_fx_fix as OF
        if step == 'rec' and self._objrules is None: self._objrules = OF.load_rules()
        PD = DW.read(cur, 'le')
        changes, notes = OF.fix_drm(XD, PD, [step], self._objrules or {})
        odd = [n for n in notes if 'words set' not in n]
        if not changes:
            return None, ('%s %s: 0 words; %s' % (name, rel, '; '.join(odd))) if odd else None
        new = encode(PD, cur)
        try:
            proof = OF.verify(cur, new, changes, XD, [step], self._objrules or {})
        except AssertionError as e:
            return None, '%s %s: proof failed (%s) - nothing changed' % (name, rel, e)
        return new, '%s %s: %d words (%s);%s' % (name, rel, len(changes),
                                               '; '.join(n for n in notes if 'words set' in n and ': 0 words' not in n),
                                               proof[0].replace('  proof:', ''))

    def s_objid(self, rel, xf, XD, cur):
        """player data breath-sound ids +0x94 / +0x98 of the +0xc8 data block (tools/objdata_idword_fix.fix_drm, N8
        2026-11-04: doppelganger_casual DTP 20212 0x68f40000 -> 26868); proven class only. Proof: the decoded DRM
        differs from the input only in the planned bytes, headers / relocations identical, re-check plans 0 words"""
        import objdata_idword_fix as IW
        PD = DW.read(cur, 'le')
        changes, lines, cnt = IW.fix_drm(XD, PD)
        if not changes: return None, None
        new = encode(PD, cur)
        D0, D1 = DW.read(cur, 'le'), DW.read(new, 'le')
        planned = {(k, o + j) for k, o, a, b in changes for j in range(4) if a[j] != b[j]}
        got = set()
        for k, (a, b) in enumerate(zip(D0.sections, D1.sections)):
            if (a.type, a.id, a.flags, a.ver, a.spec, a.pad, bytes(a.reloc), len(a.data)) != \
               (b.type, b.id, b.flags, b.ver, b.spec, b.pad, bytes(b.reloc), len(b.data)):
                return None, 'objid %s: proof failed (section %d header / relocation changed) - nothing changed' % (rel, k)
            got |= {(k, i) for i in range(len(a.data)) if a.data[i] != b.data[i]}
        if got != planned or len(D0.sections) != len(D1.sections) or (D0.names, D0.pad) != (D1.names, D1.pad):
            return None, 'objid %s: proof failed (%d bytes differ, %d planned) - nothing changed' % (rel, len(got), len(planned))
        again = IW.fix_drm(XD, DW.read(new, 'le'))[0]
        if again: return None, 'objid %s: proof failed (re-check plans %d words) - nothing changed' % (rel, len(again))
        return new, 'objid %s: %d words (%s); proof: %d bytes differ = planned, headers + relocations identical, ' \
                    're-check 0' % (rel, len(changes), ', '.join('DTP %d +0x%x %s -> %s' % (
                        PD.sections[k].id, o, a.hex(), b.hex()) for k, o, a, b in changes), len(got))

    # ---- data fixes of 2026-11-07 (steps since 2026-11-08, agent P2 / N8). Each tool's fix_drm proves its write (the
    # decoded DRM differs only in the planned bytes, headers + relocations identical, re-plan 0) and raises
    # AssertionError otherwise (-> nothing changed, logged as 'proof failed'); an UNEXPECTED word (no byte order of the
    # Xbox word) raises SystemExit in the tool: nothing is guessed
    PROOF_NOTE = 'proof: only the planned bytes differ, headers + relocations identical, re-check 0'

    @staticmethod
    def _wlist(items, n=12):
        items = list(items)
        return ', '.join(items[:n]) + (', ... %d more' % (len(items) - n) if len(items) > n else '')

    def s_chunkrec(self, rel, xf, XD, cur):
        """chunkdoll piece records {u8,u8,s16 | s16,s16 | f32 | ptr | u32} (tools/chunkdoll_record_fix.fix_drm,
        2026-11-07, docs Befund-Datenfixes-0711.md 1); only chunkdoll DRMs"""
        import chunkdoll_record_fix as CR
        if not CR.is_chunkdoll(rel): return None, None
        try:
            new, changes, info = CR.fix_drm(XD, cur, rel)
        except AssertionError as e:
            return None, 'chunkrec %s: proof failed (%s) - nothing changed' % (rel, e)
        if new is None: return None, ('chunkrec %s: 0 words; %s' % (rel, info['skip'])) if info['skip'] else None
        return new, 'chunkrec %s: %d words (%s); %s' % (rel, len(changes), self._wlist(
            'DTP %d +0x%x %s -> %s' % (sid, q, a.hex(), b.hex()) for k, q, a, b, sid in changes), self.PROOF_NOTE)

    def s_exttuning(self, rel, xf, XD, cur):
        """DLC 2 player tuning DTP 22497: targeter table + K9 pair table (tools/player_ext_tuning_fix.fix_drm,
        2026-11-07, docs Befund-Datenfixes-0711.md 5 / 6); only player_tru_dlc2_extension.drm"""
        import player_ext_tuning_fix as PX
        if os.path.basename(rel.replace('\\', '/')).lower() != PX.NAME: return None, None
        try:
            new, changes, info = PX.fix_drm(XD, cur, rel)
        except AssertionError as e:
            return None, 'exttuning %s: proof failed (%s) - nothing changed' % (rel, e)
        if new is None:
            return None, ('exttuning %s: 0 words; %s' % (rel, info['skip'])) if info['skip'] else None
        return new, 'exttuning %s: %d words (%s); %s' % (rel, len(changes), self._wlist(
            ['+0x%x %s -> %s' % (q, a.hex(), b.hex()) for k, q, a, b, sid in changes], 20), self.PROOF_NOTE)

    def s_thrallext(self, rel, xf, XD, cur):
        """thrall extension objects (object data type 0x3d) typed by their TU readers (tools/thrall_extension_fix.fix_drm,
        N4b 2026-11-07, docs Befund-N4b-Extensions-0711.md); only DRMs with such a section; an extension section the
        tool cannot pair / whose layout differs is reported NOT PAIRED (the check fails on it)"""
        import thrall_extension_fix as TE
        if not TE.interesting(DW.read(cur, 'le'), False): return None, None
        try:
            new, changes, info = TE.fix_drm(XD, cur)
        except AssertionError as e:
            return None, 'thrallext %s: proof failed (%s) - nothing changed' % (rel, e)
        odd = info['unpaired'] + info['layout']
        unj = sum(1 for r in info['rows'] if r[7] == 'UNJUDGED')
        tail = '%s%s' % ((', %d unjudged left alone' % unj) if unj else '',
                         ('; NOT PAIRED: %s' % ', '.join(odd)) if odd else '')
        if new is None:
            return None, ('thrallext %s: 0 words%s' % (rel, tail)) if tail else None
        cl = collections.Counter(c[5] for c in changes)
        return new, 'thrallext %s: %d words in %d extension section(s) (%s)%s; %s' % (
            rel, len(changes), len(info['exts']), self._wlist('%s %d' % kv for kv in sorted(cl.items())), tail,
            self.PROOF_NOTE)

    def s_thrallmove(self, rel, xf, XD, cur):
        """move records reached from thrall extension data (h+48 / r+08 + melee links), typed by the meleelink table
        (tools/thrall_extension_fix.fix_drm(move=True), D7 2026-11-30); a fitting target without the melee record
        anchor, a one-sided relocation or a word both tables claim is reported NOT PAIRED (the check fails on it)"""
        import thrall_extension_fix as TE
        if not TE.interesting(DW.read(cur, 'le'), False): return None, None
        try:
            new, changes, info = TE.fix_drm(XD, cur, move=True)
        except AssertionError as e:
            return None, 'thrallmove %s: proof failed (%s) - nothing changed' % (rel, e)
        odd = info['unpaired'] + info['layout']
        unj = sum(1 for r in info['rows'] if r[7] == 'UNJUDGED')
        tail = '%s%s' % ((', %d unjudged left alone' % unj) if unj else '',
                         ('; NOT PAIRED: %s' % ', '.join(odd)) if odd else '')
        if new is None:
            return None, ('thrallmove %s: 0 words%s' % (rel, tail)) if tail else None
        return new, 'thrallmove %s: %d words in %d move record(s) (%s)%s; %s' % (
            rel, len(changes), len(info['moves']), self._wlist(
                'DTP %d +0x%x %s %s -> %s' % (sid, q, key, a.hex(), b.hex()) for k, q, a, b, sid, key, what in changes),
            tail, self.PROOF_NOTE)

    def s_castmember(self, rel, xf, XD, cur):
        """member operand of `op7e <script T>; op13 / op14 / op15 X` = the offset of the same member in T's PC class
        chain (tools/script_cast_member_fix.py; base proof once per process, SystemExit when it fails; T2a 2026-12-01:
        room script 25417 +0x1b0 cast 25894 108 -> 120). A PC operand that is neither the Xbox nor the rule's offset
        is left and logged NOT PAIRED (the check fails on it). T2e 2026-12-01: every member path (own ops op0c .. op10,
        other-object ops op11 .. op15 after a cast / own member / op13 / op15), see the tool's docstring"""
        import script_cast_member_fix as CM
        ok, lines = CM.proven()
        if not ok:
            raise SystemExit('castmember: base proof FAILED - %s' % ' / '.join(lines[:3]))
        new, changes, unexpected = CM.fix_drm(XD, cur)
        tail = ''
        if unexpected: tail = '; NOT PAIRED (%d: %s)' % (len(unexpected), ', '.join(
            'script %d +0x%x type %d Xbox %d PC %d rule %d' % u for u in unexpected[:6]))
        if new is None: return None, ('castmember %s: 0 words%s' % (rel, tail)) if tail else None
        return encode(new, cur), 'castmember %s: %d words (%s)%s; %s' % (rel, len(changes), self._wlist(
            'script %d +0x%x type %d %d -> %d' % (c[0], c[1], c[2], c[4], c[5]) for c in changes), tail, lines[0])

    def s_markuppoly(self, rel, xf, XD, cur):
        """object markup poly lines: every word u32 = the Xbox word byte-reversed (tools/markup_poly_fix.fix_drm; base
        proof once per process, SystemExit when it fails; T2c 2026-12-01: dlc2_uo_gooconverter DTP 22645 +0x938). A
        PC word that is no byte order of the wanted word, or a section that cannot be paired, is left and logged NOT
        PAIRED (the check fails on it)"""
        import markup_poly_fix as MP
        ok, lines = MP.proven()
        if not ok:
            raise SystemExit('markuppoly: base proof FAILED - %s' % ' / '.join(lines[:3]))
        try:
            new, changes, others, notes = MP.fix_drm(XD, cur)
        except AssertionError as e:
            return None, 'markuppoly %s: proof failed (%s) - nothing changed' % (rel, e)
        tail = ''
        if others: tail += '; NOT PAIRED (other values %d: %s)' % (len(others), ', '.join(
            'DTP %d +0x%x %s/%s' % (c[0], c[1], c[3].hex(), c[4].hex()) for c in others[:6]))
        if notes: tail += '; %s' % ', '.join(notes[:6])
        if new is None: return None, ('markuppoly %s: 0 words%s' % (rel, tail)) if tail else None
        return new, 'markuppoly %s: %d words (%s)%s; %s' % (rel, len(changes), self._wlist(
            'DTP %d +0x%x %s %s -> %s' % (c[0], c[1], c[2], c[4].hex(), c[5].hex()) for c in changes), tail, lines[0])

    def s_halfswap(self, rel, xf, XD, cur):
        """rule VF: f32 words the PC holds as a u16 pair while the same Xbox value is a u32 in the same section = u32
        (tools/halfswap_value_fix.fix_drm; base proof once per process, SystemExit when it fails; T2f 2026-12-01)"""
        import halfswap_value_fix as HV
        ok, lines = HV.proven()
        if not ok:
            raise SystemExit('halfswap: base proof FAILED - %s' % ' / '.join(lines[:3]))
        try:
            new, changes = HV.fix_drm(XD, cur)
        except AssertionError as e:
            return None, 'halfswap %s: proof failed (%s) - nothing changed' % (rel, e)
        if new is None: return None, None
        return new, 'halfswap %s: %d words (%s); %s' % (rel, len(changes), self._wlist(
            'DTP %d +0x%x %s -> %s' % (c[0], c[1], c[3].hex(), c[4].hex()) for c in changes), lines[0])

    def s_meleelink(self, rel, xf, XD, cur):
        """melee attack records incl. those reached only through the follow-up link +0x1c8: typed byte order per field
        (tools/melee_link_record_fix.fix_drm, 2026-11-07, docs Befund-Melee-Kombo-Datenfix-0711.md); only DRMs with
        enemy data; SystemExit on an UNEXPECTED / AMBIGUOUS word"""
        import melee_link_record_fix as ML
        try:
            new, changes, info = ML.fix_drm(XD, cur, rel)
        except AssertionError as e:
            return None, 'meleelink %s: proof failed (%s) - nothing changed' % (rel, e)
        if info['skip'] == 'no enemy data': return None, None
        skipped = ['DTP %d %s' % (d['dtp'], d['skip']) for d in info['dtps'] if 'skip' in d]
        unj = sum(1 for r in info['rows'] if r[8] == 'UNJUDGED')
        tail = '%s%s' % ((', %d unjudged left alone' % unj) if unj else '', ('; %s' % ', '.join(skipped)) if skipped else '')
        if new is None:
            return None, ('meleelink %s: 0 words; %s' % (rel, info['skip'])) if info['skip'] else None
        return new, 'meleelink %s: %d words (%s)%s; %s' % (rel, len(changes), self._wlist(
            'DTP %d +0x%x %s -> %s' % (sid, q, a.hex(), b.hex()) for k, q, a, b, sid in changes), tail, self.PROOF_NOTE)

    def s_genintro(self, rel, xf, XD, cur):
        """pool generator intro data (header +0x00..+0x6f, spawn list): typed byte order per field proven on 22 retail
        pairs (tools/generator_intro_fix.fix_drm, 2026-11-07, docs Befund-Generator-Datenfix-0711.md); the Xbox object
        list = the pack of this DRM's Xbox source (process); a unit with generator-named intros the rule cannot pair
        is reported NOT PAIRED (the check fails on it); SystemExit on an UNEXPECTED word"""
        import generator_intro_fix as GI
        pack = self.xpack or os.environ.get('TRUDLC_PACK_FIRST') or 'pack10'
        try:
            new, changes, info = GI.fix_drm(XD, cur, rel, pack)
        except AssertionError as e:
            return None, 'genintro %s: proof failed (%s) - nothing changed' % (rel, e)
        if info['skip'] == 'no unit': return None, None
        if info['skip'] or info['mismatch']:
            if GI.has_generators(DW.read(cur, 'le')) is None: return None, None      # no generator-named intro at all
            return None, 'genintro %s: NOT PAIRED (%s, Xbox %s) - nothing changed' % (
                rel, info['skip'] or 'one side without the layout: intro %s' % info['mismatch'], pack)
        if new is None: return None, None
        unj = sum(1 for r in info['rows'] if r[9] == 'UNJUDGED')
        return new, 'genintro %s: %d words in %d of %d generator(s) (%s)%s; %s' % (
            rel, len(changes), len({c[6] for c in changes}), len(info['gens']), self._wlist(
                'intro %d %s %s -> %s' % (uid, key, a.hex(), b.hex()) for k, q, a, b, sid, key, uid in changes),
            (', %d unjudged left alone' % unj) if unj else '', self.PROOF_NOTE)

    def s_costumedtp(self, rel, xf, XD, cur):
        """dlc_costume_*.drm: model DTP u16 arrays (MESH16) and costume list counts (LISTCOUNT) from the Xbox bytes
        (tools/costume_dtp_fix.fix_drm, P4a 2026-11-07, docs Befund-P4a-Kostueme-0711.md); the Xbox source is the
        tool's own (costume_dtp_fix.XORDER)"""
        import costume_dtp_fix as CD
        # P4.4 K-2 (2026-11-14): LISTCOUNT on every DRM (20213 +0x10 in doppelganger_casual / lara_doppelganger),
        # MESH16 stays costume-only (costume_dtp_fix.LISTCOUNT_ALL)
        if not CD.is_costume(rel) and not CD.LISTCOUNT_ALL: return None, None
        try:
            new, changes, rep, src = CD.fix_drm(cur, rel)
        except AssertionError as e:
            return None, 'costumedtp %s: proof failed (%s) - nothing changed' % (rel, e)
        except SystemExit as e:
            if not CD.is_costume(rel): return None, None
            return None, 'costumedtp %s: NOT PAIRED (no Xbox source: %s) - nothing changed' % (rel, e)
        kept = [l for l in rep if 'kept' in l or 'not provable' in l]
        tail = ('; %d word(s) kept / not provable: %s' % (len(kept), self._wlist(kept, 3))) if kept else ''
        if new is None: return None, ('costumedtp %s: 0 words%s' % (rel, tail)) if kept else None
        cl = collections.Counter('%s DTP %d' % (c[5], c[4]) for c in changes)
        return new, 'costumedtp %s: %d words (%s; Xbox %s)%s; %s' % (
            rel, len(changes), ', '.join('%s %d' % kv for kv in sorted(cl.items())), src, tail, self.PROOF_NOTE)

    def s_dspkind(self, rel, xf, XD, cur):
        """SoundPlex DSP node kind u16 (type-12 record +4) of dlc_caverns_hall DTP 23469 +0x74 from the Xbox word
        (tools/soundplex_dsp_kind_fix.fix_drm, P4c 2026-11-07, docs Befund-P4c-Caverns-0711.md)"""
        import soundplex_dsp_kind_fix as DK
        try:
            new, changes, lines, src = DK.fix_drm(cur, rel)
        except AssertionError as e:
            return None, 'dspkind %s: proof failed (%s) - nothing changed' % (rel, e)
        except SystemExit as e:
            return None, 'dspkind %s: NOT PAIRED (no Xbox source: %s) - nothing changed' % (rel, e)
        if new is None:
            odd = [l.strip() for l in lines if 'skipped' in l or 'left' in l]
            return None, ('dspkind %s: 0 words; %s' % (rel, '; '.join(odd))) if odd else None
        return new, 'dspkind %s: %d words (%s; Xbox %s); %s' % (rel, len(changes), ', '.join(
            'DTP %d +0x%x %s -> %s' % (sid, q, a.hex(), b.hex()) for k, q, a, b, sid in changes), src, self.PROOF_NOTE)

    def s_playerblock(self, rel, xf, XD, cur):
        """player data block (player object DTP +0xc8, 0x1034 B, PC `[0xfad764]`): words in the byte order of the five
        base player pairs, READERS where they are ambiguous (tools/player_block_fix.fix_drm, K-5b 2026-11-10, docs
        Befund-Lock-Tuning-1011.md: doppelganger_casual DTP 20212 block +0x294 = LT lock time 0 -> no lock-on); only
        DRMs with such a block; ids / pointers are left alone"""
        import player_block_fix as PB
        if PB.words(DW.read(cur, 'le'), 'le') is None: return None, None
        try:
            new, changes, info = PB.fix_drm(XD, cur, rel, self.xpack)
        except AssertionError as e:
            return None, 'playerblock %s: proof failed (%s) - nothing changed' % (rel, e)
        if info['skip']: return None, 'playerblock %s: NOT PAIRED (%s) - nothing changed' % (rel, info['skip'])
        if new is None: return None, None
        return new, 'playerblock %s: %d words (%s); %s' % (rel, len(changes), self._wlist(
            'DTP %d +0x%x %s -> %s' % (sid, q, a.hex(), b.hex()) for k, q, a, b, sid in changes), self.PROOF_NOTE)

    def s_waveid(self, rel, xf, XD, cur):
        """SoundPlex Wave leaves (node type 2): data +0 wave id = ids(6, Xbox id) (the converter wrote ids(7, x) or kept
        the Xbox id), data +4 {u8 priority, u8, u16} = u8u8u16 of the Xbox word (tools/soundplex_wave_id_fix.fix_drm,
        Q4 2026-11-11, docs Befund-Doppelgaenger-Wellen-1111.md: doppelganger_casual 164 words in 11 group-78 DTPs,
        pipeline 1011 also DTP 22707 +4 x9). The base proof (750 pairs, 4718 leaves, 0 contradicting) runs once per
        process; a failed proof stops the step (SystemExit). UNEXPECTED leaves (old word no known form, target no wave
        of the DRM / base PC wave) are left and logged as NOT PAIRED, so the check fails on them."""
        import soundplex_wave_id_fix as WF
        ok, lines = WF.proven()
        if not ok:
            raise SystemExit('waveid: base proof FAILED - %s' % ' / '.join(lines[-3:]))
        try:
            new, changes, info = WF.fix_drm(XD, cur)
        except AssertionError as e:
            return None, 'waveid %s: proof failed (%s) - nothing changed' % (rel, e)
        odd = [r for r in info['rows'] if r[7].startswith('UNEXPECTED')]
        tail = ('; NOT PAIRED (UNEXPECTED leaves %d: %s)' % (len(odd), '; '.join(
            'DTP %d leaf +%#x +%d %s' % (r[1], r[2], r[3], r[7]) for r in odd[:6]))) if odd else ''
        if info['layout']: tail += '; layout differs (not planned): DTP %s' % info['layout'][:10]
        if info['mismatch']: tail += '; wave-section pairing != ids(6): %s' % info['mismatch'][:5]
        if new is None:
            return None, ('waveid %s: 0 words%s' % (rel, tail)) if tail else None
        cl = collections.Counter(c[5] for c in changes)
        return new, 'waveid %s: %d words (%s: %s)%s; %s' % (
            rel, len(changes), ', '.join('%s %d' % kv for kv in sorted(cl.items())), self._wlist(
                'DTP %d +0x%x %s -> %s' % (sid, q, a.hex(), b.hex()) for k, q, a, b, sid, c in changes), tail, self.PROOF_NOTE)

    def s_objfield(self, rel, xf, XD, cur):
        """object ids (u16) left as the Xbox id in typed record fields: unit default gear lists (level env +0x2b4) and
        the chunkdoll data D+8 (tools/object_id_field_fix.fix_drm, Q110 2026-11-12: DLC 2 gear list DTP 25270 Xbox 51
        g_pda = PC g_tanks -> 48). The base proof (1466 gear entries, 3 chunkdolls, 0 contradicting) runs once per
        process; a failed proof stops the step (SystemExit). UNEXPECTED / unmapped fields and fields that cannot be
        paired are logged as NOT PAIRED, so the check fails on them."""
        import object_id_field_fix as OF
        ok, lines = OF.proven()
        if not ok:
            raise SystemExit('objfield: base proof FAILED - %s' % ' / '.join(lines[-3:]))
        if not OF.fields(OF.Img(DW.read(cur, 'le'), 'le')): return None, None
        try:
            new, changes, info = OF.fix_drm(XD, cur, self.xpack)
        except AssertionError as e:
            return None, 'objfield %s: proof failed (%s) - nothing changed' % (rel, e)
        odd = [r for r in info['rows'] if r[7] in ('UNEXPECTED', 'unmapped')]
        tail = ('; NOT PAIRED (%s)' % '; '.join(['%s DTP %d +0x%x Xbox %d PC %d %s' % (
            r[0], r[3], r[2], r[4], r[5], r[7]) for r in odd[:6]] + info['miss'][:3])) if (odd or info['miss']) else ''
        if new is None:
            return None, ('objfield %s: 0 words%s' % (rel, tail)) if tail else None
        return new, 'objfield %s: %d words (%s)%s; %s' % (rel, len(changes), self._wlist(
            '%s DTP %d +0x%x %d -> %d' % (cl, sid, o, a, b) for k, o, a, b, sid, cl, w in changes), tail, self.PROOF_NOTE)

    # ---- typed families of the night 07./08.11. (steps since 2026-11-08, 17n): tools/typed_family_fix.fix_drm proves
    # the rule on the base pairs once per process (SystemExit when it fails), changes only words whose PC bytes are
    # another byte order of the Xbox word (others are counted as kept) and proves its write (AssertionError ->
    # nothing changed, logged as 'proof failed')
    def _typed(self, rule, rel, XD, cur):
        import typed_family_fix as TF
        try:
            new, changes, info = TF.fix_drm(rule, XD, cur, rel, self.xpack)
        except AssertionError as e:
            return None, '%s %s: proof failed (%s) - nothing changed' % (rule, rel, e)
        kept = info['kept']
        tail = '%s%s' % ((', %d kept (no byte order of the Xbox word)' % len(kept)) if kept else '',
                         ('; ' + '; '.join(info['notes'])) if info['notes'] else '')
        if new is None:
            return None, ('%s %s: 0 words%s' % (rule, rel, tail)) if (kept or any('skipped' in n for n in info['notes'])) else None
        cl = collections.Counter(c[5] for c in changes)
        return new, '%s %s: %d words (%s: %s)%s; %s' % (
            rule, rel, len(changes), ', '.join('%s %d' % kv for kv in sorted(cl.items())), self._wlist(
                '+0x%x %s -> %s' % (q, a.hex(), b.hex()) for k, q, a, b, sid, tag in changes), tail, self.PROOF_NOTE)

    def s_fadecard(self, rel, xf, XD, cur):
        """fade-record DTPs: header +0x44 and records {s16, s16, raw} (17h-B, typed_family_fix)"""
        return self._typed('fadecard', rel, XD, cur)

    def s_uberanim(self, rel, xf, XD, cur):
        """uber play-anim words (action kind 2 / 3 argument, transition +0x28) = u16 pair (17h-C, D13; typed_family_fix)"""
        return self._typed('uberanim', rel, XD, cur)

    def s_uberact(self, rel, xf, XD, cur):
        """uber action argument words with a firm base rule per (kind, word), e.g. kind 6 +4 raw (night 6 2911)"""
        return self._typed('uberact', rel, XD, cur)

    def s_plexswitch(self, rel, xf, XD, cur):
        """SoundPlex type-9 record +0 = s16 of the Xbox word (night 6 2911, typed_family_fix)"""
        return self._typed('plexswitch', rel, XD, cur)

    def s_fxrec(self, rel, xf, XD, cur):
        """FX particle records +0x18 / +0x38 with an Xbox word XX000000 raw (17j-b, typed_family_fix)"""
        return self._typed('fxrec', rel, XD, cur)

    def s_sgmesh(self, rel, xf, XD, cur):
        """streamgroup mesh-list DTPs all u32 (17j-b, typed_family_fix)"""
        return self._typed('sgmesh', rel, XD, cur)

    def s_introtyped(self, rel, xf, XD, cur):
        """unit DTP intro data: +0x7c u32, data blocks by (object, size) from base units, name strings raw (17j-b)"""
        return self._typed('introtyped', rel, XD, cur)

    def s_leveltwin(self, rel, xf, XD, cur):
        """Level section without a same-size base twin: the l7 twin's PC word where the Xbox words agree (17j-b)"""
        return self._typed('leveltwin', rel, XD, cur)

    def s_basecopy(self, rel, xf, XD, cur):
        """DTPs whose Xbox payload is the base Xbox DTP of the same id = the PC base copy, trailer kept (17j-b / 17l)"""
        return self._typed('basecopy', rel, XD, cur)

    def s_fxrecread(self, rel, xf, XD, cur):
        """0x17c particle records at the offsets objrec does not rule, by the reads of tru.exe 0x543f70 (17o / 18e)"""
        return self._typed('fxrecread', rel, XD, cur)

    # ---- Q5 (2026-11-11): the R4 / R5 data words of the played test trees
    def _q5_tool(self, name, mod, rel, XD, cur, fmt):
        """idpair / fxrelayout: the tool's base proof once per process (SystemExit when it fails), then its proven
        fix_drm (AssertionError -> nothing changed, logged as 'proof failed')"""
        ok, got = mod.proven()
        if not ok: raise SystemExit('%s: base proof FAILED - %s (expected %s)' % (name, got, mod.PROOF_EXPECT))
        try:
            new, changes, st = mod.fix_drm(XD, cur)
        except AssertionError as e:
            return None, '%s %s: proof failed (%s) - nothing changed' % (name, rel, e)
        if new is None: return None, None
        return new, '%s %s: %d %s (%s); %s' % (name, rel, len(changes), 'words' if name == 'idpair' else 'DTPs',
                                              self._wlist(fmt(c) for c in changes), self.PROOF_NOTE)

    def s_idpair(self, rel, xf, XD, cur):
        """thrall sound record ids (R1) = u32 PC id (tools/dlc_idpair_fix.py; 51i_ids)"""
        import dlc_idpair_fix as IP
        PD = DW.read(cur, 'le')
        return self._q5_tool('idpair', IP, rel, XD, cur, lambda c: 'DTP %d +0x%x %s -> %s' % (
            PD.sections[c[0]].id, c[1], c[2].hex(), c[3].hex()))

    def s_fxrelayout(self, rel, xf, XD, cur):
        """table-record DTPs re-laid to the PC stride 0x28 (tools/fxrec_relayout_fix.py; 51i_ids)"""
        import fxrec_relayout_fix as FR
        PD = DW.read(cur, 'le')
        return self._q5_tool('fxrelayout', FR, rel, XD, cur, lambda c: 'DTP %d +0x%x %d B' % (
            PD.sections[c[0]].id, c[1], len(c[3])))

    def s_lv90dtp(self, rel, xf, XD, cur):
        """[Level+0x90]+0x1c DTP every word s32 (17p / 17q, typed_family_fix)"""
        return self._typed('lv90dtp', rel, XD, cur)

    def s_odtwin(self, rel, xf, XD, cur):
        """thrall object data copies by the aligned base twin (17l align_twin, typed_family_fix)"""
        return self._typed('odtwin', rel, XD, cur)

    def s_fpkeys(self, rel, xf, XD, cur):
        """dtp_audit structure keys with >= typed_family_fix.FP_MIN (20 since P4.4 K-1) unanimous base samples"""
        return self._typed('fpkeys', rel, XD, cur)

    # ---- Q32 (2026-11-11): unit-DTP curve records
    def s_unitcurve(self, rel, xf, XD, cur):
        """unit-DTP curve records: the 64 u16 of every record = s16 (tools/unit_curve_fix.py, Q32 decision 7)"""
        import unit_curve_fix as UC
        ok, got = UC.proven()
        if not ok: raise SystemExit('unitcurve: base proof FAILED - %s (expected %s)' % (got, UC.PROOF_EXPECT))
        try:
            new, changes, info = UC.fix_drm(XD, cur)
        except AssertionError as e:
            return None, 'unitcurve %s: proof failed (%s) - nothing changed' % (rel, e)
        kept = info['kept']
        tail = '%s%s' % ((', %d kept (no byte order of the Xbox word)' % len(kept)) if kept else '',
                         ('; ' + '; '.join(info['notes'])) if info['notes'] else '')
        if new is None:
            return None, ('unitcurve %s: 0 words%s' % (rel, tail)) if (kept or info['notes']) else None
        return new, 'unitcurve %s: %d words (%s)%s; %s' % (rel, len(changes), self._wlist(
            '+0x%x %s -> %s' % (q, a.hex(), b.hex()) for k, q, a, b, sid in changes), tail, self.PROOF_NOTE)

    def s_seqrepeat(self, rel, xf, XD, cur):
        """SoundPlex Sequence nodes: data +0xc raw (tools/soundplex_sequence_fix.fix_drm, F5 2026-11-05, finding 49).
        Proof per DRM (in fix_drm): the decoded DRM differs only in the planned bytes, headers / relocations identical,
        re-plan 0 words - a failed proof leaves the DRM unchanged (the check gate then fails); a PC word that is no
        byte order of the Xbox word raises SystemExit (nothing is guessed)"""
        import soundplex_sequence_fix as SQ
        try:
            new, changes, info = SQ.fix_drm(XD, cur)
        except AssertionError as e:
            return None, 'seqrepeat %s: proof failed (%s) - nothing changed' % (rel, e)
        notes = []
        if info['layout']: notes.append('layout differs (not paired): DTP %s' % info['layout'])
        if info['unpaired']: notes.append('no PC section by position: DTP %s' % info['unpaired'])
        if new is None:
            return None, ('seqrepeat %s: 0 words; %s' % (rel, '; '.join(notes))) if notes else None
        return new, 'seqrepeat %s: %d words (%s); proof: only the planned bytes differ, headers + relocations ' \
                    'identical, re-check 0%s' % (rel, len(changes), ', '.join(
                        'DTP %d +0x%x %s -> %s' % (sid, q, a.hex(), b.hex()) for k, q, a, b, sid in changes),
                        ('; ' + '; '.join(notes)) if notes else '')

    def s_navraw(self, rel, xf, XD, cur):
        """NavPower NavGraph image of a unit (Level+0x60) = the Xbox bytes, the count word after resource 1 u32-swapped
        (tools/navgraph_raw_fix.fix_drm, 2026-11-05, docs Befund-Navmesh-Kombi-0511.md). The base proof
        (navgraph_raw_fix proof: 82 base pairs, 0 byte-order words) runs once per process; it failing stops the step
        (SystemExit). Proof per DRM (in fix_drm): only the planned bytes differ, headers / relocations identical,
        re-plan 0 words - a failed proof leaves the DRM unchanged; a PC word that is no byte order of the wanted word
        raises SystemExit; a unit whose image the rule cannot pair is left alone and reported (the gate fails on it)"""
        import navgraph_raw_fix as NR
        ok, lines = NR.proven()
        if not ok:
            raise SystemExit('navraw: base proof FAILED - %s' % ' / '.join(lines))
        try:
            new, changes, info = NR.fix_drm(XD, cur)
        except AssertionError as e:
            return None, 'navraw %s: proof failed (%s) - nothing changed' % (rel, e)
        if info['status'] not in ('ok', 'no image'):
            return None, 'navraw %s: NOT PAIRED (%s) - nothing changed' % (rel, info['status'])
        if new is None: return None, None
        cl = collections.Counter(r[3] for r in info['rows'])
        return new, 'navraw %s: %d words (%s) in the image (section %d, %d bytes, %d resource(s)); proof: only the ' \
                    'planned bytes differ, headers + relocations identical, re-check 0' % (
                        rel, len(changes), ', '.join('%s %d' % kv for kv in sorted(cl.items())), info['pi']['sec'],
                        info['pi']['len'], len(info['resources']))

    def s_vmliteral(self, rel, xf, XD, cur):
        """VM literals after opcode 2 (tools/vm_literal_fix.py, test 48l: one u32 whatever it holds)"""
        # the check of vm_literal_fix.check, but only byte-order errors are set: a literal whose PC value is no byte
        # order of the Xbox u32 was re-numbered on purpose (e.g. lara_doppelganger DTP 2242 = the PC base copy)
        import vm_literal_fix as VL
        PD = DW.read(cur, 'le')
        xs = {s.id: s for s in XD.sections if s.type == 7}
        n = 0; notes = []; kept = 0
        for ps in PD.sections:
            if ps.type != 7 or ps.id not in xs: continue
            x, p = bytes(xs[ps.id].data), bytearray(ps.data)
            if len(x) != len(p): continue
            if not any(struct.unpack_from('>I', x, o)[0] == VL.CALL for o in range(0, len(x) - 3, 4)): continue
            it = VL.rel(ps, 'le'); ch = False
            for o in range(0, len(x) - 7, 4):
                if struct.unpack_from('>I', x, o)[0] != VL.PUSH or struct.unpack_from('<I', p, o)[0] != VL.PUSH: continue
                q = o + 4
                if q in it: continue
                want = x[q:q + 4][::-1]; got = bytes(p[q:q + 4])
                if got == want: continue
                m = VL.mode(x[q:q + 4], got)
                if m == 'other': kept += 1; continue
                p[q:q + 4] = want; n += 1; ch = True
                notes.append('DTP %d +0x%x %s -> u32 0x%08x' % (ps.id, q, m, struct.unpack('<I', want)[0]))
            if ch: ps.data = bytes(p)
        if not n:
            return None, ('vmliteral %s: %d literals re-numbered on the PC (no byte order) kept' % (rel, kept)) if kept else None
        return encode(PD, cur), 'vmliteral %s: %d literals set (%s); %d re-numbered kept' % (rel, n, ', '.join(notes[:20]), kept)

    # ---- 2026-11-29 (workspace docs Befund-Pipeline-Fixes-2911.md): the repairs of 28./29.11. as steps
    def s_indirect(self, rel, xf, XD, cur):
        """SoundPlex Indirect node data +0 = PC id of the paired DTP of the same DRM (tools/soundplex_indirect_fix.py;
        base proof 129 508 words / 0 wrong once per process, SystemExit when it fails; Befund-Byte-Audit-2811.md
        check A: 320 words in 13 DRMs, pillar_of_doom 21176 +0xc0 1174 -> 3634)"""
        import soundplex_indirect_fix as IX
        ok, lines = IX.proven()
        if not ok:
            raise SystemExit('indirect: base proof FAILED - %s' % ' / '.join(lines[-3:]))
        try:
            new, changes, info = IX.fix_drm(XD, cur)
        except AssertionError as e:
            return None, 'indirect %s: proof failed (%s) - nothing changed' % (rel, e)
        if new is None: return None, None
        cl = collections.Counter(c[5] for c in changes)
        return new, 'indirect %s: %d words (%s: %s); %s' % (
            rel, len(changes), ', '.join('%s %d' % kv for kv in sorted(cl.items())), self._wlist(
                'DTP %d +0x%x %s -> %s' % (sid, o, a.hex(), b.hex()) for si, o, a, b, sid, form in changes), lines[0])

    def s_markup2(self, rel, xf, XD, cur):
        """markup2 item flag word +0x50 .. +0x53 = the Xbox bytes (tools/markup2_item_fix.py; base proof 1779 item
        pairs / 0 other once per process, SystemExit when it fails; Befund-Markup-Byte50-2811.md D3: dlc2_goo_room 18
        ledgegrab items u32-swapped). A unit whose items cannot be paired, or a word that is no byte order of the Xbox
        word, is left and logged NOT PAIRED (the check fails on it)"""
        import markup2_item_fix as MX
        ok, lines = MX.proven()
        if not ok:
            raise SystemExit('markup2: base proof FAILED - %s' % ' / '.join(lines[-3:]))
        try:
            new, changes, info = MX.fix_drm(XD, cur)
        except AssertionError as e:
            return None, 'markup2 %s: proof failed (%s) - nothing changed' % (rel, e)
        tail = ''
        if info['note']: tail = '; %s' % info['note']
        if info['unexpected']: tail += '; NOT PAIRED (UNEXPECTED words %d: %s)' % (len(info['unexpected']), ', '.join(
            'item %d %s/%s' % (r[0], r[3].hex(), r[4].hex()) for r in info['unexpected'][:6]))
        if new is None: return None, ('markup2 %s: 0 words%s' % (rel, tail)) if tail else None
        return new, 'markup2 %s: %d words (%s)%s; %s' % (rel, len(changes), self._wlist(
            'item %d DTP %d +0x%x %s -> %s' % (k, sid, o, a.hex(), b.hex()) for k, si, o, a, b, sid in changes), tail, lines[0])

    def s_uberorder(self, rel, xf, XD, cur):
        """uber record byte order R1 - R6 (tools/uber_record_order_fix.fix_drm; --selftest on the base uber DTPs once
        per process: 0 words, SystemExit otherwise; Befund-Reparatur-2811.md: dragon slider 10, raft bridge 1, machine
        column 4 words)"""
        import uber_record_order_fix as UO
        ok, lines = UO.proven()
        if not ok:
            raise SystemExit('uberorder: base selftest FAILED - %s' % ' / '.join(lines[-3:]))
        try:
            new, hits = UO.fix_drm(XD, cur)
        except AssertionError as e:
            return None, 'uberorder %s: proof failed (%s) - nothing changed' % (rel, e)
        if new is None: return None, None
        cl = collections.Counter(h[2] for h in hits)
        return new, 'uberorder %s: %d words (%s: %s); %s' % (
            rel, len(hits), ', '.join('%s %d' % kv for kv in sorted(cl.items())), self._wlist(
                'DTP %d +0x%x %s %s -> %s' % (sid, o, rule, a.hex(), b.hex()) for sid, o, rule, a, b in hits), lines[-1])

    # ---- 2026-11-29 (D5, workspace docs Befund-Werkzeuge-D5-D9-2911.md): unit light records
    def s_unitrec(self, rel, xf, XD, cur):
        """unit light records (Level +0x74 -> unit DTP {+0 count, +4 list, +8 records of 0xe0 B}): the byte fields
        +0x50 .. +0xb4 / +0xd4 = the Xbox bytes, the colour word +0x50 also when the converter changed its value
        (tools/unit_light_fix.py; field widths from tools/reader_width.py 0x5c6530; base proof 573 records / 0 byte
        order once per process, SystemExit when it fails; Audit 2811 / 2911: 82 + 96 words in 11 DLC units). A unit
        whose records cannot be paired, or another non-colour value, is left and logged NOT PAIRED (the check fails)"""
        import unit_light_fix as UL
        ok, lines = UL.proven()
        if not ok:
            raise SystemExit('unitrec: base proof FAILED - %s' % ' / '.join(lines[:3]))
        try:
            new, changes, info = UL.fix_drm(XD, cur)
        except AssertionError as e:
            return None, 'unitrec %s: proof failed (%s) - nothing changed' % (rel, e)
        tail = ''
        if info['note']: tail = '; %s' % info['note']
        if info['unexpected']: tail += '; NOT PAIRED (other values %d: %s)' % (len(info['unexpected']), ', '.join(
            'record %d +0x%x %s/%s' % (r[0], r[3], r[4].hex(), r[5].hex()) for r in info['unexpected'][:6]))
        if new is None: return None, ('unitrec %s: 0 words%s' % (rel, tail)) if tail else None
        cl = collections.Counter('+0x%x' % c[3] for c in changes)
        return new, 'unitrec %s: %d words (%s)%s; %s' % (rel, len(changes), ', '.join(
            '%s %d' % kv for kv in sorted(cl.items())), tail, lines[0])

    # ---- 2026-11-30 (D2, workspace docs Befund-D2-Regeln-3011.md): script word rules
    def _d2_proven(self, name):
        import script_symbol_rules as SR
        ok, lines = SR.proven()
        if not ok:
            raise SystemExit('%s: base proof FAILED - %s' % (name, ' / '.join(lines[-3:])))
        return SR, lines

    def s_symplace(self, rel, xf, XD, cur):
        """Symbol halves of converted DLC scripts still holding a B138 calibration placeholder whose PC Symbol the base
        pairs prove (tools/script_symbol_rules.py rule 1; docs/data/symbol_placeholder_evidence.json: Xbox 2047 / 2048
        = PC 2108 / 2109; 12 DLC 1 level copies of generalbank script 72 +0x6a40 / +0x6a5c). A half of such a Symbol
        with another value is left and logged NOT PAIRED (the check fails on it)"""
        SR, lines = self._d2_proven('symplace')
        new, changes, unexpected = SR.fix_symplace(XD, cur)
        tail = ''
        if unexpected: tail = '; NOT PAIRED (other values %d: %s)' % (len(unexpected), ', '.join(
            'script %d +0x%x h%d Xbox %d PC %d' % r for r in unexpected[:6]))
        if new is None: return None, ('symplace %s: 0 words%s' % (rel, tail)) if tail else None
        words = len({(sid, o) for sid, o, *_ in changes})
        return encode(new, cur), 'symplace %s: %d words (%d halves: %s)%s; %s' % (rel, words, len(changes), self._wlist(
            'script %d +0x%x h%d %d -> %d' % c for c in changes), tail, lines[0])

    def s_uireauth(self, rel, xf, XD, cur):
        """UI init words of a DLC script whose Xbox data is a copy of a base script (same name, same size), kept by
        the DLC, re-authored on the PC base: the PC base value (tools/ui_init_fix.py reauth_*, D2 rule 2; text id and id
        leaves never; uitext ut 301 [0, 112] generalbank 72 +0x3774 Xbox 1 -> PC 2 in the 12 DLC 1 level copies)"""
        import ui_init_fix as UF
        new, changes, note = UF.reauth_fix(rel, cur)
        if note: return None, 'uireauth %s: proof failed (%s) - nothing changed' % (rel, note)
        if new is None: return None, None
        return encode(new, cur), 'uireauth %s: %d words (%s)' % (rel, len(changes), self._wlist(
            'script %d +0x%x %s -> %s' % (sid, o, a.hex(), b.hex()) for sid, o, a, b in changes))

    def s_gbsym(self, rel, xf, XD, cur):
        """generalbank.drm only: Symbol halves of the ported title-update scripts (script_symbol_rules.GB_PORTS) whose
        PC value names ANOTHER Xbox Symbol -> DlcIds.sym of their Xbox Symbol (D2 rule 3; script 6 +0xb414 3181 ->
        42932)"""
        if os.path.basename(rel).lower() != 'generalbank.drm': return None, None
        SR, lines = self._d2_proven('gbsym')
        new, plan, st = SR.fix_gb(cur)
        if new is None: return None, None
        return encode(new, cur), 'gbsym %s: %d words (%s); %s' % (rel, len({(p[1], p[2]) for p in plan}), self._wlist(
            'script %d +0x%x h%d Xbox %d %d -> %d' % p[1:] for p in plan), lines[-1])

    # ---- 2026-12-11 (DFX1, workspace docs Befund-DFX1-1112.md): upstream rules taken over
    def s_uidebug(self, rel, xf, XD, cur):
        """uidebugtext init words (tools/uidebugtext_fix.py plan): the words planned `fix` (PC word = a converter fault
        form of the Xbox word) are set to the PC layout; UNEXPECTED / LAYOUT are only logged, never written. DFX2: g_pda
        (UIDEBUG_SKIP) is left to tools/gpda_port.py, and words of inline u16 arrays (Symbol paths) are kept"""
        if os.path.basename(rel).lower() in UIDEBUG_SKIP: return None, None
        import uidebugtext_fix as UD
        PD = DW.read(cur, 'le')
        info = UD.plan(XD, PD)
        todo, kept = self._uidebug_unpath(XD, UD, UD.todo_rows(info))
        stop = UD.stop_rows(info)
        tail = ''
        if stop or info['layout']: tail = '; kept: %d UNEXPECTED (%s), %d layout' % (len(stop), ', '.join(
            'script %d +0x%x' % (r[1], r[2]) for r in stop[:4]), len(info['layout']))
        if kept: tail += '; kept: %d u16 array word(s) (%s)' % (len(kept), ', '.join(
            'script %d +0x%x' % (r[1], r[2]) for r in kept[:4]))
        if not todo: return None, ('uidebug %s: 0 words%s' % (rel, tail)) if tail else None
        secs = {}
        for k, sid, o, xw, pw, want, _ in todo:
            b = secs.setdefault(k, bytearray(PD.sections[k].data)); b[o:o + 4] = want
        for k, b in secs.items(): PD.sections[k].data = bytes(b)
        new = encode(PD, cur)
        left = self._uidebug_unpath(XD, UD, UD.todo_rows(UD.plan(XD, DW.read(new, 'le'))))[0]
        return new, 'uidebug %s: %d words (%s)%s; re-plan %d' % (rel, len(todo), self._wlist(
            'script %d +0x%x %s -> %s' % (r[1], r[2], r[4].hex(), r[5].hex()) for r in todo), tail, len(left))

    @staticmethod
    def _uidebug_unpath(XD, UD, rows):
        """DFX2: split the uidebug `fix` rows into (to write, kept): a word that is the count or a data word of an
        inline u16 array of the Xbox script section (tools/script_u16array_check.arrays: {u32 n, internal pointer to
        the next word, u16[n]}) is a Symbol path that tru.exe resolves by name - never a u32 / float / colour"""
        from script_u16array_check import arrays
        xs = UD.scripts(XD, 'be')
        inside = {}
        for sid in {r[1] for r in rows}:
            x = xs[sid][1]
            inside[sid] = set()
            for co, n, t, words in arrays(x.data, x.rel):
                inside[sid].add(co)
                inside[sid].update(t + 4 * k for k in range(words))
        keep = [r for r in rows if r[2] in inside[r[1]]]
        return [r for r in rows if r[2] not in inside[r[1]]], keep

    def s_unitintro(self, rel, xf, XD, cur):
        """UnderWaterRay ids / intro +0x70 of unit DRMs (tools/unit_intro_id_fix.py fix_drm, all rules); base proof once
        per process (PC base pairs), SystemExit when it fails; a refused DRM is logged NOT PAIRED"""
        import unit_intro_id_fix as UI
        if not getattr(self, '_ui_proven', False):
            if not UI.require_proof(UI.RULES): raise SystemExit('unitintro: base proof FAILED (unit_intro_id_fix.py proof)')
            self._ui_proven = True
        if not UI.is_unit(DW.read(cur, 'le')): return None, None
        try:
            new, changes, info = UI.fix_drm(UI.RULES, XD, cur)
        except (ValueError, AssertionError) as e:
            return None, 'unitintro %s: NOT PAIRED (%s) - nothing changed' % (rel, e)
        if new is None: return None, None
        return new, 'unitintro %s: %d words (%s)' % (rel, len(changes), self._wlist(
            '%s DTP %d +0x%x %s -> %s' % (c[0], c[5], c[2], c[3].hex(), c[4].hex()) for c in changes))

    def s_jumpflags(self, rel, xf, XD, cur):
        """jump record flag word +0x2c of a DLC player block = the Xbox word as u32 (tools/jump_flags_fix.py plan_pair)"""
        import jump_flags_fix as JF
        PD = DW.read(cur, 'le')
        if JF.jump_records(PD, 'le') is None: return None, None
        plan = JF.plan_pair(XD, PD, collections.Counter())
        if not plan: return None, None
        for si, off, old, new_, jid in plan:
            d = bytearray(PD.sections[si].data); d[off:off + 4] = new_; PD.sections[si].data = bytes(d)
        new = encode(PD, cur)
        return new, 'jumpflags %s: %d words (%s)' % (rel, len(plan), self._wlist(
            'DTP %d jump %d +0x%x %s -> %s' % (PD.sections[si].id, jid, off, old.hex(), n.hex()) for si, off, old, n, jid in plan))

    def process(self, rel, path, steps, log, st):
        from convert_dlc import raw_dlc
        from drm import cdrm_decode
        raw, pk = raw_dlc(rel.replace('/', '\\'))
        if raw is None: raw, pk = raw_dlc(os.path.basename(rel))
        if raw is None:
            # generalbank.drm (D2 rule 3): no DLC Xbox original, the step reads the TU generalbank itself
            gb = [s for s in steps if s in GB_STEPS] if os.path.basename(rel).lower() == 'generalbank.drm' else []
            if not gb: return None
            cur = open(path, 'rb').read(); orig = cur
            for name in gb:
                new, line = getattr(self, 's_' + name)(rel, None, None, cur)
                if line: log.append(line)
                if new is not None: cur = new; st[name] += 1
            return cur if cur != orig else None
        # pack label of the Xbox source ('.../pack11.000' -> 'pack11'; genintro reads that pack's object list)
        self.xpack = os.path.basename(pk.replace('\\', '/')).split('.')[0]
        xraw = cdrm_decode(raw, 'be'); XD = DW.read(xraw, 'be')
        xf = os.path.join(self.tmp, 'x_' + os.path.basename(rel)); open(xf, 'wb').write(xraw)
        cur = open(path, 'rb').read(); orig = cur
        for name in steps:
            new, line = getattr(self, 's_' + name)(rel, xf, XD, cur)
            if line: log.append(line)
            if new is not None:
                cur = new; st[name] += 1
        return cur if cur != orig else None


def run_tree(srcs, out, steps, names=None, objlist=None, write_in_place=False):
    """srcs: folders (later wins); changed DRMs are written to out. Returns (files, log)."""
    import dtp_audit as DA
    tmpdir = os.path.join(W, 'statechart'); os.makedirs(tmpdir, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix='struct_', dir=tmpdir)
    st = collections.Counter(); files, log = [], []
    try:
        if 'twins' in steps:
            files, log = run_twins(srcs, out, names, tmp)
            steps = [s for s in steps if s != 'twins']
            srcs = list(srcs) + [out]          # the following steps read the twins output
        S = Steps(tmp, objlist)
        for rel, path in sorted(DA.overlay([os.path.abspath(s) for s in srcs], names).items()):
            if steps == ['fadeslots'] and os.path.basename(rel).lower() not in FADE_OBJECTS: continue
            if not steps: break
            new = S.process(rel, path, steps, log, st)
            if new is not None:
                q = os.path.join(out, rel); os.makedirs(os.path.dirname(q), exist_ok=True); open(q, 'wb').write(new)
                DW.read(open(q, 'rb').read(), 'le')
                if rel not in files: files.append(rel)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    log.append('total %s' % dict(st))
    return files, log


def run_twins(srcs, out, names, tmp):
    """step 'twins': tools/dlc_structure_audit.py check --out over TWIN_FILES (one base-corpus pass for all of them):
    words of every same-size section whose PC bytes the base twins prove (leave-one-DRM-out precision >= 99.9 % per
    family / level, every 5th base DRM) and the converter wrote in another byte order; re-authored values stay"""
    import dtp_audit as DA, dlc_structure_audit as AU
    from convert_dlc import raw_dlc
    from drm import cdrm_decode
    files, log, argv = [], [], ['check']
    todo = sorted((rel, p) for rel, p in DA.overlay([os.path.abspath(s) for s in srcs], names).items()
                  if os.path.basename(rel).lower() in TWIN_FILES)
    for rel, path in todo:
        raw, _ = raw_dlc(rel.replace('/', '\\'))
        if raw is None: raw, _ = raw_dlc(os.path.basename(rel))
        if raw is None: continue
        xf = os.path.join(tmp, 'twx_' + os.path.basename(rel)); open(xf, 'wb').write(cdrm_decode(raw, 'be'))
        argv += [xf, path]
    if len(argv) == 1: return files, ['twins: none of %s in the tree' % (TWIN_FILES,)]
    od = os.path.join(tmp, 'twins_out'); rep = os.path.join(tmp, 'twins_report.txt')
    _, txt = quiet(AU.main, argv + ['--out', od, '--report', rep, '--list', '20'])
    log += [l for l in open(rep, encoding='utf-8').read().splitlines() if l.strip()]
    for rel, path in todo:
        p = os.path.join(od, os.path.basename(rel))
        if not os.path.exists(p): continue
        new = open(p, 'rb').read()
        if DW.read(new, 'le').write('le') == DW.read(open(path, 'rb').read(), 'le').write('le'): continue
        q = os.path.join(out, rel); os.makedirs(os.path.dirname(q), exist_ok=True); open(q, 'wb').write(new)
        files.append(rel)
    return files, log


CHECK_STEPS = ('objtex', 'objrec', 'objid') + DATAFIX_STEPS + TYPED_STEPS + Q5_STEPS + Q32_STEPS + ('seqrepeat', 'navraw') + REPAIR29_STEPS   # REPAIR29_STEPS since 2026-11-29; steps with a check mode (no tool run, no shared corpus pass); Q5_STEPS since 2026-11-11
CHECK_STEPS = CHECK_STEPS + D5_STEPS   # unitrec in the default gate since 2026-11-29 (D5)
CHECK_STEPS = CHECK_STEPS + D2_STEPS   # symplace / uireauth / gbsym in the default gate since 2026-11-30 (D2)
CHECK_STEPS = CHECK_STEPS + D7_STEPS   # thrallmove in the default gate since 2026-11-30 (D7)
CHECK_STEPS = CHECK_STEPS + T2A_STEPS  # castmember in the default gate since 2026-12-01 (T2a)
CHECK_STEPS = CHECK_STEPS + T2C_STEPS  # markuppoly in the default gate since 2026-12-01 (T2c)
CHECK_STEPS = CHECK_STEPS + T2F_STEPS  # halfswap in the default gate since 2026-12-01 (T2f)
CHECK_STEPS = CHECK_STEPS + DFX1_STEPS # uidebug / unitintro / jumpflags in the default gate since 2026-12-11 (DFX1)
CHECK_ALLOWED = CHECK_STEPS   # Q32_STEPS in the default gate since 2026-11-11 (Q32 follow-up); pipeline_check_1111b
                              # was built before unitcurve: check it with --skip unitcurve (or rebuild it)
                              # navraw in the default gate since 2026-11-06 (step of dlc_fixes_build.STRUCT_STEPS); the
                              # 2026-11-07 data fixes (DATAFIX_STEPS) since 2026-11-08, the typed families (TYPED_STEPS,
                              # 17n) since 2026-11-08


def run_check(tree, steps, names=None, report=None):
    """check mode (2026-11-04, agent N11): run the steps on every DRM of TREE in memory, write nothing; exit code 1 when
    any DRM would change (a fix left out), 0 otherwise. Report: JSON {step: {files, lines}}."""
    import dtp_audit as DA, json
    tmpdir = os.path.join(W, 'statechart'); os.makedirs(tmpdir, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix='structchk_', dir=tmpdir)
    rep = {s: {'files': [], 'lines': []} for s in steps}; n = 0; nox = []
    from convert_dlc import raw_dlc
    try:
        S = Steps(tmp, None)
        # TREE may be 'A,B' (an overlay, the later folder wins: e.g. a pipeline tree plus a fix tree on top)
        for rel, path in sorted(DA.overlay([os.path.abspath(t) for t in tree.split(',')], names).items()):
            n += 1
            if 'objtex' in steps and rel.lower().endswith('.drm'):
                # pack-independent structural check (agent F25 2026-11-05): the Xbox comparison above skips a DTP whose
                # Xbox copy has another layout - e.g. the DLC 2 (pack11) dlc_fx_cine_thrall_death checked against the
                # pack10 copy ("u16 group count +0x64 Xbox 4 PC 7", 0 words, check ok) - so a raw group count
                # (0x04000000, crash tru+0x12b4a0 in DLC 1 dlc_dungeon) passed; objdata_texlist_check walks the groups
                # of the PC file alone and fails on a count > 64 / byte-swapped / past the DTP end
                import objdata_texlist_check as TLC
                buf = io.StringIO()
                with contextlib.redirect_stdout(buf):
                    _, nbad_tl = TLC.check_drm(path, 64, False)
                if nbad_tl:
                    rep['objtex']['files'].append(rel)
                    rep['objtex']['lines'] += ['objtex %s: structural (pack independent): %s' % (
                        rel, ' | '.join(x.strip() for x in buf.getvalue().splitlines()))]
            if raw_dlc(rel.replace('/', '\\'))[0] is None and raw_dlc(os.path.basename(rel))[0] is None:
                if not (os.path.basename(rel).lower() == 'generalbank.drm' and any(s in GB_STEPS for s in steps)):
                    nox.append(rel); continue
            for s in steps:
                log = []
                if S.process(rel, path, [s], log, collections.Counter()) is not None and rel not in rep[s]['files']:
                    rep[s]['files'].append(rel)
                # navraw: a unit the rule cannot pair or whose proof failed is not "ok" either (nothing is assumed);
                # the same for the data fix steps (2026-11-08)
                if (s == 'navraw' or s in DATAFIX_STEPS or s in TYPED_STEPS or s in Q5_STEPS or s in Q32_STEPS or s in REPAIR29_STEPS) and any('NOT PAIRED' in l or 'proof failed' in l for l in log) \
                        and rel not in rep[s]['files']:
                    rep[s]['files'].append(rel)
                if (s in D5_STEPS or s in D2_STEPS or s in D7_STEPS or s in T2A_STEPS or s in T2C_STEPS or s in T2F_STEPS) and any('NOT PAIRED' in l or 'proof failed' in l for l in log) \
                        and rel not in rep[s]['files']:
                    rep[s]['files'].append(rel)
                rep[s]['lines'] += log
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    bad = sum(len(v['files']) for v in rep.values())
    print('check %s: %d DRMs, %d without an Xbox original (not checked)%s' % (
        tree, n, len(nox), (': ' + ', '.join(nox[:10])) if nox else ''))
    import re
    for s in steps:
        rep[s]['words'] = sum(int(m.group(1)) for m in (re.match(r'%s \S+: (\d+) words' % s, l) for l in rep[s]['lines']) if m)
        print('check %-7s %d of %d DRMs would change, %d words%s' % (s, len(rep[s]['files']), n, rep[s]['words'],
                                                          (': ' + ', '.join(rep[s]['files'][:20])) if rep[s]['files'] else ''))
        for l in rep[s]['lines'][:200]: print('   ', l[:400])
    print('check: %s' % ('FAIL - %d file/step pair(s) still to fix' % bad if bad else 'ok (%d DRMs, steps %s)' % (n, ','.join(steps))))
    if report:
        os.makedirs(os.path.dirname(os.path.abspath(report)), exist_ok=True)
        json.dump(dict(tree=tree, drms=n, no_xbox_original=nox, steps=list(steps), result='fail' if bad else 'ok', per_step=rep),
                  open(report, 'w', encoding='utf-8'), indent=1)
    return 1 if bad else 0


def main(argv):
    names = None; steps = None
    if '--names' in argv: k = argv.index('--names'); names = set(argv[k + 1].split(',')); del argv[k:k + 2]
    if '--steps' in argv: k = argv.index('--steps'); steps = argv[k + 1].split(','); del argv[k:k + 2]
    if '--pack' in argv: k = argv.index('--pack'); os.environ['TRUDLC_PACK_FIRST'] = argv[k + 1]; del argv[k:k + 2]
    if argv and argv[0] == 'check':
        rep = None
        if '--report' in argv: k = argv.index('--report'); rep = argv[k + 1]; del argv[k:k + 2]
        skip = []
        if '--skip' in argv: k = argv.index('--skip'); skip = argv[k + 1].split(','); del argv[k:k + 2]
        steps = [s for s in (steps or list(CHECK_STEPS)) if s not in skip]
        if len(argv) != 2 or not steps or any(s not in CHECK_ALLOWED for s in steps + skip): raise SystemExit(__doc__)
        sys.exit(run_check(argv[1], [s for s in ALL if s in steps], names, rep))
    if len(argv) != 2 or not steps or any(s not in ALL for s in steps): raise SystemExit(__doc__)
    ol = os.path.join(argv[0], 'tr8', 'pc-w', 'objectlist.txt')
    files, log = run_tree([argv[0]], argv[1], [s for s in ALL if s in steps], names, ol if os.path.exists(ol) else None)
    for l in log: print(l)
    print('written %d files to %s: %s' % (len(files), argv[1], ', '.join(files)))


if __name__ == '__main__':
    main(sys.argv[1:])
