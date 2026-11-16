#!/usr/bin/env python3
"""Memory inventory of the twin's shared code for MIPS (P06 WP3).

Reads the objects of `tools/ps1/check_link.sh --twin --keep` (build/sizecheck_twin): every data object
(.data / .bss / .rodata, nm -S) with its MIPS size, the functions that reference it (relocations of the
.text.<function> sections, -ffunction-sections) and a class from the readers' files:

  logic     read by a logic file (physics, AI, race, camera, animation, game loop)
  loader    read only by loaders (model, track, texture, save files)
  draw      read only by drawing files (sky, weather, fade, scene drawing)
  front     read only by the front end (screens, title, pause menu)
  sound     read only by the sound files
  none      no function references it (dead, or only referenced from data)

usage: meminv.py [DIR] [--md]     table on stdout (--md: the markdown of docs/ps1/memory-model.md)
       meminv.py [DIR] --small    the small arrays (< 64 KiB each) and their sum per class
"""
import collections
import os
import re
import subprocess
import sys

NM = "mipsel-none-elf-nm"
OBJDUMP = "mipsel-none-elf-objdump"
LARGE = 64 * 1024

CLASS_OF_FILE = {}
for f in ("animation camera camera_per_track frame_logic game_loop ghost ground_collision physics_main physics_small "
          "player_camera player_init player_movement race race_setup race_timing race_update track_anim "
          "track_anim_init track_surface_ai vehicle_physics view_matrix util init main globals globals_extra "
          "anim_data input shutdown").split():
    CLASS_OF_FILE[f] = "logic"
for f in "model_load track_geometry track_init track_load track_per_level texture save".split():
    CLASS_OF_FILE[f] = "loader"
for f in ("render_scene sky_gradient sky_render weather logo_render fade_overlay envmap_model_data "
          "balloon_model_data").split():
    CLASS_OF_FILE[f] = "draw"
for f in "screens title_render pause_menu".split():
    CLASS_OF_FILE[f] = "front"
for f in "adp adx music_rwops music_sdl replay_voice sfx_sdl sound".split():
    CLASS_OF_FILE[f] = "sound"
ORDER = ["logic", "loader", "draw", "front", "sound"]


def file_class(name):
    if name.startswith("screen_"):
        return "front"
    return CLASS_OF_FILE.get(name, "logic")


