# PR-G patches (golden shotgun port fixes) against upstream `origin/main` 4be8902

Made without a checkout: `work/prg_0612/prg_make_upstream.py` writes the edited files to `work/prg_0612/upstream_new/`,
the blobs go into a private index (`work/prg_0612/upstream.index`, read from `origin/main`), `git write-tree` gives
tree `4c1df19b6f224924e2faf1d0663fb07a4af25784`, and `git diff origin/main <tree> -- <paths> --output=...` writes:

| Patch | Files | What |
|---|---|---|
| `01-uidebugtext-converter.patch` | `tools/script_learn.py` | converter rule `uidebug_words` (ENGINE 7.2) |
| `02-exe-hud-kind5.patch` | `docs/data/exe_patches.json`, `docs/EXE_PATCHES.md` | catalogue entry `ours.tu77bd80` |
| `03-docs.patch` | `docs/ENGINE.md`, `docs/FINDINGS.md`, `docs/TRU-Knowledge.md`, `docs/INVESTIGATION.md` | knowledge excerpts |

Check: `git read-tree origin/main` into the private index again, then `git apply --cached --check` of all three.
Details and the coordinator's steps: workspace `docs\Befund-PRG-0612.md`.
