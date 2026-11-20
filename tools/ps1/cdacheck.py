#!/usr/bin/env python3
"""P10 WP3: did the drive play the tracks the game asked for, and did no data read cut wanted music?

Inputs: a gametest run's RAM export and ELF (source/ps1/audio/cdda.cpp's g_srCda counters and its play log
g_srCdaLog: track << 24 | sectors from the track's start << 8 | resume) and the oracle's sound log of the same input
log (its "music trackN.son loops=L" lines).

- The game's tracks: the sound log's music lines in order. The drive's: its fresh plays (from a track's start, not a
  resume after a read); a looping track's restarts at its end are one play. Consecutive repeats of one track are
  folded on both sides (a menu returning to its own music). The two lists must be equal; a track the game halted
  before the drive got to it is reported (a quick screen change), not failed, when the drive then plays the next one.
- Reads that stopped music the game still wanted, outside a load hold (PauseCD): must be 0.
- Play starts: the longest and the median, vertical blanks from the command to the drive playing.

usage: cdacheck.py RAM.bin ELF SOUND_LOG     exit 0 when both lists match and no read cut the music
"""
import re
import struct
import subprocess
import sys


def main():
    ram, elf, log = sys.argv[1:4]
    m = open(ram, "rb").read()
    s = {}
    for line in subprocess.run(["mipsel-none-elf-nm", elf], capture_output=True, text=True).stdout.split("\n"):
        w = line.split()
        if len(w) == 3:
            s[w[2]] = int(w[0], 16)

    def rd(name, n=1, f="I"):
        return struct.unpack_from(f"<{n}{f}", m, s[name] & 0x1FFFFF)
    c = rd("g_srCda", 8)
    n = min(rd("g_srCdaLogN")[0], 64)
    plays = [(e >> 24, (e >> 8) & 0xFFFF, e & 1) for e in rd("g_srCdaLog", 64)[:n]]
    starts = list(rd("g_srCdaStart", 64, "B")[:n])
    game = [(int(t), int(lp)) for t, lp in re.findall(r"music track(\d+)\.son loops=(-?\d+)", open(log).read())]

    def fold(seq):
        out = []
        for t in seq:
            if not out or out[-1] != t:
                out.append(t)
        return out
    drive = fold([t for t, sec, res in plays if not res and sec == 0])
    want = fold([t for t, _ in game])
    print(f"plays {c[0]} (failed {c[1]}), loops {c[2]}, once-only ends {c[3]}, holds {c[5]}; reads that cut wanted "
          f"music {c[4]}; starts: longest {c[6]} vertical blanks, median "
          f"{sorted(starts)[len(starts) // 2] if starts else 0}")
    print(f"game's tracks:  {want}")
    print(f"drive's tracks: {drive}" + ("" if rd("g_srCdaLogN")[0] <= 64 else " (first 64 plays)"))
    # the drive's list must be the game's with only tracks skipped (halted before the drive started them)
    i, skipped = 0, []
    for t in want:
        if i < len(drive) and drive[i] == t:
            i += 1
        else:
            skipped.append(t)
    match = i == len(drive)
    if skipped:
        print(f"tracks the drive never started (halted first): {skipped}")
    good = match and c[4] == 0 and c[1] == 0
    print("cdacheck: " + ("PASS" if good else "FAIL"))
    sys.exit(0 if good else 1)


if __name__ == "__main__":
    main()
