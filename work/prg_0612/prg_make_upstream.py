"""PR-G (2026-12-07): build the changed upstream files of the golden-shotgun port fixes from origin/main - no checkout.

Reads each file with `git show origin/main:<path>`, applies the edits below (every anchor must occur exactly once,
else nothing is written and the exit code is 1), keeps the file's line endings (CRLF or LF, detected per file) and
writes
  work/prg_0612/upstream_base/<path>   the origin/main file as it is
  work/prg_0612/upstream_new/<path>    the edited file
The patch itself is made with git plumbing in a private index (see docs Befund-PRG-0612.md, the coordinator's steps).

Usage (from trudlcport): ../bin/pyt -t 110 work/prg_0612/prg_make_upstream.py [--entry work/prg_0612/entry_tu77bd80.json]
"""
import sys, os, json, subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
BASE_DIR = os.path.join(HERE, 'upstream_base')
NEW_DIR = os.path.join(HERE, 'upstream_new')

# ---------------------------------------------------------------- tools/script_learn.py
SL_UT = '''PREF = {c: i for i, c in enumerate(CLASSES)}
'''
SL_UT_NEW = SL_UT + '''# uidebugtext init blocks (docs/ENGINE.md 7.2): the learned table has no informative base word for this userType, so
# every init word of such a member fell back to the generic label prefix ('init', 10, 1[, 0]) = id16a:100 (a Symbol
# in the first u16 half): flags, floats and colours came out as u16 halves (flag 1 -> 0x10000, 9.0 -> 2.4e-41,
# -1.0 -> 6.9e-41). The PC layout comes from the PC's own pair (PC generalbank script 9 member 1 / Xbox retail
# generalbank script 10 member 1): every leaf s32, the text node (0, 92, *) and the byte field (0, 108) raw.
UIDEBUG_UT = 329           # Xbox userType Symbol of uidebugtext (native type script 8:91; PC 331)
'''
SL_CONV = '''def convert(xd, rel, ids, T, fallback=None, W=None):
    """xd: Xbox section data, rel: parsed BE reloc. fallback(w, xw) -> class for words the walker did not label."""
    W = W or S.walk(xd, rel)
    out = bytearray(xd)
    skip = set(rel.pointer_offsets()) | set(rel.id_offsets())
    for w in range(0, len(xd) // 4 * 4, 4):
        if w in skip: continue
        xw = xd[w:w + 4]
        lab = W.lab.get(w)
        if lab is not None: c = T.best(lab + ('~' + _shape(xw),))
'''
SL_CONV_NEW = '''def _init_node(W, t):
    """word offsets of the init node starting at t: the run of ('init', ...) / ('itext', ...) labels with offsets
    0, 4, 8, ... (the walker's offset field saturates at 64, so beyond that the run goes on while the labels stay
    'init' at the same depth); a pointer target ends the run"""
    lab = W.lab.get(t)
    if not lab or lab[0] not in ('init', 'itext'): return []
    out = []; o = t
    while True:
        l = W.lab.get(o)
        if not l or l[0] != lab[0] or (lab[0] == 'init' and (l[2] != lab[2] or l[3] != min(o - t, 64))): break
        if o != t and o in W.targets: break
        out.append(o); o += 4
    return out

def _init_leaves(W, a, path=(), seen=None):
    """(path, offset) of every non-pointer word of an init tree; path = word offsets from the member's init root"""
    seen = set() if seen is None else seen
    if a in seen: return
    seen.add(a)
    for o in _init_node(W, a):
        if o in W.it: yield from _init_leaves(W, W.it[o], path + (o - a,), seen)
        else: yield path + (o - a,), o

def uidebug_roots(xd, W, e='be'):
    """[(entry offset, init root offset)] of every uidebugtext member / argument / local (20-byte entries, userType
    at +4, init pointer at +16); also used by tools/uidebugtext_fix.py"""
    E = '>' if e == 'be' else '<'
    out = []
    for nm, t, n, sz in W.arrays:
        if nm not in ('members', 'args', 'locals') or sz != 20: continue
        for k in range(n):
            a = t + 20 * k
            if a + 20 > len(xd) or struct.unpack_from(E + 'H', xd, a + 4)[0] != UIDEBUG_UT: continue
            ia = W.it.get(a + 16)
            if ia is not None: out.append((a, ia))
    return out

def uidebug_words(xd, W, e='be'):
    """init leaves of uidebugtext members / args / locals -> {offset: class} by their path in the PC layout
    (UIDEBUG_UT above). TRUDLC_SCRIPT_UIDEBUG=off in convert restores the learned classes (A/B runs)."""
    out = {}
    for a, ia in uidebug_roots(xd, W, e):
        for path, o in _init_leaves(W, ia):
            if o + 4 <= len(xd): out[o] = 'raw' if path[:2] == (0, 92) or path == (0, 108) else 's32'
    return out

def convert(xd, rel, ids, T, fallback=None, W=None):
    """xd: Xbox section data, rel: parsed BE reloc. fallback(w, xw) -> class for words the walker did not label.
    uidebugtext init words (uidebug_words) take their class from the PC layout first."""
    W = W or S.walk(xd, rel)
    out = bytearray(xd)
    skip = set(rel.pointer_offsets()) | set(rel.id_offsets())
    udbg = uidebug_words(xd, W) if os.environ.get('TRUDLC_SCRIPT_UIDEBUG', '').lower() != 'off' else {}
    for w in range(0, len(xd) // 4 * 4, 4):
        if w in skip: continue
        xw = xd[w:w + 4]
        lab = W.lab.get(w)
        if w in udbg: c = udbg[w]
        elif lab is not None: c = T.best(lab + ('~' + _shape(xw),))
'''

