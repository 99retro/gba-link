#!/usr/bin/env python3
"""GBA Link's pixel art, Python alone (the drawing class is SAROO Link's): the mark (a Game Boy Advance on a slab of
its bezel, a trophy on its screen, the link port sending waves up), the flags of the page's languages, the icons of
its tabs and the A and B of its keys.

    python3 tools/pixel_art.py           write brand/, docs/icon.png, docs/brand/ and the sprites of firmware/web/index.html
    python3 tools/pixel_art.py --check   fail if any of them is not what this script draws

The page's sprites are data: URLs in custom properties, between /*<sprites>*/ and /*</sprites>*/.
"""
import base64
import math
import os
import re
import struct
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PAGE = os.path.join(ROOT, "firmware", "web", "index.html")

# The AGB's indigo in three steps, the dark bezel round its screen, the screen's glacier blue, the launch fuchsia.
INK, BEZEL, BEZEL2, BEZEL3 = "#14121f", "#22203a", "#2e2b4d", "#3b3763"
BODY, BODY_HI, BODY_LO = "#4b3f9e", "#7d70d8", "#3d3286"
SCREEN, SCREEN_HI = "#8fb8de", "#cfe6f7"
FUCHSIA, PINK, ORANGE, LIME, PALE = "#c43a7c", "#ff5fa8", "#e8822a", "#9bd35a", "#f2eefc"
GOLD, GOLD2 = "#ffd23e", "#f0a020"
GREY, GREY_HI, GREY_LO = "#6a64a0", "#8f89c4", "#4a4578"


def rgb(colour):
    return tuple(int(colour[i:i + 2], 16) for i in (1, 3, 5))


class Art:
    def __init__(self, w, h):
        self.w, self.h, self.px = w, h, [[None] * w for _ in range(h)]

    def dot(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[y][x] = c

    def rect(self, x, y, w, h, c):
        for j in range(y, y + h):
            for i in range(x, x + w):
                self.dot(i, j, c)

    def box(self, x, y, w, h, c, edge=INK):
        self.rect(x, y, w, h, edge)
        self.rect(x + 1, y + 1, w - 2, h - 2, c)

    def oval(self, cx, cy, rx, ry, c, edge=None):
        inside = lambda i, j: ((i - cx) / rx) ** 2 + ((j - cy) / ry) ** 2 <= 1.0
        for j in range(int(cy - ry) - 1, int(cy + ry) + 2):
            for i in range(int(cx - rx) - 1, int(cx + rx) + 2):
                if inside(i, j):
                    rim = edge and not (inside(i - 1, j) and inside(i + 1, j) and inside(i, j - 1) and inside(i, j + 1))
                    self.dot(i, j, edge if rim else c)

    def rows(self, x, y, lines, colours):
        for j, line in enumerate(lines):
            for i, ch in enumerate(line):
                if ch in colours:
                    self.dot(x + i, y + j, colours[ch])

    def png(self, scale=1):
        rows = [[c for c in row for _ in range(scale)] for row in self.px for _ in range(scale)]
        raw = b"".join(b"\0" + b"".join(bytes(rgb(c)) + b"\xff" if c else b"\0\0\0\0" for c in row) for row in rows)
        def chunk(kind, data):
            return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
        return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", self.w * scale, self.h * scale, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))

    def svg(self, scale=1):
        parts = []
        for y, row in enumerate(self.px):
            x = 0
            while x < self.w:
                c, end = row[x], x
                while end < self.w and row[end] == c:
                    end += 1
                if c:
                    parts.append('<rect x="%d" y="%d" width="%d" height="1" fill="%s"/>' % (x, y, end - x, c))
                x = end
        return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d" shape-rendering="crispEdges">'
                % (self.w, self.h, self.w * scale, self.h * scale) + "".join(parts) + "</svg>\n").encode()


