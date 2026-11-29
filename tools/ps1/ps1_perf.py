"""P08 WP7: the paced run's race-frame records (demo.cpp g_srPerfRec) -> CSV and a summary. See ps1_perf.sh.

P16 WP0 step 1: the frames that draw the start grid or the post-race camera (g_srPerfGridMask, one bit per record,
set from g_introCountdown / g_postRaceCameraMode) are reported apart, and the statistics the 30 fps gate reads are
computed over the racing frames alone. The CSV keeps every frame and its `grid` flag, so an old capture still reads.
"""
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
paced_mode = word(sym["g_srPaced"]) if "g_srPaced" in sym else 1
realtime = paced_mode == 3
gridmask = sym.get("g_srPerfGridMask")
cols = ["frame", "logic", "world", "racers", "objects", "hud", "cpu", "ticks" if realtime else "gpu",
        "vblanks", "words", "racer_drops", "world_drops", "grid"]
rows = []
for k in range(n):
    a, b, c = struct.unpack_from("<3I", mem, (base & 0x1FFFFF) + 12 * k)
    logic, world, racers = a & 0x3FF, a >> 10 & 0x7FF, a >> 21 & 0x7FF
    objects, hud, col7 = b & 0x3FF, b >> 10 & 0x3FF, (b >> 20 & 0x3) if realtime else (b >> 20 & 0xFFF)
    vbl, words, rdrop, wdrop = c & 0xF, (c >> 4 & 0x7FF) * 16, c >> 15 & 0x1FF, c >> 24 & 0xFF
    cpu = logic + world + racers + objects + hud
    grid = (word(gridmask + 4 * (k >> 5)) >> (k & 31)) & 1 if gridmask else 0
    rows.append([k, logic, world, racers, objects, hud, cpu, col7, vbl, words, rdrop, wdrop, grid])
with open(csv, "w") as f:
    f.write(",".join(cols) + "\n")
    for r in rows:
        f.write(",".join(map(str, r)) + "\n")


