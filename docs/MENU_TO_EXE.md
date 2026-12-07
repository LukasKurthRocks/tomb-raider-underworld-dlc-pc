# TruMenu / live patches that moved into the exe

Which fixes started as a TruMenu memory patch or a TruLink live patch and now sit in `tru.exe`, since when, and what the
menu does about it now. The bytes, sites and evidence of each patch live only in the catalogue
([EXE_PATCHES.md](EXE_PATCHES.md), machine-readable `docs/data/exe_patches.json`); this list names the catalogue entry
and does not repeat them.

Add a row whenever a patch tested from the menu (or live) is built into the exe. Columns:

- **Moved**: date the exe with the entry was installed.
- **Came from**: menu path / command or live patch, and when it was tested there.
- **Entry**: catalogue id in EXE_PATCHES.md.
- **Exe since**: build profile and md5 of the first exe that holds it.
- **Menu now**: what TruMenu shows / does with that exe.
- **Menu item**: kept (status, A/B test, fallback for older exes) or removed.

| Moved | Came from | Entry | Exe since | Menu now | Menu item |
|---|---|---|---|---|---|
| 2026-12-01 | `ledge.tu` (Tests -> TU candidates (testing) -> Ledge floor limit as TU (B274)); live fix 2026-11-30 in DLC 2 | `B274` | `ours_b138`, md5 `a077a515...` | shows `in exe`; A/B with `exe.set B274 0/1` (Experimental=1) | kept (status + A/B) |
| 2026-12-01 | TruLink live patch of the getter 0x5d5930 (64 bytes), 2026-11-30 in DLC 2 (no menu item) | `ours.k13a` | `ours_b138`, md5 `a077a515...` | TruMenu only calls the getter (gets the TU result); the live script reports "already patched"; A/B with `exe.set ours.k13a 0/1` | no menu item; live script kept |
| 2026-12-07 | `golden.hud` / `[Golden] HudName` (memory patch since TruMenu 0.22.97); HUD icon for weapon kind 5 | `ours.tu77bd80` - prepared for upstream (golden shotgun port fixes), **not yet in our catalogue** | `ours_b138` + this entry, md5 `ba0568fb...` (tested in game 2026-12-07, DLC 1: golden shotgun, pistols and shotgun each show their own icon) | refuses its memory patch ("bytes ... neither the original nor ours"), the icon comes from the exe; should report `in exe` once the in-place form is recognised (open) | kept (fallback for older exes) |

## Open

- `ours.tu77bd80` into `docs/data/exe_patches.json` / EXE_PATCHES.md (and a Plugin overlaps row for `golden.hud`).
- TruMenu `golden.hud`: recognise the in-place exe form (compare 5, table entry 6 in the int3 filler) and report
  `in exe` like `ledge.tu`.
- Not checked yet whether `ours.k13b`, `ours.tu5e7db0` and `ours.tu6fe790` were tested from the menu / live before
  they went into the exe (all four are A/B-switchable with `exe.set`); add rows when confirmed.