def frame(fill, hi, lo, edge=INK, deep=1):
    """A 9 by 9 frame for border-image (slice 4): outline with the corners cut, a lit edge, a shaded one."""
    a = Art(9, 9)
    a.rect(1, 0, 7, 9, edge); a.rect(0, 1, 9, 7, edge)
    a.rect(1, 1, 7, 7, fill)
    a.rect(1, 1, 7, 1, hi); a.rect(1, 1, 1, 7, hi)
    a.rect(2, 8 - deep, 6, deep, lo); a.rect(7, 2, 1, 6, lo)
    return a


# The console, 28 by 14, seen from the front. o outline, h lit top, b body, s shade, k bezel, g screen, l its light,
# p pad, a the A and B buttons, m start and select, Y the trophy on the screen (D its shade).
GBA = [
    "....oooooooooooooooooooo....",
    "..oohhhhhhhhhhhhhhhhhhhhoo..",
    ".ohhbbbbkkkkkkkkkkkkbbbbbbo.",
    "ohbbbbbbklllgggggggkbbbbbbbo",
    "ohbbbbbbkllgYYYYgggkbbbbbbbo",
    "ohbbpbbbkggYYYYDgggkbbbbaabo",
    "ohbpppbbkgggYYDggggkbbbbaabo",
    "ohbbpbbbkggggYDggggkbbaabbbo",
    "ohbbbbbbkgggYYYDgggkbbaabbbo",
    "ohbbbbbbkggggggggggkbbbbbbbo",
    "osbbmbmbkkkkkkkkkkkkbbbbbbso",
    ".osbbbbbbbbbbbbbbbbbbbbbbso.",
    "..oossssssssssssssssssssoo..",
    "....oooooooooooooooooooo....",
]
GBA_COLOURS = {"o": INK, "h": BODY_HI, "b": BODY, "s": BODY_LO, "k": BEZEL, "g": SCREEN, "l": SCREEN_HI,
               "p": INK, "a": FUCHSIA, "m": BEZEL, "Y": GOLD, "D": GOLD2}


def mark():
    """The mark, 32 by 32: the console on a slab of its bezel; over its link port, three waves going out."""
    assert all(len(r) == len(GBA[0]) for r in GBA), "every row of GBA must be as wide"
    a = Art(32, 32)
    a.rect(2, 0, 28, 32, INK); a.rect(0, 2, 32, 28, INK); a.rect(1, 1, 30, 30, INK)
    a.rect(2, 2, 28, 28, BEZEL2); a.rect(3, 1, 26, 1, BEZEL3); a.rect(1, 3, 1, 26, BEZEL3)
    a.rect(3, 30, 26, 1, BEZEL); a.rect(30, 3, 1, 26, BEZEL)
    a.rect(3, 2, 26, 1, BEZEL3); a.rect(2, 3, 1, 26, BEZEL3)
    for r, c in ((4, PINK), (7, FUCHSIA), (10, ORANGE)):        # the waves: circle arcs over the port, 2 pixels thick
        for j in range(32):
            for i in range(32):
                d, up = math.hypot(i + .5 - 16, j + .5 - 14), math.atan2(16 - (i + .5), 14 - (j + .5))
                if r - 1 <= d < r + .6 and abs(up) < math.radians(48):
                    a.dot(i, j, c)
    a.rows(2, 15, GBA, GBA_COLOURS)
    a.rect(14, 14, 4, 1, INK); a.rect(15, 13, 2, 1, INK)        # the link port on its top edge
    return a


LETTERS = {
    "a": (FUCHSIA, PINK, ["..###..", ".#...#.", "#.....#", "#.....#", "#######", "#.....#", "#.....#"]),
    "b": (GREY, GREY_HI, ["######.", "#.....#", "#.....#", "######.", "#.....#", "#.....#", "######."]),
}


