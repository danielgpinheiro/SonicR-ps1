# Pins

Revisions and versions every result of the port depends on. Updated when one changes (last: 2026-12-10, P17).

| What | Value |
|---|---|
| Upstream source | `jnmartin84/sonic-r` @ `f131026` ("Update README.md", 2026-11-10); branch `ps1` starts there |
| SDK | `third_party/nugget` @ `65262fea9a7c256205aed25264a455fd3b557d50` (2026-12-07; P17's clean-clone proof and the user's guide `build.md` use it; was `56e2e254` at P14, `400f25b0c` at P03; tracks upstream, the workspace policy) |
| MIPS compiler | `mipsel-none-elf-gcc` 16.2.0 (`/opt/homebrew/bin`) |
| Host compiler | **Apple clang 21.0.0** (`/usr/bin/clang`) — see the note below |
| Host libraries | SDL2 2.32.74 (sdl2-compat), SDL2_mixer 2.8.2, miniupnpc 2.3.3 (Homebrew) |
| Python | 3.15.0 (tools use the standard library only) |
| Emulator | stock PCSX-Redux `0.1-12490-gd38183754` (`/Applications/PCSX-Redux.app`), instance `../pcsx-redux-sonicr`, GDB 3347, web 8107 |
| OpenBIOS image | `emu/pcsx-redux-16mb/openbios.bin`, SHA-256 `713ea2aed5860628…` |
| Retail BIOS | `data/bios/SCPH101.BIN`, SHA-256 `aca9cbfa974b9336…` |
| Second emulator | windowless DuckStation regression-test host `emu/duckstation-gh3-headless/duckstation-regtest` (core `fbf93c3a`, binary SHA-256 `96a5502a0ba8ddd7…`, built for the GH3 port), with SCPH-101; never the DuckStation application |
| Disc tools | `third_party/mkpsxiso-2.30-Darwin/bin/mkpsxiso` 2.30 (or `MKPSXISO` / `PATH`); psxavenc `f6757f8` (`third_party/psxavenc`, or `PSXAVENC` / `PATH`) |
| Release disc | `tools/ps1/build_disc.sh` at `20544ce`: SHA-256 `82d18a397e3ff73d…` (695,326,464 bytes), the same from a clean clone (P17) |
| Host | macOS 27.2.1, arm64 |
| Game data | `tools/ps1/pc_manifest.txt`: 646 game files / 86,140,655 bytes, 20 music files / 584,921,448 bytes |

## Host compiler note

`clang` on this machine's `PATH` is Homebrew clang 23.1.3. With it the upstream desktop build stops on
`-Werror,-Wunused-but-set-global` (a warning newer than the upstream's compiler) in `track_geometry.c` and
`game_loop.c`. The source is not changed for that: host builds pass `CC=/usr/bin/clang`. Objects built by the two
compilers must not be mixed (the address-sanitizer runtimes differ: `___asan_version_mismatch_check_v8`); clean
`source/sdl/build` when switching.