# ---------------------------------------------------------------- docs/EXE_PATCHES.md
EP_ROW_AFTER = '`f7 c6 00 00 40 00 74 05` / `e8 4b f7 13 00 75 06 90` | played, not targeted (2026-12-01) |\n'
EP_ROW = ('| ours.tu77bd80 | 0x77be4c 1, 0x77bfb8 4, 0x83dc60 10, 0x83dc6c 20 | TU | DLC 1: weapon kind 5 = the golden '
          'shotgun (DLC 1 reward 219); the TU function 0x8247dbc0 has a sixth case, retail 0x82478168 and PC 1.1 stop at '
          '4; in game 2026-12-07 (fork, DLC 1) with the entry the golden shotgun shows its own HUD icon | - | HUD weapon '
          'icon 0x77bd80 (TU 0x8247dbc0): kind 5 -> `wp_dlc_gold_shotgun` instead of the default `wp_handgun` (the name '
          'picks the icon); compare 4 -> 5, sixth table entry in the int3 padding after the table, case + name in the '
          '`.text` zero tail; bytes below | JSON | tested in game 2026-12-07 |\n')
EP_PARA_BEFORE = '## Profiles and the tool\n'
EP_PARA = '''**HUD weapon icon 0x77bd80 (`ours.tu77bd80`, 2026-12-07)**: the function that names the weapon in Lara's hand for
the HUD (`uigamedata`; the HUD shows no text, the name picks the weapon icon) switches on the weapon kind (byte +4 of
the weapon data). PC 1.1 and the retail exe compare with
4 (`cmp eax,4; ja 0x77bf35; jmp [eax*4+0x77bfa4]`, five cases `wp_uzi`, `wp_shotgun`, `wp_assault_rifle`, `wp_tranq`,
`wp_speargun`); the TU compares with 5 (TU 0x8247dc94) and its sixth case (0x8247dd10) names `wp_dlc_gold_shotgun`, the
only code reference of that name in the TU image. On PC 1.1 kind 5 takes the default branch 0x77bf35, which returns
the preset `wp_handgun`: the HUD shows the pistols' icon while the golden shotgun is in hand. The entry needs no new section:

- 0x77be4c: the compare's immediate 4 -> 5 (`83 f8 04` -> `83 f8 05`).
- 0x77bfb8: the sixth table entry (`60 dc 83 00` = 0x83dc60) in the int3 padding right after the five-entry table
  (0x77bfb8 .. 0x77bfbf; the next function starts at 0x77bfc0). No branch lands in it, and the table address has one
  reference, the `jmp` at 0x77be53 (byte search and rel32 scan of the Steamless exe).
- 0x83dc60 (10 bytes): `push 0x83dc6c; jmp 0x77bf6a` (`68 6c dc 83 00 e9 00 e3 f3 ff`). 0x77bf6a is the common tail
  where every original case continues after pushing the address of its name; 0x4a2a90 there copies the `const char *`.
  The original cases push a stack buffer they filled, this case pushes a constant: the same single push.
- 0x83dc6c (20 bytes): `wp_dlc_gold_shotgun` and its NUL; it ends at 0x83dc80, where the `up.dlc2data` cave starts.

0x83dc60 .. 0x83dc7f is zero and unreferenced in the Steamless, build_exe.sh, B138, B270, B274, `ours` and `ours_b138`
exes and in the exe of chain stage 37 (`padshadow`); the GOG exe after `gog_exe_normalize` equals the Steamless exe.
The first zero byte of that run (0x83dc5f) is left alone. Offline proof: `tools/exe_patches.py build` with this entry on
the `ours_b138` and the `b274` profile (md5 `ba0568fb46a6c9f9b6ef1f5bfb7b53a3` and `746e02d9da5cb2237d45f9ce26681fbd`);
`diff` against the profile exe = exactly the three ranges of this entry; the new case decoded and followed to the name
and to 0x77bf6a. In game 2026-12-07 (fork, DLC 1, the `ours_b138` exe with this entry): the golden shotgun, the
pistols and the shotgun each show their own HUD icon. The fork's run-time form of the same logic (a six-entry copy of
the table in plugin memory, 2026-12-06) refused the changed bytes in that run, so the icon came from the exe alone.

'''
EP_OPEN_AFTER = '''- Needed for `unknown` (`up.laa`, `up.lighttex`, `up.reticle`) and the single DLC 1 entry (`up.soundplex`, file of the
  null node not named): an exe without the entry and a play test of the matching DLC would decide.
'''
EP_OPEN = '''- `ours.tu77bd80`: tables that pick something by weapon kind without a compare (holster, model) were not searched for
  kind 5.
'''
EP_REPL = [
    ('45 entries (2026-12-01; `tools/exe_patches.py list` prints the counts):',
     '46 entries (2026-12-07; `tools/exe_patches.py list` prints the counts):'),
    ('| DLC 1 | 1 | - | - | - | 1 |', '| DLC 1 | 1 | 1 | - | - | 2 |'),
    ('| all | 16 | 24 | 3 | 2 | 45 |', '| all | 16 | 25 | 3 | 2 | 46 |'),
    ('TU = 19 upstream translations + B274 + 4 own translations (`ours.*`).',
     'TU = 19 upstream translations + B274 + 5 own translations (`ours.*`).'),
    (EP_ROW_AFTER, EP_ROW_AFTER + EP_ROW),
    (EP_PARA_BEFORE, EP_PARA + EP_PARA_BEFORE),
    (EP_OPEN_AFTER, EP_OPEN_AFTER + EP_OPEN),
]