def button(name):
    """The GBA's A or B, 15 by 15: its colour, the light on its dome, its letter pressed into it."""
    colour, light, glyph = LETTERS[name]
    a = Art(15, 15)
    a.oval(7, 7, 7.4, 7.4, colour, INK)
    a.rect(4, 2, 6, 1, light)
    a.rows(4, 4, glyph, {"#": INK})
    return a


def icon_console():
    a = Art(16, 16)
    a.rows(0, 4, ["..oooooooooooo..", ".obbkkkkkkkkbbo.", "obbbkggggggkbbbo", "obpbkggggggkbaao", "opppkggggggkbbbo",
                  "obpbkggggggkaabo", "obbbkkkkkkkkbbbo", ".osssssssssssso.", "..oooooooooooo.."],
           {"o": INK, "b": BODY_HI, "s": BODY, "k": BEZEL, "g": SCREEN, "p": INK, "a": PINK})
    return a


def icon_trophy():
    a = Art(16, 16)
    cup = ["...oooooooooo...", ".ooYYYYYYYYYYoo.", "oYoYWYYYYYYDoYo.", "oYoYWYYYYYYDoYo.", "oYoYWYYYYYYDoYo.", ".ooYWYYYYYYDoo..",
           "...oYYYYYYDo....", "....oYYYYDo.....", ".....oYYDo......", "......oYo.......", "......oYo.......", ".....oYYDo......",
           "...ooooooooo....", "...oDDDDDDDo....", "...ooooooooo....", "................"]
    a.rows(0, 0, cup, {"o": INK, "Y": GOLD, "W": "#fff4c0", "D": GOLD2})
    return a


def icon_cart():
    """A Game Boy Advance cartridge: the grey shell, its label, the notch at the top."""
    a = Art(16, 16)
    a.rows(1, 1, ["ooooooooooooo.", "oGGGGGGGGGGGGo", "oGHHHHHHHHHHGo", "oGHLLLLLLLLHGo", "oGHLPPPPPPLHGo", "oGHLPPPPPPLHGo",
                  "oGHLLLLLLLLHGo", "oGHHHHHHHHHHGo", "oGGGGGGGGGGGGo", "oGGoGoGoGoGGGo", "oGGGGGGGGGGGGo", "oSSSSSSSSSSSSo",
                  "oooooooooooooo"],
           {"o": INK, "G": "#9a98b0", "H": "#b8b6cc", "S": "#6e6c86", "L": PALE, "P": FUCHSIA})
    return a


def icon_save():
    a = Art(16, 16)
    a.box(2, 1, 12, 14, GREY)
    a.rect(4, 2, 8, 4, PALE); a.rect(9, 3, 2, 2, BEZEL)
    a.box(4, 8, 8, 6, SCREEN, INK); a.rect(5, 10, 6, 1, PALE)
    return a


def icon_net():
    a = Art(16, 16)
    waves = ["..aaaaaaaaaa..", ".a..........a.", "a...bbbbbb...a", "...b......b...", "..b...cc...b..", "....c....c....", "......pp......", "......pp......"]
    a.rows(1, 3, waves, {"a": ORANGE, "b": FUCHSIA, "c": PINK, "p": PALE})
    return a


def icon_gear():
    a = Art(16, 16)
    a.rows(0, 0, ["......oooo......", "......oGGo......", "..oo.oGGGGo.oo..", ".oGGoGGGGGGoGGo.", ".oGGGGGGGGGGGGo.", "..oGGGGooGGGGo..",
                  ".oGGGGo..oGGGGo.", "oGGGGo....oGGGGo", "oGGGGo....oGGGGo", ".oGGGGo..oGGGGo.", "..oGGGGooGGGGo..",
                  ".oGGGGGGGGGGGGo.", ".oGGoGGGGGGoGGo.", "..oo.oGGGGo.oo..", "......oGGo......", "......oooo......"],
           {"o": INK, "G": SCREEN})
    return a


def caret():
    a = Art(5, 3)
    a.rows(0, 0, ["#####", ".###.", "..#.."], {"#": PALE})
    return a


