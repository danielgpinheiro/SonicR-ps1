# Build Sonic R for PlayStation yourself

*Back to the [project README](../../README.md). Looking for the PC or Dreamcast versions? See the
[desktop guide](../desktop.md) or the [Dreamcast guide](../dreamcast.md).*

> **You supply your own game data.** This repository holds only code. It contains no Sonic R data, no converted
> assets, no disc image and no Sony licence data, and none of them are distributed. You build the disc on your own
> computer, from a copy of the PC game you own. The decompilation this port is based on may be built and modified,
> but **not sold**, and neither may anything built from it.

## What you get

The whole game on an **unmodified PlayStation** (2 MB RAM). It includes:

- all five courses, in every weather and time of day;
- all ten characters, and every mode: Grand Prix, Time Attack with ghosts, the Reverse, Tag and Balloon challenges,
  and two-player split screen, vertical or horizontal;
- the soundtrack as CD audio, sound effects on the SPU, and the replay commentary;
- saves on a standard memory card (one 15-block card holds them);
- five languages.

It runs at 320×240, aiming at 30 fps. Frameskip is on by default (Options), so the game keeps its speed on heavy
frames.

The disc was tested on a real SCPH-7001, from a CD-R and from a PSIO, and on DuckStation and PCSX-Redux.

## What you need

