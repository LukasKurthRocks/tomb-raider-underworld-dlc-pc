# PR-G patches (golden shotgun port fixes) against upstream `origin/main` 4be8902

Made without a checkout: `work/prg_0612/prg_make_upstream.py` writes the edited files to `work/prg_0612/upstream_new/`,
the blobs go into a private index (`work/prg_0612/upstream.index`, read from `origin/main`), `git write-tree` gives
tree `741325c1a8fa4c9f020f1fcfa1929635d484cb4b` (2026-12-07 10:43; before: `4c1df19`), and
`git diff origin/main <tree> -- <paths> --output=...` writes:

| Patch | Files | What |
|---|---|---|
| `01-uidebugtext-converter.patch` | `tools/script_learn.py` | converter rule `uidebug_roots` / `uidebug_words` (ENGINE 7.2) |
| `02-exe-hud-kind5.patch` | `docs/data/exe_patches.json`, `docs/EXE_PATCHES.md` | catalogue entry `ours.tu77bd80` (HUD icon, weapon kind 5) |
| `03-docs.patch` | `docs/ENGINE.md`, `docs/FINDINGS.md`, `docs/TRU-Knowledge.md`, `docs/INVESTIGATION.md` | knowledge excerpts |
| `04-uidebugtext-fix-tool.patch` | `tools/uidebugtext_fix.py` (new), `docs/DATA_FIXES.md` | scan / fix of finished trees, row `D.uidebug` |

Check: `git read-tree origin/main` into the private index again, then `git apply --cached --check` of all four.
Commit object for the scan / the branch: `4b2619b72bc32f62a8017a5ca1da9aa58c1a2423` (tree above, parent `origin/main`,
message `work/prg_0612/commit_msg.txt`). Details and the coordinator's steps: workspace `docs\Befund-PRG-0612.md`.
