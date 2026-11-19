"""P08 WP7: the paced run's race-frame records (demo.cpp g_srPerfRec) -> CSV and a summary. See ps1_perf.sh."""
import struct
import subprocess
import sys

elf, ram, csv = sys.argv[1:4]
sym = {}
for line in subprocess.check_output(["mipsel-none-elf-nm", elf], text=True).splitlines():
    f = line.split()
    if len(f) == 3:
        sym[f[2]] = int(f[0], 16)
mem = open(ram, "rb").read()
word = lambda a: struct.unpack_from("<I", mem, a & 0x1FFFFF)[0]
n, base = word(sym["g_srPerfRecCount"]), word(sym["g_srPerfRec"])
if not base or not n:
    sys.exit("ps1_perf: no records (was the run paced? heap full?)")
cols = ["frame", "logic", "world", "racers", "objects", "hud", "cpu", "gpu", "vblanks", "words", "racer_drops",
        "world_drops"]
rows = []
for k in range(n):
    a, b, c = struct.unpack_from("<3I", mem, (base & 0x1FFFFF) + 12 * k)
    logic, world, racers = a & 0x3FF, a >> 10 & 0x7FF, a >> 21 & 0x7FF
    objects, hud, gpu = b & 0x3FF, b >> 10 & 0x3FF, b >> 20 & 0xFFF
    vbl, words, rdrop, wdrop = c & 0xF, (c >> 4 & 0x7FF) * 16, c >> 15 & 0x1FF, c >> 24 & 0xFF
    cpu = logic + world + racers + objects + hud
    rows.append([k, logic, world, racers, objects, hud, cpu, gpu, vbl, words, rdrop, wdrop])
with open(csv, "w") as f:
    f.write(",".join(cols) + "\n")
    for r in rows:
        f.write(",".join(map(str, r)) + "\n")


def stat(i):
    v = sorted(r[i] for r in rows[:-1] if r[8])  # the last frame has no GPU tail / vblanks yet
    return v[len(v) // 2], v[len(v) * 95 // 100], v[-1]


print(f"ps1_perf: {n} race frames -> {csv} (lines of 64 us; a frame of two vertical blanks = 526)")
for i, c in enumerate(cols):
    if i == 0:
        continue
    m, p, w = stat(i)
    print(f"  {c:12s} median {m:6d}  95th {p:6d}  worst {w:6d}")
# the paced run waits each frame's GPU out before the next frame's CPU work, so its vertical blanks are CPU + GPU in
# series; the game overlaps them (the GPU draws frame N while the CPU builds N + 1), so a frame is late there when its
# CPU work or its GPU tail alone passes two vertical blanks (526 lines)
late = [r for r in rows[:-1] if r[6] > 526 or r[7] > 526]
print(f"  frames late at 30 fps (CPU or GPU over 526 lines, overlapped): {len(late)} of {n - 1}"
      + (f" (first at race frame {late[0][0]})" if late else ""))
over = [r for r in rows[:-1] if r[8] > 2]
print(f"  paced run's frames over two vertical blanks (CPU + GPU in series): {len(over)}")
print(f"  frames with racer faces dropped: {sum(1 for r in rows if r[10])}, with world objects dropped: "
      f"{sum(1 for r in rows if r[11])}")
