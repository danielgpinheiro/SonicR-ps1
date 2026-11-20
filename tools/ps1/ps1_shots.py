#!/usr/bin/env python3
"""ps1_shots.sh's second half: DUMPDIR ELF NAME ROWS OUTDIR [REFDIR FRAMES].

Finds each held shot among DuckStation's frame dumps by its tag (cell 0 white at (4, 20), then 6 bits, 8x8 cells
10 pixels apart, in 320x240 game pixels), reads the camera it drew with from the RAM export (g_srShotCam), renders
srconv's preview at that camera and writes OUTDIR/shot_NAME_ROW.png (preview left, console right). With REFDIR and
FRAMES (P09, ps1_shots.sh --ref) the left picture is the reference oracle's frameNNNNNN.png of that row, scaled to
320x240."""
import glob
import os
import struct
import subprocess
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "srconv"))
import preview  # noqa: E402

USED = (0, 4, 8, 1, 5, 9, 2, 6, 10)
COURSE = {"race_course%d" % c: c for c in range(1, 6)}


def tag(img):
    w, h = img.size
    sx = w / 320.0
    sy = 1.0 if h <= 240 else h / 240.0
    top = (240 - h) // 2 if h <= 240 else 0  # the display crops the frame (320x224: 8 lines off the top)
    rgb = img.convert("RGB")

    def on(i):
        r, g, b = rgb.getpixel((int((8 + 10 * i) * sx), int((24 - top) * sy)))
        return r > 200 and g > 200 and b > 200

    def off(i):
        r, g, b = rgb.getpixel((int((8 + 10 * i) * sx), int((24 - top) * sy)))
        return r < 40 and g < 40 and b < 40

    if not on(0):
        return 0
    n = 0
    for i in range(1, 7):
        if on(i):
            n |= 1 << (i - 1)
        elif not off(i):
            return 0
    return n


def main():
    dumps, elf, name, rows, outdir = sys.argv[1:6]
    refdir, frames = (sys.argv[6], [int(f) for f in sys.argv[7].split(",")]) if len(sys.argv) > 7 else (None, None)
    rows = [int(r.lstrip("f")) for r in rows.split(",") if r]
    course = COURSE.get(name.split("@")[0], 1)
    sym = {}
    for line in subprocess.check_output(["mipsel-none-elf-nm", elf], text=True).splitlines():
        f = line.split()
        if len(f) == 3:
            sym[f[2]] = int(f[0], 16)
    ram = open(os.path.join(dumps, "ram.bin"), "rb").read()
    found = {}
    for path in sorted(glob.glob(os.path.join(dumps, "*.png"))):
        n = tag(Image.open(path))
        if n and n not in found:
            found[n] = path
    bad = 0
    for k, row in enumerate(rows, 1):
        if k not in found:
            print(f"ps1_shots: shot {k} (row {row}): no dump with its tag")
            bad += 1
            continue
        c = struct.unpack_from("<14i", ram, (sym["g_srShotCam"] & 0x1FFFFF) + 56 * (k - 1))
        pose = {"cam_x": c[0], "cam_y": c[1], "cam_z": c[2], "far_clip": c[12]}
        for i in range(16):
            pose[f"view{i}"] = 0
        for i, v in enumerate(USED):
            pose[f"view{v}"] = c[3 + i]
        # --ref: the game's own frame instead of the preview (P11: menu frames have no camera)
        fb, ntri = (None, 0) if refdir else preview.render(os.path.join(HERE, "../../build/ps1data"), course, pose, c[13])
        dst = os.path.join(outdir, f"shot_{name}_{row}.png")
        # the dump as 320x240 game pixels: the display's crop (320x224) back in place, 8 lines from the top
        im = Image.open(found[k]).convert("RGB")
        if im.size != (320, 240):
            full = Image.new("RGB", (320, 240))
            if im.size[0] == 320 and im.size[1] < 240:
                full.paste(im, (0, (240 - im.size[1]) // 2))
            else:
                full = im.resize((320, 240))
            im = full
        if refdir:
            rp = os.path.join(refdir, "frame%06d.png" % frames[k - 1])
            ref = Image.open(rp).convert("RGB").resize((320, 240), Image.BOX) if os.path.exists(rp) else Image.new("RGB", (320, 240), (255, 0, 255))
            out = Image.new("RGB", (644, 240))
            out.paste(ref, (0, 0))
            out.paste(im, (324, 0))
            out.save(dst.replace(".png", "_ref.png"))
            dst = dst.replace(".png", "_ref.png")
        else:
            tmp = dst + ".console.png"
            im.save(tmp)
            preview.sheet(dst, [(fb, tmp)])
            os.remove(tmp)
        print(f"ps1_shots: shot {k} row {row}: camera ({c[0]}, {c[1]}, {c[2]}) far {c[12]} at {c[13]} %, "
              f"preview {ntri} triangles -> {dst}")
        if "g_srShotHud" in sym:
            h = struct.unpack_from("<8i", ram, (sym["g_srShotHud"] & 0x1FFFFF) + 32 * (k - 1))
            print(f"           fade level {h[0]}, iris quads {h[1]}, HUD quads {h[2]}, prim words left {h[3]}, "
                  f"words after world / racers {h[4]} / {h[6]}, world objects dropped {h[5]}, "
                  f"racer faces dropped (total) {h[7]}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
