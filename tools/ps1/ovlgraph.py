#!/usr/bin/env python3
"""P11: the front end's overlay boundary, from the objects' relocations.

  ovlgraph.py [BUILD_DIR] [--edges] [--check] [--ld OUT]

BUILD_DIR (default build/ps1/game) holds the console's objects, one section per function and per data object
(nugget's -ffunction-sections -fdata-sections). A node is one section of one object; an edge is a relocation in one
section that names a symbol defined in another (a call, a jump table, an address taken, a data reference).

The front end is the objects of FRONT (below): everything in them leaves the resident image for the overlay
(docs/ps1/screens.md). Any reference from a resident section to a front section must go through an overlay stub
(source/ps1/ui/overlay.c) or be moved; this tool lists them:

- default: the front end's size by kind (text, rodata, data, bss), the resident -> front edges by callee, the front
  -> resident callees count;
- --edges: every resident -> front edge with its caller section;
- --check: exit 1 when a resident -> front edge is not to an entry point of ENTRIES (a stub exists for each). On a
  build with the overlay (WP4: front_sections.ld present) it checks the linked ELF instead: every jal / j into .front
  from resident .text must be in a __wrap_ stub (ui/overlay.c).
- --ld OUT (WP4): writes the overlay's input sections for source/ps1/front.ld: the front objects' text and rodata
  sections, less every section resident code reaches (and, to a fixpoint, what those reach), the ENTRIES excepted
  (resident code calls them through ui/overlay.c's --wrap stubs). Front data and bss stay resident: screen state then
  survives an overlay reload, and resident code may name them. Prints what was kept resident and the overlay's size.
"""
import collections
import os
import re
import subprocess
import sys

# the front end's source files (game_src/src_<name>.o): the screens, the title and logo scenes, credits
FRONT = ["screens", "screen_menu", "screen_charsel", "screen_course", "screen_results", "screen_misc",
         "screen_timeattack", "screen_multimode", "logo_render", "title_render"]
# the functions resident code may call through a stub (main.c's screen flow, game_loop.c's scene set-up)
ENTRIES = {"SegaLogoScreen", "TravellersTalesLogoScreen", "TitleScreen", "MainMenuScreen", "CharacterSelectScreen",
           "CourseSelectScreen", "MultiPlayerScreen", "TimeAttackModeSelect", "MultiPlayerModeSelect",
           "OptionsMenuScreen", "LoadSaveScreen", "TimeRankingScreen", "CreditsScreen", "ResultsScreen",
           "NetworkScreen", "NetworkScreenReentry"}


def objects(build):
    for root, _, files in os.walk(build):
        for f in files:
            if f.endswith(".o"):
                yield os.path.join(root, f)


def front_obj(path):
    b = os.path.basename(path)
    return b.startswith("src_") and b[4:-2] in FRONT


def read(path):
    """section sizes, symbol -> section (defined), and relocations per section"""
    secs = {}
    h = subprocess.run(["mipsel-none-elf-objdump", "-h", path], capture_output=True, text=True).stdout
    for line in h.split("\n"):
        w = line.split()
        if len(w) >= 7 and w[0].isdigit():
            secs[w[1]] = int(w[2], 16)
    defs, glob = {}, set()
    t = subprocess.run(["mipsel-none-elf-objdump", "-t", path], capture_output=True, text=True).stdout
    for line in t.split("\n"):
        m = re.match(r"^[0-9a-f]{8} (.)(.{6}) (\S+)\s+[0-9a-f]{8} (.+)$", line)
        if not m:
            continue
        scope, sec, name = m.group(1), m.group(3), m.group(4).strip()
        if sec in ("*UND*", "*ABS*") or name.startswith(".hidden "):
            name = name.replace(".hidden ", "")
            if sec in ("*UND*", "*ABS*"):
                continue
        defs[name] = sec
        if scope in "gu" or "O" in m.group(2) and scope == "g":
            glob.add(name)
    relocs = collections.defaultdict(set)
    r = subprocess.run(["mipsel-none-elf-objdump", "-r", path], capture_output=True, text=True).stdout
    cur = None
    for line in r.split("\n"):
        m = re.match(r"RELOCATION RECORDS FOR \[(.+)\]:", line)
        if m:
            cur = m.group(1)
            continue
        w = line.split()
        if cur and len(w) == 3 and re.match(r"[0-9a-f]{8}$", w[0]):
            relocs[cur].add(re.sub(r"[+-]0x[0-9a-f]+$", "", w[2]))
    return secs, defs, glob, relocs


def kind(sec):
    for k in ("text", "rodata", "data", "sdata", "bss", "sbss"):
        if sec == "." + k or sec.startswith("." + k + "."):
            return {"sdata": "data", "sbss": "bss"}.get(k, k)
    return None