def stat(i, sel):
    v = sorted(r[i] for r in rows[:-1] if r[8] and sel(r))  # the last frame has no GPU tail / vblanks yet
    return v[len(v) // 2], v[len(v) * 95 // 100], v[-1]


racing = lambda r: not r[-1]
transient = lambda r: r[-1] == 1
n_racing = sum(1 for r in rows[:-1] if r[8] and racing(r))
n_trans = sum(1 for r in rows[:-1] if r[8] and transient(r))
mode_tag = " [REALTIME overlapped + frameskip]" if realtime else ""
print(f"ps1_perf: {n} race frames -> {csv} (lines of 64 us; 2 vblanks = 526, 3 vblanks = 789){mode_tag}")
print(f"  racing frames: {n_racing} of {n - 1}; start grid / post-race (named exception): {n_trans}")
for i, c in enumerate(cols[:-1]):
    if i == 0:
        continue
    m, p, w = stat(i, racing)
    print(f"  {c:12s} median {m:6d}  95th {p:6d}  worst {w:6d}")
if n_trans:
    print(f"  the named exception (start grid / post-race), {n_trans} frames:")
    for i, c in enumerate(cols[:-1]):
        if i == 0:
            continue
        m, p, w = stat(i, transient)
        print(f"    {c:10s} median {m:6d}  95th {p:6d}  worst {w:6d}")
if realtime:
    rr = [r for r in rows[:-1] if r[8] and racing(r)]
    vbls = [r[8] for r in rr]
    tks = [r[7] for r in rr]
    tot_vbl = sum(vbls)
    n2 = sum(1 for v in vbls if v <= 2)
    n3 = sum(1 for v in vbls if v == 3)
    n4 = sum(1 for v in vbls if v >= 4)
    pct_le3 = 100.0 * (n2 + n3) / len(vbls) if vbls else 0.0
    pct_30 = 100.0 * n2 / len(vbls) if vbls else 0.0
    # Sliding 1-second (60-vblank) window drawn fps over racing frames
    ts = [0]
    for v in vbls:
        ts.append(ts[-1] + v)
    win_fps = []
    j = 0
    for i in range(len(vbls)):
        if ts[-1] - ts[i] < 60:
            break
        while j < len(vbls) and ts[j + 1] <= ts[i] + 60:
            j += 1
        win_fps.append(j - i)
    win_fps.sort()
    min_1s = win_fps[0] if win_fps else 0
    med_1s = win_fps[len(win_fps) // 2] if win_fps else 0
    mean_fps = 60.0 * len(vbls) / tot_vbl if tot_vbl else 0.0
    mean_hz = 60.0 * sum(tks) / tot_vbl if tot_vbl else 0.0
    skipped = word(sym["g_srSkipped"]) if "g_srSkipped" in sym else 0
    gate_ok = min_1s >= 20 and pct_le3 >= 99.0
    print(f"  realtime racing ({len(vbls)} drawn frames, {sum(tks)} ticks, {skipped} skipped total):")
    print(f"    vblanks: <=2 (30fps) {n2} ({pct_30:.1f}%), 3 (20fps) {n3} ({100.0 * n3 / len(vbls):.1f}%), "
          f"4+ (<=15fps) {n4} ({100.0 * n4 / len(vbls):.1f}%) -> <=3: {pct_le3:.2f}%")
    print(f"    drawn fps: mean {mean_fps:.2f}, 1s-window min {min_1s}, median {med_1s}; logic rate {mean_hz:.2f} Hz")
    print(f"    WP3 GATE (1s min >= 20 fps AND <=3 vblanks >= 99%): {'PASS' if gate_ok else 'FAIL'}")
else:
    # the paced run waits each frame's GPU out before the next frame's CPU work, so its vertical blanks are CPU + GPU in
    # series; the game overlaps them (the GPU draws frame N while the CPU builds N + 1), so a frame is late there when its
    # CPU work or its GPU tail alone passes two vertical blanks (526 lines)
    late = [r for r in rows[:-1] if racing(r) and (r[6] > 526 or r[7] > 526)]
    print(f"  frames late at 30 fps (CPU or GPU over 526 lines, overlapped), racing: {len(late)} of {n_racing}"
          + (f" (first at race frame {late[0][0]})" if late else ""))
    late_t = [r for r in rows[:-1] if transient(r) and (r[6] > 526 or r[7] > 526)]
    if n_trans:
        print(f"  the same over the named exception: {len(late_t)} of {n_trans}")
    over = [r for r in rows[:-1] if r[8] > 2]
    print(f"  paced run's frames over two vertical blanks (CPU + GPU in series): {len(over)}")
print(f"  frames with racer faces dropped: {sum(1 for r in rows[:-1] if r[8] and racing(r) and r[10])}, "
      f"with world objects dropped: {sum(1 for r in rows[:-1] if r[8] and racing(r) and r[11])} (racing frames)")
if n_trans:
    print(f"  the named exception: racer faces dropped {sum(1 for r in rows[:-1] if r[8] and transient(r) and r[10])}, "
          f"world objects dropped {sum(1 for r in rows[:-1] if r[8] and transient(r) and r[11])}")
# D63: World::draw's stages and the test sink, means over the racing frames (demo.cpp g_srPerfSums)
sums = sym.get("g_srPerfSums")
if sums:
    v = [word(sums + 4 * i) for i in range(11)]
    if v[6]:
        names = ["grid+backdrop", "cell walk", "cull", "parts", "decos+band"]
        print("  world stages, mean lines a racing frame: "
              + ", ".join(f"{nm} {v[i] / v[6]:.1f}" for i, nm in enumerate(names)))
        print(f"  test work (trace copy + CRCs), mean: {v[5] / v[6]:.1f} lines a frame, already taken out of the logic column (the release has none)")
        print(f"  objects a frame, mean: {v[7] / v[6]:.0f} candidates from the cells, {v[8] / v[6]:.0f} visible; tree nodes passed {v[9] / v[6]:.1f}; the course's objects {v[10]}")