# ---------------------------------------------------------------- docs/ENGINE.md
EN_72_BEFORE = '## 9. Uber objects (state graph in a DTP)\n'
EN_72 = '''### 7.2 uidebugtext init blocks (class fallback of the learned script table)

| Item | PC | Level |
|---|---|---|
| Where | members (and arguments / locals) of the native type `uidebugtext` (Xbox userType Symbol 329, PC 331, native type script 8:91). Their init block is a tree of plain fields: a flag, floats (size, scale), ARGB colours, counts, a text node and one byte field | offline |
| Cause | a DLC script takes the converter's `convert` route (`tools/script_learn.py`), which classes each word by the learned script table. The table has no informative base word for this userType, so every init word falls back to the generic prefix `('init', 10, 1[, 0])`, whose majority class is `id16a:100` (a Symbol in the first u16 half): flag 1 -> `0x00010000`, 9.0 -> 2.4e-41, 0.1 -> `0xcccd334f`, -1.0 -> 6.9e-41, colours as swapped u16 halves | offline |
| PC layout | the PC's own pair, PC generalbank script 9 member 1 against Xbox retail generalbank script 10 member 1: every leaf is a u32 / float / colour (`s32`), the text node (path (0, 92, *)) a string (`raw`), the leaf (0, 108) a byte field (`raw`) | offline |
| Rule | `uidebug_words`: every init leaf of a `uidebugtext` member, argument or local gets its class from that layout before the table is asked; `TRUDLC_SCRIPT_UIDEBUG=off` restores the learned classes (A/B runs) | offline |
| Finished trees | `tools/uidebugtext_fix.py` applies the same rule to a converted tree without converting again: `scan` (words to fix, exit 1) / `fix TREE OUT` (writes only the changed DRMs, each write proven, re-scan). The leaves and classes come from `script_learn.uidebug_roots` / `uidebug_words` on the Xbox original; a PC word is written only when it is one of the converter's outputs for that Xbox word, and only when the member entry sits at the same offset with the PC userType 331 and the same init pointer | offline |
| DLC data (B281) | 415 wrong words in 46 members of 24 unit DRMs (19 script ids): the golden shotgun's unlock screen (`dlc_dungeon` script 23339, member 2: 10 words) and 45 copies of the countdown digit of a "title update missing" error screen (9 words each, e.g. script 22902 +0x1054 flag 1, +0x1088 / +0x108c 0.1). Converted with the rule exactly these 415 words change, each to the Xbox value in PC order; no word outside these leaves changes (`uidebug_words` on the Xbox originals of the 24 DRMs, compared with B281 and with a build of the fork that has the same fix) | offline |
| Visible? | the error screen opens only where the profile menu's title-update query (`uiprofilemenu` native 18) answers "not found"; on PC 1.1 that native returns the constant 2 (`0x798580`), so the screen is never built. Script 23339 has no opener in the DLC data on either platform. The rule restores Xbox values; nothing changes on screen in the shipped game | offline |

'''
EN_202_BEFORE = '## 21. Input\n'
EN_202 = '''### 20.2 HUD weapon icon, weapon kind 5 (golden shotgun)

| Item | PC | Level |
|---|---|---|
| Function | `0x77bd80` (TU `0x8247dbc0`, retail `0x82478168`): the name of the weapon in Lara's hand for the HUD (`uigamedata`); the HUD shows no text, the name picks the weapon icon. Choice byte player state `+0x50d`: 0 = `wp_handgun`, 2 = `wp_thorhammer`, 1 = the weapon in slot 1, named by its kind (byte `+4` of the weapon data, query `0x36`) | offline |
| Kinds | 0 `wp_uzi`, 1 `wp_shotgun`, 2 `wp_assault_rifle`, 3 `wp_tranq`, 4 `wp_speargun`; the TU adds 5 `wp_dlc_gold_shotgun` (TU `cmplwi 5`, sixth case `0x8247dd10`, the only code reference of that name in the TU image). PC 1.1 and retail compare with 4; kind 5 takes the default branch `0x77bf35` = `wp_handgun` | offline |
| Ammunition | the golden shotgun uses ammunition kind 1 (the shotgun's); the ammunition functions behind `larabase` 11 / 12 (`0x777950` / `0x777a10`) take kinds 0..5 and need no change | offline |
| Search | TU against retail: of the call sites of query `0x36` (TU 65, retail 68) three read byte `+4` right after it and only this one tests a kind limit; compares with 5 after that byte and changed constants 4 -> 5 / 5 -> 6 add no other weapon-kind place. Tables indexed by the kind without a compare are not ruled out | offline |
| Fix | exe entry `ours.tu77bd80` (`docs/EXE_PATCHES.md`): compare 5, sixth table entry in the int3 padding, case + name in the `.text` zero tail | in game 2026-12-07 (fork, DLC 1): golden shotgun, pistols and shotgun each show their own icon |

'''

