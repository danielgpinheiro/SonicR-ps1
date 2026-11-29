"""srconv ui: the front end's pages (P11 WP1; docs/ps1/ui-layout.md).

The screens load 256 x 256 24-bit pages with LoadTPageRGB and 640 x 480 pictures with SetTitleTextureFile +
LoadTitleTextureD3D (the logos, the title, the ending). This converts every page the in-scope screens load:

- UI_<LANG>.PAK (ENG, FRE, GER, ITA, SPA): the 15 localised pages, from LOCALISE/<LANG>/_X.RAW (the installer's
  _<LANG>.BAT copies them over the install's names; NET00, the network lobby's, is out of scope);
- UI.PAK: the language-free pages and the 15 pictures.

A page keeps its full 256 x 256 texels: the screens draw them at two PC pixels a texel, one texel a pixel on the
console (as the race HUD, docs/ps1/hud-layout.md). Depth: 4-bit when one 16-colour CLUT stays within the course
pages' line (tex.OK_MEAN / OK_P99) in every language, else 8-bit (one 256-colour CLUT). The key green is CLUT index
0 = the transparent word 0; every other CLUT word has bit 15 set (semi-transparency per texel when a draw asks
for it; opaque black is 0x8000). SONICR, the waving background, is a tint page: its texels are the blue byte of the
source (both of the game's recolours, TintBackgroundTPage and ColorizeTpageHiColor, read only the blue byte), the
console writes the CLUT from the tint ramp. A picture is box-filtered to 320 x 240, 15-bit, opaque.

Every page has a fixed home in VRAM (HOMES below). The front end runs with no course loaded, so it owns the course
slots of row 0 and the slots of row 256 from MISC00 on; the race load uploads the shared pages it took (ICON00,
MISC00, MISC01) again. Pages that two screens never show together may share a home; COLIVE lists what each screen
holds at once and `check` proves no two of them overlap.

A pack is a KIND_UI directory pack, then each page as a KIND_TEX pack (its rectangles at most 16 KiB, so the
console streams it through a small buffer), each starting on a sector.
"""
import hashlib
import os

import course as C
import formats as F
import langlabel
import padglyphs
import tex as T

LANGS = ("ENG", "FRE", "GER", "ITA", "SPA")

# localised pages: name -> (the install's path, the LOCALISE file)
LOCAL = {
    "TITLES00": ("BIN/TITLES/TITLES00.RAW", "_TITLE00"), "ICON00": ("GENERAL/ICON00.RAW", "_ICON00"),
    "CTRL00": ("BIN/OPTION/CTRL00.RAW", "_CTRL00"), "LOAD00": ("BIN/OPTION/LOAD00.RAW", "_LOAD00"),
    "MP00": ("BIN/OPTION/MP00.RAW", "_MP00"), "OPT00": ("BIN/OPTION/OPT00.RAW", "_OPT00"),
    "OPT01": ("BIN/OPTION/OPT01.RAW", "_OPT01"), "RANK00": ("BIN/OPTION/RANK00.RAW", "_RANK00"),
    "SCHAR00": ("BIN/OPTION/SCHAR00.RAW", "_SCHAR00"), "SCRSE00": ("BIN/OPTION/SCRSE00.RAW", "_SCRSE00"),
    "SMODE00": ("BIN/OPTION/SMODE00.RAW", "_SMODE00"), "SMPMOD00": ("BIN/OPTION/SMPMOD00.RAW", "_SMPMD00"),
    "STAMOD00": ("BIN/OPTION/STAMOD00.RAW", "_STAMD00"), "EM00": ("BIN/RESULT/EM00.RAW", "_EM00"),
    "RES00": ("BIN/RESULT/RES00.RAW", "_RES00"),
}
# language-free pages
FREE = {
    "SONICR": "GENERAL/SONICR.RAW", "ICON01": "GENERAL/ICON01.RAW", "SCRSE01": "BIN/OPTION/SCRSE01.RAW",
    "EM01": "BIN/RESULT/EM01.RAW", "CREDIT00": "BIN/CREDITS/CREDIT00.RAW", "VIEWS00": "BIN/CREDITS/VIEWS00.RAW",
    "VIEWS01": "BIN/CREDITS/VIEWS01.RAW", "VIEWS02": "BIN/CREDITS/VIEWS02.RAW",
    # the title's env map (InitTitleScreen: LoadTextureSubRect of BIN/EMAP/SONICR.RAW over tpage 1's (0, 0), then
    # HackTPageBrightness x 1.5): its own page, derived on the host (derived_page), drawn by RenderEnvMappedModel3D
    "EMSONICR": "BIN/EMAP/SONICR.RAW",
    # the results' trophy env maps (ResultsScreen, GP: LoadTextureSubRect of BIN/EMAP/NO<place>.RAW over
    # g_tpageParallax2's (0, 0), not brightened): gold, silver, bronze, dim, darkest
    **{f"NO{k}": f"BIN/EMAP/NO{k}.RAW" for k in range(1, 6)},
}
# pages made from a game file on the host (into build/ps1data/derived, never the data folder)
DERIVED_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "build", "ps1data", "derived")


