#!/usr/bin/env python3
"""Report of tools/ps1/check_link.sh: section sizes per object, big static arrays, soft-float calls."""
import glob
import os
import re
import subprocess
import sys

out = sys.argv[1]
P = "mipsel-none-elf-"
objs = sorted(glob.glob(out + "/*.o"))
rows, tot = [], [0, 0, 0, 0]
for o in objs:
    txt = subprocess.run([P + "size", "-A", o], capture_output=True, text=True).stdout
    t = r = d = b = 0
    for line in txt.splitlines():
        f = line.split()
        if len(f) < 2 or not f[1].isdigit():
            continue
        n, s = f[0], int(f[1])
        if n.startswith(".text"):
            t += s
        elif n.startswith(".rodata"):
            r += s
        elif n.startswith(".data") or n.startswith(".sdata"):
            d += s
        elif n.startswith(".bss") or n.startswith(".sbss") or n == "COMMON":
            b += s
    rows.append((os.path.basename(o)[:-2], t, r, d, b))
    for i, v in enumerate((t, r, d, b)):
        tot[i] += v
rows.sort(key=lambda x: -x[1])
print(f"objects: {len(objs)}")
print("| File | .text | .rodata | .data | .bss |")
print("|---|---:|---:|---:|---:|")
for n, t, r, d, b in rows[:25]:
    print(f"| {n}.c | {t:,} | {r:,} | {d:,} | {b:,} |")
print(f"| (other {max(0, len(rows) - 25)} files) | " +
      " | ".join(f"{sum(x[i] for x in rows[25:]):,}" for i in (1, 2, 3, 4)) + " |")
print(f"| **total** | **{tot[0]:,}** | **{tot[1]:,}** | **{tot[2]:,}** | **{tot[3]:,}** |")


def group(pred):
    return sum(x[1] + x[2] for x in rows if pred(x[0]))


front = group(lambda n: n.startswith(("screen_", "title", "logo", "credits")))
rend = group(lambda n: n.startswith(("render", "r_")) or n in ("nearclip", "weather", "hud_full"))
snd = group(lambda n: n in ("adp", "adx", "sound", "replay_voice"))
print(f"front end (screen_*, title*, logo*, credits*): .text + .rodata = {front:,}")
print(f"desktop renderer path (render*, r_*, nearclip, weather, hud_full): .text + .rodata = {rend:,}")
print(f"sound files kept (adp, adx, sound, replay_voice): .text + .rodata = {snd:,}")

big = []
for o in objs:
    txt = subprocess.run([P + "nm", "-S", "--size-sort", o], capture_output=True, text=True).stdout
    for line in txt.splitlines():
        f = line.split()
        if len(f) == 4 and f[2] in "bBdDCrR":
            big.append((int(f[1], 16), f[3], f[2], os.path.basename(o)[:-2]))
big.sort(reverse=True)
print("\nlargest data objects (bytes, symbol, section, file):")
for s, n, k, o in big[:25]:
    print(f"  {s:>10,}  {n}  [{k}]  {o}.c")
print(f"  objects of 64 KiB or more: {sum(1 for b in big if b[0] >= 65536)}, their sum "
      f"{sum(b[0] for b in big if b[0] >= 65536):,}; everything below 64 KiB: "
      f"{sum(b[0] for b in big if b[0] < 65536):,}")

FL = re.compile(r"__(add|sub|mul|div|neg|eq|ne|lt|le|gt|ge|unord|fix|fixuns|float|floatun|extend|trunc)"
                r"(sf|df|sfdf|dfsf|sisf|sidf|unsisf|unsidf|sfsi|dfsi|sfdi|dfdi|unssfsi|unsdfsi|disf|didf)[0-9]*$")
LIBM = {"sin", "cos", "tan", "atan", "atan2", "sqrt", "pow", "floor", "ceil", "fmod", "sinf", "cosf", "sqrtf",
        "atan2f", "floorf", "ceilf", "fabs", "fabsf", "lrintf", "lrint", "tanf", "powf", "fmodf", "roundf",
        "round", "acos", "asin", "acosf", "asinf", "exp", "log", "atanf"}
per_file, per_fn, routines = {}, {}, {}
for o in objs:
    txt = subprocess.run([P + "objdump", "-dr", o], capture_output=True, text=True).stdout
    fn = None
    name = os.path.basename(o)[:-2]
    for line in txt.splitlines():
        m = re.match(r"^[0-9a-f]+ <(\w+)>:", line)
        if m:
            fn = m[1]
            continue
        m = re.search(r"R_MIPS_26\s+(\w+)", line)
        if m and (FL.match(m[1]) or m[1] in LIBM):
            per_file[name] = per_file.get(name, 0) + 1
            per_fn[(name, fn)] = per_fn.get((name, fn), 0) + 1
            routines[m[1]] = routines.get(m[1], 0) + 1
print(f"\nsoft-float / libm call sites: {sum(per_file.values()):,} in {len(per_fn)} functions of "
      f"{len(per_file)} files")
print("by routine:", ", ".join(f"{k} {v}" for k, v in sorted(routines.items(), key=lambda x: -x[1])[:18]))
print("by file (call sites, file, functions with float):")
for k, v in sorted(per_file.items(), key=lambda x: -x[1])[:40]:
    nf = sum(1 for (f, _fn) in per_fn if f == k)
    print(f"  {v:>6}  {k}.c  ({nf})")
print(f"  files without any float call: {len(objs) - len(per_file)}")
fails = open(out + "/failed.txt").read().strip()
print("\nnot compiled:")
print(fails or "  (none)")
print("desktop-only, left out:", ", ".join(l.strip() for l in open(out + "/skipped.txt")))
