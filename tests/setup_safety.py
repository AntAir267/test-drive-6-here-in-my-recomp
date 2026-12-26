#!/usr/bin/env python3
"""tests/setup_safety.py [--launcher PROGRAM --bundle DIR]: setup never deletes a player's own copy of the game.
On throwaway folders (a small stand-in for the game with the real TD6.exe, from GAME), each way of choosing a source:
what the player had must be unchanged afterwards. Without --launcher it runs tools/install.py --replace; with it, the
launcher's own setup (with a compiler that only fails: the copy step is what is tested)."""
import argparse, ctypes, functools, os, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ap = argparse.ArgumentParser(); ap.add_argument('--launcher'); ap.add_argument('--bundle'); a = ap.parse_args()
GAME = os.path.expanduser(os.environ.get('GAME', '~/.local/share/td6-native/game'))
os.makedirs(os.path.join(ROOT, 'work'), exist_ok=True)
T = tempfile.mkdtemp(prefix='setup.', dir=os.path.join(ROOT, 'work'))


def game(d, mark, readonly=False, exe=True):
    for n in ('LEVELS', 'cars', 'sound', 'objects', 'param'):
        os.makedirs(os.path.join(d, n)); open(os.path.join(d, n, 'x.zip'), 'w').write(mark + n)
    for n in ('frontend.zip', 'static.zip'):
        open(os.path.join(d, n), 'w').write(mark + n)
    if exe:
        shutil.copyfile(os.path.join(GAME, 'TD6.exe'), os.path.join(d, 'TD6.exe'))
    else:
        open(os.path.join(d, 'TD6.exe'), 'w').write('another program')
    if readonly:
        for r, ds, fs in os.walk(d, topdown=False):
            for f in fs: os.chmod(os.path.join(r, f), 0o444)
            os.chmod(r, 0o555)
    return d


WIN = os.name == 'nt'


def link(target, at):
    """a folder link: on Windows a junction, which needs no special rights and is what people make there"""
    if WIN:
        import _winapi; _winapi.CreateJunction(target, at)
    else:
        os.symlink(target, at)


def unreadable(p):
    """p can't be read while the returned thing is held: a copy stops there"""
    if WIN:
        k = ctypes.windll.kernel32; k.CreateFileW.restype = ctypes.c_void_p
        return k.CreateFileW(p, 0x80000000, 0, None, 3, 0, None)        # (shared with nobody)
    os.chmod(p, 0)


def snap(d):
    out = {}
    for r, ds, fs in os.walk(d):
        for x in ds: out[os.path.relpath(os.path.join(r, x), d)] = 'dir'
        for f in fs: out[os.path.relpath(os.path.join(r, f), d)] = open(os.path.join(r, f), 'rb').read()
    return out


@functools.cache
def bundle():
    """the real bundle, but for the compiler, which only fails"""
    b = T + '/bundle'; os.makedirs(b + '/zig')
    for n in os.listdir(a.bundle):
        x = os.path.join(os.path.abspath(a.bundle), n)
        if n in ('zig', 'lib', 'licenses'): continue
        (shutil.copytree if os.path.isdir(x) else shutil.copyfile)(x, os.path.join(b, n))
    if not WIN:                                             # (on Windows none at all, which fails as well)
        open(b + '/zig/zig', 'w').write('#!/bin/sh\nexit 1\n'); os.chmod(b + '/zig/zig', 0o755)
    return b


def setup(user, src):
    if not a.launcher:
        return subprocess.run([sys.executable, '-B', os.path.join(ROOT, 'tools/install.py'), src, '--to', user + '/game', '--replace'],
                              capture_output=True, text=True)
    return subprocess.run([os.path.abspath(a.launcher), '--setup-from', src, '--no-launch'], capture_output=True, text=True,
                          env=dict(os.environ, TD6_USER=user, TD6_BUNDLE=bundle(), SDL_VIDEO_DRIVER='offscreen'))


