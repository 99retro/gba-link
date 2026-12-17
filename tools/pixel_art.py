#!/usr/bin/env python3
"""GBA Link's pixel art, drawn from the grids below: the logo mark (a Game Boy Advance seen from the front, its
link port sending Wi-Fi waves up), in light and dark, as SVG and PNG, and the favicon.

    python3 tools/pixel_art.py           write brand/, docs/icon.png and firmware/web/mark.svg
    python3 tools/pixel_art.py --check   fail if any of them is not what this script draws
"""
import io
import os
import sys
import zlib
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# The console: 32 x 17. b body, d bezel, s screen, l screen light, p pad, a/c the two buttons, k link port,
# w the waves. The waves sit above the link port, on the console's top edge, where the cable goes in.
MARK = [
    "..........wwwwwwwwwwww..........",
    ".........w............w.........",
    "............wwwwwwww............",
    "...........w........w...........",
    "...............kk...............",
    "....bbbbbbbbbbbkkbbbbbbbbbbbb...",
    "..bbbbbbbbbbbbbbbbbbbbbbbbbbbbb.",
    ".bbbbbbbbddddddddddddddbbbbbbbbb",
    "bbbbbbbbbdllssssssssssdbbbbbbbbb",
    "bbbbpbbbbdlsssssssssssdbbbbbbccb",
    "bbbpppbbbdssssssssssssdbbbbbbccb",
    "bbbbpbbbbdssssssssssssdbbbaabbbb",
    "bbbbbbbbbdssssssssssssdbbbaabbbb",
    ".bbbbbbbbddddddddddddddbbbbbbbbb",
    "..bbbbbbbbbbbbbbbbbbbbbbbbbbbbb.",
    "....bbbbbbbbbbbbbbbbbbbbbbbbb...",
    "................................",
]

PALETTES = {
    # The AGB's indigo, its purple-grey buttons, a dark bezel; the waves in the launch fuchsia.
    "light": {"b": "#4b3f9e", "d": "#22203a", "s": "#3c4a78", "l": "#8fb8de", "p": "#22203a", "a": "#c43a7c", "c": "#c43a7c", "k": "#22203a", "w": "#c43a7c"},
    "dark": {"b": "#7d70d8", "d": "#14121f", "s": "#2b3558", "l": "#a9d2f2", "p": "#14121f", "a": "#ff5fa8", "c": "#ff5fa8", "k": "#14121f", "w": "#ff5fa8"},
}


def svg(grid, palette, scale=1):
    w, h = len(grid[0]), len(grid)
    parts = []
    for y, row in enumerate(grid):
        x = 0
        while x < w:
            c = row[x]
            if c == ".":
                x += 1
                continue
            end = x
            while end < w and row[end] == c:
                end += 1
            parts.append(f'<rect x="{x}" y="{y}" width="{end - x}" height="1" fill="{palette[c]}"/>')
            x = end
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w * scale}" height="{h * scale}" '
            f'shape-rendering="crispEdges">' + "".join(parts) + "</svg>\n")


def png(grid, palette, scale, pad=0):
    w, h = len(grid[0]) * scale + 2 * pad, len(grid) * scale + 2 * pad
    rgba = lambda c: bytes(int(c[i:i + 2], 16) for i in (1, 3, 5)) + b"\xff"
    rows = []
    for y in range(h):
        gy = (y - pad) // scale
        line = bytearray(b"\x00")
        for x in range(w):
            gx = (x - pad) // scale
            inside = 0 <= gy < len(grid) and 0 <= gx < len(grid[0]) and y >= pad and x >= pad
            c = grid[gy][gx] if inside else "."
            line += rgba(palette[c]) if c != "." else b"\x00\x00\x00\x00"
        rows.append(bytes(line))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


def outputs():
    assert all(len(r) == len(MARK[0]) for r in MARK), "every row of MARK must be as wide"
    light, dark = PALETTES["light"], PALETTES["dark"]
    return {
        "brand/logo-mark.svg": svg(MARK, light, 8).encode(),
        "brand/logo-mark-dark.svg": svg(MARK, dark, 8).encode(),
        "brand/logo-mark.png": png(MARK, light, 16, 16),
        "brand/logo-mark-dark.png": png(MARK, dark, 16, 16),
        "docs/icon.png": png(MARK, light, 2, 0),
        "docs/brand/logo-mark.svg": svg(MARK, light, 8).encode(),
        "docs/brand/logo-mark-dark.svg": svg(MARK, dark, 8).encode(),
        "firmware/web/mark.svg": svg(MARK, light).encode(),
    }


if __name__ == "__main__":
    check = "--check" in sys.argv
    bad = []
    for path, data in outputs().items():
        full = os.path.join(ROOT, path)
        if check:
            if not os.path.exists(full) or open(full, "rb").read() != data:
                bad.append(path)
            continue
        os.makedirs(os.path.dirname(full), exist_ok=True)
        open(full, "wb").write(data)
    if bad:
        sys.exit("not what tools/pixel_art.py draws: " + ", ".join(bad))
    print("pixel art " + ("checked" if check else "written"))
