#!/usr/bin/env python3
# Local-only preparation of the Android build from the user's own PSP ISO (ULUS10537).
#   python3 tools/android_prepare.py --iso /path/to/game.iso [--assets] [--check]
# It reads the ISO (never copies or uploads it) and writes, next to the repository and git-ignored:
#   game/        EBOOT.OLD and overlays (patched) - what the app imports with its "game" folder button
#   generated/   programa.json + src/*.cpp, *.h - the recompiled game; the Android CMake compiles generated/src when it exists
#   assets/      only with --assets: the extracted assets (the app's "assets" folder)
# Nothing here is committed: .gitignore covers all of it. The same steps as tools/build_from_iso.py up to "traducir", without its
# Windows-only compile/launcher steps (the NDK compiles the generated sources as part of the APK build).
# Gradle runs this by itself when the ISO is given as the property ttt.iso (local.properties or -Pttt.iso=...) or TTT_ISO.
import argparse, os, subprocess, sys

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--iso', default=os.environ.get('TTT_ISO', ''))
    ap.add_argument('--assets', action='store_true', help='also extract assets/ (slow; needed once, the app imports them)')
    ap.add_argument('--check', action='store_true', help='only report whether generated/src is current; run nothing')
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--eboot', default=os.environ.get('TTT_EBOOT', ''), help='decrypted EBOOT (ELF) when the ISO\'s own is encrypted')
    a = ap.parse_args()
    src = os.path.join(REPO, 'generated', 'src')
    have = os.path.isfile(os.path.join(src, 'tablas.cpp')) and os.path.isfile(os.path.join(src, 'game_data.cpp'))
    if a.check:
        print('generated/src: %s' % ('present' if have else 'missing'))
        return 0 if have else 2
    if not a.iso or not os.path.isfile(a.iso):
        print('android_prepare: no ISO (use --iso, TTT_ISO or ttt.iso); the Android shell build does not need it', file=sys.stderr)
        return 3
    cmd = [sys.executable, os.path.join(REPO, 'tools', 'build_from_iso.py'), '--iso', a.iso, '--root', REPO, '--until', 'traducir', '--resume']
    if a.eboot:
        cmd += ['--eboot', os.path.abspath(a.eboot)]
    if a.force:
        cmd.remove('--resume'); cmd.append('--force')
    print('$ ' + ' '.join(cmd), flush=True)
    r = subprocess.call(cmd, cwd=REPO)
    if r:
        return r
    if a.assets:
        r = subprocess.call([sys.executable, os.path.join(REPO, 'tools', 'port_assets.py'), '--colors', 'all', '--iso', a.iso], cwd=REPO)
        if r:
            return r
    ok = os.path.isfile(os.path.join(src, 'tablas.cpp')) and os.path.isfile(os.path.join(src, 'game_data.cpp'))
    print('android_prepare: generated/src %s' % ('ready' if ok else 'NOT produced'))
    return 0 if ok else 4


if __name__ == '__main__':
    sys.exit(main())
