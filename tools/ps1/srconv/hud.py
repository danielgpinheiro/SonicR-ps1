"""srconv: the race HUD's texels (P08 WP5; docs/ps1/hud-layout.md).

The HUD (hud_full.c's DrawTimerAndStatus and what it calls, pause_menu.c's DrawPauseOverlay) draws from three of the
game's pages:
  ICON00            (g_tpageObjects) banners, placings, pause box: a shared 8-bit page, as it is (tex.SHARED_PAGES,
                    SHR.PAK); 16 colours lose too much of its gradients (mean 1.5-3, p99 6-11 steps at 16 colours a
                    group or a 16 x 16 tile, 0.2-0.5 / 1.4-2.0 at 256)
  ICON01 composite  (g_tpageParallax1) as the PC draws it (track_per_level.c): ICON01 + the splash sprites at (224,0)
                    32 x 224 (texture.c's LoadPlopSprites: PLOP2 / FLAKE2, courses 1-4, near-black -> the key), then
                    R_FreezeTexture, then the course map at (128,0) 96 x 80 (re-uploaded by R_UploadTextureSubRect).
                    The PLOP / FLAKE copy at (0,224) after the freeze never reaches the drawn texture (only the map
                    and the env-map are re-uploaded), so ICON01's heads and placings there stay; the env-map at (0,0)
                    128 x 128 is the env-mapped models' and no HUD rectangle reads it. Per course and variant,
                    only the regions below, each with its own 16-colour CLUT, in a 4-bit atlas in the system slot
                    (rows 64-255 of x 960; CLUTs at rows 48-63), uploaded by the course's texture pack
  MISC00            (g_tpageCharBase) the ring icon: the shared MISC00 page (P08 WP4)

A region is a rectangle of the composite; a quad maps to the first region that holds its whole texel rectangle
(regions may overlap in the composite: the atlas holds a copy of each). The layout is the same on every course
(only the texels differ), so the console's table is generated (source/ps1/gen/srhud.h, `srconv.py header`).
"""
import os

import tex as T

ATLAS_X, ATLAS_V0, ATLAS_V1 = 960, 64, 256       # atlas texels: page at x 960 (4-bit: 256 texels), v 64..255
CLUT_X, CLUT_Y0, CLUT_ROWS = 960, 48, 16         # 4 CLUTs a row (64 halfwords), rows 48..63

MAPS = {1: "ISLAND/MAP_I.RAW", 2: "CITY/MAP_C.RAW", 3: "RUIN/MAP_R.RAW", 4: "FACTORY/MAP_F.RAW",
        5: "EMERALD/MAP_E.RAW"}
# P09 WP4: the env-mapped models' texture, the composite's (0, 0) 128 x 128 (track_per_level.c LoadTextureSubRect of
# BIN/EMAP/NO<course>.RAW), held at half size: one more atlas entry, last, outside the HUD's region table
EMAPS = {c: f"BIN/EMAP/NO{c}.RAW" for c in range(1, 6)}
EMAP_SIZE = 64


