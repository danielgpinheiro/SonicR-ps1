#!/usr/bin/env python3
"""P07 WP5: the console image by origin, from a link map (build/ps1/<kind>/sonicr.map).

  memmap.py [MAP] [--md] [--top N]

Groups every input section (.text .rodata .data .bss and their small forms) by where it comes from: the shared game
code (game_src/: source/sdl/src and the twin's stand-ins), the oracle layer (gametest), the console C library
(libc/), the console glue (game/, fiber), the P03-P05 program (boot tests, demo scene, packs, platform), psyqo and
libgcc / nugget's libc. Prints KiB per group and section, the image end and what is left of 2 MiB, then the largest
arrays.
"""
import re
import sys

RAM_TOP = 0x80200000


def group(obj):
    if "game_src/oracle_sdl_fake" in obj:
        return "shared: twin stand-ins"
    if "game_src/oracle_" in obj or "game_src/twin_null_oracle" in obj or "game/testmode" in obj or "game/bot_stub" in obj:
        return "oracle layer (gametest)"
    if "game_src/twin_" in obj:
        return "shared: twin stand-ins"
    if "game_src/" in obj:
        return "shared game code"
    if "libc/sr_" in obj:
        return "console C library"
    if "game/" in obj or "fiber" in obj or "sr_imath" in obj:
        return "console glue"
    if "libpsyqo" in obj or "/psyqo/" in obj:
        return "psyqo (+ EASTL, nugget libc)"
    if "libgcc" in obj or "/gcc/" in obj:
        return "libgcc (soft float, 64-bit)"
    return "P03-P05 program"


def main(argv):
    path = next((a for a in argv[1:] if not a.startswith("--")), "build/ps1/game/sonicr.map")
    top = int(argv[argv.index("--top") + 1]) if "--top" in argv else 12
    md = "--md" in argv
    lines = open(path).read().split("\n")
    sizes, items, end = {}, [], 0
    # P11 WP4: the course arena is a fixed region below the RAM top (front.ld); the heap ends at its base, and the
    # front end's overlay (.front) is linked inside it: counted apart, not as resident
    arena = ovl = 0
    for l in lines:
        ma = re.match(r"^\s+0x([0-9a-f]+)\s+__sr_arena_course = ", l)
        if ma:
            arena = int(ma.group(1), 16)
    for i, l in enumerate(lines):
        m = re.match(r"^ (\.(?:text|rodata|data|sdata|bss|sbss)[.\w$-]*)\s*(0x[0-9a-f]+)?\s*(0x[0-9a-f]+)?\s*(\S+)?", l)
        if not m:
            mm = re.match(r"^\s+0x([0-9a-f]+)\s+__heap_start = ", l) or re.match(r"^\s+0x([0-9a-f]+)\s+__bss_end", l)
            if mm:
                end = max(end, int(mm.group(1), 16))
            continue
        name, addr, size, obj = m.groups()
        if size is None and i + 1 < len(lines):
            m2 = re.match(r"^\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+(\S+)", lines[i + 1])
            if m2:
                addr, size, obj = m2.groups()
        if not size or not addr or int(addr, 16) < 0x80000000:
            continue
        sz = int(size, 16)
        if arena and int(addr, 16) >= arena:
            ovl += sz
            continue
        sec = name.split(".")[1]
        sec = {"sdata": "data", "sbss": "bss"}.get(sec, sec)
        g = group(obj or "")
        sizes.setdefault(g, {}).setdefault(sec, 0)
        sizes[g][sec] += sz
        if sec in ("bss", "data", "rodata"):
            items.append((sz, name.split(".", 2)[-1], g))
    secs = ["text", "rodata", "data", "bss"]
    tot = {s: sum(v.get(s, 0) for v in sizes.values()) for s in secs}
    order = sorted(sizes, key=lambda g: -sum(sizes[g].values()))
    if md:
        print("| Group | .text | .rodata | .data | .bss | KiB |\n|---|---:|---:|---:|---:|---:|")
        for g in order:
            v = sizes[g]
            print(f"| {g} | " + " | ".join(f"{v.get(s, 0) / 1024:.1f}" for s in secs) + f" | {sum(v.values()) / 1024:.1f} |")
        print("| **total** | " + " | ".join(f"{tot[s] / 1024:.1f}" for s in secs) + f" | **{sum(tot.values()) / 1024:.1f}** |")
    else:
        print(f"{'group':<32}" + "".join(f"{s:>9}" for s in secs) + f"{'KiB':>9}")
        for g in order:
            v = sizes[g]
            print(f"{g:<32}" + "".join(f"{v.get(s, 0) / 1024:9.1f}" for s in secs) + f"{sum(v.values()) / 1024:9.1f}")
        print(f"{'total':<32}" + "".join(f"{tot[s] / 1024:9.1f}" for s in secs) + f"{sum(tot.values()) / 1024:9.1f}")
    if end and arena:
        print(f"\nimage end 0x{end:08x}: {(end - 0x80000000) / 1024:.1f} KiB from 0x80000000 (BIOS 64 KiB included), "
              f"{(arena - end) / 1024:.1f} KiB left for the heap at 2 MiB (up to the course arena at 0x{arena:08x}, "
              f"{(RAM_TOP - arena) / 1024:.0f} KiB with the 4 KiB above it; the front end's overlay in it: "
              f"{ovl / 1024:.1f} KiB)")
    elif end:
        print(f"\nimage end 0x{end:08x}: {(end - 0x80000000) / 1024:.1f} KiB from 0x80000000 (BIOS 64 KiB included), "
              f"{(RAM_TOP - end) / 1024:.1f} KiB left for the heap at 2 MiB")
    print(f"\nlargest arrays:")
    for sz, n, g in sorted(items, reverse=True)[:top]:
        print(f"  {sz / 1024:8.1f} KiB  {n}  ({g})")


if __name__ == "__main__":
    main(sys.argv)
