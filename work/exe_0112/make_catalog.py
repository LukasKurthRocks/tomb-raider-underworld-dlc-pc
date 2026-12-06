"""exe_0112: build docs/data/exe_patches.json from the exe comparison (Steamless output vs the upstream B270 exe) plus
the title-update / own patch sites whose bytes live in the existing proposal tools.

Every byte that differs between the Steamless output and the upstream B270 exe is assigned to exactly one catalogue
entry through the address ranges below (the upstream exe chain stages, work/ws/exe_chain/CATENA.md in origin/main);
a byte outside every range, or inside two, stops the script. Sites = the changed bytes of one entry, ranges closer
than 8 bytes merged. Original bytes are kept as hex up to 64 bytes (else md5), patched bytes up to 256 (else md5, then
`build` takes them from the upstream exe).

Usage (from the repository root):
  ../bin/pyt -t 300 work/exe_0112/make_catalog.py STEAMLESS_EXE B270_EXE --out docs/data/exe_patches.json
         [--md OUT.md]   (markdown catalogue table, for docs/EXE_PATCHES.md)
Exit 0 = every changed byte assigned, no overlapping sites except declared alternatives; 1 otherwise.
"""
import argparse
import hashlib
import importlib.util
import json
import os
import re
import struct
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO, 'tools'))
import exe_patches as X  # noqa: E402

NEW_LO, NEW_HI = 0x1236000, 0x1243000      # the four sections upstream added (.tuload .tuext .tufx .tufin)
MD5 = {'steam': 'b36da327a320eab8b5c8464b27685840', 'steamless': '56d1ce2dffa62f16354063da2df44d5a',
       'build_exe_sh': 'f47814ff116a4a33842bdb846bf97982', 'b138': '5560abacbc6968cdc17871c3ec8ca21c',
       'b270': '2b7ee74c37394be208195efd0952cd5f', 'b274': 'eee91f786b7d198a51de2b2d7c7cddab',
       # measured with exe_patches.py build (2026-12-01), reproducible from the Steamless output (+ the B270 exe)
       'ours': '6f795ed40271b3d91a45e654486b3de8', 'ours_b138_0112': '2ce1444f1a2bded1b6a7ac5ced9b3e1e',
       'ours_b138': 'a077a515b3d674faab281e8651a0d065'}   # 2026-12-01 T2d: + ours.tu6fe790