def derived_page(data, name):
    """EMSONICR: the 128 x 128 env map brightened as HackTPageBrightness does (game_loop.c: each 5-bit channel
    expanded to 8 bits, x 6 >> 2, clamped, back to 5 bits; the key green left alone), at (0, 0) of a 256 x 256 page
    filled with the key. NO<k>: the same without the brightening (ResultsScreen loads them as they are)."""
    b = open(C.find(data, FREE[name]), "rb").read()
    assert len(b) == 128 * 128 * 3, name
    out = bytearray(bytes((0, 255, 0)) * (256 * 256))
    for y in range(128):
        for x in range(128):
            i = 3 * (y * 128 + x)
            c5 = [b[i + k] >> 3 for k in range(3)]
            if tuple(c5) != T.KEY and name == "EMSONICR":
                c5 = [min(255, ((v << 3 | v >> 2) * 6) >> 2) >> 3 for v in c5]
            out[3 * (y * 256 + x):3 * (y * 256 + x) + 3] = bytes(v << 3 for v in c5)
    os.makedirs(DERIVED_DIR, exist_ok=True)
    path = os.path.join(DERIVED_DIR, name + ".RAW")
    if not os.path.exists(path) or open(path, "rb").read() != bytes(out):
        open(path, "wb").write(bytes(out))
    return path


DERIVED = {"EMSONICR", "NO1", "NO2", "NO3", "NO4", "NO5"}


def pad_page(data, lang):
    """CTRL00 of a language with the pad's button glyphs over the default keys' caps and the Esc hint (WP5,
    padglyphs.py)"""
    out = padglyphs.apply(open(C.find(data, f"LOCALISE/{lang}/{LOCAL['CTRL00'][1]}.RAW"), "rb").read())
    os.makedirs(DERIVED_DIR, exist_ok=True)
    path = os.path.join(DERIVED_DIR, f"CTRL00_{lang}.RAW")
    if not os.path.exists(path) or open(path, "rb").read() != out:
        open(path, "wb").write(out)
    return path


def lang_page(data, lang):
    """OPT00 of a language with item 6's label ("Exit to Windows") reading its word for "language" (WP6,
    langlabel.py: the console's language item)"""
    pages = {n: open(C.find(data, f"LOCALISE/{lang}/{LOCAL[n][1]}.RAW"), "rb").read() for n in ("OPT00", "OPT01")}
    out = langlabel.build(pages, lang)
    os.makedirs(DERIVED_DIR, exist_ok=True)
    path = os.path.join(DERIVED_DIR, f"OPT00_{lang}.RAW")
    if not os.path.exists(path) or open(path, "rb").read() != out:
        open(path, "wb").write(out)
    return path
