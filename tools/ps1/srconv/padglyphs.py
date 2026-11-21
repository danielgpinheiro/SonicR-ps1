"""P11 WP5: the PlayStation pad's button glyphs on the Controls page (docs/ps1/ui-layout.md "Pad glyphs").

The PC's Controls page (CTRL00, one per language) draws each binding as the cap of the key it is bound to
(screen_misc.c DrawKeyBindingItems: a 32 x 12 cell found by LookupKeycapSpriteUV) and a pulsing "Esc..." hint (36 x 13
at (0xDC, 0x6B)). On the console every action is one fixed button (docs/ps1/controls.md), and the bindings are the
game's defaults (init.c g_defaultKeyMap: no KEYS.BIN), so the cells of those twenty keys are drawn over with the
button the action is on, and the hint with Circle, the console's ESC. The game's code draws the page unchanged.

The glyphs are this port's own drawing (shapes and a 5 x 9 pixel font below), in the page's style: a light face, a
dark outline, on the key colour.
"""

# DirectInput scan code -> keycap cell (screen_misc.c s_scancodeToKeycapUV), for the twenty default keys
KEYCAP_UV = {
    0x1C: (0x40, 0xA8), 0xCB: (0x20, 0xE4), 0xCD: (0x40, 0xE4), 0xC8: (0xE0, 0xD8), 0xD0: (0x00, 0xE4),
    0x39: (0xC0, 0xCC), 0x1E: (0x60, 0xA8), 0x2C: (0x20, 0xC0), 0x2D: (0x40, 0xC0), 0x02: (0x00, 0x84),
    0x19: (0xE0, 0x9C), 0x24: (0x20, 0xB4), 0x26: (0x60, 0xB4), 0x17: (0xA0, 0x9C), 0x25: (0x40, 0xB4),
    0x18: (0xC0, 0x9C), 0x16: (0x80, 0x9C), 0x31: (0xC0, 0xC0), 0x32: (0xE0, 0xC0),
    0x03: (0x20, 0x84),
}
# init.c g_defaultKeyMap: player 1, then player 2; actions Start Left Right Up Down Jump Accel DriftL DriftR Camera
DEFAULT_KEYS = (0x1C, 0xCB, 0xCD, 0xC8, 0xD0, 0x39, 0x1E, 0x2C, 0x2D, 0x02,
                0x19, 0x24, 0x26, 0x17, 0x25, 0x18, 0x16, 0x31, 0x32, 0x03)
# the button of each action (docs/ps1/controls.md, game_glue.cpp sr_consolePadBits)
BUTTONS = ("START", "LEFT", "RIGHT", "UP", "DOWN", "CROSS", "SQUARE", "L1", "R1", "TRIANGLE")
ESC_HINT = (0xDC, 0x6B, 0x24, 0x0D)
CELL = (0x20, 0x0C)

KEY = (0, 255, 0)
OUTLINE = (16, 16, 24)
FACE = (232, 232, 240)
COLOURS = {"CROSS": (120, 150, 255), "CIRCLE": (255, 96, 96), "TRIANGLE": (64, 216, 160), "SQUARE": (240, 128, 216)}