def cart_big():
    """The cover a game without one gets: the cartridge, 32 by 32, on the screen's blue."""
    a = Art(32, 32)
    a.rect(0, 0, 32, 32, "#2b3558")
    small = icon_cart()
    for j in range(16):
        for i in range(16):
            if small.px[j][i]:
                a.rect(i * 2, j * 2, 2, 2, small.px[j][i])
    return a


# The flags of the page's languages, 16 by 11 inside an outline (SAROO Link's).
RED, WHITE, YELLOW, GREEN, NAVY, SKY = "#d52b1e", "#f4f4f8", "#ffcc00", "#009b3a", "#012169", "#0d5eaf"


def flag(draw):
    a = Art(18, 13)
    a.rect(0, 0, 18, 13, INK)
    f = Art(16, 11)
    draw(f)
    for j in range(11):
        for i in range(16):
            a.dot(i + 1, j + 1, f.px[j][i])
    return a


def stripes(colours, across=False):
    """Even bands: across=True is vertical ones (left to right), else top to bottom."""
    def draw(f):
        n = len(colours)
        for k, c in enumerate(colours):
            if across:
                x0, x1 = round(16 * k / n), round(16 * (k + 1) / n)
                f.rect(x0, 0, x1 - x0, 11, c)
            else:
                y0, y1 = round(11 * k / n), round(11 * (k + 1) / n)
                f.rect(0, y0, 16, y1 - y0, c)
    return draw


def fill_where(f, test, c):
    for j in range(f.h):
        for i in range(f.w):
            if test(i, j):
                f.dot(i, j, c)


def brazil(f):
    f.rect(0, 0, 16, 11, GREEN)
    fill_where(f, lambda i, j: abs(i - 7.5) / 7 + abs(j - 5) / 4.6 <= 1, YELLOW)
    f.oval(7.5, 5, 2.6, 2.6, NAVY)
    f.rect(6, 5, 4, 1, WHITE)


def britain(f):
    f.rect(0, 0, 16, 11, NAVY)
    on = lambda i, j, w: abs(j - i * 10 / 15) < w or abs(j - (10 - i * 10 / 15)) < w
    fill_where(f, lambda i, j: on(i, j, 1.4), WHITE)
    fill_where(f, lambda i, j: on(i, j, .5), RED)
    f.rect(0, 4, 16, 3, WHITE); f.rect(6, 0, 4, 11, WHITE)
    f.rect(0, 5, 16, 1, RED); f.rect(7, 0, 2, 11, RED)


def spain(f):
    f.rect(0, 0, 16, 11, RED); f.rect(0, 3, 16, 5, YELLOW)


def sweden(f):
    f.rect(0, 0, 16, 11, SKY); f.rect(0, 4, 16, 3, YELLOW); f.rect(4, 0, 3, 11, YELLOW)


def greece(f):
    for j in range(11):
        f.rect(0, j, 16, 1, SKY if j % 2 == 0 else WHITE)
    f.rect(0, 0, 6, 5, SKY); f.rect(0, 2, 6, 1, WHITE); f.rect(2, 0, 1, 5, WHITE)


def japan(f):
    f.rect(0, 0, 16, 11, WHITE); f.oval(7.5, 5, 3.2, 3.2, "#bc002d")


def china(f):
    f.rect(0, 0, 16, 11, "#de2910")
    f.rows(1, 1, ["..#..", "#####", ".###.", "#...#"], {"#": YELLOW})
    for x, y in ((7, 1), (8, 3), (8, 5), (7, 7)):
        f.dot(x, y, YELLOW)


def taiwan(f):
    f.rect(0, 0, 16, 11, "#fe0000"); f.rect(0, 0, 8, 6, "#000095")
    f.rows(1, 0, ["..#..", "#####", ".###.", "#####", "..#.."], {"#": WHITE})
    f.dot(3, 2, "#000095")


