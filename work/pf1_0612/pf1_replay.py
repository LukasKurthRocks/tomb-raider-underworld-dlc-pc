"""PF1 (2026-12-06): replay steps FROM..TO of tools/generalbank_build.py with its own plan (steps()), reusing the
outputs of steps 1-5, 8 and 10 of an earlier full run (the two generic-store converters and the extractions take
minutes and do not depend on step 6). The step outputs of SRC are copied once into OUT/steps; every replayed step runs
the same tool with the same arguments as the pipeline; md5 of each output and the EXPECT checks are printed.

Usage (from the repository root; split into ranges to stay inside the runner's time limit):
  ../bin/pyt -t 110 work/pf1_0612/pf1_replay.py OUT_DIR SRC_DIR [--port-fixes] [--from N] [--to N]
  e.g. OUT_DIR work/rebuild/pf1_gb_portfixes, SRC_DIR work/rebuild/generalbank_build
"""
import sys, os, shutil, subprocess, hashlib, time
T = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools')
sys.path.insert(0, T)
import generalbank_build as GB

REUSED = (1, 2, 3, 4, 5, 8, 10)


def md5(p):
    return hashlib.md5(open(p, 'rb').read()).hexdigest()


def main(argv):
    pf = '--port-fixes' in argv; argv = [a for a in argv if a != '--port-fixes']
    lo, hi = 1, 99
    if '--from' in argv: k = argv.index('--from'); lo = int(argv[k + 1]); del argv[k:k + 2]
    if '--to' in argv: k = argv.index('--to'); hi = int(argv[k + 1]); del argv[k:k + 2]
    out_dir, src_dir = argv
    st = os.path.join(out_dir, 'steps'); out = os.path.join(out_dir, 'mods', 'generalbank.drm')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    plan = GB.steps('work/rebuild/b138_pristine/mods/generalbank.drm', st, out, True, pf)
    src_plan = GB.steps('work/rebuild/b138_pristine/mods/generalbank.drm', os.path.join(src_dir, 'steps'), 'unused', True)
    for (n, title, cmd, made, env), (_, _, _, smade, _) in zip(plan, src_plan):
        if n in REUSED:
            if not os.path.isfile(made):
                os.makedirs(os.path.dirname(made), exist_ok=True); shutil.copyfile(smade, made)
                print('[%2d] reused %s md5 %s' % (n, os.path.relpath(smade), md5(made)), flush=True)
            continue
        if not lo <= n <= hi: continue
        t0 = time.time()
        e = dict(os.environ); e.update(env or {})
        r = subprocess.run([sys.executable, '-u', '-I', '-X', 'utf8', os.path.join(T, cmd[0])] + list(cmd[1:]), env=e,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace')
        open(os.path.join(out_dir, 'replay_log.txt'), 'a', encoding='utf-8').write(
            '[%2d] %s: %s\n%s' % (n, title, ' '.join(cmd), r.stdout))
        if r.returncode != 0 or not os.path.isfile(made):
            print('[%2d] %s FAILED exit %d' % (n, title, r.returncode)); print(r.stdout[-2000:]); return 1
        print('[%2d] %s -> md5 %s (%.0f s)' % (n, title, md5(made), time.time() - t0), flush=True)
        if n == 21: print('     step 21 vs EXPECT21%s: %s' % ('_PF' if pf else '', md5(made) == (GB.EXPECT21_PF if pf else GB.EXPECT21)))
        if n == 22: print('     step 22 vs EXPECT22%s: %s' % ('_PF' if pf else '', md5(made) == (GB.EXPECT22_PF if pf else GB.EXPECT22)))
    if os.path.isfile(out) and hi >= 23:
        print('result md5 %s, vs EXPECT%s: %s' % (md5(out), '_PF' if pf else '', md5(out) == (GB.EXPECT_PF if pf else GB.EXPECT)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
