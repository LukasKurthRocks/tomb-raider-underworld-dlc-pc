# Exe hash list: which build is a `tru.exe`?

`docs/data/exe_hash_list.tsv` lists the MD5 of every exe the upstream exe chain (`work/ws/exe_chain/` on upstream
`main`; not on this branch) produces from the git history this checkout knows: each stage of the main line, the stage
branches as they were proposed (also their earlier heads from the reflog), and the run-time mask variants of the stages
that have a mask word. Only MD5 values and metadata, no exe bytes; the exes stay outside the repository.

## Check an exe

1. MD5: PowerShell `Get-FileHash -Algorithm MD5 tru.exe`, Linux `md5sum tru.exe`.
2. Look it up in the first column of `docs/data/exe_hash_list.tsv`.
   - Found: the row names the stage (`46 climb`), the branches and the first commit that build it, the MD5 of the exe
     the stage was applied to (`input_md5`) and the stage script.
   - Not found: not made by a chain state of this list as it is. Typical causes: Steamless without "Realign sections"
     (`2d3d469f...` instead of `56d1ce2d...`; every stage refuses it), a stage script changed locally, an extra patch,
     a different assembler for the stages that assemble with clang (they check only their input MD5; `rebuild.py`
     marks a different output `NO` and stops, but the file is written).

What to ask for when an exe is not in the list: MD5 of the Steam `tru.exe` and of the Steamless output, the commit
built from (`git rev-parse HEAD`), the table `rebuild.py catena` printed (`work/ws/exe_chain/rebuild/catena/esito_catena.tsv`),
`clang --version`, and `python -I tools/exe_patches.py check tru.exe` (entry states only, no game bytes).

## Columns

| Column | Meaning |
|---|---|
| `md5` | MD5 of the exe |
| `stage` | chain position and stage name from that state's `tools/chain.py` (`input` = not built, `mask` = mask variant) |
| `chain_or_branch` | branches whose chain builds this exe (`origin:` upstream, `fork:` this fork, `local:` never pushed, `contrib:` a contributor's fork, `~reflogN` = an earlier head of that branch), then how many upstream `main` commits do |
| `commit` / `date` | first commit (by commit date) whose chain builds it |
| `input_md5` | the exe the stage was applied to (for `mask` rows: the chain exe whose mask word was changed) |
| `script` | stage script (`builtin laa` = the flag `rebuild.py` sets), or the mask word and value |
| `known` | how many exe files of the local workspace have this MD5 (count only, no paths) |
| `note` | `expected md5` = the MD5 that state's `chain.py` expects; number of commits that build it |

Mask rows: stages 44 / 45 / 46 / 48 / 49 keep a run-time mask word in their section (`NEW.json` of the stage:
`data.mask_file_offset`, `mask_default`). The list has the exe with that word 0, with one default bit cleared, and for
masks of up to 4 bits every subset. Such an exe is not a chain output; it means the word was changed in the file.

## How the list is made

Tool `work/exh1_1213/tmp_exh1_buildloop.py` (working name; upstream copy `work/ws/exe_chain/tools/build_variants.py`),
run from this checkout with `--strip-prefix` for the owner prefix of the topic branches:

    plan  --repo . --out PLAN.json --since 2026-12-03 --reflog --ref contrib:<branch>=<sha> ...
    build --plan PLAN.json --repo . --wt-root WT --out OUT --steamless <Steamless exe> --xenia <TRU_XENIA>
          --xbox-base <TRU_XBOX_BASE> --clang <CLANG_DIR> --jobs 16 --rounds 3
    masks --out OUT
    list  --plan PLAN.json --out OUT --tsv docs/data/exe_hash_list.tsv --known <local exe md5 list> --find <md5>

`plan` groups the git states by the chain's script files (same scripts = same exes); `build` runs one worktree per group
in parallel with that worktree's own `rebuild.py`, then every stage script on every other exe of the stage before it.

Run of 2026-12-13 (offline, one PC, clang 23.1.7, Python 3.14): 266 git states with a chain, 100 groups, 102 chain builds
(2 determinism controls, same MD5s), 39 cross builds (all refused by the stage's input check), 517 s with 16 workers:
60 distinct chain exes and 205 mask variants. States before 2026-12-03 (absolute paths in `chain.py`) do not build in
another checkout; they end at stage 36 `tu616` anyway.