def run(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout


def inventory(d):
    objs = sorted(f for f in os.listdir(d) if f.endswith(".o"))
    syms = {}            # (file, name) -> [size, section, local]
    secsym = {}          # (file, section name) -> name (a static's own data section)
    for o in objs:
        f = o[:-2]
        for line in run(NM, "-S", "--size-sort", os.path.join(d, o)).splitlines():
            p = line.split()
            if len(p) != 4 or p[2] not in "bBdDrRgGsSC":
                continue
            size, kind, name = int(p[1], 16), p[2], p[3]
            sec = {"b": "bss", "s": "bss", "c": "bss", "d": "data", "g": "data", "r": "rodata"}[kind.lower()]
            syms[(f, name)] = [size, sec, kind.islower(), set()]
            base = name.split(".")[0]
            for pre in (".bss.", ".sbss.", ".data.", ".sdata.", ".rodata."):
                secsym[(f, pre + name)] = name
                secsym[(f, pre + base)] = name
    globals_by_name = {n: (f, n) for (f, n), v in syms.items() if not v[2]}
    for o in objs:
        f = o[:-2]
        func = None
        for line in run(OBJDUMP, "-r", os.path.join(d, o)).splitlines():
            m = re.match(r"RELOCATION RECORDS FOR \[(.*)\]:", line)
            if m:
                s = m.group(1)
                func = None
                if s.startswith(".text."):
                    func = s[len(".text."):]
                else:  # a pointer in data: the referencing data object stands in for its readers
                    for pre in (".data.", ".sdata.", ".rodata."):
                        if s.startswith(pre):
                            func = "@" + s[len(pre):]
                continue
            if func is None:
                continue
            p = line.split()
            if len(p) < 3 or not p[0][0].isdigit():
                continue
            target = re.sub(r"[+-]0x[0-9a-f]+$", "", p[2])
            key = None
            if (f, target) in syms and syms[(f, target)][2]:
                key = (f, target)
            elif (f, target) in secsym:
                key = (f, secsym[(f, target)])
            elif target in globals_by_name:
                key = globals_by_name[target]
            if key:
                syms[key][3].add((f, func))
    # resolve "@data" readers to the functions that read that data object (a few levels: pointer tables)
    def resolve(f, name, seen):
        out = set()
        for rf, fn in syms[(f, name)][3]:
            if not fn.startswith("@"):
                out.add((rf, fn))
                continue
            k = (rf, secsym.get((rf, ".data." + fn[1:]), fn[1:].split(".")[0]))
            if k not in syms:
                k = globals_by_name.get(fn[1:].split(".")[0])
            if k and k not in seen:
                inner = resolve(k[0], k[1], seen | {k})
                out |= inner if inner else {(rf, fn)}
        return out
    for k in list(syms):
        syms[k][3] = resolve(k[0], k[1], {k})
    rows = []
    for (f, name), (size, sec, local, readers) in syms.items():
        classes = {file_class(rf) for rf, fn in readers if not fn.startswith("@")}
        cls = next((c for c in ORDER if c in classes), "none")
        rows.append((size, name, f, sec, cls, sorted(readers)))
    rows.sort(key=lambda r: (-r[0], r[1]))
    return rows


def readers_text(readers, n=4):
    names = sorted({fn for _, fn in readers})
    t = ", ".join(names[:n])
    return t + (f" (+{len(names) - n})" if len(names) > n else "")


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    d = args[0] if args else "build/sizecheck_twin"
    rows = inventory(d)
    big = [r for r in rows if r[0] >= LARGE and r[3] != "rodata"]
    small = [r for r in rows if r[0] < LARGE and r[3] != "rodata"]
    ro = [r for r in rows if r[3] == "rodata"]
    if "--small" in sys.argv:
        tot = collections.Counter()
        for r in small:
            tot[r[4]] += r[0]
        for r in small:
            if r[0] >= 1024:
                print(f"{r[0]:>9,}  {r[4]:<6} {r[3]:<5} {r[1]:<32} {r[2]:<20} {readers_text(r[5])}")
        print("small writable arrays (< 64 KiB) per class:",
              ", ".join(f"{c} {tot[c] / 1024:.1f} KiB" for c in ORDER + ["none"] if tot[c]),
              f"| total {sum(tot.values()) / 1024:.1f} KiB")
        return
    md = "--md" in sys.argv
    for title, rs in (("Large writable arrays (64 KiB or more each)", big),
                      ("Small writable arrays of 1 KiB or more", [r for r in small if r[0] >= 1024]),
                      ("Read-only tables of 1 KiB or more", [r for r in ro if r[0] >= 1024])):
        print(f"\n### {title}\n" if md else f"\n{title}")
        if md:
            print("| Bytes | Array | File | Class | Read by |\n|---:|---|---|---|---|")
        for r in rs:
            if md:
                print(f"| {r[0]:,} | `{r[1]}` | {r[2]}.c | {r[4]} | {readers_text(r[5])} |")
            else:
                print(f"{r[0]:>10,}  {r[4]:<6} {r[1]:<32} {r[2]:<20} {readers_text(r[5])}")
    for label, rs in (("large writable", big), ("small writable", small), ("read-only", ro)):
        tot = collections.Counter()
        for r in rs:
            tot[r[4]] += r[0]
        line = ", ".join(f"{c} {tot[c] / 1024:.1f}" for c in ORDER + ["none"] if tot[c])
        print(f"{'- ' if md else ''}{label}: {sum(tot.values()) / 1024:.1f} KiB ({line} KiB)")


if __name__ == "__main__":
    main()