TINT = {"SONICR"}
# pictures (640 x 480): the logos, the title, the ending (screen_misc.c's s_endingImages)
PICTURES = {"SEGALOGO": "BIN/TITLES/SEGALOGO.RAW", "TTLOGO": "BIN/TITLES/TTLOGO.RAW",
            "TITLES": "BIN/TITLES/TITLES.RAW"}
PICTURES.update({n: f"BIN/END/{n}.RAW" for n in ("AMY", "DTAILS", "EMERALDS", "KNUCKLES", "MKNUCK", "MROBOT",
                                                 "MSONIC", "ROBOTNIK", "SONIC", "SSONIC", "TAILS", "THE_END")})


def A(c):
    return (T.SLOT_X[c], 0)


def B(c):
    return (T.SLOT_X[c], 256)


PICTURE_HOME = A(0)                       # 320 x 240 halfwords: columns A0-A4
SCENE_HOME = (B(4), 4)                    # the menu scene's atlas (srconv front): B4-B7
# page -> its home (top-left; an 8-bit page is two columns of 64 halfwords, a 4-bit page one)
HOMES = {
    "SONICR": A(0),
    # the screen's own page (g_uiTexPage + 1)
    **{n: A(2) for n in ("SMODE00", "SCHAR00", "SCRSE00", "MP00", "STAMOD00", "SMPMOD00", "LOAD00", "RANK00",
                         "OPT00", "RES00", "EM00")},
    # g_uiTexPage + 2 (and the emerald screen's second page)
    "SCRSE01": A(4), "OPT01": A(4), "EM01": A(4),
    # g_uiTexPage + 3
    "CTRL00": A(6),
    # the logos' and the title's page 0 (beside the picture)
    "TITLES00": A(5),
    # the scene's page 16 and the title's page 1 (ICON00's place: ICON00 is the race's)
    "ICON01": A(8),
    # the title's env map: a smooth gradient, 8-bit (16 colours: mean 3.97 steps, worst 18.9), in the menu scene's
    # home (not live on the title; the scene's atlas is uploaded again after it, front.c invalidate)
    "EMSONICR": B(4),
    # the results' trophy env map of the player's place (one at a time; CTRL00 / CREDIT00 are not live there)
    **{f"NO{k}": A(6) for k in range(1, 6)},
    # credits
    "CREDIT00": A(6), "VIEWS00": B(4), "VIEWS01": B(6), "VIEWS02": B(8),
}
# CLUT rows of the homes (y 496..505, x 0: a 256-entry CLUT; a 4-bit page uses x 0..15); ICON00 keeps its shared one
CLUT_ROW = {A(0): 496, A(2): 497, A(4): 498, A(5): 499, A(6): 500, A(8): 501, B(4): 502, B(6): 503, B(8): 504}
SHARED_ICON00 = T.SHARED_PAGES["ICON00"]
# what each screen holds in VRAM at once (screens.md); PICTURE = any picture, SCENE = the menu scene's atlas,
# PLAYER00/01 = the shared racer pages
SCENE_SET = ["SCENE", "ICON01", "PLAYER00", "PLAYER01"]
COLIVE = {
    "logos": ["PICTURE", "TITLES00"],
    "title": ["PICTURE", "TITLES00", "ICON01", "EMSONICR", "PLAYER00", "PLAYER01"],
    "mode select": SCENE_SET + ["SONICR", "SMODE00"],
    "character select": SCENE_SET + ["SONICR", "SCHAR00"],
    "course select": SCENE_SET + ["SONICR", "SCRSE00", "SCRSE01"],
    "VS join": SCENE_SET + ["SONICR", "MP00"],
    "Time Attack": SCENE_SET + ["SONICR", "STAMOD00"],
    "VS mode": SCENE_SET + ["SONICR", "SMPMOD00"],
    "options": SCENE_SET + ["SONICR", "OPT00", "OPT01", "CTRL00"],
    "load / save": SCENE_SET + ["SONICR", "LOAD00"],
    "times": SCENE_SET + ["SONICR", "RANK00"],
    # SCENE: the results' decoration atlas (srconv front RTX<n>); NO1 stands for the one NO<place> loaded
    "results": ["SONICR", "RES00", "PLAYER00", "PLAYER01", "SCENE", "NO1"],
    "emerald": ["SONICR", "EM00", "EM01", "PLAYER00", "PLAYER01"],
    "credits": ["PICTURE", "CREDIT00", "VIEWS00", "VIEWS01", "VIEWS02", "PLAYER00", "PLAYER01"],
}
KIND_PAGE, KIND_TINTP, KIND_PICTURE, KIND_SHARED = 0, 1, 2, 3
RECT_BYTES = 16384