def regions():
    """(name, u, v, w, h) in the composite, most specific first."""
    R = []
    # DrawTimer: large digits 8 x 16 at row 0x88 (u = digit * 8 + baseX), colon 3 wide at 0x50 + baseX
    R.append(("digits", 0, 0x88, 0x53, 16))                         # baseX 0: 15 colours, one CLUT
    for d in range(10):                                             # baseX 0x56 (results): 307 colours, per digit
        R.append((f"rdigit{d}", 0x56 + 8 * d, 0x88, 8, 16))
    R.append(("rcolon", 0xA6, 0x88, 3, 16))
    # DrawTimer display 0: rows 0x92 / 0x95 (results) 3 high, colon at 0xB1
    R.append(("small", 0, 0x92, 0x50, 3))
    R.append(("rsmall", 0x56, 0x95, 0x50, 3))
    R.append(("scolon", 0xB1, 0x92, 8, 6))
    # DrawLapTime: digits 6 x 8 at row 0x80 (baseX 0 / 0x40), colon 2 wide at baseX + 0x3C
    R.append(("lap", 0, 0x80, 0x3E, 8))
    R.append(("lapb", 0x40, 0x80, 0x3E, 8))
    # icons 16 x 16 at row 0x70 (0x80 / 0x90 / 0xA0 / 0xB0), the "x" sign
    R.append(("icons", 0x80, 0x70, 0x40, 16))
    R.append(("times", 0xAC, 0x8A, 5, 13))
    # racers: small heads 16 x 16 at row 0xD8, the placing labels "1ST".."5TH" 16 x 8 at 0x90 + 16 position (1..5),
    # row 0xE0, big heads 24 x 24 at row 0xE8
    for c in range(10):
        R.append((f"head{c}", 16 * c, 0xD8, 16, 16))
    for r in range(1, 6):
        R.append((f"rank{r}", 0x90 + 16 * r, 0xE0, 16, 8))
    for c in range(10):
        R.append((f"bighead{c}", 24 * c, 0xE8, 24, 24))
    # the splash sprites (ground particles, hud_full.c DrawGroundParticlesD3D: v = 32 * (age / 2)), the course map,
    # its racer dots
    for k in range(7):
        R.append((f"splash{k}", 224, 32 * k, 32, 32))
    R.append(("map", 0x80, 0, 0x60, 0x50))
    for c in range(10):
        R.append((f"dot{c}", (c % 5) * 16 + 0x80, (c // 5) * 16 + 0x50, 16, 16))
    return R


def layout():
    """-> [(name, u, v, w, h, au, av, clut_x, clut_y)]: shelf-packed, tallest first (stable), fixed for every course.
    The last entry is the env map (EMAPS), not a HUD region."""
    R = regions() + [("emap", 0, 0, EMAP_SIZE, EMAP_SIZE)]
    order = sorted(range(len(R)), key=lambda i: (-R[i][4], i))
    place = {}
    x, y, shelf = 0, ATLAS_V0, 0
    for i in order:
        _n, _u, _v, w, h = R[i]
        if x + w > 256:
            x, y, shelf = 0, y + shelf, 0
        if y + h > ATLAS_V1:
            raise ValueError(f"HUD atlas full at {R[i][0]}")
        place[i] = (x, y)
        x += w
        shelf = max(shelf, h)
    if len(R) > 4 * CLUT_ROWS:
        raise ValueError("HUD CLUTs: more regions than CLUT room")
    return [R[i] + place[i] + (CLUT_X + 16 * (i % 4), CLUT_Y0 + i // 4) for i in range(len(R))]


def composite(data, cid, vi):
    """The ICON01 composite of course cid, variant vi (0 normal, 1 snow) as the game builds it: 256 x 256 15-bit."""
    px = list(T.Img.get(os.path.join(data, "GENERAL", "ICON01.RAW")).px)

    def put(rel, w, h, dx, dy):
        src = T.Img.get(os.path.join(data, rel), w).px
        for j in range(h):
            px[(dy + j) * 256 + dx:(dy + j) * 256 + dx + w] = src[j * w:(j + 1) * w]
    if cid != 5:  # LoadPlopSprites: r, g and b under 0x18 become the key (15-bit: under 3)
        src = T.Img.get(os.path.join(data, "GENERAL", "FLAKE2.RAW" if vi == 1 else "PLOP2.RAW"), 32).px
        for j in range(224):
            for i in range(32):
                c = src[j * 32 + i]
                px[j * 256 + 224 + i] = T.KEY if max(c) < 3 else c
    put(MAPS[cid], 96, 80, 128, 0)
    return px


def uploads(data, cid, vi):
    """-> ([(x, y, w, h, halfwords)], [(name, mean, p99)]): the atlas texels and its CLUT block."""
    px = composite(data, cid, vi)
    texels = [0] * (256 * (ATLAS_V1 - ATLAS_V0))
    clut = [0] * (64 * CLUT_ROWS)
    errs = []
    for name, u, v, w, h, au, av, cx, cy in layout():
        if name == "emap":  # the 128 x 128 env map, 2 x 2 averaged
            e = T.Img.get(os.path.join(data, EMAPS[cid]), 128).px
            cpx = [tuple(sum(e[(2 * j + dy) * 128 + 2 * i + dx][k] for dy in (0, 1) for dx in (0, 1)) // 4
                         for k in range(3)) for j in range(h) for i in range(w)]
        else:
            cpx = [px[(v + j) * 256 + u + i] for j in range(h) for i in range(w)]
        pal, idx, mean, p99, key = T.quantise(cpx, 16)
        pal = pal + [(0, 0, 0)] * (16 - len(pal))
        for j in range(h):
            texels[(av - ATLAS_V0 + j) * 256 + au:(av - ATLAS_V0 + j) * 256 + au + w] = idx[j * w:(j + 1) * w]
        o = (cy - CLUT_Y0) * 64 + (cx - CLUT_X)
        stp = 0x8000 if name.startswith("splash") else 0  # drawn half blended (the PC's alpha 0x80): STP per texel
        clut[o:o + 16] = [T.word(c, key, i) | (stp if T.word(c, key, i) else 0) for i, c in enumerate(pal)]
        errs.append((name, mean, p99))
    return [(CLUT_X, CLUT_Y0, 64, CLUT_ROWS, clut),
            (ATLAS_X, ATLAS_V0, 64, ATLAS_V1 - ATLAS_V0, T.pack_texels(texels, 4))], errs


def header_c():
    L = ["/* Generated by tools/ps1/srconv/srconv.py header -- do not edit. The HUD atlas (tools/ps1/srconv/hud.py,",
         " * docs/ps1/hud-layout.md): composite rectangle -> atlas texels and CLUT, the same on every course. */",
         "#pragma once", "#include <stdint.h>", "",
         "struct SrHudRegion {", "    uint8_t u, v, w, h;   /* in the ICON01 composite */",
         "    uint8_t au, av;       /* in the atlas page (4-bit at x 960, y 0) */",
         "    uint16_t clut;        /* GP0 CLUT attribute */", "};", "",
         f"#define SR_HUD_ATLAS_TPAGE 0x{T.tpage_word(ATLAS_X, 0, 4):04x}u",
         "/* the shared pages the HUD reads as they are (tex.SHARED_PAGES) */"]
    for name in ("ICON00", "MISC00"):
        (px, py), (cx, cy), depth = T.SHARED_PAGES[name]
        L += [f"#define SR_HUD_{name}_TPAGE 0x{T.tpage_word(px, py, depth):04x}u",
              f"#define SR_HUD_{name}_CLUT 0x{T.clut_word(cx, cy):04x}u"]
    em = layout()[-1]
    L += [
         "/* the env map (P09 WP4): BIN/EMAP/NO<course>.RAW at half size, the atlas's last entry (not a HUD region) */",
         f"#define SR_HUD_EMAP_AU {em[5]}", f"#define SR_HUD_EMAP_AV {em[6]}", f"#define SR_HUD_EMAP_SIZE {em[3]}",
         f"#define SR_HUD_EMAP_CLUT 0x{T.clut_word(em[7], em[8]):04x}u",
         "/* w = 0: 256 wide */",
         f"#define SR_HUD_NREGIONS {len(layout()) - 1}",
         f"#define SR_HUD_SPLASH0 {[r[0] for r in layout()].index('splash0')} /* splash0..6, consecutive */",
         "#ifdef __cplusplus", "extern \"C\" const struct SrHudRegion srHudRegions[SR_HUD_NREGIONS];", "#else",
         "extern const struct SrHudRegion srHudRegions[SR_HUD_NREGIONS];", "#endif",
         "#ifdef SR_HUD_DEFINE /* one file defines the table (game/hud.c) */",
         "const struct SrHudRegion srHudRegions[SR_HUD_NREGIONS] = {"]
    for name, u, v, w, h, au, av, cx, cy in layout()[:-1]:
        L.append(f"    {{{u}, {v}, {w & 0xff}, {h}, {au}, {av}, 0x{T.clut_word(cx, cy):04x}}}, /* {name} */")
    L += ["};", "#endif", ""]
    return "\n".join(L)