# ---------------------------------------------------------------- docs/DATA_FIXES.md
DF_AFTER = '| `tools/doppel_costume_clone.py` | - | #18 | DLCs | offline |\n'
DF_ROW = ('| D.uidebug | init blocks of `uidebugtext` script members / arguments / locals (native type 8:91): the golden '
          "shotgun's unlock screen `dlc_dungeon` 23339 member 2, 45 countdown digits of the \"title update missing\" "
          'error screen in 24 unit DRMs | conversion | no base sample for the userType: flags, floats and colours '
          'converted as u16 halves with the first half Symbol-mapped (B281: 415 words in 46 members, 19 script ids); '
          'nothing visible on PC 1.1 (these screens are never opened there) | `script_learn.uidebug_words` (converter, '
          'new conversions); `tools/uidebugtext_fix.py` scan / fix (finished trees, same rule) | 2026-12-06 | this PR | '
          'DLCs | offline |\n')

# ---------------------------------------------------------------- docs/FINDINGS.md (appended)
FI_APPEND = '''
## Golden shotgun (DLC 1 reward 219, Dec 2026)
Detail: `docs/ENGINE.md` 7.2 and 20.2, `docs/EXE_PATCHES.md` `ours.tu77bd80`.
* HUD icon: `0x77bd80` names the weapon in hand by its kind, and the name picks the HUD icon; PC 1.1 knows kinds 0..4,
  the TU adds kind 5 = `wp_dlc_gold_shotgun`. Without it the HUD shows the pistols' icon while the golden shotgun is in
  hand. Exe entry `ours.tu77bd80`: compare 5, sixth table entry in the int3 padding after the table, case + name in the
  `.text` zero tail (no new section). In game 2026-12-07 (fork, DLC 1): golden shotgun, pistols and shotgun each show
  their own icon, from the exe alone.
* uidebugtext init blocks: the learned script table has no base sample for `uidebugtext` (Xbox userType 329), so the
  converter Symbol-mapped the first u16 of flags, floats and colours. B281: 415 wrong words in 46 members of 24 unit
  DRMs (`dlc_dungeon` 23339 member 2: 10; 45 countdown digits of the title-update error screen: 9 each).
  `tools/script_learn.py` `uidebug_words` classes them by the PC layout; nothing outside these leaves changes. PC 1.1
  never shows these screens, so the fix restores Xbox values without a visible change. For a finished tree:
  `tools/uidebugtext_fix.py` (`scan` B281: 415 words in 24 DRMs; `fix`, re-scan 0; only these words differ).
* Loading screen, for a port of the title-update version of generalbank script 6 (PC 1.1 and B281 carry the PC
  script, which has no golden-shotgun entry): at the TU offsets the entry's label text id is TU 1287 -> PC 5172 (the
  weapon's name), its label binding path TU [16417, 361] -> PC [16897, 363] (member renamed by the converter's
  DLC Symbol shift, field 361 -> 363), and its binding count stays 1. A converter that cannot map 16417 keeps the raw
  value and, if it treats the count as a glyph-list count, zeroes it (seen in the fork's port).
'''

