#!/usr/bin/env python3
"""P10: do the console's effects sound where, and for as long as, the game started them?

Inputs: an audio capture of a gametest run (tools/ps1/ds_boot.sh DS_CAPTURE=..., 44.1 kHz 16-bit WAV, emulated time),
the run's RAM export and ELF (the key-on ring g_srSndRing: slot << 24 | live vertical blank, and the counters
g_srSnd / g_srSndSlotKeys of source/ps1/audio/sound.cpp), and optionally the oracle's sound log.

1. Key-ons per slot = the sound log's sfx lines per slot (the console played what the game asked for).
2. The clock: vertical blank -> capture time at 59.826 Hz (NTSC), offset by the run's first key on, which follows the
   boot's silence, against the capture's first sound.
3. No key on falls where the capture is silent (the 60 ms after it); the keys shifted by 2 s are the control.
4. The expected effects track (with the music added when the run played some, item 6) is rendered on the host: every key on's sample decoded from SFX.BNK (srconv's ADPCM
   decoder) at its time, a slot keyed again cutting its previous sound, summed as energy, at unit volume. Its 5 ms
   envelope is correlated with the capture's over the race at lags -200..+200 ms: the peak must be at |lag| <= 20 ms,
   >= 0.85, and stand 0.05 over every lag beyond 100 ms (a wrong time, length or a missing sound flattens it).

5. The replay commentary (D35), when the run played it: the decoded clip against the capture with the effects taken
   out, at its play's vertical blank: peak within 20 ms, >= 0.7.
6. The music (P10 WP3), when the run played any (g_srCdaLog / g_srCdaAt / g_srCdaStart / g_srCdaStop of
   source/ps1/audio/cdda.cpp): every play's track from its sector offset, from the drive's start to its stop, decoded
   from the disc's tracks (MUSIC_DIR: build/ps1/music-short, or the install's MUSIC for a full disc) and added to the
   expected track: the correlation must rise by 0.02 or more, and its peak stay within 20 ms.

usage: sndcheck.py CAPTURE.wav RAM.bin ELF [SOUND_LOG [MUSIC_DIR]]     exit 0 when every check passes
"""
import array
import os
import re
import struct
import subprocess
import sys

WIN = 220  # 5 ms at 44.1 kHz


def wav_env(path):
    b = open(path, "rb").read()
    i = 12
    while i < len(b) - 8:
        cid, ln = b[i:i + 4], struct.unpack("<I", b[i + 4:i + 8])[0]
        if cid == b"fmt ":
            ch, rate = struct.unpack("<HI", b[i + 10:i + 16])
        if cid == b"data":
            d = array.array("h")
            d.frombytes(b[i + 8:i + 8 + (min(ln, len(b) - i - 8) & ~3)])
            break
        i += 8 + ln + (ln & 1)
    env = []
    step = WIN * ch
    for k in range(0, len(d) - step, step):
        s = 0
        for x in d[k:k + step:4]:  # every 4th sample: enough for an envelope
            s += x * x
        env.append((s / (step / 4)) ** 0.5)
    return rate, env


def syms(elf):
    out = {}
    for line in subprocess.run(["mipsel-none-elf-nm", elf], capture_output=True, text=True).stdout.split("\n"):
        w = line.split()
        if len(w) == 3:
            out[w[2]] = int(w[0], 16)
    return out


