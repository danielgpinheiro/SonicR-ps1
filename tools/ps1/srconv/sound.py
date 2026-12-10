"""P10 WP1: the effects as SPU ADPCM (srconv.py sound).

- SFX.BNK: every effect file the game loads at InitDirectSound (the slot table of source/sdl/src/sound/sfx_sdl.c),
  each file once (a slot sharing a file shares its sample), encoded by psxavenc (third_party/psxavenc) at its rate of
  RATES (docs/ps1/sfx-banks.md) and laid out from SPU address BANK_ADDR. The four looping slots get a looping encode.
  The file is uploaded as one block at boot.
- RPL1..6.BNK: the replay commentary clips (plan D35), 11.025 kHz, one at a time at CLIP_ADDR (after the bank).
- source/ps1/gen/srsound.h: the slot and clip tables (addresses, sizes, rates; numbers only, no sound data).

psxavenc prepends a silent block to every sample (the decoder starts clean), ends a one-shot with an end-without-
repeat block (the voice releases and mutes: the end needs no polling) and a loop (-l 0) with end + repeat back to
its first sound block. Samples are padded to 16 bytes (one ADPCM block); the bank and each clip to 64 bytes (the SPU
DMA's 16-word chunk). Deterministic: the same input gives the same bytes (checked by `sound --twice`).
"""
import os
import re
import struct
import subprocess
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "../../.."))
# P17 (D70): $PSXAVENC, else the workspace's build, else psxavenc on PATH
PSXAVENC = os.environ.get("PSXAVENC") or os.path.join(REPO, "../../third_party/psxavenc/build/psxavenc")
if not os.path.isfile(PSXAVENC):
    import shutil as _shutil
    PSXAVENC = _shutil.which("psxavenc") or PSXAVENC

BANK_ADDR = 0x1000          # 0x0000-0x0FFF: the SPU's capture buffers
SPU_END = 0x7FFE0           # the silent block for parked voices (the driver writes it)
MARGIN = 4096
LOOP_SLOTS = (0x05, 0x06, 0x0B, 0x11)   # UpdateRaceSFX's aggregate sounds (PlaySoundWithParams)
CLIP_RATE = 11025
# docs/ps1/sfx-banks.md "Rate list": the six longest effects at 11.025 kHz, every other at its source rate
# P12b WP4: the spin dash pair at 14 kHz (the SPU RAM's spare: +7.2 KB), their sound above 5.5 kHz was most of what
# 11.025 kHz lost (console RMS against the PC's: -3.4 / -4.8 dB -> -1.9 / -3.5); the other four lose little (0.5 dB)
RATES = {"TAILS.WAV": 11025, "THUNDER.WAV": 11025, "GETCHAOS.WAV": 11025, "SPIN.WAV": 14000, "GOTALL.WAV": 11025,
         "SPINREV.WAV": 14000}


def slot_table():
    s = open(os.path.join(REPO, "source/sdl/src/sound/sfx_sdl.c")).read()
    return {int(a, 16): b for a, b in re.findall(r'\{\s*(0x[0-9A-F]+),\s*"([A-Z0-9]+\.WAV)"\s*\}', s)}


def wav_info(path):
    b = open(path, "rb").read()
    i, rate, ch, bits, n = 12, 0, 0, 0, 0
    while i < len(b) - 8:
        cid, ln = b[i:i + 4], struct.unpack("<I", b[i + 4:i + 8])[0]
        if cid == b"fmt ":
            ch, rate = struct.unpack("<HI", b[i + 10:i + 16])
            bits = struct.unpack("<H", b[i + 22:i + 24])[0]
        if cid == b"data":
            n = ln // (ch * bits // 8)
            break
        i += 8 + ln + (ln & 1)
    return rate, n


