"""PFX (2026-12-06): install package for the uidebugtext init fix (PF1 section 6) - build and check, never installs.

build: for each named unit DRM, the word list comes from the same comparison as work/pf1_0612/pf1_uidebug_gate.py
  (every type-8 section of the Xbox file dlc:NAME converted by tools/script_learn.convert with TRUDLC_SCRIPT_UIDEBUG=off
  and on; a word is listed when off != on and the PC copy holds the off value = the installed error). Any gate violation
  stops the DRM. The words are written by tools/script_word_set.py (one call per script, each word checked against its
  old value first), chained IN -> OUT -> OUT. Word list per DRM: WORDS_DIR/NAME.txt ("sid off old new class", hex LE).
check: independent of the conversion - snapshot copy against the new file: same container, same raw (decoded) DRM
  size and header, same section list (type, id, size, flags, relocations), the writer reproduces the unchanged
  snapshot byte for byte (so the CDRM file size moves only with the re-compressed blocks), the differing words are exactly the listed ones, every listed word is a uidebugtext
  init leaf of the Xbox script (script_learn.uidebug_words) and the new word is the Xbox word in PC layout (s32 =
  byte-swapped, raw = the same bytes). Writes a md5 list (--out). Exit 1 on any failure.

Usage (from the repository root):
  ../bin/pyt -t 110 work/pfx_0612/pfx_build.py build PC_DIR NAME[,NAME...] MODS_DIR WORDS_DIR
  ../bin/pyt -t 110 work/pfx_0612/pfx_build.py check PC_DIR NAME[,NAME...] MODS_DIR WORDS_DIR --out REPORT
  ../bin/pyt -t 110 work/pfx_0612/pfx_build.py copy SRC DST MD5
  ../bin/pyt -t 110 work/pfx_0612/pfx_build.py manifest PC_DIR NAME[,NAME...] MODS_DIR EXTRA_NAME=BEFORE_PATH[,...] --out CSV
  ../bin/pyt -t 110 work/pfx_0612/pfx_build.py doccheck CSV DOC.md      (md5 table of a document against the manifest)
"""
import sys, os, struct, hashlib
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import drm_write as DW, drm_reloc as R, script_conv as SC, script_learn as SL, dlc_generic as DG
import script_func_list as FL, script_word_set as WS


def md5(path):
    return hashlib.md5(open(path, 'rb').read()).hexdigest()


def conv(xd, xr, ids, T, on):
    os.environ['TRUDLC_SCRIPT_UIDEBUG'] = '' if on else 'off'
    try:
        return SL.convert(xd, R.parse(xr, 'be'), ids, T)[0]
    finally:
        os.environ.pop('TRUDLC_SCRIPT_UIDEBUG', None)


def xbox_scripts(name):
    xs, _ = FL.sections('dlc:' + name)
    return [(sid, xd, xr) for t, sid, xd, xr in xs if t == 8]


def pc_scripts(path):
    D = DW.read(open(path, 'rb').read(), 'le')
    return D, {s.id: s for s in D.sections if s.type == 8}


