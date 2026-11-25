#!/usr/bin/env python3
"""Plan a race that collects given objects (Sonic Tokens, Chaos Emeralds) by simulation (P13 WP0).

  route.py --course N --targets I,J,... --idle IDLE.bin --menu MENU.txt --out PREFIX.txt [--racer R] [--unlock]
           [--keys "k=v ..."]

IDLE.bin is the trace of an idle race (the player stands still): racer R's first lap is the line, with its heights.

The autopilot (source/sdl/oracle/bot.c) cannot find a way to an object off the racing line by itself: they sit on
ledges, under bridges, behind walls. This tool searches for one with the deterministic oracle instead. For each
object, in the order the line passes them, it replays the input found so far (`input=` + `autopilot_from=`) and lets
the bot leave the line at a chosen line index (`approach=`), drive to the object and come back the way it went. The
candidate line points are those at about the object's height (many objects sit on another level than the nearest part
of the line: under a bridge, on a ledge), nearest first. The first one (and jump pattern) whose run collects the object
is kept: the run's pad words up to the frame the bot
was back on the line become the new prefix. Objects no approach reaches are reported and skipped.

Output: PREFIX.txt, an input script (menus and the collecting drive) plus a "# route:" line with the frame where the
autopilot takes over, for record_race.sh ROUTE=.
"""
import os
import re
import subprocess
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
JUMPS = [None, "120:0-4,6-16"]
CANDIDATES = 10                      # line points tried per object and jump pattern
CHAR_HEIGHT = 64                     # the trigger compares the object with the player's height + about this (units)


def line_from_trace(path, racer, every=5):
    """The line as trace.py path makes it (same points), with each point's height."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from trace import Trace
    t = Trace(path)
    ix = t.index
    px, py, pz, laps = (ix[f"p{racer}_posX"], ix[f"p{racer}_posY"], ix[f"p{racer}_posZ"],
                        ix[f"p{racer}_lapsCompleted"])
    out, n = [], 0
    for i in range(t.rows):
        r = t.row(i)
        if r[ix["race"]] != 1 or r[ix["intro_countdown"]] > 0:
            continue
        if r[laps] >= 1:
            break
        if n % every == 0:
            out.append((r[px], r[pz], -r[py] >> 12))
        n += 1
    return out


def candidates(line, x, z, h):
    """Line indices at about height h (the object's), nearest in plan first, at least 4 points apart."""
    scored = []
    for i, (lx, lz, lh) in enumerate(line):
        dh = h - CHAR_HEIGHT - lh
        if -150 < dh < 250:
            scored.append((((lx / 4096 - x) ** 2 + (lz / 4096 - z) ** 2) ** 0.5, i))
    out = []
    for _, i in sorted(scored):
        if all(min(abs(i - j), len(line) - abs(i - j)) >= 4 for j in out):
            out.append(i)
        if len(out) == CANDIDATES:
            break
    return out


def opt(args, name, default=None):
    return args[args.index(name) + 1] if name in args else default


def read_lines(path):
    return [ln for ln in open(path).read().splitlines() if ln and not ln.startswith("#")]


def truncate(lines, end):
    """Run-length script lines (first count p0 p1 p2 p3) cut at frame end."""
    out = []
    for ln in lines:
        f = ln.split()
        first, count = int(f[0]), int(f[1])
        if first >= end:
            break
        out.append(" ".join([str(first), str(min(count, end - first))] + f[2:]))
    return out


def run(tag, unlock, keys):
    cmd = [os.path.join(ROOT, "tools/ps1/oracle.sh"), "--tag", tag, "--timeout", "300"]
    if unlock:
        cmd.append("--unlock")
    subprocess.run(cmd + ["--"] + keys, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    d = os.path.join(ROOT, "build/oracle/runs", tag)
    log = open(os.path.join(d, "oracle.log")).read() if os.path.exists(os.path.join(d, "oracle.log")) else ""
    return d, log


def main(argv):
    args = argv[1:]
    course, targets = int(opt(args, "--course")), opt(args, "--targets").split(",")
    idle, menu, out = opt(args, "--idle"), opt(args, "--menu"), opt(args, "--out")
    unlock, extra = "--unlock" in args, (opt(args, "--keys", "") or "").split()
    work = os.path.join(os.path.dirname(os.path.abspath(out)), f"route-c{course}")
    os.makedirs(work, exist_ok=True)
    line = line_from_trace(idle, int(opt(args, "--racer", 2)))
    path = os.path.join(work, "path.txt")
    open(path, "w").write("".join(f"{x} {z}\n" for x, z, _ in line))

    # line index of each object: the bot's own listing (first run)
    _, log = run("route-scan", unlock, [f"input={menu}", "autopilot=1", f"path={path}", f"targets={','.join(targets)}",
                                        "frames=1600"] + extra)
    pts = {int(m.group(1)): (int(m.group(2)), int(m.group(3)), int(m.group(4)), int(m.group(5)))
           for m in re.finditer(r"bot: point (\d+) at \((-?\d+), (-?\d+)\) height (-?\d+): line index (\d+)", log)}
    lidx = {k: v[3] for k, v in pts.items()}
    order = sorted(range(len(targets)), key=lambda k: lidx.get(k, 0))
    prefix, start, found = read_lines(menu), 0, []
    for k in order:
        t, ok = targets[k], False
        if k not in pts:
            print(f"route.py: {t}: not listed by the bot (hidden?)", flush=True)
            continue
        cands = candidates(line, *pts[k][:3])
        print(f"route.py: {t} at {pts[k][:3]}: line points {cands}", flush=True)
        for jump in JUMPS:
            for ap in cands:
                pre = os.path.join(work, "prefix.txt")
                open(pre, "w").write("\n".join(prefix) + "\n")
                keys = [f"input={pre}", "autopilot=1", f"autopilot_from={start}", f"path={path}", f"targets={t}",
                        f"approach={ap}", "record=r.txt", f"frames={start + 4500}"] + extra
                if jump:
                    keys.append(f"jump={jump}")
                d_, log = run("route-try", unlock, keys)
                got = re.search(r"target 0 collected after \d+ frames at frame (\d+)", log)
                back = re.search(r"target 0 collected.*\n(?:.*\n)*?bot: back on the line at frame (\d+)", log)
                if got and back:
                    rec = read_lines(os.path.join(d_, "r.txt"))
                    end = int(back.group(1))
                    prefix, start = truncate(rec, end), end
                    found.append((t, ap, jump, int(got.group(1))))
                    print(f"route.py: {t} collected at frame {got.group(1)} (leaving the line at {ap}, jump {jump}),"
                          f" back on the line at {end}", flush=True)
                    ok = True
                    break
            if ok:
                break
        if not ok:
            print(f"route.py: {t}: no approach collects it", flush=True)
    subprocess.run(["rm", "-rf", os.path.join(ROOT, "build/oracle/runs/route-scan"),
                    os.path.join(ROOT, "build/oracle/runs/route-try"), work])
    with open(out, "w") as f:
        f.write(f"# route.py --course {course} --targets {','.join(targets)}: {len(found)} of {len(targets)} collected\n")
        for t, ap, jump, fr in found:
            f.write(f"#   {t} at frame {fr} (line index {ap}, jump {jump})\n")
        f.write(f"# route: autopilot_from={start}\n")
        f.write("\n".join(prefix) + "\n")
    return 0 if len(found) == len(targets) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