# Needed for: where a missing patch shows (base game = also without DLC; DLC 1 / DLC 2 / DLCs = the DLC does not work
# or not as on the Xbox; tool = guard / diagnostics; unknown = no evidence). Every value names its evidence; ELIM =
# the elimination rule in docs/EXE_PATCHES.md ("Needed for"): an upstream crash guard added after B138, while upstream
# converted DLC 2 (B139-B269) - the base game runs on the retail exe and DLC 1 was played start to end on B132, whose
# exe is chain stage `reticle` (= B138), so neither needs it.
ELIM = 'ELIM: upstream guard added in %s during the DLC 2 work; base game = retail exe, DLC 1 played to the end on B132 without it'
TYPES2223 = 'markup types 22 / 23 = DLC 2 rock veins (TU-new types; the TU changes no base-game data, Knowledge 13)'
NEEDED_FOR = {
    'up.laa': ('unknown', 'no record why upstream set the flag (no crash or memory figure in CHANGELOG / ENGINE)'),
    'up.fmodinit': ('base game', 'boot crash before any DLC content (FMOD System::init fails, AV 0x7b92fb); upstream '
                                 'B138 CHANGELOG "Rare crash right at game start"'),
    'up.lighttex': ('unknown', 'AV 0x5076fa seen in PC dumps (2 of 36 lights); level / data of the light not recorded '
                               '(ENGINE 16)'),
    'up.soundplex': ('DLC 1', 'AV 0x592218 in the upstream user test of B89 (2026-10-17), a DLC 1 build (DLC 2 '
                              'converted from B139); the file of the null node is not named (tools/soundplex_guard.py)'),
    'up.reticle': ('unknown', 'B117 guard; what triggered it is not recorded (Befund-Kit-Unabhaengigkeit-1011 section 3)'),
    'up.nullret': ('DLC 2', ELIM % 'B139-B157'),
    'up.dlc2data': ('DLC 2', 'natives 0x46..0x49 of the native class `dlc2data`, upstream B157 (DLC 2 work)'),
    'up.sections': ('DLC 2', 'carries the code of the DLC 2 TU entries (every entry with requires up.sections)'),
    'up.tuload': ('DLC 2', 'player object 857 doppelganger_casual = the DLC 2 player (ENGINE 19, Knowledge 2.3)'),
    'up.s1.tables': ('DLC 2', 'doppelganger condition / action / state tables = the DLC 2 player (Knowledge 2.3)'),
    'up.s2.frame': ('DLC 2', 'shadow power module = DLC 2 (Knowledge 4)'),
    'up.s2.pred': ('DLC 2', 'shadow meter predicates 1046 / 1047 = DLC 2 shadow power (Knowledge 4)'),
    'up.s4.tm10': ('DLC 2', 'upstream CHANGELOG B269: TU code "needed by DLC2 (wall-run, attacks)"; TruShadowCombat '
                            'ports the same list for the DLC 2 combat'),
    'up.s4.slot7': ('DLC 2', 'upstream CHANGELOG B269 "attacks"; TruShadowCombat maps TU slot 6 for the DLC 2 combat'),
    'up.k13a': ('DLC 2', 'same logic as ours.k13a: live 2026-11-30 DLC 2 ledges 2517 / 2527 -> vein 2569'),
    'up.k13b': ('DLC 2', TYPES2223),
    'up.s6.markup': ('DLC 2', TYPES2223),
    'up.s7.wallrun': ('DLC 2', 'wall run on veins (Knowledge 3 "Wall run (DLC 2)"); upstream CHANGELOG B269 "wall-run"'),
    'up.s8.nullkey': ('DLC 2', ELIM % 'B159'),
    'up.fmodempty': ('base game', 'boot crash before any DLC content (empty FMOD list, AV 0x7c4984); B269 still lists '
                                  '"Rare FMOD crash at start-up"'),
    'up.cs': ('DLC 2', ELIM % 'B225' + '; DLC 2 pack11 ships its own camerashakes.drm (+ shake 26087, ENGINE 22)'),
    'up.s8n': ('DLC 2', ELIM % 'B234'),
    'up.log': ('tool', 'diagnostics: animation / chart condition logger'),
    'up.btnmap': ('DLC 2', 'K8: TU buttons 141..147 of the DLC 2 chart attacks and shadow power (DATA_FIXES K8)'),
    'up.logf': ('tool', 'diagnostics: wall probe logger'),
    'up.att608': ('DLC 2', 'action 608 attaches to a type 22 vein; live 2026-11-19 dlc2_goo_room (ENGINE 14 N10)'),
    'up.g0': ('DLC 2', ELIM % 'B236'),
    'up.fx.cm': ('DLC 2', 'K11 doppelganger mode only (Knowledge 3: no adrenaline in the DLC 2 doppelganger mode)'),
    'up.fx.null': ('DLC 2', ELIM % 'B236'),
    'up.fx2': ('DLC 2', ELIM % 'B236'),
    'up.keep': ('DLC 2', 'K12: object 857 (DLC 2 player) must be in the keep list, else camera crash 0x5ff851 (ENGINE 20.1)'),
    'up.gp7': ('DLC 2', 'shadow sounds / shadow meter HUD (Knowledge 4)'),
    'up.dmg': ('DLC 2', 'K14: DLC 2 damage types 17..27; on PC 1.1 DLC 2 hits do nothing (Knowledge 13, live)'),
    'up.splash': ('DLC 2', 'K9: doppelganger damage types 0x10 / 0x16 (ENGINE 13.7)'),
    'up.fin': ('DLC 2', 'finisher on thralls (DLC 2 enemies, Knowledge 3 / 13); upstream CHANGELOG B269 "attacks"'),
    'up.dtpg': ('DLC 2', ELIM % 'B246'),
    'up.chunk': ('DLC 2', 'ChunkDoll "failed to create geom" live 2026-11-07 hall02 (DLC 2), first thrall shatter '
                          '(CHANGELOG 2026-11-07)'),
    'up.hairdt': ('DLC 2', 'K1 doppelganger mode only; upstream CHANGELOG B269 "cloth time step for the doppelganger\'s hair"'),
    'up.sap': ('DLC 2', ELIM % 'B265' + '; upstream CHANGELOG B269 "larger SweepAndPrune pool"'),
    'up.cs2': ('DLC 2', ELIM % 'B269' + '; DLC 2 pack11 ships its own camerashakes.drm (ENGINE 22)'),
    'B274': ('DLC 2', 'live 2026-11-30 dlc2_goo_room ledge 2580 (TruLink); base-game ledges 616 - 629 deep not checked'),
    'ours.k13a': ('DLC 2', 'live 2026-11-30 dlc2_uo_piston_a ledge 2517, dlc2_goo_room ledge 2527 -> vein 2569 (TruLink)'),
    'ours.k13b': ('DLC 2', TYPES2223),
    'ours.tu5e7db0': ('DLC 2', 'type 22 -> camera mode 61, a TU climb mode of the doppelganger camera settings (DTP '
                               '21237, ENGINE 22); ' + TYPES2223),
    'ours.tu6fe790': ('DLC 2', 'type 22 vein boxes get no neighbour segment (TU 0x82400598); ' + TYPES2223),
}

