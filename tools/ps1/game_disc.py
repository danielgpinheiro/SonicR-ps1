#!/usr/bin/env python3
"""P07: the game kinds' disc tree (tools/ps1/mkdisc.sh game|gametest).

Mirrors the game-data directories of the user's install (the data shim, read only) into mkpsxiso <dir>/<file>
elements with upper-case names, so a path the game opens resolves on the disc exactly as on the host twin (and a
file missing there is missing here). Checks every name is ISO9660 level 1 and that every file of
tools/ps1/game_files.txt (what the NODRAW twin opens over the input logs) is in the tree.

usage: game_disc.py DATA_ROOT GAME_FILES DATE  > fragment.xml
       game_disc.py --sizes DATA_ROOT            > MUSIC.SZ

--sizes: "MUSIC/TRACKn.SON <bytes>" per music track. The tracks (558 MB) are not on the P07 disc; the mixer
stand-in only needs their sizes (MusicRW_OpenSon), so the console serves them as size-only files of zeros
(game/cdfile.cpp). P10 brings the music as CD audio.
"""
import os
import re
import sys
from xml.sax.saxutils import quoteattr

DIRS = ["AI", "BIN", "CITY", "EMERALD", "FACTORY", "GENERAL", "GHOST", "ISLAND", "RUIN", "SAVE", "SOUND"]
NAME = re.compile(r"[A-Z0-9_]{1,8}(\.[A-Z0-9_]{0,3})?")


def find(root, name):
    for e in os.listdir(root):
        if e.upper() == name:
            return os.path.join(root, e)
    return None


def tree(path, rel, date, depth, out, have):
    pad = "\t" * depth
    for e in sorted(os.listdir(path), key=str.upper):
        full = os.path.join(path, e)
        up = e.upper()
        if e.startswith("."):
            continue  # Finder's .DS_Store and the like
        if not NAME.fullmatch(up):
            sys.exit(f"game_disc.py: {rel}/{e}: not an ISO9660 level-1 name")
        if os.path.isdir(full):
            if len(up) > 8 or "." in up:
                sys.exit(f"game_disc.py: {rel}/{e}: directory name")
            out.append(f"{pad}<dir name={quoteattr(up)} date=\"{date}\">")
            tree(full, f"{rel}/{up}", date, depth + 1, out, have)
            out.append(f"{pad}</dir>")
        elif os.path.isfile(full):
            out.append(f"{pad}<file name={quoteattr(up)} type=\"data\" source={quoteattr(os.path.abspath(full))} "
                       f"date=\"{date}\"/>")
            have.add(f"{rel}/{up}".lstrip("/"))


def main():
    if sys.argv[1] == "--sizes":
        music = find(sys.argv[2], "MUSIC")
        for e in sorted(os.listdir(music), key=str.upper):
            if e.upper().endswith(".SON"):
                print(f"MUSIC/{e.upper()} {os.path.getsize(os.path.join(music, e))}")
        return
    root, listf, date = sys.argv[1], sys.argv[2], sys.argv[3]
    out, have = [], set()
    for d in DIRS:
        full = find(root, d)
        if not full:
            sys.exit(f"game_disc.py: {root} has no {d}")
        out.append(f"\t\t\t<dir name=\"{d}\" date=\"{date}\">")
        tree(full, d, date, 4, out, have)
        out.append("\t\t\t</dir>")
    need = [l.strip() for l in open(listf) if l.strip() and not l.startswith("#")]
    missing = [n for n in need if n not in have]
    if missing:
        sys.exit(f"game_disc.py: {len(missing)} files the twin opens are not in the tree: {missing[:5]}")
    print("\n".join(out))
    print(f"game_disc.py: {len(have)} files, the {len(need)} of {listf} all present", file=sys.stderr)


if __name__ == "__main__":
    main()
