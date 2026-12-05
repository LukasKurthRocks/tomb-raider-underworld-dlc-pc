"""Whole-level budget of a set of unit DRMs (read-only; AL1 2026-12-05: can a whole level stay loaded and visible?).

For every unit DRM of the given folders (PC, little endian; *_map.drm skipped) this prints
  * file size, decoded size, section bytes by type (5 texture, 6 wave, 12 mesh / other),
  * unit id (Level +0x4c), Level +0x2c (bit 0x100000 = connect to any loaded unit), portals and the auto-load set
    (unit-DTP portal record flag byte +0xb bit 0, as STREAM_LevelLoadAdjacentUnits 0x5d2940),
  * streamgroup record count (Level +0x90 table) and the streamgroup files `<sgdir>/<unit>_*.drm` with their sizes,
  * the environment block (Level +0x70): fog colour bytes +0x18.., floats +0x38 / +0x3c / +0x40 (fog), +0x44 / +0x48 /
    +0x4c (under water), s32 +0x78 and floats +0x7c / +0x80, +0x8c / +0x90, +0x1e0 / +0x1e8,
  * the "fast level load" byte ([[Level+0x70]+0x2b4]+0xb),
and with --from UNIT the portal hop distance of every unit (breadth first over all portals) and the slot count a
whole-level load would need. With --exe EXE the PE header's large-address-aware flag is printed.

Usage (from the repository root):
  ../bin/pyt -t 110 work/al1_0512/level_budget.py DIR [DIR ...] [--prefix a,b] [--names u1,u2] [--sg SGDIR]
      [--from UNIT] [--exe EXE] [--out FILE] [--sgdecode]
      --sgdecode: also decode the streamgroup files of the read units and sum their section bytes (slow)
Also printed: intros (placed instances, Intro 0x90 B) and distinct object ids (Intro +0x50) per unit and over all units.
"""
import sys, os, struct, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
import drm, drm_reloc as R, unit_ids as U

OUT = []


def say(s=''):
    OUT.append(s)
    print(s)


def f32(d, o):
    return struct.unpack_from('<f', d, o)[0] if o + 4 <= len(d) else float('nan')


def load(path):
    blob = open(path, 'rb').read()
    raw = drm.cdrm_decode(blob, 'le')
    h, secs = drm.sections_with_data(raw, 'le')
    L = U.level_info(secs, 'le')
    if L is None or len(secs[0]['data']) < 0x94: return None
    d0 = secs[0]['data']
    u = dict(file=len(blob), raw=len(raw), nsec=len(secs))
    by = collections.Counter()
    for s in secs: by[s['type']] += s['size']
    u['bytype'] = by
    u['id'] = struct.unpack_from('<I', d0, 0x4c)[0]
    u['f2c'] = struct.unpack_from('<I', d0, 0x2c)[0]
    dflag = {}
    for si, o in L['dportals']:
        d = secs[si]['data']
        dflag[struct.unpack_from('<H', d, o + 8)[0]] = d[o + 0xb]
    ports = []
    for si, o in L['portals']:
        d = secs[si]['data']
        name = d[o:o + 128].split(b'\0', 1)[0].decode('latin-1').split('\\')[-1].lower()
        to_id, own, dest = struct.unpack_from('<3h', d, o + 0x80)
        ports.append((name, own, dflag.get(own & 0xffff)))
    u['ports'] = ports
    u['intros'] = len(L['intros'])
    u['objs'] = set(struct.unpack_from('<H', secs[si]['data'], o + 0x50)[0] for si, o in L['intros'])
    u['sg'] = U.streamgroup_count(secs, 'le')
    ext = {so: (si, do) for si, so, do in R.parse(secs[0]['reloc'], 'le').external}
    u['env'] = None
    if 0x70 in ext:
        si, do = ext[0x70]
        e = secs[si]['data'][do:]
        ev = dict(rgb=tuple(e[0x18:0x1b]), uw=tuple(e[0x1c:0x1f]),
                  fog=(f32(e, 0x38), f32(e, 0x3c), f32(e, 0x40)), uwf=(f32(e, 0x44), f32(e, 0x48), f32(e, 0x4c)),
                  i78=struct.unpack_from('<i', e, 0x78)[0] if len(e) >= 0x7c else None,
                  f7c=(f32(e, 0x7c), f32(e, 0x80)), f8c=(f32(e, 0x8c), f32(e, 0x90)),
                  f1e0=(f32(e, 0x1e0), f32(e, 0x1e8)), fast=None)
        ri = {so: (ti, to) for ti, so, to in R.parse(secs[si]['reloc'], 'le').external}
        rint = dict(R.parse(secs[si]['reloc'], 'le').internal)
        if do + 0x2b4 in ri:
            ti, to = ri[do + 0x2b4]
            ev['fast'] = secs[ti]['data'][to + 0xb]
        elif do + 0x2b4 in rint:
            ev['fast'] = secs[si]['data'][rint[do + 0x2b4] + 0xb]
        u['env'] = ev
    return u


