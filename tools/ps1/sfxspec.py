#!/usr/bin/env python3
"""P12b WP4 (plan D40): where the effects' high end goes, stage by stage (host only; numbers, no sound written).

  sfxspec.py [DATA] [--only NAME[,NAME...]] [--emph] [--csv OUT]

For every effect file of the bank (srconv sound's slot table, its stored rate from RATES), each stage's band levels
relative to the PC's file, in dB (the bands' energy share, so a gain change cancels):

- pc: the game's WAV at its own rate (the PC mixer plays it resampled to 44.1 kHz; the reference);
- stored: psxavenc's encode at the stored rate, decoded (the rate cut and the ADPCM noise together);
- spu: that decode through the SPU's 4-point interpolation at the voice's pitch (stored rate / 44,100 * 0x1000), out
  at 44.1 kHz: psx-spx "4-Point Gaussian Interpolation", its table copied below, the hardware's formula;
- (--emph) the same two with srconv sound's pre-emphasis in front of the encode (sound.py EMPHASIS).

Bands: 0.1-2, 2-4, 4-6, 6-8, 8-11 kHz. Spectra: Hann-windowed 1,024-point FFTs, averaged (pure Python, stdlib).
"""
import cmath
import math
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "srconv"))
import sound  # noqa: E402

PSXSPX = os.path.join(HERE, "../../../../third_party/psx-spx.github.io/docs/ps1/spu/soundprocessingunitspu.md")
BANDS = ((100, 2000), (2000, 4000), (4000, 6000), (6000, 8000), (8000, 11000))
N = 1024
MAX_FRAMES = 96


def gauss_table():
    t = open(PSXSPX).read()
    i = t.index("The Gauss table contains the following values")
    body = t[t.index("```", i) + 3:t.index("```", t.index("```", i) + 3)]
    vals = []
    for line in body.split("\n"):
        for w in line.split(";")[0].split(","):
            w = w.strip()
            if w:
                neg = w.startswith("-")
                v = int(w.lstrip("-").rstrip("h"), 16)
                vals.append(-v if neg else v)
    assert len(vals) == 512, len(vals)
    return vals


G = gauss_table()


def spu_play(pcm, rate):
    """the SPU voice: pitch counter in 0x1000 = one sample per 44.1 kHz tick, index = bits 4-11 (psx-spx)"""
    pitch = rate * 4096 // 44100
    out, pos = [], 0
    h = [0, 0, 0] + list(pcm)  # oldest, older, old, new: the decoder starts from zeros
    end = len(pcm) << 12
    while pos < end:
        k, i = pos >> 12, (pos >> 4) & 0xFF
        o = (G[0x0FF - i] * h[k]) >> 15
        o += (G[0x1FF - i] * h[k + 1]) >> 15
        o += (G[0x100 + i] * h[k + 2]) >> 15
        o += (G[0x000 + i] * h[k + 3]) >> 15
        out.append(o)
        pos += pitch
    return out


