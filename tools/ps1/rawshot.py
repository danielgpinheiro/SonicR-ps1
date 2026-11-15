#!/usr/bin/env python3
"""Turn a headless run's raw captures into PNGs and printed statistics.

    rawshot.py OUT/shot500.raw      -> shot500.png  (the display area, PCSX.GPU.takeScreenShot)
    rawshot.py OUT/shot500.vram     -> shot500_vram.png (1024x512 or 1024x1024, the whole VRAM),
                                       shot500_fb0.png / shot500_fb1.png (the two 320x240 framebuffers)

The emulator's software GPU returns the display rectangle as RGB555 halfwords (16 bpp) or RGB888
(24 bpp); the width/height/bpp come from the sidecar .txt that headless.sh's Lua writes. VRAM is the
web server's raw dump (2 MB with the 2 MB VRAM mod, 1 MB without): the ground truth for both
framebuffers and every texture page, independent of the display-area registers.

Every image prints its non-black and distinct-colour counts, so a run can be judged without opening
the picture: a uniform clear is 1 colour; a real frame is hundreds.
"""
import struct
import sys

from PIL import Image

VRAM_W = 1024


def to888(v):
    return ((v & 31) << 3, ((v >> 5) & 31) << 3, ((v >> 10) & 31) << 3)


def stats(img):
    colours = img.getcolors(maxcolors=1 << 22) or []
    nonblack = sum(c for c, p in colours if p != (0, 0, 0))
    return nonblack, len(colours)


def shot(raw):
    stem = raw[:-4]
    w, h, bpp = (int(x) for x in open(stem + ".txt").read().split())
    data = open(raw, "rb").read()
    if bpp == 16:
        px = struct.unpack("<%dH" % (w * h), data[: w * h * 2])
        img = Image.new("RGB", (w, h))
        img.putdata([to888(v) for v in px])
    else:
        img = Image.frombytes("RGB", (w, h), data[: w * h * 3])
    img.save(stem + ".png")
    nonblack, colours = stats(img)
    print("%s %dx%d %d bpp: nonblack=%d colours=%d" % (raw.rsplit("/", 1)[-1], w, h, bpp, nonblack, colours))


def vram(raw):
    stem = raw[:-5]
    data = open(raw, "rb").read()
    if len(data) < VRAM_W * 512 * 2:
        print("%s: short VRAM dump (%d bytes)" % (raw, len(data)))
        return
    h = len(data) // (VRAM_W * 2)
    px = struct.unpack("<%dH" % (VRAM_W * h), data[: VRAM_W * h * 2])
    img = Image.new("RGB", (VRAM_W, h))
    img.putdata([to888(v) for v in px])
    img.save(stem + "_vram.png")
    for i, y0 in enumerate((0, 256)):
        fb = img.crop((0, y0, 320, y0 + 240))
        fb.save("%s_fb%d.png" % (stem, i))
        nonblack, colours = stats(fb)
        print("%s_fb%d 320x240: nonblack=%d colours=%d" % (raw.rsplit("/", 1)[-1], i, nonblack, colours))
    nonblack, colours = stats(img)
    print("%s %dx%d: nonblack=%d colours=%d" % (raw.rsplit("/", 1)[-1], VRAM_W, h, nonblack, colours))


def vbuff(raw):
    """A GP0(C0h) readback: x, y, w, h from the .vbtxt sidecar, RGB555 halfwords as the GPU stores them."""
    stem = raw[:-6]
    x, y, w, h, checksum = (int(v) for v in open(stem + ".vbtxt").read().split())
    data = open(raw, "rb").read()
    if len(data) != w * h * 2:
        print("%s: %d bytes, expected %d" % (raw.rsplit("/", 1)[-1], len(data), w * h * 2))
        return
    px = struct.unpack("<%dH" % (w * h), data)
    img = Image.new("RGB", (w, h))
    img.putdata([to888(v) for v in px])
    img.save(stem + ".png")
    nonblack, colours = stats(img)
    print("%s %dx%d at %d,%d: nonblack=%d colours=%d sum=%d"
          % (raw.rsplit("/", 1)[-1], w, h, x, y, nonblack, colours, checksum))


def main():
    for raw in sys.argv[1:]:
        if raw.endswith(".vram"):
            vram(raw)
        elif raw.endswith(".vbuff"):
            vbuff(raw)
        elif raw.endswith(".raw"):
            shot(raw)


if __name__ == "__main__":
    main()