def encode(src, rate, loop):
    """psxavenc cannot write to stdout (it makes a file named "-"): a temporary file in the system's temp folder"""
    tmp = os.path.join(os.environ.get("TMPDIR", "/tmp"), f"srconv_{os.getpid()}.spu")
    args = [PSXAVENC, "-q", "-t", "spu", "-f", str(rate), "-a", "16"] + (["-l", "0"] if loop else []) + [src, tmp]
    subprocess.run(args, check=True, capture_output=True)
    data = open(tmp, "rb").read()
    os.remove(tmp)
    return data


# ---- P12b WP4 (plan D40): pre-emphasis for the SPU's 4-point interpolation ----
# The SPU interpolates every voice with psx-spx's 4-point table (a cosine window, "4-Point Gaussian Interpolation"),
# a low-pass that depends only on f / stored rate: -1.7 dB at 0.18, -3.9 at 0.27, -7.0 at 0.36, -11.2 at 0.45
# (tools/ps1/sfxspec.py measures it through the hardware's formula). On the PC the mixer resamples flat, so every effect
# sounded dull on the console (P10's listening). Each effect is filtered at its source rate, before psxavenc, by a
# symmetric FIR fitted to the inverse of that response up to EMPH_TOP of the stored band, at most EMPH_CAP dB. Same
# rates, same sizes, same SPU RAM; deterministic (integer output, fixed design).
EMPH_TAPS = 15
EMPH_CAP = 9.0      # dB
EMPH_TOP = 0.45     # of the stored rate: the boost is fitted up to here, flat (no boost) past the stored band
PSXSPX = os.path.join(REPO, "../../third_party/psx-spx.github.io/docs/ps1/spu/soundprocessingunitspu.md")
_gauss, _taps = None, {}


def gauss_table():
    """psx-spx's interpolation table, read from the document (the single definition)"""
    global _gauss
    if _gauss is None and not os.path.isfile(PSXSPX):  # P17 (D70): a clone outside the workspace: the committed copy
        _gauss = [int(w) for line in open(os.path.join(HERE, "spu_gauss.txt")) if not line.startswith("#")
                  for w in line.split()]
        assert len(_gauss) == 512
    if _gauss is None:
        t = open(PSXSPX).read()
        i = t.index("The Gauss table contains the following values")
        a = t.index("```", i) + 3
        vals = []
        for line in t[a:t.index("```", a)].split("\n"):
            for w in line.split(";")[0].split(","):
                w = w.strip()
                if w:
                    v = int(w.lstrip("-").rstrip("h"), 16)
                    vals.append(-v if w.startswith("-") else v)
        assert len(vals) == 512
        copy = [int(w) for line in open(os.path.join(HERE, "spu_gauss.txt")) if not line.startswith("#")
                for w in line.split()]
        assert copy == vals, "tools/ps1/srconv/spu_gauss.txt differs from psx-spx's table: regenerate it"
        _gauss = vals
    return _gauss


def spu_gain(x, stored):
    """the SPU voice's amplitude gain for a sine at x = f / stored rate, played at 44.1 kHz (pitch = stored / 44100
    * 0x1000): the table's weights at every phase the pitch counter visits, averaged as the hardware outputs them"""
    import cmath
    import math
    g = gauss_table()
    pitch = stored * 4096 // 44100
    phases = sorted({(k * pitch >> 4) & 0xFF for k in range(4096)})
    acc = 0
    w = 2 * math.pi * x
    for i in phases:
        h = (g[0x0FF - i] * cmath.exp(-3j * w) + g[0x1FF - i] * cmath.exp(-2j * w) + g[0x100 + i] * cmath.exp(-1j * w)
             + g[i]) / 32768
        acc += h * cmath.exp(1j * w * (2 - i / 256))  # against the ideal sample at the same instant
    return abs(acc / len(phases))


