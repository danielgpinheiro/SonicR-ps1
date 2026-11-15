#!/usr/bin/env python3
"""Input script that drives the front end from boot into a Grand Prix race.

  menu_script.py gp --course N [--char-presses K]   > script.txt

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


def gp(course, char_presses):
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
    if len(argv) < 2 or argv[1] != "gp":
        print(__doc__)
        return 64
    args = argv[2:]
    course, presses = 1, 0
    while args:
        if args[0] == "--course":
            course = int(args[1])
        elif args[0] == "--char-presses":
            presses = int(args[1])
        else:
            print(__doc__)
            return 64
        args = args[2:]
    if not 1 <= course <= 5:
        sys.exit("course must be 1..5")
    print("\n".join(gp(course, presses)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
