# DragonLR

**DragonLR** is an unofficial Android adaptation project intended to bring two independent recompilation projects to Android:

- **Dragon Ball Z: Budokai Tenkaichi 3** — based on [Tenkaichi3Decomp](https://github.com/z3xox/Tenkaichi3Decomp).
- **Dragon Ball Z: Tenkaichi Tag Team** — based on [TTTRecomp](https://github.com/MarquitoK/TTTRecomp).

The goal is to support ARM64 Android phones and tablets, with touchscreen controls and external gamepads.

> **Development status:** Android porting work is in its planning and initial setup stage. Compatibility and performance have not yet been demonstrated on Android devices.

## Project principles

- Keep the two upstream projects' attributions and applicable license notices.
- Keep platform-specific Android changes separate from upstream Windows/Linux code where practical.
- Run the recompiled game as native ARM64 C++ built with the Android NDK; DragonLR does not run a PSP emulator or a MIPS instruction interpreter.
- Do not distribute game disc images, extracted game assets, or other copyrighted game data.
- Users must provide their own legally obtained game copies. Compatibility with particular regions and revisions will be documented after testing.
- Document third-party dependencies and their licenses.

## Upstream projects

| Game | Upstream project | Upstream repository |
|---|---|---|
| Budokai Tenkaichi 3 | Tenkaichi3Decomp | https://github.com/z3xox/Tenkaichi3Decomp |
| Tenkaichi Tag Team | TTTRecomp | https://github.com/MarquitoK/TTTRecomp |

The upstream README is preserved locally as [README-TTTRecomp.md](README-TTTRecomp.md) for source reference only; it documents the original Windows project, not DragonLR's Android build process.

## License

Original DragonLR contributions in this repository are offered under **GNU GPL v3.0**; see [LICENSE](LICENSE).

This project also intends to reuse or adapt components from upstream projects. Those components retain their applicable upstream license terms and copyright notices. In particular, the current Tenkaichi3Decomp port code includes AGPL-3.0-only-licensed portions as described in its README, while TTTRecomp is GPL-3.0. See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) for the preliminary license inventory.

The root GPL-3.0 file does not replace or erase the terms attached to separately licensed upstream components. The inventory must be checked against the exact upstream revisions and files actually incorporated.

## Disclaimer

DragonLR is an independent, unofficial fan project. It is not affiliated with, endorsed by, or sponsored by Bandai Namco Entertainment, Spike, Sony, or the original developers or rights holders. Dragon Ball and all related names, characters, and trademarks belong to their respective owners.