| What | Version this guide was checked with | Where |
|---|---|---|
| Sonic R, PC release (1998) | the files `tools/ps1/pc_manifest.txt` lists | your copy, installed or copied from the CD |
| MIPS toolchain `mipsel-none-elf-gcc` | 16.2.0 (gcc 10 or newer works with psyqo) | macOS: `brew install pcsx-redux/mips/mipsel-none-elf-gcc`; Linux: nugget's [spawn-compiler.sh](https://github.com/pcsx-redux/nugget/blob/main/psyqo/GETTING_STARTED.md) |
| [nugget](https://github.com/pcsx-redux/nugget) (psyqo, the SDK) | commit `65262fea9a7c256205aed25264a455fd3b557d50` | cloned beside this repository (below) |
| [mkpsxiso](https://github.com/Lameguy64/mkpsxiso) | 2.30 | its releases page, or build it; on `PATH` or `MKPSXISO=` |
| [psxavenc](https://codeberg.org/WonderfulToolchain/psxavenc) | `f6757f8` (needs FFmpeg libraries and Meson) | `meson setup build && meson compile -C build`; on `PATH` or `PSXAVENC=` |
| Python | 3.9 or newer, standard library only | your system's |
| A host C compiler | Apple clang or gcc | Xcode command-line tools, `build-essential` |
| `make`, `git` | any recent | your system's |

Host systems:
- **macOS** (Apple silicon) is where this guide was checked.
- **Linux** should work: every tool above exists there and the scripts have no macOS-only steps. It has not been
  tested yet.
- **Windows**: use WSL with the Linux instructions; also untested.

Space: about 1.5 GB free in the repository's `build/` folder (the disc image alone is about 700 MB with the music).
Time: about five minutes on a recent machine.

### The game data

The build checks your copy, file by file, against `tools/ps1/pc_manifest.txt`. That list has sizes and SHA-256
hashes only, no data. It expects a copy of the 1998 PC game's folder with its uppercase names:

- the game: `AI`, `BIN`, `CITY`, `EMERALD`, `FACTORY`, `GENERAL`, `GHOST`, `HELP`, `ISLAND`, `LOCALISE`, `RUIN`,
  `SOUND`, `SONICR.EXE` and the files beside it;
- the music, as `MUSIC/track2.son` … `MUSIC/track21.son`. These are raw 44.1 kHz, 16-bit stereo audio, the CD audio
  tracks' own format.

Check it on its own at any time:

```bash
tools/ps1/check_data.sh /path/to/SonicR
```

It prints each `missing:` or `different:` file, then a count. A different release of the game (another language, a
patched executable, music in another format) does not match. The converter and the disc's file layout were
written against this one, so the build stops there instead of making a disc that may not work.

## Build

1. Get the code. nugget goes **beside** this repository, at the commit above:

   ```bash
   mkdir sonicr-ps1 && cd sonicr-ps1
   git clone -b ps1 https://github.com/danielgpinheiro/SonicR-ps1.git SonicR-ps1
   git clone https://github.com/pcsx-redux/nugget.git nugget
   git -C nugget checkout 65262fea9a7c256205aed25264a455fd3b557d50
   cd SonicR-ps1
   ```

   nugget can live elsewhere: set `NUGGET=/path/to/nugget`.

2. Build the disc, pointing `SR_DATA` at your copy of the game:

   ```bash
   SR_DATA=/path/to/SonicR tools/ps1/build_disc.sh
   ```

   If mkpsxiso or psxavenc are not on `PATH`, add `MKPSXISO=/path/to/mkpsxiso PSXAVENC=/path/to/psxavenc` in front.
   The script checks every requirement first and names each one it cannot find.

3. The disc is `build/ps1/disc/SonicR.bin` + `SonicR.cue`: one data track and the twenty music tracks in a single
   `.bin`. The script prints its SHA-256. The build is reproducible: the same commit, the same game data and the
   same tools give the same image.

`build_disc.sh` options:
- `--debug-overlay` builds the same game with a small performance overlay in the top right (frames per second,
  memory, the CD counters `CD S E G`); L2 + R2 hides it.
- `--music none` leaves the CD audio tracks out (a disc of about 110 MB, no music).

### What the script runs

The script runs these steps, if you want to do them by hand (from the repository root, with `SR_DATA` exported):

```bash
tools/ps1/check_data.sh "$SR_DATA"                    # 1. the data matches the manifest
make -C source/sdl ORACLE=1 -j8 CC=cc                 # 2. a host build of the game's logic, no window
                                                      #    (the converter runs it once for a camera path)
python3 -I tools/ps1/srconv/srconv.py all --data "$SR_DATA"   # 3. convert everything -> build/ps1data
make -C source/ps1 GAME=1 -j8                         # 4. the PlayStation program -> build/ps1/game/sonicr.ps-exe
MUSIC=full tools/ps1/mkdisc.sh game                   # 5. the disc -> build/ps1/game/game.bin + game.cue
```

The logs of each step are in `build/` (`check_data.log`, `srconv.log`, `ps1_build.log`, `mkdisc.log`).

`make -C source/ps1 dist` is **not** the game: it builds the renderer demo the port started from.

## Run it

- **Emulators:** open `SonicR.cue` in DuckStation or PCSX-Redux, with a PlayStation BIOS of your own.
- **CD-R on a console:** burn the `.cue` in disc-at-once mode, at a low speed. A console still needs a modchip or
  another way to boot burned discs. The cold boot of a real console also checks the licence sectors. This build
  leaves them empty, because that data is Sony's and is not included. If you have a licence file of your own (for
  example the PsyQ SDK's `LICENSEA.DAT`), pass it as `SR_LICENSE=/path/to/LICENSEA.DAT`.
- **PSIO:** the game runs from the single `.bin`. For the music, the PSIO needs a `.cu2` sheet beside it, made from
  the `.cue` with the usual `cue2cu2` tool. Without one the game plays, silently.
- **Memory card:** the game saves its progress, options and Time Attack ghosts to the card in slot 1. It
  works without a card too; it says so at boot and does not save.

## Troubleshooting

| What you see | What to do |
|---|---|
| `build_disc: MISSING …` | install what the line names, or set the variable it mentions |
| `the data does not match the 1998 PC release` | run `tools/ps1/check_data.sh` and compare the `missing:` / `different:` names with your copy (uppercase names, the music in `MUSIC/`) |
| the host helper or the converter fails | read the end of `build/oracle_build.log` or `build/srconv.log`; set `CC=gcc` or `CC=clang` if `cc` is not your compiler |
| the game does not compile | `build/ps1_build.log`; check nugget is at the commit above (`git -C ../nugget log -1`) |
| a red "The game has stopped" screen on a console | write down the message and its `CD …` lines; they count the drive's read errors. A scratched or badly burned disc shows high numbers. Burn again at a lower speed |
| no music on a PSIO | the `.cu2` sheet (above) |

The PlayStation-specific documents (design, tests, measurements) are listed in [docs/ps1/README.md](README.md).
The test harness is described in the [harness guide](harness.md).

## Credits

- **Original game:** *Sonic R*, developed by Traveller's Tales and published by Sega. The PC release is the game-data source; the Dreamcast version is part of the original game's release history and a reference for this console adaptation. Game names, characters, trademarks, and original assets belong to Sega and their respective owners.
- **PC decompilation:** [jnmartin84/sonic-r](https://github.com/jnmartin84/sonic-r), the original PC decompilation this port builds on. The PS1 port reuses its game logic and adapts platform-specific systems.
- **Dreamcast version:** the original *Sonic R* Dreamcast release by Traveller's Tales and Sega; its backend is reference material for this port, not a bundled dependency.
- **QA testing:** [juiceala](https://retrogametalk.com/members/juiceala.27541/) for quality-assurance testing.
- **PS1 loading icon:** the spinning Sonic R emblem from [Sonic R loading animation](https://www.tumblr.com/chrispypixels/713453829400723456/sonic-r-loading-animation) by chrispypixels, reduced to a 48 × 36, 16-colour sprite (`source/ps1/gen/srloadicon.h`, generated by `tools/ps1/loadicon.py`).
- **PS1 memory-card icon:** [Sonic R artwork](https://www.steamgriddb.com/icon/168) by its [SteamGridDB contributor](https://www.steamgriddb.com/profile/76561198309108992).

## PS1 tool and reference credits

Credits for shared PlayStation tools and references used by this port:

- **psyqo, nugget, and PCSX-Redux:** the PCSX-Redux authors; **EASTL / EABase:** Electronic Arts.
- **PS1 driver reference:** [spicyjpeg](https://github.com/spicyjpeg) and the [ps1-bare-metal](https://github.com/spicyjpeg/ps1-bare-metal) project.
- **Disc and audio tools:** [Lameguy64](https://github.com/Lameguy64) and contributors for [mkpsxiso](https://github.com/Lameguy64/mkpsxiso); Ben “GreaseMonkey” Russell and Adrian “asie” Siekierka for [psxavenc](https://codeberg.org/WonderfulToolchain/psxavenc).
- **PlayStation hardware documentation:** Martin “nocash” Korth and contributors to [psx-spx](https://psx-spx.consoledev.net/).
