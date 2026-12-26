"""The exact 0.2.4 Windows zip as a player has it (run.cmd unpacked it): set-up from the game folder, the build, an
off-screen race, then a start through the launcher in a real window (about 15 s). Exit 0 only when all pass.
--no-setup: a user folder already built (to try this script under Wine, where Zig can't compile)."""
import hashlib, os, platform, subprocess, sys, time
H = os.path.dirname(os.path.abspath(__file__)); B = os.path.join(H, 'a folder with spaces', 'td6-recomp'); U = os.path.join(H, 'user data')
G = os.path.join(H, 'game'); L = os.path.join(B, 'td6-recomp.exe'); X = os.path.join(U, 'bin', 'td6.exe'); bad = []
SHA = 'f782f1ab17e5a3cfe0e7e2ec9f3473d9804100195f15b43919b49dd04a2d2384'
rep = open(os.path.join(H, 'result.txt'), 'w')


def say(ok, text):
    line = '%-5s%s' % ({True: 'ok', False: 'FAIL', None: ''}[ok], text); print(line, flush=True); rep.write(line + '\n'); rep.flush()
    if ok is False: bad.append(text)


def tail(p, n=6):
    try: return ''.join('       ' + l for l in open(p, errors='replace').readlines()[-n:])
    except OSError as e: return '       ' + str(e)


def frames(p):
    try: return [l.split()[:3] for l in open(p) if l.strip()]
    except OSError: return []


def drew(p, how):
    """the log says Vulkan started, on which card; False with what it says instead"""
    try: v = [l.strip() for l in open(p, errors='replace') if 'Vulkan:' in l or 'FATAL' in l]
    except OSError as e: v = [str(e)]
    good = [l for l in v if '(%s), depth format' % how in l]
    say(bool(good) and not any('cannot' in l or 'FATAL' in l for l in v), 'graphics (%s): %s' % (how, (good or v or ['nothing in the log'])[0][:170]))


def snap(d):
    return sorted((os.path.relpath(os.path.join(r, f), d), os.path.getsize(os.path.join(r, f))) for r, _, fs in os.walk(d) for f in fs)


def go(args, env, minutes):
    t = time.time()
    try: rc = subprocess.run(args, env=dict(os.environ, TD6_USER=U, **env), stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT, timeout=60 * minutes).returncode
    except subprocess.TimeoutExpired: rc = 'stopped after %d min' % minutes
    return rc, time.time() - t


say(None, '%s, %s, %s cores' % (platform.platform(), platform.processor(), os.cpu_count()))
z = [f for f in os.listdir(H) if f.endswith('.zip')][0]
say(hashlib.sha256(open(os.path.join(H, z), 'rb').read()).hexdigest() == SHA, 'the zip is the finished 0.2.4-alpha')
if '--no-setup' not in sys.argv:
    before = snap(G); rc, s = go([L, '--setup-from', G, '--no-launch'], {}, 20)
    say(rc == 0 and os.path.exists(X), 'set-up and build: exit %s in %.0f s' % (rc, s))
    if rc: say(None, 'the end of setup.log:\n' + tail(os.path.join(U, 'setup.log'), 15))
    say(snap(G) == before, 'the chosen game folder is unchanged')
if os.path.exists(X):
    keys = '60:ESCAPE*3,120:ESCAPE*3,180:ESCAPE*3,240:ESCAPE*3,267:RETURN,307:RETURN,987:RETURN,1127:RETURN,1377:UP*1600,1577:LEFT*40,1777:RIGHT*70'
    h, lg, u = os.path.join(H, 'race.hash'), os.path.join(H, 'race.log'), os.path.join(H, 'race user')
    os.makedirs(u, exist_ok=True)
    rc, s = go([X, '--game', os.path.join(U, 'game'), '--user', u, '--test', '--frames', '1800', '--hash', h, '--logfile', lg], {'TD6_GPU_OFFSCREEN': '1', 'TD6_KEYS': keys}, 6)
    n = frames(h); want = frames(os.path.join(H, 'expected.hash'))
    say(rc == 0 and len(n) >= 1800, 'off-screen race: exit %s, %d of 1800 frames in %.0f s' % (rc, len(n), s))
    drew(lg, 'offscreen')
    d = next((i for i, (a, b) in enumerate(zip(n, want)) if a != b), None)
    say(None, 'against the Linux build: ' + ('identical' if n and len(n) == len(want) and d is None else 'differs from frame %s (not a failure by itself)' % (d if d is None else want[d][0])))
    if rc: say(None, 'the end of race.log:\n' + tail(lg))
    h2 = os.path.join(H, 'window.hash'); rc, s = go([L, '--test', '--frames', '400', '--hash', h2], {}, 2)   # (the launcher starts the game and leaves)
    t = time.time()
    while len(frames(h2)) < 400 and time.time() - t < 90: time.sleep(1)
    time.sleep(3)
    say(rc == 0 and len(frames(h2)) >= 400, 'through the launcher, in a window: %d of 400 frames' % len(frames(h2)))
    drew(os.path.join(U, 'last-run.log'), 'window')
if not os.path.exists(X): say(False, 'no built game, so no race')
say(None, 'RESULT: ' + ('FAIL: ' + '; '.join(bad) if bad else 'PASS')); rep.close(); sys.exit(1 if bad else 0)