def page_names():
    """The page table's order (gen/srui.h): localised, language-free, pictures."""
    return list(LOCAL) + list(FREE) + list(PICTURES)


def src(data, name, lang):
    if name == "CTRL00":
        return pad_page(data, lang)
    if name == "OPT00":
        return lang_page(data, lang)
    if name == "OPT01":
        return fskip_page(data, lang)
    if name in LOCAL:
        return C.find(data, f"LOCALISE/{lang}/{LOCAL[name][1]}.RAW")
    if name in DERIVED:
        return derived_page(data, name)
    if name in FREE:
        return C.find(data, FREE[name])
    return C.find(data, PICTURES[name])


def fskip_page(data, lang):
    """OPT01 of a language with item 23's label (Resolution) reading its word for "frameskip" (P16, plan D64:
    the Graphics page's Frameskip option, langlabel.py)"""
    pages = {n: open(C.find(data, f"LOCALISE/{lang}/{LOCAL[n][1]}.RAW"), "rb").read() for n in ("OPT00", "OPT01")}
    out = langlabel.build_frameskip(pages, lang)
    os.makedirs(DERIVED_DIR, exist_ok=True)
    path = os.path.join(DERIVED_DIR, f"OPT01_{lang}.RAW")
    if not os.path.exists(path) or open(path, "rb").read() != out:
        open(path, "wb").write(out)
    return path


_qcache = {}


def quant(path, n):
    """quantise a page file once per content and size"""
    b = open(path, "rb").read()
    k = (hashlib.sha256(b).hexdigest(), n)
    if k not in _qcache:
        _qcache[k] = T.quantise(T.Img.get(path).px, n)
    return _qcache[k]


def depths(data):
    """name -> (depth, [(lang, mean, p99) at that depth])"""
    out = {}
    for name in list(LOCAL) + list(FREE):
        if name in TINT:
            out[name] = (8, [])
            continue
        langs = LANGS if name in LOCAL else ("",)
        if name == "ICON00":
            out[name] = (8, [(lg,) + quant(src(data, name, lg), 256)[2:4] for lg in langs])
            continue
        four = [quant(src(data, name, lg), 16) for lg in langs]
        if all(m <= T.OK_MEAN and p <= T.OK_P99 for _p, _i, m, p, _k in four):
            out[name] = (4, [(lg, q[2], q[3]) for lg, q in zip(langs, four)])
        else:
            out[name] = (8, [(lg,) + quant(src(data, name, lg), 256)[2:4] for lg in langs])
    for name in PICTURES:
        out[name] = (16, [])
    return out


def width(depth):
    return {4: 64, 8: 128, 16: 320}[depth]


def home(name):
    if name == "ICON00":
        return SHARED_ICON00[0]
    if name in PICTURES:
        return PICTURE_HOME
    return HOMES[name]


def clut_xy(name):
    if name == "ICON00":
        return SHARED_ICON00[1]
    return (0, CLUT_ROW[HOMES[name]])


