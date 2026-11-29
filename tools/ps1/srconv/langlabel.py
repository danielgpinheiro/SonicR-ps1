"""P11 WP6: the Options list's language item (docs/ps1/ui-layout.md "Languages").

The PC's Options list has "Exit to Windows" as item 6 (OPT00, the 128 x 16 label at (0, 160)). The console has no
desktop to return to, so the item chooses the language instead (screen_misc.c under SONICR_PS1_CONSOLE), and its
label reads that language's word for "language".

Every label is built from letters of the same language's own labels, in the page's own font: a letter is one run of
face columns (the faces are coloured, the pill's red and blue are under 8; a one-pixel gap parts two faces) and the
columns after it up to the next face (its shadow). The letters are recoloured row by row to the faces of the label
they replace, and set, centred, on that label's pill with its old text wiped (a text-free column of the pill copied
over it: the pill's shading changes with the row only).
"""

W, H = 256, 256
ROW = 16
TARGET = (0, 160)          # item 6's label on OPT00
LABEL_W = 128

# the label rows the letters come from: (page, x, y, text); the text is the label as drawn (spaces between words)
SOURCES = {  # rows whose face runs match their letters (the bold fonts' faces touch in some labels)
    "ENG": [("OPT00", 0, 208, "ALPHA BLENDING"), ("OPT01", 128, 240, "COLOUR")],
    "FRE": [("OPT00", 0, 96, "GRAPHIQUES"), ("OPT00", 0, 128, "CONTROLES")],
    "GER": [("OPT00", 0, 144, "SPIEL"), ("OPT00", 0, 96, "GRAFIK"), ("OPT00", 0, 176, "ZURICK"),
            ("OPT00", 0, 208, "ALPHA BLENDING")],
    "ITA": [("OPT00", 0, 128, "CONTROLLI"), ("OPT00", 128, 128, "GUIDA")],
    "SPA": [("OPT00", 0, 112, "SONIDO"), ("OPT00", 128, 144, "MAPA")],
}
WORD = {"ENG": "LANGUAGE", "FRE": "LANGUE", "GER": "SPRACHE", "ITA": "LINGUA", "SPA": "IDIOMA"}
# the row whose pill is the base: a short label (its text is wiped)
BASE = {"ENG": 176, "FRE": 176, "GER": 176, "ITA": 64, "SPA": 176}


def _px(img, x, y):
    i = 3 * (y * W + x)
    return tuple(img[i:i + 3])


def _face(p):
    """a letter's face: coloured (red + blue well above the pill's), not the pill's whitish-green highlight; the
    faces' blended edges (red + blue under 100) count as pill"""
    r, g, b = p
    return r + b > 100 and not (abs(r - b) < 30 and g > max(r, b) + 40)


def _runs(img, x0, y0):
    """face column runs of a label row: [(first, last)]"""
    cols = [any(_face(_px(img, x0 + x, y0 + y)) for y in range(3, 12)) for x in range(LABEL_W)]
    out, x = [], 0
    while x < LABEL_W:
        if cols[x]:
            s = x
            while x < LABEL_W and cols[x]:
                x += 1
            out.append((s, x - 1))
        else:
            x += 1
    return out


def _shadow(p):
    """a gap column's pixel: a letter's dark shadow stays, anything of the next letter (its face or blended edge) is
    left out (None: the pill shows)"""
    return None if _face(p) or p[0] + p[2] > 20 else p