# ---------------------------------------------------------------- docs/TRU-Knowledge.md
TK_SCRIPTS_AFTER = ('| In game | With the same correction on our own data the machine room passed, the checkpoint was saved '
                    'and DLC 2 was played to the end | in game | ENGINE 7.1 |\n')
TK_SCRIPTS = ('| Debug text boxes | A few DLC screens carry a small debug text box whose settings (on / off, size, colours) '
              'had no example in the base game for the converter to learn from; it turned half of each value into a name '
              'number. B281 has 415 such values in 24 DLC files; a converter rule now takes them as the PC stores its own '
              'debug text box, and a fix tool corrects them in an already converted tree | offline | ENGINE 7.2 |\n'
              '| Visible? | These boxes belong to screens the PC game never opens (a "title update missing" error screen and '
              "the golden shotgun's unlock screen), so nothing changes on screen | offline | ENGINE 7.2 |\n")
TK_EXE_AFTER = ('| Camera on a vein | While Lara hangs on a vein the title update switches the camera to a climbing mode; '
                'PC 1.1 keeps the normal mode | in game | EXE_PATCHES ours.tu5e7db0 |\n')
TK_EXE = ('| Golden shotgun in the HUD | The title update taught the HUD one more weapon kind, the golden shotgun; PC 1.1 '
          "shows the pistols' icon while it is in hand. A small exe change adds the sixth kind as the title update has it; "
          'with it each weapon shows its own icon | in game | EXE_PATCHES ours.tu77bd80, ENGINE 20.2 |\n')

# ---------------------------------------------------------------- docs/INVESTIGATION.md (appended)
IN_APPEND = '''
## 13. Golden shotgun (DLC 1 reward 219)

* `ours.tu77bd80` (HUD icon, kind 5): tables that pick something by weapon kind without a compare (holster, model) were
  not searched for kind 5.
* B284: the fix tool `tools/uidebugtext_fix.py` was run on B281 only (B284 is not available to us); `scan` on B284 tells
  whether the 415 words are still there.
* How the Xbox offers the weapon: in the data read so far nothing gives it by code - the reward code sets the reward
  bit and counters only, script 23339 (the unlock screen) has no opener, and the weapon comes into the hand only by its
  name (loading-screen choice list, PDA). `docs/STATUS.md` says "unlocked after all treasures"; no matching rule was
  found. A source for that line would help.
* Loading screen: only relevant once the title-update version of generalbank script 6 is ported (FINDINGS "Golden
  shotgun").
'''


