#!/usr/bin/env python3
"""P10 WP0: what the game asks of the sound hardware.

Reads the slot table of source/sdl/src/sound/sfx_sdl.c, the WAV headers of the user's SOUND/SFX (the data shim, read
only), the source's effect calls, and the oracle's sound logs (build/twin/ref/<hash>/*.sound: "row sfx slot=0xNN
loops=L ms=M" and "row music trackN.son loops=L ms=M" / "row music stop", a row = one 30 Hz tick).

Prints markdown: the slot table (file, how the game plays it, plays in the logs, sizes as SPU ADPCM at the source
rate and at 11.025 kHz), the peak number of effects sounding at once per log, and the music events per log.

usage: sndcensus.py [REF_DIR]      (default: the newest build/twin/ref/<hash>)
"""
import glob
import os
import re
import struct
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
SRC = os.path.join(ROOT, "source", "sdl", "src")
SFX = os.path.join(ROOT, "..", "SonicR_Data", "SOUND", "SFX")

# PlaySoundWithParams: the four aggregate sounds of UpdateRaceSFX (sound.c), looping with a pitch
LOOPS = {0x05: "Amy's car (engine A)", 0x06: "engines (Eggman, Metal Sonic, Metal Knuckles, Egg Robo)",
         0x0B: "Tails' rotor", 0x11: "Amy's car hovering (engine B)"}
PITCHED = {0x0D: "double jump, pitched one-shot (22050 + 5512 Hz)"}


def slot_table():
    s = open(os.path.join(SRC, "sound", "sfx_sdl.c")).read()
    return {int(a, 16): b for a, b in re.findall(r'\{\s*(0x[0-9A-F]+),\s*"([A-Z0-9]+\.WAV)"\s*\}', s)}


def wav(name):
    b = open(os.path.join(SFX, name), "rb").read()
    i, rate, bits, n = 12, 0, 0, 0
    while i < len(b) - 8:
        cid, ln = b[i:i + 4], struct.unpack("<I", b[i + 4:i + 8])[0]
        if cid == b"fmt ":
            ch, rate = struct.unpack("<HI", b[i + 10:i + 16])
            bits = struct.unpack("<H", b[i + 22:i + 24])[0]
        if cid == b"data":
            n = ln // (ch * bits // 8)
            break
        i += 8 + ln + (ln & 1)
    return rate, bits, n


def adpcm(samples):
    return (samples + 27) // 28 * 16


def callers():
    """slot -> source files that start it (constants only; the variable paths are named in the doc)"""
    out = {}
    pat = [re.compile(r"PlaySoundEffect\(\s*(0x[0-9A-Fa-f]+|\d+)\s*,"), re.compile(r"sfxTrigger\s*=\s*(0x[0-9A-Fa-f]+|\d+)\s*;"),
           re.compile(r"sfxTrigger\s*=\s*\(rv & 1\) \+ (0x33)")]
    for f in sorted(glob.glob(os.path.join(SRC, "*.c")) + glob.glob(os.path.join(SRC, "sound", "*.c"))):
        for line in open(f, errors="replace"):
            for p in pat:
                for m in p.finditer(line):
                    v = int(m.group(1), 0) & 0xFFFF
                    out.setdefault(v, set()).add(os.path.basename(f))
                    if "0x33" in p.pattern:
                        out.setdefault(0x34, set()).add(os.path.basename(f))
    return out


def logs(ref):
    res = {}
    for f in sorted(glob.glob(os.path.join(ref, "*.sound"))):
        name = os.path.basename(f)[:-6]
        if "@" in name:
            continue  # the forced conditions repeat their log's sounds
        sfx, music = [], []
        for line in open(f):
            w = line.split()
            if len(w) < 2:
                continue
            row = int(w[0])
            if w[1] == "sfx":
                slot = int(w[2].split("=")[1], 16)
                ms = int(w[4].split("=")[1])
                sfx.append((row, slot, ms))
            elif w[1] == "music":
                music.append((row, " ".join(w[2:])))
        res[name] = (sfx, music)
    return res


def peak(sfx):
    """effects sounding at once: a slot holds one sound (a replay restarts it); a loop lasts to the log's end"""
    end = {}
    best, at = 0, 0
    last = max((r for r, _, _ in sfx), default=0) + 1
    for row, slot, ms in sfx:
        t = row / 30.0
        end[slot] = float(last) / 30.0 if slot in LOOPS else t + ms / 1000.0
        n = sum(1 for e in end.values() if e > t)
        if n > best:
            best, at = n, row
    return best, at


def main():
    refs = sorted(glob.glob(os.path.join(ROOT, "build", "twin", "ref", "*")), key=os.path.getmtime)
    ref = sys.argv[1] if len(sys.argv) > 1 else refs[-1]
    table, who, lg = slot_table(), callers(), logs(ref)
    plays = {}
    for name, (sfx, _) in lg.items():
        for _, slot, _ in sfx:
            plays[slot] = plays.get(slot, 0) + 1
    print("| Slot | File | Rate | Played by | Kind | Plays in the logs | ADPCM at source | at 11.025 kHz |")
    print("|---|---|---|---|---|---|---|---|")
    files, tot, tot11 = set(), 0, 0
    for slot in sorted(table):
        f = table[slot]
        rate, bits, n = wav(f)
        a = adpcm(n)
        a11 = adpcm(n * 11025 // rate)
        kind = ("loop: " + LOOPS[slot]) if slot in LOOPS else PITCHED.get(slot, "one-shot")
        share = f in files and slot not in LOOPS
        if not share:
            tot, tot11 = tot + a, tot11 + a11
        files.add(f)
        src = ", ".join(sorted(who.get(slot, []))) or "a table or variable (doc)"
        print(f"| 0x{slot:02X} | {f}{' (shared)' if share else ''} | {rate}{'' if bits == 16 else ' 8-bit'} | {src} | "
              f"{kind} | {plays.get(slot, 0)} | {a / 1024:.1f} | {a11 / 1024:.1f} |")
    print(f"\nResident set (each file once, a looping copy where a file is also a one-shot): {tot / 1024:.1f} KiB at "
          f"the source rates, {tot11 / 1024:.1f} KiB all at 11.025 kHz.\n")
    print("| Clip | Samples | ADPCM at 22.05 kHz | at 11.025 kHz |\n|---|---|---|---|")
    for i in range(1, 7):
        rate, bits, n = wav(f"REPLAY{i}.WAV")
        print(f"| REPLAY{i}.WAV | {n} | {adpcm(n) / 1024:.1f} | {adpcm(n * 11025 // rate) / 1024:.1f} |")
    print("\n| Log | Effects started | Peak at once (row) |\n|---|---|---|")
    for name, (sfx, _) in lg.items():
        p, at = peak(sfx)
        print(f"| {name} | {len(sfx)} | {p} ({at}) |")
    print("\n| Log | Music events (row: event) |\n|---|---|")
    for name, (_, music) in lg.items():
        print(f"| {name} | " + "; ".join(f"{r}: {e.split(' ms=')[0]}" for r, e in music) + " |")


if __name__ == "__main__":
    main()