def word_list(name, pc_path, ids, T):
    """[(sid, off, old, new, cls)] for one DRM; raises on a gate violation."""
    _, psec = pc_scripts(pc_path); out = []
    for sid, xd, xr in xbox_scripts(name):
        if sid not in psec or len(psec[sid].data) != len(xd): continue
        ud = SL.uidebug_words(xd, SC.walk(xd, R.parse(xr, 'be')))
        if not ud: continue
        off, on, pd = conv(xd, xr, ids, T, False), conv(xd, xr, ids, T, True), psec[sid].data
        for o in range(0, len(xd) // 4 * 4, 4):
            a, b, p = off[o:o + 4], on[o:o + 4], pd[o:o + 4]
            if a == b: continue
            if o not in ud: raise SystemExit('%s 8:%d +%#x changed outside uidebugtext' % (name, sid, o))
            if p == b: continue
            if p != a: raise SystemExit('%s 8:%d +%#x installed is neither off nor on' % (name, sid, o))
            out.append((sid, o, struct.unpack('<I', a)[0], struct.unpack('<I', b)[0], ud[o]))
    return out


def build(pc_dir, names, mods_dir, words_dir):
    T = SL.table(); ids = DG.DlcIds(); total = 0
    os.makedirs(words_dir, exist_ok=True)
    for name in names:
        src, dst = os.path.join(pc_dir, name), os.path.join(mods_dir, name)
        words = word_list(name, src, ids, T)
        if not words: raise SystemExit('%s: no words to fix' % name)
        with open(os.path.join(words_dir, name + '.txt'), 'w', newline='\n') as f:
            for sid, o, old, new, cls in words: f.write('%d %x %08x %08x %s\n' % (sid, o, old, new, cls))
        inp = src
        for sid in dict.fromkeys(w[0] for w in words):
            items = ','.join('%x=%08x:%08x' % (o, old, new) for s, o, old, new, _ in words if s == sid)
            WS.main([inp, dst, str(sid), items]); inp = dst
        total += len(words)
        print('%s: %d words in %d scripts, %s -> %s' % (name, len(words), len({w[0] for w in words}), md5(src), md5(dst)))
    print('built %d DRMs, %d words' % (len(names), total))
    return 0


def read_words(words_dir, name):
    out = {}
    for line in open(os.path.join(words_dir, name + '.txt')):
        sid, o, old, new, cls = line.split()
        out[(int(sid), int(o, 16))] = (int(old, 16), int(new, 16), cls)
    return out


def check_one(name, pc_dir, mods_dir, words_dir):
    """-> (errors, n_words, n_scripts, n_sections)"""
    src, dst = os.path.join(pc_dir, name), os.path.join(mods_dir, name)
    err = []; words = read_words(words_dir, name)
    sraw, draw = open(src, 'rb').read(), open(dst, 'rb').read()
    if (sraw[:4] == b'CDRM') != (draw[:4] == b'CDRM'): err.append('container differs (CDRM / raw)')
    su, du = DW.cdrm_decode(sraw, 'le'), DW.cdrm_decode(draw, 'le')
    if len(su) != len(du): err.append('raw DRM size %d != %d' % (len(su), len(du)))
    A = DW.read(sraw, 'le'); B = DW.read(draw, 'le')
    rt = A.write('le')       # the writer alone must reproduce the snapshot byte for byte
    if rt != su or (sraw[:4] == b'CDRM' and DW.cdrm_encode(rt, 'le') != sraw): err.append('snapshot round trip not byte-equal')
    if (A.names, A.pad, A.ver, A.u0, A.u1) != (B.names, B.pad, B.ver, B.u0, B.u1): err.append('DRM header differs')
    if len(A.sections) != len(B.sections): err.append('section count'); return err, 0, 0, 0
    got = {}; changed = set()
    for a, b in zip(A.sections, B.sections):
        if (a.type, a.id, len(a.data), a.flags, a.ver, a.spec, a.pad) != (b.type, b.id, len(b.data), b.flags, b.ver, b.spec, b.pad): err.append('section %d:%d head' % (a.type, a.id)); continue
        if a.reloc != b.reloc: err.append('section %d:%d relocations' % (a.type, a.id))
        if a.data == b.data: continue
        changed.add((a.type, a.id))
        if a.type != 8: err.append('non-script section %d:%d changed' % (a.type, a.id)); continue
        for o in range(0, len(a.data) // 4 * 4, 4):
            x, y = struct.unpack_from('<I', a.data, o)[0], struct.unpack_from('<I', b.data, o)[0]
            if x != y: got[(a.id, o)] = (x, y)
        if len(a.data) % 4 and a.data[-(len(a.data) % 4):] != b.data[-(len(a.data) % 4):]: err.append('tail bytes 8:%d' % a.id)
    if set(got) != set(words): err.append('differing words %d != listed %d' % (len(got), len(words)))
    for k, (x, y) in got.items():
        if k in words and words[k][:2] != (x, y): err.append('8:%d +%#x %08x -> %08x not as listed' % (k[0], k[1], x, y))
    xs = {sid: (xd, xr) for sid, xd, xr in xbox_scripts(name)}
    for (sid, o), (old, new, cls) in words.items():
        if sid not in xs: err.append('8:%d not in the Xbox file' % sid); continue
        xd, xr = xs[sid]; ud = SL.uidebug_words(xd, SC.walk(xd, R.parse(xr, 'be')))
        if ud.get(o) != cls: err.append('8:%d +%#x is not a uidebugtext %s leaf (%s)' % (sid, o, cls, ud.get(o)))
        xw = xd[o:o + 4]; want = xw[::-1] if cls == 's32' else xw
        if struct.pack('<I', new) != want: err.append('8:%d +%#x new %08x != Xbox %s' % (sid, o, new, xw.hex()))
    return err, len(words), len({k[0] for k in words}), len(changed)


def check(pc_dir, names, mods_dir, words_dir, out):
    lines = ['# name  md5_before(snapshot)  md5_after(new)  words  scripts  sections_changed  file_bytes_before/after  result']
    bad = 0; total = 0
    for name in names:
        err, nw, ns, nc = check_one(name, pc_dir, mods_dir, words_dir); total += nw
        res = 'ok' if not err else 'FAIL ' + '; '.join(err[:5])
        bad += bool(err)
        src, dst = os.path.join(pc_dir, name), os.path.join(mods_dir, name)
        lines.append('%s  %s  %s  %d  %d  %d  %d/%d  %s' % (name, md5(src), md5(dst), nw, ns, nc,
                                                       os.path.getsize(src), os.path.getsize(dst), res))
        print(lines[-1])
    lines.append('# %d DRMs, %d words, %d failed' % (len(names), total, bad))
    print(lines[-1])
    with open(out, 'w', newline='\n') as f: f.write('\n'.join(lines) + '\n')
    return 1 if bad else 0


def copy(src, dst, want):
    """Byte copy of a finished build (generalbank B) into the package, md5 checked on both sides."""
    if md5(src) != want: raise SystemExit('%s: md5 %s != %s - nothing copied' % (src, md5(src), want))
    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True); open(dst, 'wb').write(open(src, 'rb').read())
    print('%s -> %s md5 %s %s' % (src, dst, md5(dst), 'ok' if md5(dst) == want else 'MISMATCH'))
    return 0 if md5(dst) == want else 1


def manifest(pc_dir, names, mods_dir, extra, out):
    """Install manifest 'name;md5_before;md5_after' (CRLF): before = the file that must be installed now (the snapshot
    copy, or for extra NAME=PATH that path), after = the package file."""
    rows = [(n, os.path.join(pc_dir, n)) for n in names] + [tuple(x.split('=', 1)) for x in extra if x]
    lines = ['name;md5_before;md5_after']
    for n, before in rows:
        lines.append('%s;%s;%s' % (n, md5(before), md5(os.path.join(mods_dir, n))))
        print(lines[-1])
    with open(out, 'w', newline='\r\n') as f: f.write('\n'.join(lines) + '\n')
    print('%d files' % (len(lines) - 1))
    return 0


def doccheck(csv, doc):
    """Every manifest row must appear in the document as one line holding its name (with or without '.drm'), the full
    md5 after and the md5 before (in full, or its first 8 digits followed by '...')."""
    lines = open(doc, encoding='utf-8-sig').read().splitlines(); bad = 0; rows = 0
    for row in open(csv).read().splitlines()[1:]:
        n, before, after = row.split(';'); rows += 1
        stem = n[:-4] if n.endswith('.drm') else n
        hit = [l for l in lines if (('| %s |' % n) in l or ('| %s |' % stem) in l or ('| %s (' % stem) in l)
               and (before in l or before[:8] + '...' in l) and after in l]
        if len(hit) != 1: bad += 1; print('MISSING / AMBIGUOUS %s (%d lines)' % (n, len(hit)))
    print('%d manifest rows, %d not found exactly once in %s' % (rows, bad, doc))
    return 1 if bad else 0


def main(argv):
    out = None
    if '--out' in argv:
        k = argv.index('--out'); out = argv[k + 1]; del argv[k:k + 2]
    if argv and argv[0] == 'copy': return copy(argv[1], argv[2], argv[3])
    if argv and argv[0] == 'doccheck': return doccheck(argv[1], argv[2])
    if argv and argv[0] == 'manifest' and out: return manifest(argv[1], argv[2].split(','), argv[3], argv[4].split(','), out)
    cmd, pc_dir, names, mods_dir, words_dir = argv[0], argv[1], argv[2].split(','), argv[3], argv[4]
    if cmd == 'build': return build(pc_dir, names, mods_dir, words_dir)
    if cmd == 'check' and out: return check(pc_dir, names, mods_dir, words_dir, out)
    raise SystemExit(__doc__)


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