def emph_taps(src, stored):
    """the FIR (EMPH_TAPS, symmetric) at the source rate for a sample stored at `stored`: least squares on a grid"""
    import math
    key = (src, stored)
    if key in _taps:
        return _taps[key]
    r = src / stored
    half = EMPH_TAPS // 2
    rows, rhs, wts = [], [], []
    for k in range(400):
        y = 0.5 * k / 399                    # f / source rate
        x = y * r                            # f / stored rate
        if x <= EMPH_TOP:
            t, wt = min(10 ** (EMPH_CAP / 20), 1 / spu_gain(x, stored)), 1.0
        elif x < 0.5:
            continue                         # the transition up to the stored Nyquist: free
        else:
            t, wt = 1.0, 0.3                 # past the stored band (cut by the resampler): no boost
        rows.append([1.0] + [2 * math.cos(2 * math.pi * y * n) for n in range(1, half + 1)])
        rhs.append(t)
        wts.append(wt)
    n = half + 1
    a = [[sum(wts[i] * rows[i][p] * rows[i][q] for i in range(len(rows))) for q in range(n)] for p in range(n)]
    b = [sum(wts[i] * rows[i][p] * rhs[i] for i in range(len(rows))) for p in range(n)]
    for c in range(n):                       # Gaussian elimination, partial pivoting
        m = max(range(c, n), key=lambda i: abs(a[i][c]))
        a[c], a[m], b[c], b[m] = a[m], a[c], b[m], b[c]
        for i in range(c + 1, n):
            f = a[i][c] / a[c][c]
            for j in range(c, n):
                a[i][j] -= f * a[c][j]
            b[i] -= f * b[c]
    coef = [0.0] * n
    for i in reversed(range(n)):
        coef[i] = (b[i] - sum(a[i][j] * coef[j] for j in range(i + 1, n))) / a[i][i]
    taps = [coef[abs(k)] for k in range(-half, half + 1)]
    _taps[key] = taps
    return taps


def wav_pcm(path):
    """-> (rate, 16-bit mono samples) of a PCM WAV (16-bit, or 8-bit unsigned)"""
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


EMPH_LIMIT_MS = 3   # the limiter's window: a peak's gain is held and faded over this much on each side
emph_limited = {}   # file -> (samples turned down, deepest cut in dB): srconv's log


