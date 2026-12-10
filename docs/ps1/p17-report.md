# P17 report — the build-it-yourself release (plan D70)

Date: 2026-12-10. Port commits `bdbad29` … `9eb1c3b` (branch `ps1`).

## The decision (user, 2026-12-10)

"The builder I want in the port repository, not separate from the port repo. But don't need to make an ISO builder
like other ports, only supply users with a proper README on how to compile the game by themselves."

So P17 has no `builders/Sonic-R-PS1-ISO-Builder` and no prebuilt executable. A user who owns the 1998 PC game clones
this repository and nugget, and builds the disc from their own data with one script. The brief's data-free scan of
shipped binaries (D16) has nothing to scan: no binary is distributed. The repository's source is upstream's, with its
compiled-in tables published as upstream publishes them. The user made the repository public on 2026-12-10, after this phase:
<https://github.com/danielgpinheiro/SonicR-ps1> (branch `ps1`).

## What changed

| WP | Change | Evidence |
|---|---|---|
| WP1 | `NUGGET`, `SR_DATA`, `MKPSXISO`, `PSXAVENC` override the workspace paths (`build.mk`, `mkdisc.sh`, `srconv.py`, `sound.py`, `oracle.sh`); the workspace defaults are unchanged | the `game` and `release` ELFs built before and after are byte-identical (`STAMP=cmp`) |
| WP1 | `SR_LICENSE=FILE`: the user's own licence file goes in the licence sectors (`<license>`); without it the disc is unlicensed, as before | `mkdisc.sh` |
| WP1 | the SPU Gauss table: a committed copy `tools/ps1/srconv/spu_gauss.txt`, used when psx-spx is not beside the repository and checked against it when it is | the sound bank is identical from the clean clone |
| WP1 | `oracle.sh` falls back to a plain copy where `cp -c` (APFS clone) does not exist (Linux) | — |
| WP1 | `tools/ps1/build_disc.sh [--debug-overlay] [--music full\|none]`: checks every prerequisite by name, then data check, host helper, converter, game, disc; `build/ps1/disc/SonicR.bin` + `.cue` (a hard link to `build/ps1/game/game.bin`) and its SHA-256 | the run with nugget and the disc tools missing names all three and stops (exit 2) |
| WP3 | `-ffile-prefix-map`: `assert`'s `__FILE__` (`platform/cdread.cpp`) was an absolute path in the EXE, so the image depended on the clone's folder | the EXEs and `FRONT.OVL` of both builds are byte-identical |
| WP3 | every disc directory gets the fixed date: mkpsxiso stamped `<dir>` entries with the build time (main.cpp:1556 takes a `date`), so no two builds ever matched | 59 differing sectors were all directory records; after the fix, 0 |
| WP2 | `docs/ps1/build.md` rewritten as the user's guide (what you get, tools and versions, the data check, build, run on emulators / CD-R / PSIO, troubleshooting, legal, credits); the root README's PlayStation entry points at it. The old page told users to run `make dist`, which is the renderer demo | — |

## Proof from a clean clone (WP3)

The port was cloned (branch `ps1`) into a scratch folder outside the workspace, with nugget cloned beside it from
GitHub at `65262fea9a7c256205aed25264a455fd3b557d50`. mkpsxiso 2.30 and psxavenc `f6757f8` came from `PATH` only. The
environment was emptied (`env -i`, `PATH` = scratch bin + Homebrew + system), and only `SR_DATA` was set. The guide's
command was then run as written:

| Build | SHA-256 of `SonicR.bin` (695,326,464 bytes) |
|---|---|
| workspace, `tools/ps1/build_disc.sh` at `20544ce` | `82d18a397e3ff73d79d9b3d5133e0d934926ab5c718e9dbe9c330d3ef542bc9d` |
| clean clone, `env -i … SR_DATA=… tools/ps1/build_disc.sh` at `20544ce` | `82d18a397e3ff73d79d9b3d5133e0d934926ab5c718e9dbe9c330d3ef542bc9d` |

Time: about 90 s for a full build on the author's machine (M-series, macOS 27.2); the first build of the host helper
adds about 20 s.

The image boots through SCPH-101 on the windowless DuckStation host: `ds_boot.sh --kind game --no-build`, PASS (9 of 9
boot checks, 557 files in 58 directories, the game started). The suite's quick tier is 8/8 PASS, both on WP1
(report `20261210-112442`) and after the EXE's path strings changed.

Linux and WSL were not tested. The scripts have no macOS-only step left that the build uses:
- `stat -f` became `wc -c`;
- `cp -c` falls back to a plain copy;
- the mkpsxiso path is looked up on `PATH`.

## The licensed retail disc (2026-12-10, the user)

The user asked for a licensed 2 MiB retail disc after the release, for the console. It was built with the guide's own
command plus the workspace's licence file: `SR_LICENSE=data/LICENSE.DAT tools/ps1/build_disc.sh` at `dcee418`, which is
the `game` kind with no debug overlay and all 20 music tracks.

- **Image:** `~/Files/Sonic R PS1 (dcee418d)/` (`SonicR.bin` + `.cue`, `SHA256SUMS`, and a short `CHANGELOG.txt` for
  testers), never published.
- **SHA-256:** `52b56485854d39e2ec11b9046156ae60e23bada9c1c74caefc62c1df5c8678ae` (`.bin`, 695,326,464 bytes). It is not
  `82d18a39…`: that hash is the unlicensed image.
- **License:** sectors 0–11 carry `LICENSE.DAT`'s subheaders and data byte for byte. Only EDC/ECC differ, because
  mkpsxiso computes them.
- **Boot:** SCPH-101, 24,000 frames on the windowless DuckStation host, `ds_boot.sh --kind game --no-build` PASS (9 of
  9 boot checks, 22,846 drawn frames).
- **CD fix:** it carries the CD read fix (D69, `3cc3264`). Only P17's build-path commits touch `source/` after it.

## Left open

- The PSIO's `.cu2` sheet is left to the user's `cue2cu2` (the user: "not now").
- A Linux run of the guide.
- Publication: done; the repository is public since 2026-12-10 (user), and the guide's clone command names it. No disc
  image is published.
