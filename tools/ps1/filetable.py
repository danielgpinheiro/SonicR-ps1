#!/usr/bin/env python3
"""P11 WP7: the disc's file table FILES.TBL, read at boot instead of walking the ISO directories.

mkpsxiso writes each directory's records beside that directory's files, so a walk of the 59 directories seeks back
and forth across the disc: about 10 s on DuckStation (game/cdfile.cpp). The table holds what the walk found: per
file the FNV-1a hash of its path (cdfile.cpp pathHash: upper case, '/' separators, no ";1"), its LBA and its size.

Format (little-endian, a fixed FILES.TBL size so a second mkpsxiso pass keeps every LBA, as CDDA.TOC does):
  "SRFT", u32 files, u32 directories (the root counted), u32 CRC-32 of the entries, then {hash, lba, size} * files,
  zeros to SIZE.
The console checks the magic, the CRC and that the table's own entry is the FILES.TBL it read (a stale table falls
back to the walk).

usage: filetable.py blank OUT            a zero placeholder of SIZE bytes (the first pass)
       filetable.py write IMAGE OUT      the table of a built image (raw 2352-byte sectors)
"""
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import isofiles  # noqa: E402

SIZE = 16384          # 1364 files
NAME = "FILES.TBL"


def path_hash(p):
    h = 2166136261
    for c in p.upper().replace("\\", "/").split(";")[0].lstrip("/"):
        h = ((h ^ ord(c)) * 16777619) & 0xFFFFFFFF
    return h


def table(image):
    files = isofiles.files(image)
    dirs = {n.rsplit("/", 1)[0] for _, _, n in files if "/" in n}
    # every directory on a file's path (a directory holding only directories still counts)
    for d in list(dirs):
        while "/" in d:
            d = d.rsplit("/", 1)[0]
            dirs.add(d)
    seen = {}
    body = bytearray()
    for lba, size, name in files:
        h = path_hash(name)
        if h in seen:
            sys.exit(f"filetable.py: {name} and {seen[h]} share hash {h:08x}")
        seen[h] = name
        body += struct.pack("<III", h, lba, size)
    if NAME not in seen.values():
        sys.exit(f"filetable.py: the image has no {NAME}")
    out = b"SRFT" + struct.pack("<III", len(files), len(dirs) + 1, zlib.crc32(body)) + body
    if len(out) > SIZE:
        sys.exit(f"filetable.py: {len(files)} files need {len(out)} bytes, the table has {SIZE}")
    return out + bytes(SIZE - len(out)), len(files), len(dirs) + 1


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "blank":
        open(sys.argv[2], "wb").write(bytes(SIZE))
    elif len(sys.argv) == 4 and sys.argv[1] == "write":
        data, n, d = table(sys.argv[2])
        open(sys.argv[3], "wb").write(data)
        print(f"filetable.py: {n} files in {d} directories", file=sys.stderr)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