FLAGS = {"pt": brazil, "en": britain, "es": spain, "fr": stripes(["#0055a4", WHITE, "#ef4135"], True),
         "de": stripes(["#000000", "#dd0000", YELLOW]), "it": stripes(["#009246", WHITE, "#ce2b37"], True),
         "pl": stripes([WHITE, "#dc143c"]), "ro": stripes(["#002b7f", "#fcd116", "#ce1126"], True), "sv": sweden,
         "el": greece, "ru": stripes([WHITE, "#0039a6", "#d52b1e"]), "ja": japan, "zh": china, "zh-Hant": taiwan}


SPRITES = {"logo": mark, "a": lambda: button("a"), "b": lambda: button("b"), "caret": caret, "nocover": cart_big,
           "home": icon_console, "trophy": icon_trophy, "cart": icon_cart, "save": icon_save, "net": icon_net, "system": icon_gear,
           **{"flag-" + code: (lambda d=d: flag(d)) for code, d in FLAGS.items()},
           # frames, for border-image: the bezel round the screen, the A key (and pressed), the B key, a tab, the
           # picked tab, the screen, a field
           "plastic": lambda: frame(BEZEL, BEZEL3, INK), "key": lambda: frame(FUCHSIA, PINK, "#8a2458", deep=2),
           "key-down": lambda: frame("#8a2458", "#6a1a44", FUCHSIA), "key-b": lambda: frame(GREY, GREY_HI, GREY_LO, deep=2),
           "key-x": lambda: frame("#7a2a3a", "#a8475a", "#4e1a26", deep=2),
           "tab": lambda: frame("#5b4fb4", BODY_HI, BODY_LO, deep=2), "tab-on": lambda: frame(FUCHSIA, "#8a2458", PINK),
           "screen": lambda: frame("#2b3558", INK, "#34406a"), "field": lambda: frame(INK, "#000000", BEZEL3)}


def sprites_css():
    return "/*<sprites>*/:root{" + "".join("--px-%s:url(data:image/png;base64,%s);" % (name, base64.b64encode(draw().png()).decode())
                                             for name, draw in SPRITES.items()) + "}/*</sprites>*/"


def docs_css():
    """The site's sprites: the mark, the caret and the flags, for its language key (docs/kit.css)."""
    keep = ["logo", "caret", "a", "b"] + ["flag-" + c for c in FLAGS]
    return ("/* drawn by tools/pixel_art.py */\n:root{" + "".join("--px-%s:url(data:image/png;base64,%s);" % (n, base64.b64encode(SPRITES[n]().png()).decode())
                                                              for n in keep) + "}\n").encode()


def outputs():
    m = mark()
    return {"docs/sprites.css": docs_css(),"brand/logo-mark.png": m.png(16), "brand/logo-mark.svg": m.svg(8), "docs/icon.png": m.png(2),
            "docs/brand/logo-mark.svg": m.svg(8), "docs/brand/logo-mark.png": m.png(16)}


if __name__ == "__main__":
    check = "--check" in sys.argv
    page = open(PAGE, encoding="utf-8").read()
    new = re.sub(r"/\*<sprites>\*/.*?/\*</sprites>\*/", lambda _: sprites_css(), page, count=1, flags=re.S)
    assert "/*<sprites>*/" in new, "firmware/web/index.html needs a /*<sprites>*//*</sprites>*/ block"
    files = {os.path.join(ROOT, p): d for p, d in outputs().items()}
    if check:
        stale = [p for p, d in files.items() if not os.path.exists(p) or open(p, "rb").read() != d] + ([PAGE] if new != page else [])
        sys.exit("not what tools/pixel_art.py draws: " + ", ".join(stale) if stale else 0)
    open(PAGE, "w", encoding="utf-8").write(new)
    for path, data in files.items():
        os.makedirs(os.path.dirname(path), exist_ok=True)
        open(path, "wb").write(data)
    print(len(SPRITES), "sprites,", len(sprites_css()), "bytes of CSS")
