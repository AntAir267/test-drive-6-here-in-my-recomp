#!/bin/bash
# tests/launcher_sandbox.sh APPDIR USER: the download's launcher in a sandbox with its own process space (bubblewrap,
# as game launchers and containers use): the game must run to its end there, not end when the launcher does.
# APPDIR: the unpacked AppImage; USER: a scratch user folder it has built the game in (written to).
A=$(realpath "$1") U=$(realpath "$2"); rm -f "$U/sandbox.hash"
TD6_USER=$U TD6_GPU_OFFSCREEN=1 SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy timeout 100 \
    bwrap --ro-bind / / --dev-bind /dev /dev --proc /proc --bind "$U" "$U" --die-with-parent --unshare-pid --chdir "$U" \
    "$A/AppRun" --test --frames 400 --hash "$U/sandbox.hash" > "$U/sandbox.out" 2>&1
rc=$? n=$(cat "$U/sandbox.hash" 2>/dev/null | wc -l)
[ $rc = 0 ] && [ "$n" -ge 400 ] && { echo "launcher in a sandbox: PASS ($n frames)"; exit 0; }
echo "launcher in a sandbox: FAIL (exit $rc, $n of 400 frames)"; exit 1