# TU functions next to the DLC areas (work/tudiff_3011/tu_weight.py ranking) that the catalogue does not cover and
# that have no evidence yet - not patched. pc '-' = no PC twin determined.
CANDIDATES = [
    {'tu': '0x823e0568', 'retail': '-', 'pc': '-', 'kind': 'new function (124 B; TU callers 0x823e0758, 0x823e07d8, 0x823eca24)',
     'what': 'bool predicate: doppelganger flag [[0x829892b0]+0x1244] -> bit 1 of [[tracker+0x508]+4], else CM +0x1fc '
             'bit 20; then bit 7 of the u16 [[obj]+0x40]',
     'needed_for': 'DLC 2 (code: doppelganger branch)', 'state': 'what it gates not identified; no PC twin'},
    {'tu': '0x82451de0', 'retail': '-', 'pc': '-', 'kind': 'new function (132 B; TU callers 0x8246dd8c, 0x8246dda0)',
     'what': 'object [r3+0] passes 0x8227b430, then a timer test: GameTracker word +0xcc scaled minus obj +0x34 below a '
             'limit',
     'needed_for': 'unknown', 'state': 'callers and objects not identified'},
    {'tu': '0x823a3d20', 'retail': '0x823a4098', 'pc': '-', 'kind': 'changed (open, tu_weight 39, markup / navigation)',
     'what': 'two new code blocks (68 / 76 B) with GameTracker and player tracker reads, li 0x30 / 0x1f',
     'needed_for': 'unknown', 'state': 'PC twin not determined'},
    {'tu': '0x824a28c0', 'retail': '0x8249ced0', 'pc': '-', 'kind': 'changed (partial, tu_weight 51, player / chart)',
     'what': '2028 B rewritten block', 'needed_for': 'unknown', 'state': 'not read'},
    {'tu': '0x8240a430', 'retail': '0x824077e0', 'pc': '0x716f30', 'kind': 'changed (partial, tu_weight 31, player / chart)',
     'what': '220 B new block (calls 0x8240a1c0, 0x82415518; li 0x94 / 0x8f)', 'needed_for': 'unknown',
     'state': 'not read'},
    {'tu': '0x8225de30', 'retail': '0x8225fbc8', 'pc': '-', 'kind': 'changed (open, tu_weight 31, enemy / combat)',
     'what': '1716 B changed block', 'needed_for': 'unknown', 'state': 'not read'},
    {'tu': '0x8233b580', 'retail': '-', 'pc': '-', 'kind': 'new function (1452 B, enemy / combat)',
     'what': 'enemy jump animation alignment (calls ENEMY_IsValidJumpAnimTranslation, AlignData::UpdateAlignmentParams)',
     'needed_for': 'unknown', 'state': 'callers not identified'},
    {'tu': '0x82406390, 0x823c3eb8, 0x823c6790', 'retail': '0x82403850', 'pc': '0x716860',
     'kind': 'list length 7 -> 10 (up.s4.tm10 in upstream; TruShadowCombat at run time)',
     'what': 'receiver list [0x829ca648]: the TU list has 3 more objects', 'needed_for': 'DLC 2 (via up.s4.tm10)',
     'state': 'the 3 extra objects still unidentified (ENGINE 14.1)'},
]