def main():
    cap, ram, elf = sys.argv[1:4]
    m = open(ram, "rb").read()
    s = syms(elf)

    def rd(name, n=1):
        return struct.unpack_from(f"<{n}I", m, s[name] & 0x1FFFFF)
    snd = rd("g_srSnd", 8)
    print(f"keys on {snd[0]}, most voices busy {snd[1]}, voices taken {snd[2]}, plays dropped {snd[3]}, bank "
          f"{snd[4]} B read back crc {snd[5]:08x}, clip loads {snd[6]}, clip plays {snd[7]}")
    keys = rd("g_srSndSlotKeys", 64)
    ok = True
    if len(sys.argv) > 4:
        log = {}
        for line in open(sys.argv[4]):
            w = line.split()
            if len(w) > 2 and w[1] == "sfx":
                sl = int(w[2].split("=")[1], 16)
                log[sl] = log.get(sl, 0) + 1
        diff = [f"0x{x:02X} {keys[x]}/{log.get(x, 0)}" for x in range(64) if keys[x] != log.get(x, 0)]
        print(f"key-ons per slot against the sound log: {'equal' if not diff else 'DIFFER ' + ', '.join(diff)} "
              f"({sum(keys)} / {sum(log.values())})")
        ok = not diff
    n = rd("g_srSndRingN")[0]
    ring = rd("g_srSndRing", 1024)
    ev = list(ring[:min(n, 1024)])
    ev = [(e >> 24, e & 0xFFFFFF) for e in ev]
    rate, env = wav_env(cap)
    fps = rate / WIN
    hz = 59.826
    first = next(k for k in range(int(0.5 * fps), len(env)) if env[k] > 100)
    off = first - int(ev[0][1] / hz * fps)
    t = [off + int(vb / hz * fps) for _, vb in ev]
    print(f"clock: {hz} Hz, first key on (0x{ev[0][0]:02X} at vertical blank {ev[0][1]}) at {first * WIN / rate:.2f} s "
          f"of the capture; {len(ev)} keys on in the ring")

    def silent(shift):
        return [i for i in range(len(ev)) if 0 <= t[i] + shift and t[i] + shift + 12 < len(env) and
                max(env[t[i] + shift:t[i] + shift + 12]) <= 30]
    sil = silent(0)
    print(f"keys on in silence: {len(sil)}" + (" (" + ", ".join(f"0x{ev[i][0]:02X}@{ev[i][1]}" for i in sil[:8]) + ")"
                                                if sil else "")
          + f"; control, the keys 2 s later: {len(silent(int(2 * fps)))}")

    # the expected track
    here = os.path.dirname(os.path.abspath(__file__))
    sys.path.insert(0, os.path.join(here, "srconv"))
    import sound
    hdr = open(os.path.join(here, "../../source/ps1/gen/srsound.h")).read()
    rows = {int(sl, 16): (int(a, 16), int(b), int(r)) for sl, a, b, r in
            re.findall(r"/\* 0x([0-9A-F]+): 0x([0-9A-F]+) (\d+) B (\d+) Hz", hdr)}
    bank = open(os.path.join(here, "../../build/ps1data/SFX.BNK"), "rb").read()
    senv = {}
    for sl, (a, b, r) in rows.items():
        pcm = sound.decode(bank[a - sound.BANK_ADDR:a - sound.BANK_ADDR + b])
        per, e, k = WIN * r / rate, [], 0.0
        while int(k + per) <= len(pcm):
            seg = pcm[int(k):int(k + per)]
            e.append(sum(x * x for x in seg) / max(1, len(seg)))
            k += per
        senv[sl] = e
    n_env = len(env)
    ren = [0.0] * n_env
    cut = {}
    spans = []
    for i, (sl, _) in enumerate(ev):
        if sl in cut:
            j = cut[sl]
            spans[j] = (spans[j][0], spans[j][1], min(spans[j][2], t[i]))
        cut[sl] = len(spans)
        spans.append((t[i], sl, t[i] + len(senv.get(sl, []))))
    for k0, sl, k1 in spans:
        e = senv.get(sl, [])
        for k in range(max(0, k0), min(k1, n_env)):
            ren[k] += e[k - k0]
    eff2 = ren[:]
    ren = [x ** 0.5 for x in ren]
    # the music: each logged play's audio, from the drive's start to its stop (rms per window, every 4th frame)
    mus2 = [0.0] * n_env
    nplays = min(rd("g_srCdaLogN")[0], 64) if "g_srCdaLogN" in s else 0
    mdir = sys.argv[5] if len(sys.argv) > 5 else os.path.join(here, "../../build/ps1/music-short")
    for i in range(nplays):
        e, at, st, sp = rd("g_srCdaLog", 64)[i], rd("g_srCdaAt", 64)[i], struct.unpack_from("<64B", m, s["g_srCdaStart"] & 0x1FFFFF)[i], rd("g_srCdaStop", 64)[i]
        trk, sec = e >> 24, (e >> 8) & 0xFFFF
        p = os.path.join(mdir, f"track{trk}.pcm")
        if not os.path.exists(p):
            p = os.path.join(mdir, f"track{trk}.son")
        if not os.path.exists(p):
            continue
        k0 = off + int((at + st) / hz * fps)
        k1 = off + int(sp / hz * fps) if sp else n_env
        with open(p, "rb") as f:
            f.seek(sec * 2352)
            raw = f.read(max(0, (k1 - k0)) * WIN * 4)
        d = array.array("h")
        d.frombytes(raw[:len(raw) & ~3])
        for j in range(0, max(0, min(k1, n_env) - k0)):
            seg = d[j * WIN * 2:(j + 1) * WIN * 2:4]
            if not seg or k0 + j < 0:
                break
            mus2[k0 + j] += sum(x * x for x in seg) / len(seg)
    lo, hi = max(0, t[0] - 50), min(n_env, max(t) + 200)
    # the replay commentary is not in the expected track: its span (+ 1 s) is left out of the window
    clip, cvb = rd("g_srSndClipAt", 2)
    c0 = off + int(cvb / hz * fps)
    cspan = range(c0 - int(fps), c0 + int(9 * fps)) if clip else range(0)
    win = [k for k in range(lo, hi) if k not in cspan]

    def corr(lag):
        a = [env[k] for k in win]
        b = [ren[k - lag] if 0 <= k - lag < n_env else 0.0 for k in win]
        ma, mb = sum(a) / len(a), sum(b) / len(b)
        sab = sum((x - ma) * (y - mb) for x, y in zip(a, b))
        sa = sum((x - ma) ** 2 for x in a) ** 0.5
        sb = sum((y - mb) ** 2 for y in b) ** 0.5
        return sab / (sa * sb) if sa and sb else 0.0
    cs = [(lag * WIN * 1000 // rate, corr(lag)) for lag in range(-40, 41, 2)]
    blag, bc = max(cs, key=lambda x: x[1])
    far = max(c for lag, c in cs if abs(lag) > 100)
    print(f"expected track vs capture ({len(win) * WIN / rate:.0f} s): correlation {bc:.3f} at {blag:+d} ms; "
          f"best beyond 100 ms {far:.3f}")
    print("  by lag (ms): " + " ".join(f"{lag:+d}:{c:.2f}" for lag, c in cs[::4]))
    good = ok and not sil and abs(blag) <= 20 and bc >= 0.85 and bc >= far + 0.05
    if nplays:
        eff_only = bc
        best = None
        for g in (0.25, 0.5, 1.0, 2.0, 4.0):
            ren = [(a + g * g * b) ** 0.5 for a, b in zip(eff2, mus2)]
            cs2 = [(lag * WIN * 1000 // rate, corr(lag)) for lag in range(-40, 41, 2)]
            l2, c2 = max(cs2, key=lambda x: x[1])
            f2 = max(c for lag, c in cs2 if abs(lag) > 100)
            if best is None or c2 > best[2]:
                best = (g, l2, c2, f2)
        g, l2, c2, f2 = best
        print(f"with the music ({nplays} plays, gain {g}): correlation {c2:.3f} at {l2:+d} ms, best beyond 100 ms "
              f"{f2:.3f} (effects only {eff_only:.3f})")
        # the capture holds the music too: the effects are judged with it
        good = (ok and not sil and abs(l2) <= 20 and c2 >= 0.85 and c2 >= f2 + 0.05 and c2 >= eff_only + 0.02)
        ren = [x ** 0.5 for x in eff2]
    # 5. the replay commentary (D35): the clip's envelope against the capture with the expected effects taken out,
    # at its play's vertical blank; the peak must be within 20 ms and stand over the lags beyond 300 ms
    if clip:
        cb = open(os.path.join(here, f"../../build/ps1data/RPL{clip}.BNK"), "rb").read()
        pcm = sound.decode(cb)
        per, ce, k = WIN * sound.CLIP_RATE / rate, [], 0.0
        while int(k + per) <= len(pcm):
            seg = pcm[int(k):int(k + per)]
            ce.append((sum(x * x for x in seg) / max(1, len(seg))) ** 0.5)
            k += per
        res = [max(0.0, env[k] ** 2 - ren[k] ** 2) ** 0.5 for k in range(n_env)]

        def ccorr(lag):
            a = [res[c0 + lag + i] if 0 <= c0 + lag + i < n_env else 0.0 for i in range(len(ce))]
            ma, mb = sum(a) / len(a), sum(ce) / len(ce)
            sab = sum((x - ma) * (y - mb) for x, y in zip(a, ce))
            sa = sum((x - ma) ** 2 for x in a) ** 0.5
            sb = sum((y - mb) ** 2 for y in ce) ** 0.5
            return sab / (sa * sb) if sa and sb else 0.0
        cl = [(lag * WIN * 1000 // rate, ccorr(lag)) for lag in range(-120, 121, 2)]
        clag, cc = max(cl, key=lambda x: x[1])
        cfar = max(c for lag, c in cl if abs(lag) > 300)
        print(f"replay clip RPL{clip}.BNK ({len(ce) * WIN / rate:.1f} s) played at vertical blank {cvb}: correlation "
              f"{cc:.3f} at {clag:+d} ms; best beyond 300 ms {cfar:.3f}")
        good = good and abs(clag) <= 20 and cc >= 0.7 and cc >= cfar + 0.1
    print("sndcheck: " + ("PASS" if good else "FAIL"))
    sys.exit(0 if good else 1)


if __name__ == "__main__":
    main()