def wav_read(path):
    b = open(path, "rb").read()
    i, rate, bits, data = 12, 0, 16, b""
    while i + 8 <= len(b):
        cid, n = b[i:i + 4], struct.unpack("<I", b[i + 4:i + 8])[0]
        if cid == b"fmt ":
            rate, bits = struct.unpack("<I", b[i + 12:i + 16])[0], struct.unpack("<H", b[i + 22:i + 24])[0]
        elif cid == b"data":
            data = b[i + 8:i + 8 + n]
        i += 8 + n + (n & 1)
    if bits == 8:
        return rate, [(v - 128) << 8 for v in data]
    return rate, list(struct.unpack(f"<{len(data) // 2}h", data[:len(data) // 2 * 2]))


def fft(x):
    n = len(x)
    j = 0
    a = list(x)
    for i in range(1, n):
        bit = n >> 1
        while j & bit:
            j ^= bit
            bit >>= 1
        j |= bit
        if i < j:
            a[i], a[j] = a[j], a[i]
    m = 2
    while m <= n:
        w = cmath.exp(-2j * math.pi / m)
        for s in range(0, n, m):
            wk = 1
            for k in range(m // 2):
                u, v = a[s + k], a[s + k + m // 2] * wk
                a[s + k], a[s + k + m // 2] = u + v, u - v
                wk *= w
        m <<= 1
    return a


HANN = [0.5 - 0.5 * math.cos(2 * math.pi * i / N) for i in range(N)]


def bands(pcm, rate):
    """-> energy per band (linear), Hann 1,024-point frames, at most MAX_FRAMES of the loudest part"""
    frames = [pcm[i:i + N] for i in range(0, len(pcm) - N + 1, N // 2)]
    if not frames:
        frames = [list(pcm) + [0] * (N - len(pcm))]
    frames.sort(key=lambda f: -sum(v * v for v in f))
    acc = [0.0] * (N // 2)
    for f in frames[:MAX_FRAMES]:
        s = fft([v * w for v, w in zip(f, HANN)])
        for k in range(N // 2):
            acc[k] += abs(s[k]) ** 2
    out = []
    for lo, hi in BANDS:
        e = sum(acc[k] for k in range(N // 2) if lo <= k * rate / N < hi)
        out.append(e)
    return out


def rel_db(b, ref):
    """band levels as shares of the 0.1-11 kHz energy, in dB against the reference's shares"""
    t, tr = sum(b) or 1, sum(ref) or 1
    return [10 * math.log10(max(x / t, 1e-12) / max(r / tr, 1e-12)) if r > 0 else 0.0 for x, r in zip(b, ref)]


def effects(data):
    table = sound.slot_table()
    seen, out = set(), []
    for slot in sorted(table):
        f = table[slot]
        if not f or f in seen:
            continue
        seen.add(f)
        out.append((f, slot in sound.LOOP_SLOTS))
    return out


def main(argv):
    data = next((a for a in argv[1:] if not a.startswith("--") and not a.endswith(".csv")
                 and argv[argv.index(a) - 1] not in ("--only", "--csv")), os.path.join(HERE, "../../../SonicR_Data"))
    only = set(argv[argv.index("--only") + 1].upper().split(",")) if "--only" in argv else None
    emph = "--emph" in argv
    rows = []
    print(f"{'effect':14s} {'rate':>5s} {'stage':7s} " + " ".join(f"{lo // 1000}-{hi // 1000}k".rjust(7) for lo, hi in BANDS))
    for f, loop in effects(data):
        if only and f.upper() not in only:
            continue
        src = os.path.join(data, "SOUND", "SFX", f)
        srate, pcm = wav_read(src)
        rate = sound.RATES.get(f, srate)
        ref = bands(pcm, srate)
        stages = [("stored", lambda: sound.decode(sound.pad(sound.encode(src, rate, loop), 16)))]
        if emph:
            stages.append(("emph", lambda: sound.decode(sound.pad(sound.encode_emph(src, rate, loop), 16))))
        for name, dec in stages:
            d = dec()
            st = rel_db(bands(d, rate), ref)
            sp = rel_db(bands(spu_play(d, rate), 44100), ref)
            for tag, v in ((name, st), (name[:3] + "+spu", sp)):
                print(f"{f:14s} {rate:5d} {tag:7s} " + " ".join(f"{x:7.1f}" for x in v))
                rows.append((f, rate, tag, v))
        sys.stdout.flush()
    for tag in sorted({r[2] for r in rows}):
        sel = [r[3] for r in rows if r[2] == tag]
        mean = [sum(v[i] for v in sel) / len(sel) for i in range(len(BANDS))]
        print(f"{'MEAN':14s} {'':5s} {tag:7s} " + " ".join(f"{x:7.1f}" for x in mean))
    if "--csv" in argv:
        with open(argv[argv.index("--csv") + 1], "w") as fh:
            for f, rate, tag, v in rows:
                fh.write(",".join([f, str(rate), tag] + [f"{x:.2f}" for x in v]) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