# id, order, stage, upstream build, ranges [(lo, hi)], title, aliases / note
UP = [
    ('up.laa', 1, 'laa', '<=B138', ['hdr:laa'], 'LARGE_ADDRESS_AWARE flag (FileHeader.Characteristics 0x103 -> 0x123)', ''),
    ('up.fmodinit', 2, 'fmodinit', 'B87-B90', [(0x582200, 0x582206), (0x83de00, 0x83de20)],
     'fmod_init_guard: FMOD init failure leaves three locals 0 (AV 0x7b92fb)', 'tools/fmod_init_guard.py'),
    ('up.lighttex', 3, 'lighttex', 'B87-B90', [(0x50a645, 0x50a64b), (0x50a683, 0x50a689), (0x83de20, 0x83de40),
                                             (0x83de60, 0x83dee0), 'hdr:textflags'],
     'light_tex_guard: projected light X+0x418 points at a render view (AV 0x5076fa); .text made writable for counters',
     'tools/light_tex_guard.py'),
    ('up.soundplex', 4, 'soundplex', 'B87-B90', [(0x5920d5, 0x5920dc), (0x83df00, 0x83df20), (0x83df40, 0x83df90)],
     'soundplex_guard: SoundPlex node without data plays nothing (AV 0x592218)', 'tools/soundplex_guard.py'),
    ('up.reticle', 5, 'reticle', 'B117', [(0x71e710, 0x71e716), (0x83dfd0, 0x83e000)],
     'lock-on target guard in playerDrawCombatLock 0x71e710 (handle resolver 0x5b39d0)', 'tools/combat_lock_guard.py (ours, rebuilt 1:1)'),
    ('up.nullret', 6, 'nullret', 'B139-B157', [(0x4d095a, 0x4d095b)],
     'member id path 0x4d08e0: member not found -> return 0 (je target 0x4d097d -> 0x4d09a1)', 'row 3 of the K list'),
    ('up.dlc2data', 7, 'dlc2data', 'B157', [(0x7ab6a3, 0x7ab6a8), (0x7b5d23, 0x7b5d27), (0x83dc00, 0x83de00)],
     'Lara binder natives 0x46..0x49 + native class dlc2data (incl. patch_exe_wall)', ''),
    ('up.sections', 8, 'tuload / s1 / fx / fin', 'B158-B245', ['hdr:sections', (NEW_LO, NEW_HI)],
     'four new sections .tuload / .tuext / .tufx / .tufin (code + data of every later stage)', ''),
    ('up.tuload', 9, 'tuload', 'B158', [(0x5d4469, 0x5d4471), (0x5de3a3, 0x5de3a9), (0x8abe50, 0x8abe54)],
     'player object lara_doppelganger -> doppelganger_casual (spawn, level init, .data name pointer)', ''),
    ('up.s1.tables', 10, 's1', 'B159', [(0x768b82, 0x768bea), (0x787343, 0x78736e)],
     'Lara condition / action / state tables and doppelganger builder tables replaced by TU copies in .tuext', ''),
    ('up.s2.frame', 11, 's2', 'B159', [(0x7228af, 0x7228b3)], 'per-frame player hook (shadow module, hook_lara chain)', ''),
    ('up.s2.pred', 12, 's2', 'B159', [(0x7655c0, 0x7655c4), (0x765600, 0x765604)],
     'predicates 1046 / 1047: doppelganger meter bit 0 / bit 6', ''),
    ('up.s4.tm10', 13, 's4 (inferred)', 'B159', [(0x716845, 0x716846), (0x716916, 0x716918), (0x716948, 0x716949),
                                               (0x7169a3, 0x7169a5), (0x7169d2, 0x7169d3), (0x71acab, 0x71acac),
                                               (0x71dc7a, 0x71dc7b), (0x71dcd0, 0x71dcd1), (0x722631, 0x722632),
                                               (0x7228a5, 0x7228a6)],
     'targeting list 7 -> 10, mask 0x71 -> 0x3f1, array 0x1c -> 0x28 (10 sites)', ''),
    ('up.s4.slot7', 14, 's4 (inferred)', 'B159', [(0x71d8c2, 0x71d8c3), (0x765a0d, 0x765a0e), (0x765a29, 0x765a2a),
                                                (0x76d9b6, 0x76d9b7)],
     'targeting slot index 6 -> 7 at 4 callers (TU numbering)', ''),
    ('up.k13a', 15, 's6 (inferred)', 'B159', [(0x5d593f, 0x5d5944)],
     'K13a markup tuning getter 0x5d5930: types 21 / 22 / 23 -> [P+0x5c0] + 0 / 0xa0 / 0x140 (jmp to .tuext)', 'upstream #15'),
    ('up.k13b', 16, 's6 (inferred)', 'B159', [(0x759b74, 0x759b79)],
     'K13b jump / grab tuning 0x759a90: types 22 / 23 like 15 (jmp to .tuext)', 'upstream #60'),
    ('up.s6.markup', 17, 's6 (inferred)', 'B159', [(0x5d6e68, 0x5d6e6c), (0x5d6e98, 0x5d6e9c), (0x5d70ab, 0x5d70ac),
                                                 (0x5d7124, 0x5d712c), (0x5dba3e, 0x5dba41), (0x74d4b8, 0x74d4bf),
                                                 (0x770dce, 0x770dd3), (0x782a6c, 0x782a74)],
     'markup types 22 / 23: markup slots 0 / 1 / +8, type limit + table, Geo5, wall move, conditions 607 / 608', ''),
    ('up.s7.wallrun', 18, 's7 (inferred)', 'B159', [(0x6fe0e5, 0x6fe0ee), (0x6fe798, 0x6fe7a0), (0x6feb05, 0x6feb09),
                                                  (0x707fc8, 0x707fcf), (0x7097d0, 0x7097d6), (0x709899, 0x70989f),
                                                  (0x7117e3, 0x7117ea)],
     'wall run on type 22: segment range, segment step 0x6fe790 (type 22 -> -1 = TU 0x82400598), TNode hold point, '
     'corner x2, bone hold point', 'site 0x6fe798 = TU 0x82400598'),
    ('up.s8.nullkey', 19, 's8', 'B159', [(0x785dc6, 0x785dcf)], 'null action key guard (edi = 0 -> skip)', ''),
    ('up.fmodempty', 20, 'fmodempty', 'B159-B225', [(0x7c497b, 0x7c4981), (0x83de40, 0x83de60)],
     'fmod_empty_guard: empty FMOD list at boot (AV 0x7c4984) -> error 0x25', ''),
    ('up.cs', 21, 'cs', 'B225', [(0x5ee94d, 0x5ee953), (0x83df90, 0x83dfa8)],
     'camerashakes guard 1 (missing camerashakes data)', ''),
    ('up.s8n', 22, 's8n', 'B234', [(0x723330, 0x723335), (0x723380, 0x723385), (0x7295a0, 0x7295a7)],
     'null markup filter guards (pointer < 0x10000 rejected)', 'script rebuilt upstream from the delta'),
    ('up.log', 23, 'log', 'B234', [(0x441fb0, 0x441fb6), (0x785967, 0x78596e)],
     'diagnostics: animation logger + chart condition logger (ring buffers in .tuext)', ''),
    ('up.btnmap', 24, 'loge (re-hooked by fin)', 'B234 / B245', [(0x7820e0, 0x7820e9)],
     'K8 input condition 150: logical buttons 141..147 from the PC records of the same key (doppelganger mode)', 'K8, upstream #75'),
    ('up.logf', 25, 'logf', 'B234', [(0x7594c0, 0x7594c6), (0x7595a7, 0x7595ac)], 'diagnostics: wall probe logger', ''),
    ('up.att608', 26, 'att', 'B236', [(0x772f8a, 0x772f90)], 'action case 608: attach to markup type 22 (vein)', ''),
    ('up.g0', 27, 'g0', 'B236', [(0x448100, 0x448108), (0x10d9e00, 0x10da000)],
     'native script 0 guard (index / null pointer -> call skipped; cave in .shad)', ''),
    ('up.fx.cm', 28, 'fx (inferred)', 'B236', [(0x7227db, 0x7227df), (0x722866, 0x72286a)],
     'K11 CombatManager::Update: skip adrenaline tick + bar in doppelganger mode (TU 0x823dca00)', 'K11, upstream #50 / #51'),
    ('up.fx.null', 29, 'fx (inferred)', 'B236', [(0x625ff5, 0x625ffb)], 'null pointer guard edi = 0 in 0x625f60', ''),
    ('up.fx2', 30, 'fx2', 'B236', [(0x5bc70e, 0x5bc712)], 'instance pointer guard before 0x597690 (RemoveInstance)', ''),
    ('up.keep', 31, 'keep', 'B236', [(0x5de3b6, 0x5de3ba)],
     'K12 player keep list: current player object into GlobalInfo +4 list', 'K12, upstream #22'),
    ('up.gp7', 32, 'gp7', 'B245', [(0x773bea, 0x773bef)], 'GlobalParams[7] TU + shadow sounds / meter HUD', ''),
    ('up.dmg', 33, 'dmg', 'B245', [(0x63761b, 0x63761c), (0x6376d5, 0x6376e0)],
     'K14 enemy damage switch 0..16 -> 0..27 (TU 0x822f60e0 1:1)', 'K14, upstream #27 / #28'),
    ('up.splash', 34, 'fin', 'B245', [(0x6e68dc, 0x6e68e2)],
     'K9 CombatManager::MeleeSplashDamage: damage type 0x1a -> 0x10, 0x10 -> 0x16 in doppelganger mode', 'K9, upstream #30'),
    ('up.fin', 35, 'fin', 'B245', [(0x71dc5e, 0x71dc62), (0x7659ed, 0x7659f1), (0x85b0fc, 0x85b100),
                                   (0x85b15c, 0x85b160), (0x8abe54, 0x8abe58)],
     'finisher package: targeting 9 parameters, condition 2011, message 0x11c handlers, player init wrapper', ''),
    ('up.dtpg', 36, 'dtpg', 'B246', [(0x54df80, 0x54df8b), (0x54dfa0, 0x54dfab)],
     'DTP id range guard in the section getters (id >= 0x8000 -> 0)', ''),
    ('up.chunk', 37, 'chunk', 'B247', [(0x624d0b, 0x624d12), (0x697067, 0x69706f)],
     'no ChunkDoll while the physics world is locked', ''),
    ('up.hairdt', 38, 'hairdt', 'B262', [(0x5bbec2, 0x5bbec8)],
     'player cloth dt divided by the world time scale (TU 0x82278120), only in doppelganger mode', 'K1'),
    ('up.sap', 39, 'sap', 'B265', [(0x5be3a8, 0x5be3af), (0x5be3c7, 0x5be3c9)],
     'SweepAndPrune pool 1000 / 200 -> 3000 / 500 (TU 0x8227b9f0)', 'K2'),
    ('up.cs2', 40, 'cs2', 'B269', [(0x5ee9bc, 0x5ee9c2), (0x83dfa8, 0x83dfd0)], 'camerashakes guard 2', ''),
]