def tpage_word(x, y, depth):
    return (x // 64) | ((y // 256) << 4) | ({4: 0, 8: 1, 16: 2}[depth] << 7)


def rect_of(name, depth):
    x, y = home(name)
    return (x, y, width(depth), 240 if depth == 16 else 256)


def picture_words(path):
    b = open(path, "rb").read()
    assert len(b) == 640 * 480 * 3, path
    out = []
    for y in range(240):
        r0, r1 = 2 * y * 1920, (2 * y + 1) * 1920
        for x in range(320):
            o = 6 * x
            c = []
            for k in range(3):
                s = b[r0 + o + k] + b[r0 + o + 3 + k] + b[r1 + o + k] + b[r1 + o + 3 + k]
                c.append(((s + 2) // 4) >> 3)
            out.append(0x8000 | c[0] | c[1] << 5 | c[2] << 10)
    return out


def page_uploads(data, name, lang, depth):
    """-> ([(x, y, w, h, halfwords)], (mean, p99))"""
    path = src(data, name, lang)
    x, y, w, h = rect_of(name, depth)
    if depth == 16:
        return [(x, y, w, h, picture_words(path))], (0.0, 0.0)
    if name in TINT:
        raw = open(path, "rb").read()
        idx = [raw[3 * i + 2] for i in range(256 * 256)]
        return [(x, y, w, h, T.pack_texels(idx, 8))], (0.0, 0.0)
    pal, idx, mean, p99, key = quant(path, 1 << depth)
    n = 1 << depth
    pal = pal + [(0, 0, 0)] * (n - len(pal))
    clut = []
    for i, c in enumerate(pal):
        wd = T.word(c, key, i)
        clut.append(wd | 0x8000 if wd else 0)
    cx, cy = clut_xy(name)
    return [(cx, cy, n, 1, clut), (x, y, w, h, T.pack_texels(idx, depth))], (mean, p99)


def split(ups):
    """rectangles of at most RECT_BYTES, whole rows"""
    out = []
    for x, y, w, h, words in ups:
        rows = max(1, RECT_BYTES // (2 * w))
        for r in range(0, h, rows):
            n = min(rows, h - r)
            out.append((x, y + r, w, n, words[r * w:(r + n) * w]))
    return out


def tex_pack(ups):
    info = F.pack_rec("TexInfo", course=0, variant=0, nrects=len(ups), ntiles=0)
    head = 32 + 12 * 3
    pix_off = (head + len(info) + F.size("Rect") * len(ups) + 3) & ~3
    rows, pix, o = [], b"", pix_off
    for x, y, w, h, words in ups:
        assert len(words) == w * h
        rows.append({"x": x, "y": y, "w": w, "h": h, "offset": o})
        bb = b"".join(v.to_bytes(2, "little") for v in words)
        pix += bb
        o += len(bb)
    return F.build(F.KIND_TEX, [("INFO", info), ("RECT", F.pack_many("Rect", rows)), ("PIXL", pix)])


def ui_pack(lang_id, pages):
    """pages: [(page index, depth, flags, tex pack)] -> the file"""
    dir_size = 32 + 12 * 2 + 4 + 4 + F.size("UiEntry") * len(pages)
    off = (dir_size + F.SECTOR - 1) // F.SECTOR * F.SECTOR
    rows = []
    for pi, depth, flags, blob in pages:
        rows.append({"page": pi, "depth": depth, "flags": flags, "offset": off, "size": len(blob)})
        off += len(blob)
    head = F.build(F.KIND_UI, [("INFO", F.pack_rec("UiInfo", lang=lang_id, npages=len(pages))),
                               ("UDIR", F.pack_many("UiEntry", rows))])
    assert len(head) == rows[0]["offset"], "directory size"
    return head + b"".join(b for _pi, _d, _f, b in pages)


def build(data):
    """-> ({file name: bytes}, depth table, log lines)"""
    names = page_names()
    dep = depths(data)
    log, files = [], {}
    sets = [(0, "UI.PAK", [n for n in names if n not in LOCAL], "")]
    sets += [(i + 1, f"UI_{lg}.PAK", list(LOCAL), lg) for i, lg in enumerate(LANGS)]
    for lang_id, fname, members, lg in sets:
        pages = []
        for n in members:
            d = dep[n][0]
            ups, (mean, p99) = page_uploads(data, n, lg, d)
            pages.append((names.index(n), d, 1 if n in TINT else 0, tex_pack(split(ups))))
        files[fname] = ui_pack(lang_id, pages)
        log.append(f"== {fname}: {len(pages)} pages, {len(files[fname]):,} B")
    for n in list(LOCAL) + list(FREE):
        d, st = dep[n]
        worst = max(st, key=lambda r: r[2]) if st else None
        what = "tint (blue byte)" if n in TINT else f"{d}-bit"
        log.append(f"   {n:9s} {what:16s} home {home(n)} " + (f"mean {max(r[1] for r in st):.2f} p99 "
                                                              f"{worst[2]:.2f} (worst: {worst[0] or '-'})" if st else ""))
    log.append(f"   pictures: {len(PICTURES)} x 320 x 240 15-bit at {PICTURE_HOME}")
    return files, dep, log


def header_c(dep):
    names = page_names()
    L = ["/* Generated by tools/ps1/srconv/srconv.py ui -- do not edit. The front end's pages (docs/ps1/ui-layout.md). */",
         "#pragma once", "#include <stdint.h>", "",
         f"#define SRUI_PAGES {len(names)}", f"#define SRUI_LANGS {len(LANGS)}",
         f"#define SRUI_KIND_PAGE {KIND_PAGE}", f"#define SRUI_KIND_TINT {KIND_TINTP}",
         f"#define SRUI_KIND_PICTURE {KIND_PICTURE}", f"#define SRUI_KIND_SHARED {KIND_SHARED}",
         f"#define SRUI_SCENE_X {SCENE_HOME[0][0]}", f"#define SRUI_SCENE_Y {SCENE_HOME[0][1]}",
         f"#define SRUI_SCENE_SLOTS {SCENE_HOME[1]}", "",
         "/* name = the file's base name (LoadTPageRGB / SetTitleTextureFile), lang = 1 when in UI_<LANG>.PAK; tpage = the",
         " * texpage attribute (x / 64, y / 256, depth), clut = the CLUT word (0 for a picture); x, y, w, h = its VRAM "
         "rectangle */",
         "struct SrUiPage {", "    char name[10];", "    uint8_t kind;", "    uint8_t lang;", "    uint16_t tpage;",
         "    uint16_t clut;", "    uint16_t x, y, w, h;", "};",
         "static const char *const kSrUiLang[SRUI_LANGS] = {" + ", ".join(f'"{lg}"' for lg in LANGS) + "};",
         "static const struct SrUiPage kSrUiPages[SRUI_PAGES] = {"]
    for n in names:
        d = dep[n][0]
        x, y, w, h = rect_of(n, d)
        kind = KIND_PICTURE if n in PICTURES else KIND_TINTP if n in TINT else KIND_SHARED if n == "ICON00" else KIND_PAGE
        clut = 0 if d == 16 else T.clut_word(*clut_xy(n))
        L.append(f'    {{"{n}", {kind}, {1 if n in LOCAL else 0}, 0x{tpage_word(x, y, d):04x}, 0x{clut:04x}, '
                 f'{x}, {y}, {w}, {h}}},')
    L += ["};", ""]
    return "\n".join(L)


def overlaps(a, b):
    return a[0] < b[0] + b[2] and b[0] < a[0] + a[2] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3]


def colive_check(dep, scene_w=None):
    """-> list of problems: two pages a screen holds at once overlap (texels or CLUTs), or hit the framebuffers"""
    bad = []
    scene = (SCENE_HOME[0][0], SCENE_HOME[0][1], 64 * SCENE_HOME[1], 256)
    for screen, members in COLIVE.items():
        rects, cluts = [], []
        for m in members:
            if m == "PICTURE":
                rects.append((m, rect_of("TITLES", 16)))
            elif m == "SCENE":
                rects.append((m, scene))
            elif m in ("PLAYER00", "PLAYER01"):
                (px, py), (cx, cy), d = T.SHARED_PAGES[m]
                rects.append((m, (px, py, 128, 256)))
                cluts.append((m, (cx, cy, 256, 1)))
            else:
                d = dep[m][0]
                rects.append((m, rect_of(m, d)))
                if d != 16:
                    cx, cy = clut_xy(m)
                    cluts.append((m, (cx, cy, 1 << d, 1)))
        for lst in (rects, cluts):
            for i in range(len(lst)):
                for fb in T.FRAMEBUFFERS:
                    if overlaps(lst[i][1], fb):
                        bad.append(f"{screen}: {lst[i][0]} on a framebuffer")
                for j in range(i + 1, len(lst)):
                    if overlaps(lst[i][1], lst[j][1]):
                        bad.append(f"{screen}: {lst[i][0]} and {lst[j][0]} overlap")
    return bad


def check(data, files, dep):
    """re-read every pack: directory, sub-packs, texels back to the source (tint: the blue byte; pictures: the box
    filter), CLUT keys exact; homes per screen. -> problems"""
    bad = colive_check(dep)
    names = page_names()
    for fname, blob in files.items():
        _h, s = F.parse(blob[:F.unpack_many("PackHeader", blob[:32])[0]["size"]])
        info = F.unpack_many("UiInfo", s["INFO"])[0]
        lg = "" if info["lang"] == 0 else LANGS[info["lang"] - 1]
        for e in F.unpack_many("UiEntry", s["UDIR"]):
            n = names[e["page"]]
            sub = blob[e["offset"]:e["offset"] + e["size"]]
            if e["offset"] % F.SECTOR:
                bad.append(f"{fname} {n}: not on a sector")
            _h, ss = F.parse(sub)
            rects = F.unpack_many("Rect", ss["RECT"])
            if any(2 * r["w"] * r["h"] > RECT_BYTES and r["w"] * 2 <= RECT_BYTES for r in rects):
                bad.append(f"{fname} {n}: a rectangle over {RECT_BYTES} B")
            d = e["depth"]
            x, y, w, hh = rect_of(n, d)
            tex = [r for r in rects if r["w"] == w and x == r["x"] and y <= r["y"] < y + hh]
            if sum(r["h"] for r in tex) != hh:
                bad.append(f"{fname} {n}: texel rows {sum(r['h'] for r in tex)} of {hh}")
                continue
            words = []
            for r in sorted(tex, key=lambda r: r["y"]):
                words += [int.from_bytes(sub[r["offset"] + 2 * k:r["offset"] + 2 * k + 2], "little")
                          for k in range(r["w"] * r["h"])]
            path = src(data, n, lg)
            if d == 16:
                if words != picture_words(path):
                    bad.append(f"{fname} {n}: picture texels differ")
                continue
            per = 16 // d
            idx = [(words[k // per] >> (d * (k % per))) & ((1 << d) - 1) for k in range(256 * 256)]
            raw = open(path, "rb").read()
            if n in TINT:
                if idx != [raw[3 * i + 2] for i in range(256 * 256)]:
                    bad.append(f"{fname} {n}: tint texels differ")
                continue
            cl = [r for r in rects if r["h"] == 1]
            if len(cl) != 1 or (cl[0]["x"], cl[0]["y"]) != clut_xy(n):
                bad.append(f"{fname} {n}: CLUT rectangle")
                continue
            clut = [int.from_bytes(sub[cl[0]["offset"] + 2 * k:cl[0]["offset"] + 2 * k + 2], "little")
                    for k in range(cl[0]["w"])]
            src15 = T.Img.get(path).px
            worst = 0
            for k in range(256 * 256):
                c, wd = src15[k], clut[idx[k]]
                if c == T.KEY:
                    if wd != 0:
                        bad.append(f"{fname} {n}: key texel {k} not transparent")
                        break
                    continue
                if wd == 0:
                    bad.append(f"{fname} {n}: texel {k} transparent")
                    break
                got = (wd & 31, (wd >> 5) & 31, (wd >> 10) & 31)
                worst = max(worst, T.dist2(c, got))
            if worst ** 0.5 > 16:
                bad.append(f"{fname} {n}: worst texel {worst ** 0.5:.1f} steps")
    return bad