FONT = {  # 5 x 9, '#' = face
    "S": [".###.", "#...#", "#....", "#....", ".###.", "....#", "....#", "#...#", ".###."],
    "T": ["#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."],
    "A": [".###.", "#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#", "#...#"],
    "R": ["####.", "#...#", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#", "#...#"],
    "L": ["#....", "#....", "#....", "#....", "#....", "#....", "#....", "#....", "#####"],
    "1": ["..#..", ".##..", "..#..", "..#..", "..#..", "..#..", "..#..", "..#..", ".###."],
    ".": [".....", ".....", ".....", ".....", ".....", ".....", ".....", ".##..", ".##.."],
}


def _text(w, h, s):
    """face mask of s centred in w x h"""
    m = [[0] * w for _ in range(h)]
    tw = sum(5 if c != "." else 3 for c in s) + len(s) - 1
    x0, y0 = (w - tw) // 2, (h - 9) // 2
    for c in s:
        g = FONT[c]
        cw = 5 if c != "." else 3
        for y in range(9):
            for x in range(cw):
                if g[y][x] == "#" and 0 <= y0 + y < h and 0 <= x0 + x < w:
                    m[y0 + y][x0 + x] = 1
        x0 += cw + 1
    return m


def _shape(w, h, kind, cx=None):
    """face mask of a button symbol (10 x 10) at cx (centre by default)"""
    m = [[0] * w for _ in range(h)]
    cx = w // 2 if cx is None else cx
    cy = h // 2
    for y in range(h):
        for x in range(w):
            dx, dy = x - cx + 0.5, y - cy + 0.5
            if kind == "CIRCLE":
                r2 = dx * dx + dy * dy
                on = 13 <= r2 <= 25
            elif kind == "CROSS":
                on = abs(dx) <= 4.5 and abs(dy) <= 4.5 and (abs(dx - dy) <= 1.2 or abs(dx + dy) <= 1.2)
            elif kind == "SQUARE":
                on = abs(dx) <= 4 and abs(dy) <= 4 and (abs(dx) >= 2.8 or abs(dy) >= 2.8)
            elif kind == "TRIANGLE":  # apex up, 10 wide, 9 high
                t = dy + 4.5  # 0 at the apex row
                half = t * 5 / 9
                inside = 0 <= t <= 9 and abs(dx) <= half
                inner = 1.8 <= t <= 7.4 and abs(dx) <= half - 1.8
                on = inside and not inner
            else:
                on = False
            m[y][x] = 1 if on else 0
    return m


def _paint(mask, colour):
    """mask -> rows of RGB: face, a one-pixel dark outline (8-neighbourhood), the key elsewhere"""
    h, w = len(mask), len(mask[0])
    out = [[KEY] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            if mask[y][x]:
                out[y][x] = colour
            elif any(0 <= y + j < h and 0 <= x + i < w and mask[y + j][x + i]
                     for j in (-1, 0, 1) for i in (-1, 0, 1)):
                out[y][x] = OUTLINE
    return out


def glyph(button, w, h):
    """rows of RGB for one cell"""
    if button in COLOURS:
        return _paint(_shape(w, h, button), COLOURS[button])
    if button == "CIRCLE...":  # the hint: Circle, then three dots as the PC's "Esc..."
        out = _paint(_shape(w, h, "CIRCLE", cx=7), COLOURS["CIRCLE"])
        dots = [[1 if x in (16, 17, 21, 22, 26, 27) and y in (h - 4, h - 3) else 0 for x in range(w)] for y in range(h)]
        d = _paint(dots, FACE)
        return [[d[y][x] if d[y][x] != KEY else out[y][x] for x in range(w)] for y in range(h)]
    return _paint(_text(w, h, {"START": "START"}.get(button, button)), FACE)


def cells():
    """-> [(u, v, w, h, button)]: every cell this module draws over"""
    out = []
    for i, key in enumerate(DEFAULT_KEYS):
        b = BUTTONS[i % 10]
        if b in ("LEFT", "RIGHT", "UP", "DOWN"):
            if i < 10:
                continue  # player 1's cursor keys are arrows already
            u, v = KEYCAP_UV[(0xCB, 0xCD, 0xC8, 0xD0)[("LEFT", "RIGHT", "UP", "DOWN").index(b)]]
            out.append((u, v, CELL[0], CELL[1], ("COPY", KEYCAP_UV[key])))
            continue
        out.append((KEYCAP_UV[key][0], KEYCAP_UV[key][1], CELL[0], CELL[1], b))
    out.append(ESC_HINT + ("CIRCLE...",))
    return out


def apply(raw):
    """a 256 x 256 RGB page (bytes) -> the page with the pad's glyphs"""
    px = bytearray(raw)
    src = bytes(raw)
    for u, v, w, h, b in cells():
        if isinstance(b, tuple):  # player 2's direction: player 1's arrow copied over the letter key
            su, sv = u, v
            du, dv = b[1]
            for y in range(h):
                for x in range(w):
                    s = 3 * ((sv + y) * 256 + su + x)
                    d = 3 * ((dv + y) * 256 + du + x)
                    px[d:d + 3] = src[s:s + 3]
            continue
        rows = glyph(b, w, h)
        for y in range(h):
            for x in range(w):
                d = 3 * ((v + y) * 256 + u + x)
                px[d:d + 3] = bytes(rows[y][x])
    return bytes(px)
