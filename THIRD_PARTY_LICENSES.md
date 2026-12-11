# Third-party licenses and attribution

This is a **preliminary license inventory** based on the upstream README and license files reviewed on 2026-12-11. It is not a claim that every listed component has already been copied into DragonLR. Before importing code, record the exact upstream commit and verify the license of each file.

## Upstream projects

### Budokai Tenkaichi 3 — Tenkaichi3Decomp

Repository: https://github.com/z3xox/Tenkaichi3Decomp

The upstream README states:

- The port's own code is under **GNU Affero General Public License v3.0 only (AGPL-3.0-only)** for commits after `06e4671` (2026-10-14).
- Port code as it existed up to and including that commit was under the **MIT License**; MIT notices for those contributions remain relevant.
- The current upstream `LICENSE` is AGPL-3.0.
- The upstream `LICENSE-MIT` contains the historical MIT notice.
- The decompiled game code in `src/` and `include/` is identified by upstream as belonging to the game's rights holders, not as code that the port authors can license.

**Important:** Do not assume the decompiled game code in `src/` or `include/` is available for redistribution under AGPL or MIT. Do not copy or distribute those files unless their rights and permissions have been independently established. Preserve the upstream notices for any port code that is lawfully incorporated.

The upstream README also identifies these components:

| Component | Upstream location | License stated upstream |
|---|---|---|
| Dear ImGui | `port/third_party/` | MIT |
| newlib maths library | `port/third_party/` | BSD-style terms; see its included notices |

### Tenkaichi Tag Team — TTTRecomp

Repository: https://github.com/MarquitoK/TTTRecomp

The upstream source code is released under **GNU General Public License v3.0 (GPL-3.0)**. Preserve its copyright and license notices for any code incorporated into DragonLR.

The upstream README identifies these components:

| Component | Upstream location | License stated upstream |
|---|---|---|
| libjuice | `runtime/net/juice/` | Mozilla Public License 2.0 |
| stb_image | `runtime/third_party/stb_image.h` | Public domain or MIT; verify the file header |
| Source Sans 3 | `games/ttt/fonts/` | SIL Open Font License 1.1 |

The upstream setup downloads WinLibs GCC and Python from their official sources and says they are not redistributed by that repository.

## DragonLR licensing approach

- The root `LICENSE` applies to original DragonLR contributions that the project authors are entitled to license under GPL-3.0.
- GPL-3.0 and AGPL-3.0 code may be combined under the compatibility provisions of the GNU licenses, but the AGPL-specific conditions remain applicable to the AGPL-covered component and the combined distribution as required by the license.
- MIT-licensed material may be incorporated subject to retaining its copyright and permission notice.
- Each third-party dependency keeps its own license. Do not replace its license with the root GPL notice.
- The exact file-level inventory must be updated whenever upstream code or dependencies are added or upgraded.

## Review references

- https://github.com/z3xox/Tenkaichi3Decomp/blob/main/README.md
- https://github.com/z3xox/Tenkaichi3Decomp/blob/main/LICENSE
- https://github.com/z3xox/Tenkaichi3Decomp/blob/main/LICENSE-MIT
- https://github.com/MarquitoK/TTTRecomp/blob/main/README.md
- https://github.com/MarquitoK/TTTRecomp/blob/main/LICENSE

This document is informational and is not legal advice.