def limit(x, rate):
    """a peak the boost pushed past 16 bits is turned down, not clipped: the gain each sample needs, its minimum
    over a window either side, then averaged over the same window (never above the gain any peak in reach needs)"""
    need = [min(1.0, 32767 / abs(v)) if v else 1.0 for v in x]
    if min(need) >= 1.0:
        return [int(v) for v in x], 0, 0.0
    w = max(1, rate * EMPH_LIMIT_MS // 1000 // 2)
    n = len(x)
    lo = [min(need[max(0, i - w):i + w + 1]) for i in range(n)]
    pre = [0.0]
    for v in lo:
        pre.append(pre[-1] + v)
    g = [(pre[min(n, i + w + 1)] - pre[max(0, i - w)]) / (min(n, i + w + 1) - max(0, i - w)) for i in range(n)]
    out = [max(-32768, min(32767, int(round(v * gi)))) for v, gi in zip(x, g)]
    import math
    return out, sum(1 for gi in g if gi < 1.0), 20 * math.log10(min(g))


def encode_emph(src, rate, loop):
    """encode() with the pre-emphasis in front (at the source rate) and limit() on its peaks"""
    srate, pcm = wav_pcm(src)
    taps = emph_taps(srate, rate)
    half = len(taps) // 2
    pad_pcm = [0] * half + pcm + [0] * half
    raw = [sum(t * pad_pcm[i + k] for k, t in enumerate(taps)) for i in range(len(pcm))]
    out, n, db = limit(raw, srate)
    emph_limited[os.path.basename(src)] = (n, db)
    tmp = os.path.join(os.environ.get("TMPDIR", "/tmp"), f"srconv_{os.getpid()}_emph.wav")
    wav_write(tmp, srate, out)
    try:
        return encode(tmp, rate, loop)
    finally:
        os.remove(tmp)


def pad(b, n):
    return b + bytes(-len(b) % n)


def build(data):
    """-> (bank bytes, slot rows, clips [(bytes, samples)], log lines)"""
    sfx = os.path.join(data, "SOUND", "SFX")
    table = slot_table()
    samples, where, rows, log = [], {}, {}, []
    off = BANK_ADDR
    for slot in sorted(table):
        f = table[slot]
        loop = slot in LOOP_SLOTS
        key = (f, loop)
        if key not in where:
            src_rate, n = wav_info(os.path.join(sfx, f))
            rate = RATES.get(f, src_rate)
            enc = pad(encode_emph(os.path.join(sfx, f), rate, loop), 16)
            where[key] = (off, len(enc), rate, src_rate)
            samples.append(enc)
            n_lim, db_lim = emph_limited.get(f, (0, 0.0))
            log.append(f"  {f:13s} {'loop' if loop else 'once'} {src_rate:5d} -> {rate:5d} Hz  {len(enc):6d} B at 0x{off:05X}"
                       + (f"  (peaks {db_lim:.1f} dB over {n_lim} samples)" if n_lim else ""))
            off += len(enc)
        rows[slot] = where[key] + (loop,)
    bank = pad(b"".join(samples), 64)
    clips = []
    for i in range(1, 7):
        p = os.path.join(sfx, f"REPLAY{i}.WAV")
        src_rate, n = wav_info(p)
        enc = pad(encode_emph(p, CLIP_RATE, False), 64)
        clips.append((enc, n * CLIP_RATE // src_rate))
    # P11 WP7: every effect file's mixer length as the oracle's Mix_LoadWAV computes it (frames * 44100 / rate, 4
    # bytes a frame), so the console answers the game's 45 loads at boot without reading their headers (about 7 s)
    wavs = []
    for f in sorted(os.listdir(sfx)):
        if f.upper().endswith(".WAV"):
            src_rate, n = wav_info(os.path.join(sfx, f))
            wavs.append((f.upper(), (n * 44100 // src_rate) * 4 & 0xFFFFFFFF))
    return bank, rows, clips, wavs, log


def header_c(bank, rows, clips, wavs):
    clip_addr = BANK_ADDR + len(bank)
    out = ["/* Generated by tools/ps1/srconv/srconv.py sound (P10 WP1): the effects bank SFX.BNK and the replay clips",
           " * RPL1..6.BNK in SPU RAM (docs/ps1/sfx-banks.md). Numbers only. */",
           "#pragma once", "#include <stdint.h>", "",
           f"#define SR_SND_BANK_ADDR 0x{BANK_ADDR:05X}u",
           f"#define SR_SND_BANK_BYTES {len(bank)}u",
           f"#define SR_SND_BANK_CRC 0x{zlib.crc32(bank) & 0xFFFFFFFF:08X}u",
           f"#define SR_SND_CLIP_ADDR 0x{clip_addr:05X}u",
           f"#define SR_SND_CLIP_MAX {max(len(c) for c, _ in clips)}u",
           f"#define SR_SND_CLIP_RATE {CLIP_RATE}u",
           f"#define SR_SND_CLIP_PITCH 0x{CLIP_RATE * 4096 // 44100:04X}u",
           "", "/* a slot's sample: SPU address / 8 (0: the game loads nothing there) and the pitch register of its stored",
           " * rate (0x1000 = 44.1 kHz); the comment: address, bytes, stored rate, source rate, encode (tools/ps1/sndcheck.py",
           " * reads it) */",
           "struct SrSndSlot { uint16_t addr8, pitch; };",
           "struct SrSndClip { uint32_t bytes, samples; };",
           "/* an effect file's mixer length (bytes at 44.1 kHz stereo 16-bit: Mix_Chunk.alen), by name (P11 WP7) */",
           "struct SrSndWav { char name[13]; uint32_t alen; };",
           f"#define SR_SND_WAVS {len(wavs)}u", "",
           "#ifdef SR_SND_DEFINE",
           "const SrSndSlot srSndSlot[64] = {"]
    for s in range(64):
        if s in rows:
            a, n, r, sr, lp = rows[s]
            out.append(f"    {{0x{a >> 3:04X}u, 0x{r * 4096 // 44100:04X}u}}, /* 0x{s:02X}: 0x{a:05X} {n} B {r} Hz "
                       f"from {sr} Hz {'loop' if lp else 'once'} */")
        else:
            out.append(f"    {{0, 0}}, /* 0x{s:02X} */")
    out.append("};")
    out.append("const SrSndClip srSndClip[6] = {")
    for i, (c, n) in enumerate(clips):
        out.append(f"    {{{len(c)}u, {n}u}}, /* RPL{i + 1}.BNK */")
    out.append("};")
    out.append("const SrSndWav srSndWav[SR_SND_WAVS] = {")
    for f, n in wavs:
        out.append(f'    {{"{f}", {n}u}},')
    out += ["};", "#else", "extern const SrSndSlot srSndSlot[64];", "extern const SrSndClip srSndClip[6];",
            "extern const SrSndWav srSndWav[SR_SND_WAVS];", "#endif", ""]
    return "\n".join(out)


def check(bank, clips, log):
    end = BANK_ADDR + len(bank) + max(len(c) for c, _ in clips)
    room = SPU_END - end
    log.append(f"SPU RAM: bank 0x{BANK_ADDR:05X}-0x{BANK_ADDR + len(bank):05X} ({len(bank) / 1024:.1f} KiB), largest clip "
               f"{max(len(c) for c, _ in clips) / 1024:.1f} KiB, end 0x{end:05X}, {room / 1024:.1f} KiB spare "
               f"({'OK' if room >= MARGIN else 'OVER the 4 KiB margin'})")
    return room >= MARGIN


# ---- ADPCM decode for the listening set (host only) ----
FILT = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))


def decode(b):
    out, s1, s2 = [], 0, 0
    for i in range(0, len(b) - 15, 16):
        sh, fi, flags = b[i] & 15, (b[i] >> 4) & 7, b[i + 1]
        f0, f1 = FILT[min(fi, 4)]
        for k in range(28):
            nib = (b[i + 2 + k // 2] >> (4 * (k & 1))) & 15
            v = (nib - 16 if nib & 8 else nib) << 12
            v = (v >> sh) + ((s1 * f0 + s2 * f1 + 32) >> 6)
            v = max(-32768, min(32767, v))
            out.append(v)
            s2, s1 = s1, v
        if flags & 1:
            break
    return out


def wav_write(path, rate, pcm):
    data = struct.pack(f"<{len(pcm)}h", *pcm)
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16)
                + b"data" + struct.pack("<I", len(data)) + data)


def preview(data, bank, rows, clips, dst):
    """each converted effect decoded back to 16-bit WAV; the 11 kHz ones also at the source rate for comparison"""
    os.makedirs(dst, exist_ok=True)
    table, done = slot_table(), set()
    for slot, (a, n, r, sr, lp) in sorted(rows.items()):
        f = table[slot]
        if (f, lp) in done:
            continue
        done.add((f, lp))
        o = a - BANK_ADDR
        wav_write(os.path.join(dst, f"{f[:-4]}_{r}.wav"), r, decode(bank[o:o + n]))
        if r != sr:
            wav_write(os.path.join(dst, f"{f[:-4]}_{sr}.wav"), sr,
                      decode(pad(encode(os.path.join(data, "SOUND", "SFX", f), sr, lp), 16)))
    for i, (c, _) in enumerate(clips):
        wav_write(os.path.join(dst, f"REPLAY{i + 1}_{CLIP_RATE}.wav"), CLIP_RATE, decode(c))