def load_module(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def header_ranges(pe):
    table = pe.pe + 24 + struct.unpack_from('<H', pe.data, pe.pe + 20)[0]
    base = pe.base
    return {'hdr:laa': [(base + pe.pe + 0x16, base + pe.pe + 0x18)],
            'hdr:textflags': [(base + table + 0x24, base + table + 0x28)],
            'hdr:sections': [(base, base + pe.headers)]}


def expand(ranges, hdr):
    out = []
    for item in ranges:
        out.extend(hdr[item] if isinstance(item, str) else [item])
    return out


def assign(changed, entries):
    """changed bytes (va list) -> {entry id: [va..]}; narrowest containing range wins"""
    owner = {}
    bad = []
    for va in changed:
        best = None
        for ident, ranges in entries.items():
            for lo, hi in ranges:
                if lo <= va < hi and (best is None or hi - lo < best[1]):
                    best = (ident, hi - lo)
        if best is None:
            bad.append(va)
            continue
        owner.setdefault(best[0], []).append(va)
    return owner, bad


def group(vas, gap):
    sites = []
    for va in sorted(vas):
        if sites and va <= sites[-1][1] + gap:
            sites[-1][1] = va + 1
            continue
        sites.append([va, va + 1])
    return sites


def site_record(old_pe, new_pe, lo, hi, kind=None):
    length = hi - lo
    off = new_pe.va2off(lo)
    new = bytes(new_pe.data[off:off + length])
    rec = {'va': '0x%x' % lo, 'len': length, 'file_off': '0x%x' % off}
    if kind == 'section':
        rec['kind'] = 'section'
    else:
        old = old_pe.read(lo, length)
        put(rec, 'orig', old, X.LONG_ORIG)
    put(rec, 'patched', new, X.LONG_PATCHED)
    return rec, new


def put(rec, key, data, limit):
    if len(data) <= limit:
        rec[key] = data.hex()
    else:
        rec[key + '_md5'] = X.md5(data)


def refs_new_sections(va, data, new_pe=None):
    for index in range(len(data) - 3):
        word = struct.unpack_from('<I', data, index)[0]
        if NEW_LO <= word < NEW_HI:
            return True
        if data[index] in (0xe8, 0xe9) and index + 5 <= len(data):
            target = (va + index + 5 + struct.unpack_from('<i', data, index + 1)[0]) & 0xffffffff
            if NEW_LO <= target < NEW_HI:
                return True
    # 2026-12-06: a site may be only a part of a call / jmp - the opcode byte (and sometimes rel32 bytes) did not
    # change, so they are outside the site (up.s2.frame, up.s2.pred, up.fx.cm, up.fx2, up.keep had no requires).
    # Read every e8 / e9 of the patched exe whose five bytes overlap the site.
    if new_pe is not None:
        for at in range(va - 4, va + len(data)):
            ins = new_pe.read(at, 5)
            if ins[0] not in (0xe8, 0xe9):
                continue
            target = (at + 5 + struct.unpack_from('<i', ins, 1)[0]) & 0xffffffff
            if NEW_LO <= target < NEW_HI:
                return True
    return False


def upstream_entries(old, new):
    old_pe, new_pe = X.Pe(old), X.Pe(new)
    hdr = header_ranges(old_pe)
    ranges = {row[0]: expand(row[4], hdr) for row in UP}
    changed = []
    for kind, va, length, sec in X.changed_ranges(old, new, 0):
        if kind == 'bytes':
            changed.extend(range(va, va + length))
    owner, bad = assign(changed, ranges)
    if bad:
        raise SystemExit('unassigned changed bytes: %d, first %s' % (len(bad), ', '.join(hex(v) for v in bad[:10])))
    out = []
    for ident, order, stage, build, _, title, note in UP:
        sites = [site_record(old_pe, new_pe, lo, hi) for lo, hi in group(owner.get(ident, []), 8)
                 if not (NEW_LO <= lo < NEW_HI)]
        if ident == 'up.sections':
            sites += [site_record(old_pe, new_pe, sva, sva + rsize, 'section')
                      for _, sva, _, _, rsize in new_pe.sections if NEW_LO <= sva < NEW_HI]
        if not sites:
            raise SystemExit('entry %s has no changed byte' % ident)
        needs = ident != 'up.sections' and any(refs_new_sections(int(s['va'], 16), data, new_pe)
                                                for s, data in sites)
        out.append(upstream_meta(ident, order, stage, build, title, note, [s for s, _ in sites], needs))
    return out, len(changed)


def upstream_meta(ident, order, stage, build, title, note, sites, needs):
    b138 = ident in ('up.laa', 'up.fmodinit', 'up.lighttex', 'up.soundplex', 'up.reticle')
    inferred = 'inferred' in stage
    return {
        'id': ident, 'order': order, 'title': title, 'origin': origin_of(ident), 'stage': stage,
        'fixed_since': 'upstream %s' % build, 'aliases': note,
        'known_since': '2026-11-10 (B138 exe, Befund-Kit-Unabhaengigkeit-1011)' if b138
        else '2026-11-06 (B270 exe compare, Befund-Exe-Vergleich-0511); stage: CATENA.md (upstream, 14.11.)',
        'where': ('our installed exe (B138), tools/exe_build.py; ' if b138 else '') + 'upstream exe B270 (fix_exe.py bsdiff)',
        'in_game': 'yes: our installed exe since 2026-10-27 (B138)' if b138 else 'upstream played B270 (VM); here not in game',
        'status': 'tested in exe (B138)' if b138 else 'offline / to test (exe)',
        'stage_evidence': 'inferred from the target section / CATENA stage text' if inferred
        else 'VA named in CATENA.md / chain.py stage',
        'requires': ['up.sections'] if needs else [],
        'conflicts': {'up.k13a': ['ours.k13a'], 'up.k13b': ['ours.k13b'],
                      'up.s7.wallrun': ['ours.tu6fe790']}.get(ident, []),
        'sites': sites}


def origin_of(ident):
    if ident in ('up.k13a', 'up.k13b', 'up.s1.tables', 'up.s2.pred', 'up.s4.tm10', 'up.s4.slot7', 'up.s6.markup',
                 'up.s7.wallrun', 'up.btnmap', 'up.fx.cm', 'up.keep', 'up.dmg', 'up.splash', 'up.hairdt', 'up.sap',
                 'up.gp7', 'up.att608', 'up.tuload', 'up.s2.frame'):
        return 'TU (upstream translation)'
    if ident in ('up.log', 'up.logf'):
        return 'upstream (diagnostics)'
    if ident in ('up.sections', 'up.dlc2data', 'up.fin'):
        return 'upstream'
    return 'guard'


def own_entries(steamless, live_ps1):
    getter = load_module(os.path.join(REPO, 'work', 'tsearch_3011', 'patch_getter.py'), 'patch_getter')
    parity = load_module(os.path.join(REPO, 'work', 'tudiff_3011', 'check_tu_parity.py'), 'check_tu_parity')
    pe = X.Pe(steamless)
    span = getter.NEXT - getter.VA
    g_old = pe.read(getter.VA, span)
    g_new = getter.NEW + b'\xcc' * (span - len(getter.NEW))
    if g_old[:len(getter.OLD)] != getter.OLD or set(g_old[len(getter.OLD):]) != {0xcc}:
        raise SystemExit('getter 0x5d5930: Steamless bytes are not the patch_getter.py original')
    live = open(live_ps1, 'r', encoding='utf-8-sig').read()
    want_old = re.search(r"\$GetterOriginal = '([0-9a-f]+)'", live).group(1)
    want_new = re.search(r"\$GetterPatched = '([0-9a-f]+)'", live).group(1)
    if g_old.hex() != want_old or g_new.hex() != want_new:
        raise SystemExit('getter bytes differ from Apply-TruLivePatches.ps1')
    sites = {row[1]: row for row in parity.SITES}
    b274 = sites[0x85e4ac]
    if (b274[2], b274[4]) != ('213c1dc4', '0a131ac4'):
        raise SystemExit('B274 bytes changed in check_tu_parity.py')
    k13b = sites[0x759b01]
    p1, p2 = sites[0x5e7e4a], sites[0x5e7e6a]
    seg = sites[0x6fe790]
    rows = [
        own('B274', 50, 'B274 ledge floor limit (float read by 0x7260b0 at 0x726354 / 0x7263eb): -628.9395 -> -616.2975 as the TU',
            'TU', 'upstream B274 (exe stage tu616, work/ws/b274_tu616/patch_tu616.py)',
            '2026-11-21 (upstream B274 note); 2026-11-30 TU check (check_tu_parity.py)',
            'upstream exe (not published); TruMenu ledge.tu (run time); Apply-TruLivePatches.ps1',
            'yes 2026-11-30: DLC 2 dlc2_goo_room ledge 2580 (grab from the platform)',
            'tested live (TruLink) 2026-11-30; exe: to test',
            [site(0x85e4ac, bytes.fromhex(b274[2]), bytes.fromhex(b274[4]), pe)], []),
        own('ours.k13a', 51, 'K13a markup tuning getter 0x5d5930 in place (TU 0x8229ed50): 21 / 22 / 23 -> [P+0x5c0] + 0 / 0xa0 / 0x140',
            'TU (own in-place translation)', '- (upstream: #15 at 0x5d593f, jmp to .tuext, B159)',
            '2026-11-30 (Befund-Goo-Zielsuche-3011, work/tsearch_3011/patch_getter.py)',
            'Apply-TruLivePatches.ps1 (TruLink live); exe_patches.py build',
            'yes 2026-11-30: DLC 2 dlc2_uo_piston_a ledge 2517, dlc2_goo_room ledge 2527 -> vein 2569',
            'tested live (TruLink) 2026-11-30; exe: to test',
            [site(getter.VA, g_old, g_new, pe)], ['up.k13a']),
        own('ours.k13b', 52, 'K13b jump / grab tuning 0x759a90 in place (TU 0x82452198): types 22 / 23 -> [P+0x214] like 1 / 4 / 6 / 9 / 15 / 16..20',
            'TU (own in-place translation)', '- (upstream: #60 at 0x759b74, jmp to .tuext, B159)',
            '2026-11-30 (Befund-TU-Paritaet-3011, check_tu_parity.py)', 'exe_patches.py build',
            'no', 'offline / to test (exe)',
            [site(k13b[1], bytes.fromhex(k13b[2]), bytes.fromhex(k13b[4]), pe)], ['up.k13b']),
        own('ours.tu5e7db0', 53, 'markup interaction class 0x5e7db0 (TU 0x822ac0c8): type 22 -> 0x3d', 'TU (own in-place translation)',
            '-', '2026-11-30 (Befund-TU-Paritaet-3011, check_tu_parity.py)', 'exe_patches.py build', 'no',
            'offline / to test (exe)',
            [site(p1[1], bytes.fromhex(p1[2]), bytes.fromhex(p1[4]), pe),
             site(p2[1], bytes.fromhex(p2[2]), bytes.fromhex(p2[4]), pe)], []),
    ]
    if pe.read(seg[1], len(bytes.fromhex(seg[2]))) != bytes.fromhex(seg[2]):
        raise SystemExit('segment step 0x6fe790: Steamless bytes differ from check_tu_parity.py')
    segstep = load_module(os.path.join(REPO, 'work', 't2d_0112', 'patch_segstep.py'), 'patch_segstep')
    if segstep.check_proposal():
        raise SystemExit('segment step proposal (work/t2d_0112/patch_segstep.py) does not decode as listed')
    rows.append(own('ours.tu6fe790', 54, 'markup segment step 0x6fe790 (TU 0x82400598): type 22 box -> -1 like flag '
                    '0x400000; hook 0x6fe798 -> cave 0x83dee8 in the .text zero tail (no new section)',
                    'TU (own translation, hook + cave)', '- (upstream: s7 hook 0x6fe798 -> .tuext 0x123f586, B159)',
                    '2026-11-30 (Befund-TU-Paritaet-3011); bytes 2026-12-01 (work/t2d_0112/patch_segstep.py)',
                    'exe_patches.py build', 'no', 'offline / to test (exe)',
                    [site(segstep.SITE, segstep.SITE_OLD, segstep.SITE_NEW, pe),
                     site(segstep.CAVE, segstep.CAVE_OLD, segstep.CAVE_NEW, pe)], ['up.s7.wallrun']))
    return rows


def site(va, old, new, pe):
    if pe.read(va, len(old)) != old:
        raise SystemExit('site 0x%x: Steamless bytes differ from the source tool' % va)
    rec = {'va': '0x%x' % va, 'len': len(old), 'file_off': '0x%x' % pe.va2off(va)}
    put(rec, 'orig', old, X.LONG_ORIG)
    if new is not None:
        if len(new) != len(old):
            raise SystemExit('site 0x%x: patched length %d != %d' % (va, len(new), len(old)))
        put(rec, 'patched', new, X.LONG_PATCHED)
    return rec


def own(ident, order, title, origin, fixed, known, where, in_game, status, sites, conflicts):
    return {'id': ident, 'order': order, 'title': title, 'origin': origin, 'stage': '-', 'fixed_since': fixed,
            'aliases': '', 'known_since': known, 'where': where, 'in_game': in_game, 'status': status,
            'stage_evidence': '-', 'requires': [], 'conflicts': conflicts, 'sites': sites}


def profiles(entries):
    up = [e['id'] for e in entries if e['id'].startswith('up.')]
    b138 = ['up.laa', 'up.fmodinit', 'up.lighttex', 'up.soundplex', 'up.reticle']
    own_fix = ['B274', 'ours.k13a', 'ours.k13b', 'ours.tu5e7db0']
    ours = [i for i in up if i not in ('up.k13a', 'up.k13b')] + own_fix
    return {
        'steamless': {'ids': [], 'md5': MD5['steamless'], 'note': 'Steamless --realign output of the Steam exe (no patch)'},
        'build_exe_sh': {'ids': b138[:4], 'md5': MD5['build_exe_sh'], 'note': 'upstream scripts/build_exe.sh'},
        'b138': {'ids': b138, 'md5': MD5['b138'], 'note': 'upstream B138 kit exe = our installed exe'},
        'b270': {'ids': up, 'md5': MD5['b270'], 'note': 'upstream B269 / B270 exe (fix_exe.py)'},
        'b274': {'ids': up + ['B274'], 'md5': MD5['b274'], 'note': 'upstream chain.py last stage tu616 (not published)'},
        'ours': {'ids': ours, 'md5': MD5['ours'],
                 'note': 'upstream B274 state with K13 as our in-place TU translation + TU 0x5e7db0'},
        'ours_b138_0112': {'ids': b138 + own_fix, 'md5': MD5['ours_b138_0112'],
                           'note': 'first ours_b138 (2026-12-01 T0): B138 + B274 + K13 in place + TU 0x5e7db0'},
        'ours_b138': {'ids': b138 + own_fix + ['ours.tu6fe790'], 'md5': MD5['ours_b138'],
                      'note': 'our installed B138 exe + B274 + K13 in place + TU 0x5e7db0 + TU 0x6fe790 (cave 0x83dee8) '
                              '(no upstream payload; plugin sites untouched)'},
    }


def apply_needed_for(entries):
    missing = [e['id'] for e in entries if e['id'] not in NEEDED_FOR]
    if missing:
        raise SystemExit('no Needed for value: %s' % ', '.join(missing))
    for e in entries:
        e['needed_for'], e['needed_for_evidence'] = NEEDED_FOR[e['id']]


def check_overlaps(entries):
    spans = []
    for entry in entries:
        for s in entry['sites']:
            lo = int(s['va'], 16)
            spans.append((lo, lo + s['len'], entry['id'], set(entry.get('conflicts', []))))
    spans.sort()
    bad = []
    for index, (lo, hi, ident, alt) in enumerate(spans):
        for lo2, hi2, ident2, alt2 in spans[index + 1:]:
            if lo2 >= hi:
                break
            if ident2 != ident and ident2 not in alt and ident not in alt2:
                bad.append('%s 0x%x / %s 0x%x' % (ident, lo, ident2, lo2))
    return bad


def markdown(entries):
    lines = ['| ID | Site(s) | Origin | Needed for | What | Original / patched bytes | Known since | Fixed since | Where | In game | Status |',
             '|---|---|---|---|---|---|---|---|---|---|---|']
    for e in entries:
        sites = ', '.join('0x%x %d B' % (int(s['va'], 16), s['len']) for s in e['sites'][:4])
        if len(e['sites']) > 4:
            sites += ', ... (%d sites)' % len(e['sites'])
        if e['aliases']:
            sites += ' (%s)' % e['aliases']
        lines.append('| %s | %s | %s | %s | %s | %s | %s | %s | %s | %s | %s |' % (
            e['id'], sites, e['origin'] + ('' if e['stage'] == '-' else ', stage ' + e['stage']),
            '%s (%s)' % (e['needed_for'], e['needed_for_evidence']), e['title'],
            bytes_cell(e), e['known_since'], e['fixed_since'], e['where'], e['in_game'], e['status']))
    return '\n'.join(lines) + '\n'


def bytes_cell(e):
    if len(e['sites']) != 1 or e['sites'][0].get('kind') == 'section':
        return 'see JSON (%d sites)' % len(e['sites'])
    s = e['sites'][0]
    old = '`%s`' % spaced(s['orig']) if 'orig' in s else 'md5 `%s`' % s['orig_md5'][:8]
    if 'patched' in s and len(s['patched']) <= 32:
        new = '`%s`' % spaced(s['patched'])
    elif 'patched' in s:
        new = '%d B (JSON)' % s['len']
    elif 'patched_md5' in s:
        new = 'md5 `%s`' % s['patched_md5'][:8]
    else:
        new = '- (no patch)'
    if 'orig' in s and len(s['orig']) > 32:
        old = '%d B (JSON)' % s['len']
    return '%s / %s' % (old, new)


def spaced(hexval):
    return ' '.join(hexval[i:i + 2] for i in range(0, len(hexval), 2))


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument('steamless')
    ap.add_argument('b270')
    ap.add_argument('--out', required=True)
    ap.add_argument('--md')
    ap.add_argument('--live-ps1', default=os.path.join(os.path.dirname(REPO), 'scripts', 'Apply-TruLivePatches.ps1'))
    a = ap.parse_args(argv)
    old, new = open(a.steamless, 'rb').read(), open(a.b270, 'rb').read()
    if X.md5(old) != MD5['steamless'] or X.md5(new) != MD5['b270']:
        print('refused: inputs must be the Steamless output and the B270 exe')
        return 1
    up, nbytes = upstream_entries(old, new)
    entries = up + own_entries(old, a.live_ps1)
    apply_needed_for(entries)
    bad = check_overlaps(entries)
    for text in bad:
        print('OVERLAP %s' % text)
    cat = {'format': 1, 'generated_by': 'work/exe_0112/make_catalog.py (exe compare Steamless -> B270 + proposal tools)',
           'image_base': '0x400000', 'base': {'steam_md5': MD5['steam'], 'steamless_md5': MD5['steamless']},
           'patches': entries, 'profiles': profiles(entries), 'candidates': CANDIDATES}
    X.write_json(a.out, cat)
    if a.md:
        os.makedirs(os.path.dirname(os.path.abspath(a.md)), exist_ok=True)
        with open(a.md, 'w', encoding='utf-8', newline='\n') as handle:
            handle.write(markdown(entries))
    nsites = sum(len(e['sites']) for e in entries)
    print('changed bytes Steamless -> B270 (outside the new sections): %d, all assigned' % nbytes)
    print('entries %d (upstream %d, own / TU %d), sites %d, overlaps %d' % (len(entries), len(up), len(entries) - len(up),
                                                                           nsites, len(bad)))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
