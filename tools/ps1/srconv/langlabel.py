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


def letters(pages, lang):
    """-> {char: (page, x0, y0, first column, last column)} from the language's source rows"""
    rows = []
    for page, x0, y0, text in SOURCES[lang]:
        runs = _runs(pages[page], x0, y0)
        chars = [c for c in text if c != " "]
        if len(runs) != len(chars):
            raise SystemExit(f"langlabel: {lang} {page} ({x0},{y0}) '{text}': {len(runs)} face runs for {len(chars)} letters")
        rows.append((page, x0, y0, chars, runs))
    # the letter spacing: the columns from a face's end to the next face, the median of a row (a space between words
    # does not count), the tightest row's (some labels, as GER's ALPHA BLENDING, are set wider)
    step = 99
    for _, _, _, _, runs in rows:
        gaps = sorted(runs[i + 1][0] - runs[i][1] for i in range(len(runs) - 1)) or [2]
        step = min(step, gaps[len(gaps) // 2])
    out = {}
    for page, x0, y0, chars, runs in rows:
        for i, c in enumerate(chars):
            first = runs[i][0]
            nxt = runs[i + 1][0] if i + 1 < len(runs) else runs[i][1] + step
            last = min(nxt, runs[i][1] + step) - 1  # its shadow, never into the next face
            out.setdefault(c, (page, x0, y0, first, last))
    return out


def build(pages, lang):
    """the OPT00 page of `lang` (bytes, 256 x 256 RGB) with item 6's label replaced"""
    img = bytearray(pages["OPT00"])
    tx, ty = TARGET
    # the faces' colour per row, from the label being replaced
    tint = []
    for y in range(ROW):
        f = [_px(img, tx + x, ty + y) for x in range(LABEL_W) if _face(_px(img, tx + x, ty + y))]
        tint.append(tuple(sum(c[k] for c in f) // len(f) for k in range(3)) if f else None)
    # the base pill, its text wiped by a text-free column copied over it
    by = BASE[lang]
    runs = _runs(img, 0, by)
    a, b = max(runs[0][0] - 3, 0), min(runs[-1][1] + 4, LABEL_W - 1)
    ref = a - 2
    rows = [[_px(img, x, by + y) for x in range(LABEL_W)] for y in range(ROW)]
    for y in range(ROW):
        for x in range(a, b + 1):
            rows[y][x] = rows[y][ref]
    # the word
    have = letters(pages, lang)
    word = WORD[lang]
    strips = []
    for c in word:
        if c not in have:
            raise SystemExit(f"langlabel: {lang}: no '{c}' in the source labels")
        page, x0, y0, first, last = have[c]
        src = pages[page]
        strips.append([[_px(src, x0 + x, y0 + y) for x in range(first, last + 1)] for y in range(ROW)])
    width = sum(len(s[0]) for s in strips)
    x = (LABEL_W - width) // 2
    for s in strips:
        for y in range(2, ROW - 2):
            for i, p in enumerate(s[y]):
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