def main(argv):
    build = next((a for a in argv[1:] if not a.startswith("--")), "build/ps1/game")
    info = {p: read(p) for p in objects(build)}
    owner = {}  # global symbol -> (object, section)
    for p, (_, defs, glob, _) in info.items():
        for name in glob:
            if name in defs and kind(defs[name]):
                owner.setdefault(name, (p, defs[name]))
    size = collections.Counter()
    for p, (secs, _, _, _) in info.items():
        if front_obj(p):
            for s, n in secs.items():
                if kind(s):
                    size[kind(s)] += n
    into, out = collections.defaultdict(set), collections.Counter()
    for p, (secs, defs, glob, relocs) in info.items():
        for sec, syms in relocs.items():
            if not kind(sec):
                continue
            for name in syms:
                if name in defs and name not in glob:
                    tgt = (p, defs[name])  # local: this object's section
                else:
                    tgt = owner.get(name)
                if not tgt or tgt[0] == p and tgt[1] == sec:
                    continue
                src_front, tgt_front = front_obj(p), front_obj(tgt[0])
                if not src_front and tgt_front:
                    into[name].add(f"{os.path.basename(p)}:{sec}")
                elif src_front and not tgt_front:
                    out[name] += 1
    if "--ld" in argv:
        return write_ld(argv[argv.index("--ld") + 1], info, owner)
    total = sum(size.values())
    print(f"front end: {total / 1024:.1f} KiB (" + ", ".join(f"{k} {v / 1024:.1f}" for k, v in sorted(size.items())) + ")")
    print(f"resident -> front: {len(into)} symbols")
    for name in sorted(into, key=lambda n: (-len(into[n]), n)):
        callers = sorted(into[name])
        print(f"  {name}  <- {len(callers)}: " + ", ".join(c.split(':')[0].replace('src_', '').replace('.o', '') + ':'
                                                       + c.split(':')[1].replace('.text.', '') for c in callers[:6])
              + (" ..." if len(callers) > 6 else ""))
    print(f"front -> resident: {len(out)} symbols")
    if "--check" in argv and os.path.exists(os.path.join(build, "front_sections.ld")):
        return check_elf(os.path.join(build, "sonicr.elf"))
    if "--check" in argv:
        bad = [n for n in into if n not in ENTRIES]
        if bad:
            print("ovlgraph: FAIL resident code reaches the front end outside the stubs: " + ", ".join(sorted(bad)))
            return 1
        print("ovlgraph: PASS")
    return 0


def check_elf(elf):
    """WP4, on the linked image: every jal into the overlay (.front) from outside it comes from a __wrap_ stub"""
    nm = subprocess.run(["mipsel-none-elf-nm", elf], capture_output=True, text=True).stdout
    sym = {w[2]: int(w[0], 16) for w in (l.split() for l in nm.split("\n")) if len(w) == 3}
    lo, hi = sym["__sr_front_start"], sym["__sr_front_end"]
    dis = subprocess.run(["mipsel-none-elf-objdump", "-d", "--no-show-raw-insn", "-j", ".text", elf],
                         capture_output=True, text=True).stdout
    func, bad, calls = "", [], 0
    for line in dis.split("\n"):
        m = re.match(r"^[0-9a-f]{8} <(.+)>:$", line)
        if m:
            func = m.group(1)
            continue
        m = re.match(r"^\s*[0-9a-f]+:\s+(jal|j)\s+([0-9a-f]+)", line)
        if m and lo <= int(m.group(2), 16) < hi:
            calls += 1
            if not func.startswith("__wrap_"):
                bad.append(f"{func} -> {m.group(2)}")
    if bad:
        print("ovlgraph: FAIL resident code jumps into the overlay outside the stubs: " + ", ".join(bad[:12]))
        return 1
    print(f"ovlgraph: PASS ({calls} jumps into the overlay, all from the stubs; overlay {(hi - lo) / 1024:.1f} KiB)")
    return 0


def write_ld(out, info, owner):
    """the overlay's input sections (see --ld above) -> 0"""
    cand = {(p, s) for p, (secs, _, _, _) in info.items() if front_obj(p) for s in secs if kind(s) in ("text", "rodata")}
    edges = collections.defaultdict(set)  # (object, section) -> targets
    entry_secs = set()
    for p, (secs, defs, glob, relocs) in info.items():
        for sec, syms in relocs.items():
            if not kind(sec):
                continue
            for name in syms:
                tgt = (p, defs[name]) if name in defs and name not in glob else owner.get(name)
                if not tgt or tgt == (p, sec):
                    continue
                if name in ENTRIES and tgt[0] != p:
                    entry_secs.add(tgt)
                    continue  # through a stub
                edges[(p, sec)].add(tgt)
    # sections resident at run time: everything outside the front objects, and the front objects' data and bss
    keep = set()
    # roots: every section that stays resident -- outside the movable objects, and their data and bss (a function
    # pointer stored there may be called by resident code). The console's glue (game/front.c, render/front.cpp) was
    # measured as a candidate too: 1.7 KiB movable, the rest reached from resident hooks; it stays resident.
    work = [n for n in edges if n not in cand]
    seen = set(work)
    while work:
        n = work.pop()
        for t in edges.get(n, ()):
            if t in cand and t not in keep:
                keep.add(t)
                work.append(t)
            if t not in seen:
                seen.add(t)
                if t not in cand:
                    work.append(t)
    # the front data / bss sections are resident too: what they name stays where it is (a pointer into the overlay is
    # fine as long as only front code follows it), so they are not roots
    ovl = sorted(cand - keep)
    size = sum(info[p][0][s] for p, s in ovl)
    kept = sum(info[p][0][s] for p, s in keep)
    lines = ["/* Generated by tools/ps1/ovlgraph.py --ld -- do not edit. The front end's overlay sections (WP4). */"]
    for p, s in ovl:
        lines.append(f"        *{os.path.basename(p)}({s})")
    with open(out + ".tmp", "w") as fh:
        fh.write("\n".join(lines) + "\n")
    os.replace(out + ".tmp", out)
    print(f"ovlgraph: overlay {len(ovl)} sections {size / 1024:.1f} KiB; kept resident {len(keep)} sections "
          f"{kept / 1024:.1f} KiB: " + ", ".join(sorted(s.replace('.text.', '') for _, s in keep if kind(s) == "text")))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
