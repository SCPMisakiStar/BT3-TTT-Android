# DragonLR data layout and resource layers (design + current status)

## What exists today (audited)
- Runtime asset loader: `runtime/disc/disc.h` reads the extracted `assets/` tree (Packfile entries as files) and already has a mod
  layer: `runtime/disc/mods.h` (`mods_root_of`, `mods_fopen`, `mods.cfg`) that lets mod files take priority over `assets/`.
  main.inc takes the root from an environment value, default `../../assets`.
- Everything the runtime needs from the game besides the generated C++: `game/EBOOT.OLD` (+ `.60`) and `game/overlays/*.elf`
  (loaded into memory as data/code images) and `assets/`.

## Target layout (inside `<files>/DragonLR`, private app storage)
| Layer | Folder | Written by | Survives app update |
|---|---|---|---|
| 3. original (extracted from the user's ISO) | `assets/`, `game/` | importer | yes (re-importable, deletable) |
| 2. DragonLR additions | `games/ttt/` (bundled with the APK, overwritten on update) | APK | replaced |
| 1. user / mod changes | `mods/` (mods.h layer) | user, in-game tools | yes |
Lookup priority: 1 -> 2 -> 3. The ISO is only ever read.

## Status
- Done: importer into layer 3 (`tools/android_import.py`), versioned code folders, delete-data, free-space check.
- NOT done: pointing the runtime's mod root at `<files>/DragonLR/mods` on Android (today it defaults to `../../assets`), a stable module
  interface for new mechanics (the hook points in `runtime/core/hooks/*.inc` and `recomp.txt` hooks/wrappers are the real extension
  points today), and any test of the above on a device.