def main(argv):
    if not argv: sys.exit(__doc__)
    opt = dict(prefix=None, names=None, sg=None, frm=None, exe=None, out=None, sgdecode=False)
    key = {'--prefix': 'prefix', '--names': 'names', '--sg': 'sg', '--from': 'frm', '--exe': 'exe', '--out': 'out'}
    dirs = []
    i = 0
    while i < len(argv):
        if argv[i] == '--sgdecode': opt['sgdecode'] = True; i += 1; continue
        if argv[i] in key: opt[key[argv[i]]] = argv[i + 1]; i += 2; continue
        dirs.append(argv[i]); i += 1
    prefixes = [p.lower() for p in opt['prefix'].split(',')] if opt['prefix'] else []
    names = [p.lower() for p in opt['names'].split(',')] if opt['names'] else []
    files = {}
    for dd in dirs:
        for n in sorted(os.listdir(dd)):
            ln = n.lower()
            if not ln.endswith('.drm') or ln.endswith('_map.drm'): continue
            if prefixes and not any(ln.startswith(p) for p in prefixes): continue
            if names and ln[:-4] not in names: continue
            files[ln[:-4]] = os.path.join(dd, n)
    units = {}
    for n, p in sorted(files.items()):
        try:
            u = load(p)
        except Exception as ex:
            say('%s: not read (%s)' % (n, ex)); continue
        if u is not None: units[n] = u
    sgfiles = {}
    if opt['sg']:
        for n in sorted(os.listdir(opt['sg'])):
            if n.lower().endswith('.drm'): sgfiles[n.lower()[:-4]] = os.path.getsize(os.path.join(opt['sg'], n))
    say('%d unit DRMs read' % len(units))
    tot = collections.Counter()
    allobjs = set()
    for n, u in sorted(units.items()):
        auto = sorted(set(q[0] for q in u['ports'] if q[2] is not None and q[2] & 1))
        allp = sorted(set(q[0] for q in u['ports']))
        mine = {k: v for k, v in sgfiles.items() if k.startswith(n + '_') and not any(
            k.startswith(m + '_') for m in units if m != n and m.startswith(n) and len(m) > len(n))}
        by = u['bytype']
        say('== %s id %d  file %.1f MB  decoded %.1f MB (%d sections: tex %.1f, wave %.1f, other %.1f MB)' % (
            n, u['id'], u['file'] / 1e6, u['raw'] / 1e6, u['nsec'], by[5] / 1e6, by[6] / 1e6,
            (sum(by.values()) - by[5] - by[6]) / 1e6))
        say('   Level+0x2c 0x%08x%s  portals %d -> %s  auto-load %s' % (
            u['f2c'], ' CONNECT-ANY' if u['f2c'] & 0x100000 else '', len(u['ports']), ', '.join(allp) or '-',
            ', '.join(auto) or '-'))
        say('   streamgroup records %s; files %d = %.1f MB: %s' % (
            u['sg'], len(mine), sum(mine.values()) / 1e6, ', '.join(sorted(mine)) or '-'))
        say('   intros %d, distinct object ids %d' % (u['intros'], len(u['objs'])))
        allobjs |= u['objs']; tot['intros'] += u['intros']
        ev = u['env']
        if ev:
            say('   env: fog rgb %s  +0x38/3c/40 %.0f / %.0f / %.0f  underwater rgb %s +0x44/48/4c %.0f / %.0f / %.0f' % (
                ev['rgb'], *ev['fog'], ev['uw'], *ev['uwf']))
            say('        +0x78 %s  +0x7c/80 %.4g / %.4g  +0x8c/90 %.4g / %.4g  +0x1e0/1e8 %.4g / %.4g  fast-load byte %s' % (
                ev['i78'], *ev['f7c'], *ev['f8c'], *ev['f1e0'], ev['fast']))
        tot['file'] += u['file']; tot['raw'] += u['raw']; tot['tex'] += by[5]; tot['wave'] += by[6]
        tot['sgfile'] += sum(mine.values()); tot['sgn'] += len(mine)
    say('TOTAL %d units: files %.1f MB, decoded %.1f MB (tex %.1f, wave %.1f); streamgroup files %d = %.1f MB (compressed)' % (
        len(units), tot['file'] / 1e6, tot['raw'] / 1e6, tot['tex'] / 1e6, tot['wave'] / 1e6, tot['sgn'], tot['sgfile'] / 1e6))
    say('intros (placed instances) %d; distinct object ids over all units %d (object tracker 0xdb7400 has 204 entries)' % (
        tot['intros'], len(allobjs)))
    if opt['sgdecode'] and opt['sg']:
        dec = collections.Counter()
        for n in sorted(os.listdir(opt['sg'])):
            ln = n.lower()
            if not ln.endswith('.drm') or not any(ln.startswith(m + '_') for m in units): continue
            raw = drm.cdrm_decode(open(os.path.join(opt['sg'], n), 'rb').read(), 'le')
            h, secs = drm.sections_with_data(raw, 'le')
            dec['raw'] += len(raw); dec['n'] += 1
            for s in secs: dec[s['type']] += s['size']
        say('streamgroups decoded: %d files %.1f MB (tex %.1f MB, mesh type 12 %.1f MB)' % (
            dec['n'], dec['raw'] / 1e6, dec[5] / 1e6, dec[12] / 1e6))
    if opt['frm']:
        a = opt['frm'].lower()
        dist = {a: 0}; q = collections.deque([a])
        while q:
            x = q.popleft()
            if x not in units: continue
            for name, own, flag in units[x]['ports']:
                if name not in dist: dist[name] = dist[x] + 1; q.append(name)
        say('hops from %s: %s' % (a, ', '.join('%s %d%s' % (k, v, '' if k in units else ' (no file)') for k, v in sorted(dist.items(), key=lambda t: t[1]))))
        say('reached %d of %d units; slots needed for all reached: %d of 32' % (
            len([k for k in dist if k in units]), len(units), len(dist)))
        say('not reached by portals: %s' % (', '.join(sorted(k for k in units if k not in dist)) or '-'))
    if opt['exe']:
        pe = open(opt['exe'], 'rb').read(0x400)
        off = struct.unpack_from('<I', pe, 0x3c)[0]
        ch = struct.unpack_from('<H', pe, off + 22)[0]
        say('exe characteristics 0x%04x: large address aware %s' % (ch, 'YES' if ch & 0x20 else 'no'))
    if opt['out']:
        with open(opt['out'], 'w', encoding='utf-8', newline='\n') as f:
            f.write('\n'.join(OUT) + '\n')


if __name__ == '__main__':
    main(sys.argv[1:])