def case(name):
    d = os.path.join(T, name); user = d + '/user'; g = user + '/game'; os.makedirs(user)
    mine = d + '/mine'; os.makedirs(mine); want = hold = None      # want: the mark game/ must carry afterwards
    if name == 'fresh':
        game(mine, 'A'); src, want = mine, 'A'
    elif name == 'read-only-cd-twice':
        game(mine + '/InstData/GameData/Common', 'A', readonly=True); src, want = mine, 'A'; setup(user, src)
    elif name == 'game-links-to-mine-choose-mine':
        game(mine, 'A'); link(mine, g); src, want = mine, 'A'
    elif name == 'game-links-to-mine-choose-the-link':
        game(mine, 'A'); link(mine, g); src, want = g, 'A'
    elif name == 'game-links-to-mine-choose-another':
        game(mine, 'A'); link(mine, g); src, want = game(d + '/other', 'B'), 'B'
    elif name == 'a-link-inside-game':
        game(mine, 'A'); game(g, 'C'); link(mine, g + '/extra'); src, want = game(d + '/other', 'B'), 'B'
    elif name == 'choose-game-itself':
        mine = game(g, 'A'); src, want = g, 'A'
    elif name == 'cd-copy-kept-in-game':
        mine = g; game(g + '/InstData/GameData/Common', 'A'); open(g + '/readme.txt', 'w').write('rest of the CD'); src = g
    elif name == 'choose-a-folder-without-the-game':
        mine = game(g, 'A'); src, want = d + '/empty', 'A'; os.makedirs(src)
    elif name == 'choose-an-incomplete-copy':
        mine = game(g, 'A'); src, want = game(d + '/bad', 'B'), 'A'; shutil.rmtree(src + '/cars')
    elif name == 'choose-another-release':
        mine = game(g, 'A'); src, want = game(d + '/bad', 'B', exe=False), 'A'
    elif name == 'copy-stops-halfway':
        mine = game(g, 'A'); src, want = game(d + '/bad', 'B'), 'A'; hold = unreadable(src + '/sound/x.zip')
    elif name == 'copy-stops-halfway-game-a-link':
        game(mine, 'A'); link(mine, g); src, want = game(d + '/bad', 'B'), 'A'; hold = unreadable(src + '/sound/x.zip')
    elif name == 'stopped-between-the-renames':
        mine = game(g + '.setup-old', 'A'); src, want = d + '/empty', 'A'; os.makedirs(src); 
    elif name == 'build-folder-is-a-link':
        game(mine, 'A'); game(d + '/other', 'B'); link(mine, user + '/build'); src, want = d + '/other', 'B'
    before = snap(mine); r = setup(user, src)
    if hold: ctypes.windll.kernel32.CloseHandle(ctypes.c_void_p(hold))
    if name == 'stopped-between-the-renames': mine = g
    after = snap(mine); lost = [x for x in before if after.get(x) != before[x]]; bad = []
    if lost: bad.append('LOST %d of the player\'s %d files' % (len(lost), len(before)))
    got = open(g + '/frontend.zip').read()[:1] if os.path.exists(g + '/frontend.zip') else None
    if want and got != want: bad.append('game/ holds %s, wanted %s' % (got, want))
    if any('.setup-' in x for x in os.listdir(user)): bad.append('left over: %s' % os.listdir(user))
    return name, bad, (r.stdout + r.stderr).strip().splitlines()[-1:] if bad else []


NAMES = ['fresh', 'read-only-cd-twice', 'game-links-to-mine-choose-mine', 'game-links-to-mine-choose-the-link',
         'game-links-to-mine-choose-another', 'a-link-inside-game', 'choose-game-itself', 'cd-copy-kept-in-game',
         'choose-a-folder-without-the-game', 'choose-an-incomplete-copy', 'choose-another-release',
         'copy-stops-halfway', 'copy-stops-halfway-game-a-link', 'stopped-between-the-renames', 'build-folder-is-a-link']
if WIN:                                                     # (Wine has no junctions: those cases need real Windows)
    try: os.mkdir(T + '/a'); link(T + '/a', T + '/b')
    except OSError: skip = [n for n in NAMES if 'link' in n]; NAMES = [n for n in NAMES if n not in skip]; print('SKIPPED (no junctions here): ' + ', '.join(skip))
if a.launcher: bundle()
with ThreadPoolExecutor(5) as ex:
    res = list(ex.map(case, NAMES))
for n, bad, last in res:
    print('%-4s %s%s' % ('FAIL' if bad else 'ok', n, ': ' + '; '.join(bad) + ' ' + ' '.join(last)[:160] if bad else ''))
for r, ds, fs in os.walk(T):
    os.chmod(r, 0o755)
    for f in fs: os.chmod(os.path.join(r, f), 0o644)
shutil.rmtree(T)
f = sum(1 for x in res if x[1]); print('setup safety: %s' % ('%d of %d FAIL' % (f, len(res)) if f else 'PASS (%d cases)' % len(res))); sys.exit(1 if f else 0)
