# Verified technical findings -> moved to ENGINE.md

This file used to hold a compact list of verified facts ("verified" = checked against base-game Xbox / PC pairs, against
decompiled engine code, or in a running game). Since 2026-11-08 all of it lives in **[ENGINE.md](ENGINE.md)**, the engine
reference by topic; entries taken from here are marked "from FINDINGS.md" there. Do not add new facts to this file:
every new engine fact goes into the matching ENGINE.md section in the same commit (ENGINE.md section 26).

| Former topic here | Now in ENGINE.md |
|---|---|
| Containers and ids (sections, relocations, texture cache, same-id rule, dead bits, own lib id per translated material) | section 2 |
| Materials (header offsets, MaterialParams role mapping, DXN normals) | sections 17.1, 17.4 |
| Shaders (light transplant, lib 242 slots, fog read, harness rules, sampler limit s0..s15) | sections 17.3, 17.4 |
| Engine functions and crashes (fmod / light / SoundPlex guards, D3D boot crash, uber command list, script VM) | sections 7.1, 9, 16, 18.1, 18.5 |
| Cutscene command lists, grapple ring records (tag 0x404) | section 2 |
| Audio history (silence first, then XMA -> IMA ADPCM), u16-swapped SoundPlex type words | sections 18.1, 18.4 |

## Taken from upstream after the move (not yet in ENGINE.md)

Lines upstream added to its own FINDINGS.md later (#50), kept here word for word so both files stay comparable; ENGINE.md
section 2 still has to take them over.

* DLC-new Symbols (type 100, Xbox id above the base map's largest Xbox Symbol 16348) are written as Xbox id + **480** (PC max 16828 - 16348); the base pair 16348 -> 10718 is fixed too. The numbers are fixed in `docs/data/dlc_symbol_shift.json` and read by `tools/dlc_generic.py`: a learned map rebuilt without its top pair would otherwise give 481 and move every DLC-new Symbol by one. Offline: the B270 kit's DLC scripts use 480 (38 220 script values checked by the community fork, none at 481); with the fixed file `DlcIds.sym` is unchanged on all 65 536 values for our map and equal to it for a map without 16348.
