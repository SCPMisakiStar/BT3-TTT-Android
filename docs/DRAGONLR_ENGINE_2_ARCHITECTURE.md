# DragonLR Engine 2.0 — architecture and plan (draft, TTT / Android only)

Status: plan. Nothing in sections 3-6 is implemented yet; section 1 describes the code as it is today.

## Decision record
- The app contains **no game data**: no ISO, no EBOOT, no extracted assets, no code generated from the game.
- The engine only accepts an ISO whose main executable is **not encrypted**. Encrypted executables are rejected with a clear message. The engine does not decrypt anything and does not bundle keys.
- Everything else is derived on the phone from the user's ISO.
- Public branches never contain generated game code. The private pipeline remains only as a development aid.

## 1. Current state (measured / read from the repo)
- Pipeline: ISO -> patchers -> analyzer -> generated C++ -> NDK -> APK. The generated game code (~25.8 MB `.so`) and the decrypted `EBOOT.elf` (3.7 MB) are inside the private APK. APK 56.5 MB (CI log, private build).
- Import on device (Python, Chaquopy): ~567 s; paks ~310 s, audio ~120 s, patches ~64 s.
- Runtime: AArch64 fibers on one OS thread, CPU rasterizer (6 threads) + GLES/Vulkan presenter.
- Not compatible with the decision above: game code and EBOOT shipped in the APK.

## 2. Target layout
engine/ (shipped, game-agnostic): translator, runtime, VFS, HLE, presenters.
importer (on device): ISO validation, EBOOT check, cache generation.
cache (app-private storage): translated blocks, converted assets, ISO index.

## 3. Translator (replaces build-time C++)
- Decode MIPS/Allegrex into an IR (reuse `recompiler/analyzer`).
- Emit AArch64 blocks into executable memory, cache by block hash + engine version, persist to disk, size limit configurable.
- The existing interpreter is a verification oracle (compare block results in tests); it is not the execution path.
- Risk: executable memory on Android 10+ (W^X, `mmap` PROT_EXEC from app storage is blocked; anonymous RWX is allowed). Must be proven on the device first.

## 4. VFS
ISO9660 reader over SAF (`ContentResolver` file descriptor), block reads with an LRU cache, virtual paths, no full extraction. Converted formats (e.g. AT3 -> PCM) cached on first use.

## 5. Importer flow
pick ISO -> validate ISO9660 -> locate executable -> reject if encrypted -> index -> prepare only what needs conversion -> store ISO reference -> Start.

## 6. Size
No game code in the APK; Python replaced by native importer over time; strip symbols; compress libs.

## 7. Stages and verification
1. VFS block reader (unit-test on a synthetic ISO in CI; device test with the user's ISO).
2. Encrypted/plain executable detection.
3. Executable-memory probe on the device.
4. IR + first translated blocks vs interpreter in CI.
5. Boot to title with translated code (device).
Each stage is reported as: compiled / tested in CI / tested on device.

## 8. Risks
- Performance of a first-generation translator may be below the current static build.
- ISOs with encrypted executables (including the retail dump used so far) will not run until the user provides a plain one by their own means.
