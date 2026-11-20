#!/usr/bin/env python3
"""P10: the disc's CD audio tracks for the console (tools/ps1/mkdisc.sh, game kinds).

  cdda_toc.py tracks DATA KIND_DIR full|short   -> prints the mkpsxiso <track type="audio"> lines for tracks 2..21
  cdda_toc.py toc CUE TRACK_DIR OUT             -> CDDA.TOC from the image's cue sheet (OUT; empty CUE: all zero)

Tracks: the install's MUSIC/track2..21.son (raw 44.1 kHz 16-bit stereo, CD audio's own layout). full = each .son
linked as KIND_DIR/music/trackN.pcm (no copy); short = the first 10 s of each, kept in build/ps1/music-short (the test
discs: 35 MB instead of 585 MB). CDDA.TOC: 22 pairs of little-endian u32, index n = track n: the LBA of its INDEX 01
(no 150-sector offset) and its length in sectors (0 0 for tracks 0 and 1). psyqo's TOC (GetTD) has whole seconds only.
"""
import os
import re
import struct
import sys

SHORT = 10 * 44100 * 4


def tracks(data, kdir, mode):
    src = os.path.join(data, "MUSIC")
    if mode == "short":
        dst = os.path.join("build/ps1/music-short")
    else:
        dst = os.path.join(kdir, "music")
    os.makedirs(dst, exist_ok=True)
    for n in range(2, 22):
        s = os.path.join(src, f"track{n}.son")
        d = os.path.join(dst, f"track{n}.pcm")
        if mode == "short":
            if not os.path.exists(d) or os.path.getsize(d) != min(SHORT, os.path.getsize(s)):
                with open(s, "rb") as f, open(d, "wb") as g:
                    g.write(f.read(SHORT))
        else:
            if os.path.lexists(d):
                os.remove(d)
            os.symlink(os.path.abspath(s), d)
        print(f'\t<track type="audio" source="{os.path.abspath(d)}"/>')


def toc(cue, tdir, out):
    pairs = [(0, 0)] * 22
    if cue:
        n = None
        for line in open(cue):
            m = re.match(r"\s*TRACK (\d+) AUDIO", line)
            if m:
                n = int(m.group(1))
            m = re.match(r"\s*INDEX 01 (\d+):(\d+):(\d+)", line)
            if m and n:
                lba = (int(m.group(1)) * 60 + int(m.group(2))) * 75 + int(m.group(3))
                size = os.path.getsize(os.path.join(tdir, f"track{n}.pcm"))
                pairs[n] = (lba, (size + 2351) // 2352)
        missing = [k for k in range(2, 22) if not pairs[k][1]]
        if missing:
            sys.exit(f"cdda_toc.py: tracks missing from {cue}: {missing}")
    with open(out, "wb") as f:
        for a, b in pairs:
            f.write(struct.pack("<II", a, b))


if __name__ == "__main__":
    if sys.argv[1] == "tracks":
        tracks(*sys.argv[2:5])
    else:
        toc(sys.argv[2], sys.argv[3], sys.argv[4])
