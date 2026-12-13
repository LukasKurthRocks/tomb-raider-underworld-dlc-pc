# Converter build steps: how to add your own step

The converter (`scripts/windows/Invoke-TruConverter.ps1`, window `Show-TruConverter.ps1`, working name) runs a chain
of build steps. The steps are **data, not code**: `scripts/windows/converter/steps.psd1` lists them in their order.
To add a process you add one table there; the machine (`converter/TruConverterChain.ps1`) finds it, checks it, runs
it, records it in `state.json` and shows it in the window. No PowerShell code needs to change.

## 1. What the machine does with a step

- Steps run in file order. `DependsOn` may only name earlier steps.
- A step is **done** only when every command returns an allowed exit code, every output file was written in this run
  and every md5 / gate check passes. Otherwise it is **failed** and the steps that depend on it are **blocked**.
- A failed step that is not `Optional` stops the install at the end; an optional one does not.
- The next run skips a done step when its definition, its inputs (paths, sizes, times of the files in its command
  lines) and its outputs are unchanged, and no step it depends on ran again.
- Every step gets its own empty work folder `{Step}` (`<work folder>\chain\<id>`) with a scratch folder `{Tmp}`.
- Long commands print their output live; after `-WatchdogSeconds` without output the log says where it waits; after
  `TimeoutSeconds` the step fails (the process is never ended by the converter).
- The game folder is written **only** by the builtin step `Install` at the very end, after one question: every
  replaced file is kept with a time suffix, `-Restore` undoes it, `-Verify` checks it. The install record is
  `trudlcport_install.json` in the format of `scripts/install_dlc.py`, so `install_dlc.py --verify` / `--restore`
  work on it too.

Modes: no switch = check + plan (nothing runs); `-Build` = run the build steps in the work folder; `-Install` =
`-Build` + install; `-Apply` = install missing tools + `-Install`.

## 2. Fields of a step

| Field | Needed | Meaning |
|---|---|---|
| `Id` | yes | unique, lower-case letters, digits and `-` (e.g. `dlc-audio`) |
| `Title` | yes | English text for the terminal and the log |
| `Run` | yes* | list of commands, run in order (see below) |
| `Outputs` | no | files the step writes, relative to `{Step}`; each must be written in this run |
| `Check` | no | `ExitCodes = @(0)` (default 0), `Md5 = @{ 'file' = 'md5' }` (a list of md5 values = any of them), `Gate = @{ Python = ...; Arguments = ... }` (one more command, exit 0 = pass) |
| `DependsOn` | no | ids of earlier steps |
| `Optional` | no | `$true`: a failure does not stop the install |
| `When` | no | `@{ ExeSourceKind = 'steam' }` (or `steamless`, `gog`) and / or `@{ Given = @('Kit') }` (placeholders that must have a value); otherwise the step is skipped |
| `Provides` | no | `@{ Name = 'file' }`: a file of `Outputs` that later steps use as `{File:Name}` |
| `Deliver` | no | `@{ 'file' = 'mods\x.drm' }`: a file of `Outputs` and its place in the game folder |
| `TimeoutSeconds` | no | default 1800 |
| `Phase` | no | `build` (default) or `install` (runs only with `-Install` / `-Apply`) |
| `Todo` | no | marks a placeholder: no `Run`, never runs, shows "not built yet (<text>)" |
| `Note` | no | free text for readers |

\* A step without `Run` is allowed when it only checks md5 values of existing files (`Check.Md5`).

A command is one of:

```powershell
@{ Python = 'tools/my_tool.py'; Arguments = @('fix', '{Step}\in.drm', '{Step}') }   # a .py of the repository (path from its root, "/")
@{ Tool = 'Ffmpeg'; Arguments = @('-i', '{Pack10}', '{Tmp}\a.wav') }                # Steamless, Ffmpeg, Ffprobe, RadVideo
@{ Builtin = 'CopyFile'; Arguments = @('{File:SourceExe}', '{Step}\tru.exe') }      # CopyFile; Install / VerifyInstall (Phase install)
```

Python scripts run with the converter's Python (the venv of the work folder with `requirements.txt`, else the Python
the check found) as `python -u -X utf8 <script> <arguments>`, working folder `{Step}`.

Placeholders: `{Repo}` `{Work}` `{Game}` `{Dlc}` `{Kit}` `{Step}` `{Tmp}` `{Python}` `{Ffmpeg}` `{Ffprobe}`
`{Steamless}` `{Rad}` `{ExeSource}` (the original exe the game check found) `{Pack10}` `{Pack11}` `{CreditsWmv1}`
`{CreditsWmv2}` (the DLC files the check verified by md5) and `{File:<name>}`. A placeholder without a value makes
the step fail with its name.

## 3. Example

A tool `tools/menu_images_build.py` that takes `pack10.000` and writes the converted menu images into a folder:

```powershell
        @{
            Id             = 'dlc-menu-images'
            Title          = 'DLC files: menu images (raw_image_convert)'
            DependsOn      = @('dlc-files')
            Run            = @(@{ Python = 'tools/menu_images_build.py'; Arguments = @('--pack', '{Pack10}', '--out', '{Step}') })
            Outputs        = @('dlc_outfit_costume_n.raw')
            Check          = @{ Md5 = @{ 'dlc_outfit_costume_n.raw' = '0123456789abcdef0123456789abcdef' } }
            Deliver        = @{ 'dlc_outfit_costume_n.raw' = 'mods\dlc_outfit_costume_n.raw' }
            TimeoutSeconds = 600
        }
```

Replace the placeholder step with the same `Id` (remove its `Todo`) or add a new one at the right place in the list.

## 4. Check and test

1. `powershell -NoProfile -File scripts\windows\Invoke-TruConverter.ps1 -CheckSteps` - reads the step file only and
   lists every problem (unknown field, id twice, `DependsOn` on a later step, unknown placeholder, `{File:x}` that no
   earlier step provides, `Deliver` / `Provides` not in `Outputs`, ...). Exit 0 = good.
2. Plan: `Invoke-TruConverter.ps1 -DlcDir <folder>` shows every step with its command line, nothing runs.
3. Build: `Invoke-TruConverter.ps1 -DlcDir <folder> -Build [-SkipSteps a,b]` runs the steps in the work folder only.
   The log is `<work folder>\logs\Invoke-TruConverter_<time>.log`, the results `<work folder>\chain\<id>\`.
4. Window text: add `<text key="Step.<id>">...</text>` to `scripts/windows/lang/TruConverter.en.xml` (and the other
   languages); `Show-TruConverter.ps1 -CheckLanguages` lists a step without its text. Without it the window shows the
   `Title`.
5. Your own test chain: a step file anywhere, `-StepsFile <file>`; Python paths starting with `./` are next to that
   step file (small test scripts).
