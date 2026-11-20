#!/usr/bin/env python3
"""The files of a console disc image (raw 2352-byte sectors, ISO 9660 in mode 2 form 1) with their sectors: P10's
look-up from a logged CD read (an LBA) to the file it read.   usage: isofiles.py game.bin [LBA ...]"""
import struct
import sys


def files(path):
    f = open(path, "rb")

    def sector(n):
        f.seek(n * 2352 + 24)
        return f.read(2048)
    pvd = sector(16)
    out = []

    def walk(lba, size, prefix):
        data = b"".join(sector(lba + i) for i in range((size + 2047) // 2048))
        i = 0
        while i < len(data):
            ln = data[i]
            if ln == 0:
                i = (i // 2048 + 1) * 2048
                continue
            ext, sz, flags, nl = struct.unpack_from("<I", data, i + 2)[0], struct.unpack_from("<I", data, i + 10)[0], data[i + 25], data[i + 32]
            name = data[i + 33:i + 33 + nl].decode("latin-1").split(";")[0]
            if name not in ("\x00", "\x01"):
                if flags & 2:
                    walk(ext, sz, prefix + name + "/")
                else:
                    out.append((ext, sz, prefix + name))
            i += ln
    walk(struct.unpack_from("<I", pvd, 156 + 2)[0], struct.unpack_from("<I", pvd, 156 + 10)[0], "")
    return sorted(out)


if __name__ == "__main__":
    fl = files(sys.argv[1])
    if len(sys.argv) == 2:
        for a, s, n in fl:
            print(f"{a:7d} {s:10d} {n}")
    for q in map(int, sys.argv[2:]):
        hit = [n for a, s, n in fl if a <= q < a + max(1, (s + 2047) // 2048)]
        print(q, hit[0] if hit else "?")