def git_show(path):
    r = subprocess.run(['git', 'show', 'origin/main:' + path], cwd=ROOT, capture_output=True)
    if r.returncode != 0: raise SystemExit('git show failed for %s: %s' % (path, r.stderr.decode(errors='replace')))
    return r.stdout.decode('utf-8')


def eol(text):
    return '\r\n' if '\r\n' in text else '\n'


def replace_once(text, old, new, path, errors):
    n = text.count(old)
    if n != 1:
        errors.append('%s: anchor found %d times: %r' % (path, n, old[:70])); return text
    return text.replace(old, new)


def edit(path, repl=(), append=None, errors=None):
    src = git_show(path)
    nl = eol(src)
    out = src
    for old, new in repl:
        out = replace_once(out, old.replace('\n', nl), new.replace('\n', nl), path, errors)
    if append is not None:
        if not out.endswith(nl): out += nl
        out += append.replace('\n', nl)
    return src, out, nl


def entry_text(entry_path, nl):
    entry = json.load(open(entry_path, encoding='utf-8'))
    body = json.dumps(entry, indent=1, ensure_ascii=False)
    return nl.join('  ' + line for line in body.split('\n'))


def main(argv):
    entry_path = os.path.join(HERE, 'entry_tu77bd80.json')
    if argv[:1] == ['--entry']: entry_path = argv[1]
    errors, files = [], {}
    files['tools/script_learn.py'] = edit('tools/script_learn.py', [(SL_UT, SL_UT_NEW), (SL_CONV, SL_CONV_NEW)],
                                          errors=errors)
    js = git_show('docs/data/exe_patches.json'); nl = eol(js)
    anchor = '  }' + nl + ' ],' + nl + ' "profiles": {'
    js_new = replace_once(js, anchor, '  },' + nl + entry_text(entry_path, nl) + nl + ' ],' + nl + ' "profiles": {',
                          'docs/data/exe_patches.json', errors)
    files['docs/data/exe_patches.json'] = (js, js_new, nl)
    files['docs/EXE_PATCHES.md'] = edit('docs/EXE_PATCHES.md', EP_REPL, errors=errors)
    files['docs/ENGINE.md'] = edit('docs/ENGINE.md', [(EN_72_BEFORE, EN_72 + EN_72_BEFORE),
                                                      (EN_202_BEFORE, EN_202 + EN_202_BEFORE)], errors=errors)
    files['docs/FINDINGS.md'] = edit('docs/FINDINGS.md', append=FI_APPEND, errors=errors)
    files['docs/TRU-Knowledge.md'] = edit('docs/TRU-Knowledge.md', [(TK_SCRIPTS_AFTER, TK_SCRIPTS_AFTER + TK_SCRIPTS),
                                                                    (TK_EXE_AFTER, TK_EXE_AFTER + TK_EXE)], errors=errors)
    files['docs/INVESTIGATION.md'] = edit('docs/INVESTIGATION.md', append=IN_APPEND, errors=errors)
    files['docs/DATA_FIXES.md'] = edit('docs/DATA_FIXES.md', [(DF_AFTER, DF_AFTER + DF_ROW)], errors=errors)
    tool = open(os.path.join(HERE, 'uidebugtext_fix.py'), encoding='utf-8').read().replace('\r\n', '\n')
    files['tools/uidebugtext_fix.py'] = (None, tool, '\n')          # new file
    try: json.loads(js_new)
    except ValueError as exc: errors.append('exe_patches.json does not parse after the edit: %s' % exc)
    if errors:
        for e in errors: print('ERROR', e)
        return 1
    for path, (src, new, nl) in files.items():
        for top, data in ((BASE_DIR, src), (NEW_DIR, new)):
            if data is None: continue
            p = os.path.join(top, *path.split('/'))
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, 'w', encoding='utf-8', newline='') as handle: handle.write(data)
        print('%-26s eol %-4s lines %5d -> %5d' % (path, 'CRLF' if nl == '\r\n' else 'LF', (src or '').count('\n'),
                                                    new.count('\n')))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
