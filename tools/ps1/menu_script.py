#!/usr/bin/env python3
"""Input script that drives the front end from boot into a Grand Prix race.

  menu_script.py gp --course N [--char-presses K]   > script.txt
  menu_script.py ta --course N [--char-presses K] [--sub S] [--delay D]   > script.txt   (P11 WP5: the same into a Time Attack
                                                    race; P13: S = 0 normal, 1 reverse, 2 balloon, 3 tag)
  menu_script.py tour                               > script.txt   (P11: every in-scope menu screen, then a race)
  menu_script.py roundtrip N                        > script.txt   (P11: N x Grand Prix race -> pause -> quit)

course: 1 Resort Island, 2 Radical City, 3 Regal Ruin, 4 Reactive Factory, 5 Radiant Emerald
        (5 needs the game's --unlock switch: oracle.sh --unlock).
char-presses: presses of Right on the character screen before confirming (0 = the default
        character; the character that results is printed in oracle.log's "race 1 begins" line,
        and it differs with --unlock, whose cursor starts on Super Sonic).

The timings were found with the oracle's menu.log (docs/ps1/oracle-fields.md): Start on the
title after its intro, then Jump confirms each screen once its fade-in has ended.
Lines are "first-frame frame-count pad0 pad1 pad2 pad3" (hex pad words, pad_bits.h).
"""
import sys

START, JUMP, RIGHT = 0x0800, 0x0400, 0x8000
BUTTON = dict(S=0x0800, J=0x0400, A=0x0100, U=0x1000, D=0x2000, L=0x4000, R=0x8000)


def tour():
    """Title, mode select (Left / Right), Options (Up / Down: Times, Load/Save, the Graphics, Sound, Controls and Game
    pages; a page returns with its own item under the cursor, a screen with the cursor on Times), the Time Attack and
    VS menus, then Grand Prix: character select (Right, Right, Left, Left: Sonic), course select (Resort Island) and
    the race's first 500 frames. Found with the oracle's stdout.txt (the screens' DebugLog lines) and sound.log (a
    move is effect 0x01, a confirm 0x02, a back 0x00)."""
    n, sc = 40, 220  # frames after a move, after a screen change
    steps = [("S", 120)] + [("R", n)] * 4 + [("J", sc)]          # title -> mode select -> Options
    steps += [("J", sc), ("A", sc)]                               # Times (ranking) and back
    steps += [("D", n), ("J", sc), ("A", sc)]                     # Load / Save and back
    steps += [("D", n), ("D", n), ("J", n), ("A", n)]             # the Graphics page and back
    for _ in (3, 4, 5):                                           # the Sound, Controls and Game pages
        steps += [("D", n), ("J", n), ("A", n)]
    steps += [("D", n), ("D", n), ("J", sc)]                      # Back: mode select, on Options
    steps += [("L", n)] * 3 + [("J", sc), ("A", sc)]              # the Time Attack menu and back
    steps += [("R", n), ("J", sc), ("A", sc)]                     # the VS menu and back
    steps += [("L", n), ("L", n), ("J", sc)]                      # Grand Prix -> character select
    steps += [("R", n), ("R", n), ("L", n), ("L", n), ("J", 160)]  # characters, back to Sonic
    steps += [("R", n), ("L", n), ("J", sc)]                      # courses, back to Resort Island
    f, out = 400, ["# front end tour (menu_script.py tour)"]
    for b, w in steps:
        out.append(f"{f} 4 {BUTTON[b]:04x}")
        f += w
    out.append(f"{f + 200} 300 {BUTTON['A']:04x}")               # accelerate once the countdown has ended
    return out, f + 700


def roundtrip(count):
    """Grand Prix on Resort Island with Sonic, accelerate, pause (Start), Down twice to Quit, Start: back to mode
    select, cursor on Grand Prix; the next one starts 1,000 frames later."""
    out, c = [f"# {count} x Grand Prix -> race -> pause -> quit (menu_script.py roundtrip {count})", f"400 4 {START:04x}"], 500
    for _ in range(count):
        out += [f"{c} 4 {JUMP:04x}", f"{c + 80} 4 {JUMP:04x}", f"{c + 220} 4 {JUMP:04x}",
                f"{c + 480} 120 {BUTTON['A']:04x}", f"{c + 600} 4 {START:04x}", f"{c + 640} 4 {BUTTON['D']:04x}",
                f"{c + 680} 4 {BUTTON['D']:04x}", f"{c + 720} 4 {START:04x}"]
        c += 1000
    return out, c + 200


SUBS = ("Normal", "Reverse", "Balloon", "Tag")


def gp(course, char_presses, ta=False, sub=0):
    if ta:  # mode select: Right to Time Attack, Jump; the Time Attack menu: Right to the sub-mode, Jump
        out = [f"# front end: title -> Time Attack -> {SUBS[sub]} -> character -> course", f"400 4 {START:04x}",
               f"500 4 {RIGHT:04x}", f"540 4 {JUMP:04x}"]
        f = 760
        for _ in range(sub):
            out.append(f"{f} 4 {RIGHT:04x}")
            f += 40
        out.append(f"{f} 4 {JUMP:04x}")
        f += 60
    else:
        out = ["# front end: title -> Grand Prix -> character -> course", f"400 4 {START:04x}", f"500 4 {JUMP:04x}"]
        f = 560
    for _ in range(char_presses):
        out.append(f"{f} 4 {RIGHT:04x}")
        f += 20
    out.append(f"{f + 20} 4 {JUMP:04x}")
    f += 140
    for _ in range(course - 1):
        out.append(f"{f} 4 {RIGHT:04x}")
        f += 20
    out.append(f"{f + 20} 4 {JUMP:04x}")
    return out


def main(argv):
    if len(argv) >= 2 and argv[1] in ("tour", "roundtrip"):
        out, end = tour() if argv[1] == "tour" else roundtrip(int(argv[2]) if len(argv) > 2 else 10)
        print("\n".join(out + [f"# keys: frames={end}"]))
        return 0
    if len(argv) < 2 or argv[1] not in ("gp", "ta"):
        print(__doc__)
        return 64
    args = argv[2:]
    course, presses, sub, delay = 1, 0, 0, 0
    while args:
        if args[0] == "--course":
            course = int(args[1])
        elif args[0] == "--char-presses":
            presses = int(args[1])
        elif args[0] == "--delay":   # P13: every press D frames later (the race's Random() draws differ)
            delay = int(args[1])
        elif args[0] == "--sub" and argv[1] == "ta":
            sub = int(args[1])
        else:
            print(__doc__)
            return 64
        args = args[2:]
    if not 1 <= course <= 5:
        sys.exit("course must be 1..5")
    if not 0 <= sub <= 3:
        sys.exit("sub must be 0..3")
    out = gp(course, presses, argv[1] == "ta", sub)
    if delay:
        out = [ln if ln.startswith("#") else f"{int(ln.split()[0]) + delay} {ln.split(' ', 1)[1]}" for ln in out]
    print("\n".join(out))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