def letters(pages, lang, sources=None):
    """-> {char: (page, x0, y0, first column, last column)} from the language's source rows"""
    rows = []
    explicit = {}
    for page, x0, y0, text in (sources if sources is not None else SOURCES[lang]):
        if isinstance(text, dict):  # letters by their columns (face + shadow), read off the page (P16 ENG)
            for c, (first, last) in text.items():  # the face only: label() adds the letter gap after it
                explicit.setdefault(c, (page, x0, y0, first, -last - 1))
            continue
        runs = _runs(pages[page], x0, y0)
        # a group "(FF)" is one face run of touching letters, split into equal parts (P16 Frameskip sources only)
        tokens, i = [], 0
        while i < len(text):
            if text[i] == "(":
                j = text.index(")", i)
                tokens.append(text[i + 1:j])
                i = j + 1
            else:
                if text[i] != " ":
                    tokens.append(text[i])
                i += 1
        if len(runs) != len(tokens):
            raise SystemExit(f"langlabel: {lang} {page} ({x0},{y0}) '{text}': {len(runs)} face runs for {len(tokens)} letters")
        chars, split = [], []
        for t, (a, b) in zip(tokens, runs):
            w = b - a + 1
            for k, c in enumerate(t):
                chars.append(c)
                split.append((a + w * k // len(t), a + w * (k + 1) // len(t) - 1, k == len(t) - 1))
        rows.append((page, x0, y0, chars, runs, split))
    # the letter spacing: the columns from a face's end to the next face, the median of a row (a space between words
    # does not count), the tightest row's (some labels, as GER's ALPHA BLENDING, are set wider)
    step = 99
    for _, _, _, _, runs, _ in rows:
        gaps = sorted(runs[i + 1][0] - runs[i][1] for i in range(len(runs) - 1)) or [2]
        step = min(step, gaps[len(gaps) // 2])
    if step == 99:
        step = 2
    out = dict(explicit)
    for page, x0, y0, chars, runs, split in rows:
        starts = [f for f, _, _ in split]
        for i, c in enumerate(chars):
            first, end, whole = split[i]
            if whole:  # the run's last letter: its shadow, never into the next face
                nxt = starts[i + 1] if i + 1 < len(starts) else end + step
                last = min(nxt, end + step) - 1
            else:  # a letter inside a group ends where the next one starts (label() adds the gap)
                last = -end - 1
            if c != "_":  # "_": a run that is not a whole letter (a letter split by its colours), skipped
                out.setdefault(c, (page, x0, y0, first, last))
    return out, step


def build(pages, lang):
    """the OPT00 page of `lang` (bytes, 256 x 256 RGB) with item 6's label replaced"""
    return label(pages, lang, "OPT00", TARGET, (0, BASE[lang]), WORD[lang], SOURCES[lang])


def label(pages, lang, page, target, base, word, sources, fill_tint=False):
    """`page` of `lang` with the 128 x 16 label at `target` reading `word`, set in letters of `sources` on the pill
    at `base` (same page; its text wiped). A space is a blank as wide as two letter gaps."""
    img = bytearray(pages[page])
    tx, ty = target
    # the faces' colour per row, from the label being replaced
    tint = []
    for y in range(ROW):
        f = [_px(img, tx + x, ty + y) for x in range(LABEL_W) if _face(_px(img, tx + x, ty + y))]
        tint.append(tuple(sum(c[k] for c in f) // len(f) for k in range(3)) if f else None)
    if fill_tint:  # rows without a face in the old label take the nearest row's colour (P16 Frameskip)
        have = [y for y in range(ROW) if tint[y]]
        tint = [tint[y] or tint[min(have, key=lambda h: abs(h - y))] for y in range(ROW)]
    # the base pill, its text wiped by a text-free column copied over it
    bx, by = base
    runs = _runs(img, bx, by)
    a, b = max(runs[0][0] - 3, 0), min(runs[-1][1] + 4, LABEL_W - 1)
    ref = a - 2
    rows = [[_px(img, bx + x, by + y) for x in range(LABEL_W)] for y in range(ROW)]
    for y in range(ROW):
        for x in range(a, b + 1):
            if fill_tint:  # P16 Frameskip: the pill's shading across the wiped part, between the columns beside it
                l, r = rows[y][ref], rows[y][min(b + 2, LABEL_W - 1)]
                t = (x - ref) / (min(b + 2, LABEL_W - 1) - ref)
                rows[y][x] = tuple(round(l[k] + (r[k] - l[k]) * t) for k in range(3))
            else:
                rows[y][x] = rows[y][ref]
    # the word
    have, step = letters(pages, lang, sources)
    derive = FSKIP_DERIVE.get(lang, {}) if fill_tint else {}
    strips = []
    for c in word:
        if c == " ":
            strips.append([[None] * (2 * step) for _ in range(ROW)])
            continue
        if c in derive:
            d = derive[c](pages, have, ROW)
            strips.append([r + [None] * step for r in d])
            continue
        if c not in have:
            raise SystemExit(f"langlabel: {lang}: no '{c}' in the source labels")
        page, x0, y0, first, last = have[c]
        src = pages[page]
        pad = 0
        if last < 0:  # a face without its shadow (a group's letter, a letter given by columns): the gap after it
            last, pad = -last - 1, step
        strips.append([[_px(src, x0 + x, y0 + y) for x in range(first, last + 1)] +
                       [_shadow(_px(src, x0 + x, y0 + y)) for x in range(last + 1, last + 1 + pad)] for y in range(ROW)])
    width = sum(len(s[0]) for s in strips)
    x = (LABEL_W - width) // 2
    for s in strips:
        for y in range(2, ROW - 2):
            for i, p in enumerate(s[y]):
                if p is None:  # a space
                    continue
                bg = rows[y][x + i]
                t = tint[y] or p
                if _face(p):
                    rows[y][x + i] = t
                elif p[0] + p[2] > 20:  # a face's blended edge: half the new face, half the pill
                    rows[y][x + i] = tuple((t[k] + bg[k]) // 2 for k in range(3))
                elif p[1] + 12 < bg[1]:  # the shadow (darker than the pill there)
                    rows[y][x + i] = p
        x += len(s[0])
    for y in range(ROW):
        for xx in range(LABEL_W):
            i = 3 * ((ty + y) * W + tx + xx)
            img[i:i + 3] = bytes(rows[y][xx])
    return bytes(img)


# P16 (plan D64): the Graphics page's item 23 (the PC's Resolution, OPT01 (128, 96)) is the console's Frameskip; its
# label is built the same way, from the language's own labels (more rows than the language item needs, so its letters
# and spacing come from a list of their own and the language label above stays as it was)
FSKIP_TARGET = (128, 96)
FSKIP_WORD = {"ENG": "FRAMESKIP", "FRE": "SAUT IMAGES", "GER": "FRAMESKIP", "ITA": "SALTO FRAME",
              "SPA": "SALTO IMAGEN"}
FSKIP_SOURCES = {
    # ENG's Graphics page is set in a tall condensed font that only OPT01's labels use; the face test splits its
    # letters (their colours), so the letters are given by their columns, from the cleanest rows; it has no F or P:
    # they are its E and R with only the stem below the middle bar (FSKIP_DERIVE)
    "ENG": [("OPT01", 128, 112, {"E": (57, 61), "R": (62, 67), "A": (74, 78), "I": (40, 41)}),
            ("OPT01", 128, 0, {"S": (48, 52)}), ("OPT01", 128, 192, {"K": (60, 65)}),
            ("OPT01", 128, 32, {"M": (36, 42)})],
    "FRE": [("OPT00", 0, 96, "GRAPHIQUES"), ("OPT00", 0, 128, "CONTROLES"), ("OPT00", 128, 96, "TEMPS")],
    "GER": [("OPT00", 0, 96, "GRAFIK"), ("OPT00", 0, 144, "SPIEL"), ("OPT01", 128, 32, "MUSIK TEST")],
    "ITA": [("OPT00", 0, 96, "GRAFICA"), ("OPT00", 0, 64, "TEMPI"), ("OPT00", 0, 160, "ESCI A WINDOWS"),
            ("OPT00", 0, 128, "CONTROLLI")],
    "SPA": [("OPT00", 0, 112, "SONIDO"), ("OPT00", 0, 144, "JUEGO"), ("OPT00", 128, 96, "TIEMPO"),
            ("OPT00", 128, 144, "MAPA"), ("OPT00", 0, 208, "ALPHA BLENDING")],
}


def build_frameskip(pages, lang):
    """the OPT01 page of `lang` with item 23's label (Resolution) reading its word for "frameskip"; the pill is the
    label's own, its text wiped"""
    return label(pages, lang, "OPT01", FSKIP_TARGET, FSKIP_TARGET, FSKIP_WORD[lang], FSKIP_SOURCES[lang], True)


def _stem_below_bar(base):
    return lambda pages, have, rows: _cut(pages, have, rows, base)


def _cut(pages, have, rows, base):
    """a letter from the font's `base`: below its middle bar only the stem stays (R -> P, E -> F)"""
    page, x0, y0, first, last = have[base]
    last = -last - 1 if last < 0 else last
    src = pages[page]
    strip = [[_px(src, x0 + x, y0 + y) for x in range(first, last + 1)] for y in range(rows)]
    face = [[_face(p) for p in r] for r in strip]
    lit = [y for y in range(rows) if any(face[y])]
    top, bottom = lit[0], lit[-1]

    def run0(y):  # the width of the face run that starts at the left edge
        w = 0
        while w < len(face[y]) and face[y][w]:
            w += 1
        return w
    # the middle bar: in the letter's middle, the row whose leftmost run is at least 3 wide (the stem alone is 2)
    bar = next(y for y in range(top + 2, bottom - 1) if run0(y) >= 3)
    stem = run0(bar + 1)
    for y in range(bar + 1, rows):  # below the bar only the stem and its shadow column stay
        for x in range(stem + 1, len(strip[0])):
            strip[y][x] = None
    return strip


FSKIP_DERIVE = {"ENG": {"P": _stem_below_bar("R"), "F": _stem_below_bar("E")}}
