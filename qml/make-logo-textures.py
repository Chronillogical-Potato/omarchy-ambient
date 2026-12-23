#!/usr/bin/env python3
"""Rebuilds the Omarchy.Ambient logo data from logo.svg and icon.txt's grid.

Writes, into qml/modules/Omarchy/Ambient:
  icon-mask.png, wordmark-mask.png  R: the mark, G: a tight glow, B: a wide one
  icon-sdf.png, wordmark-sdf.png    distance to the mark's outline in cells, as
                                    0.5 + d / 8; below 0.5 is inside
  cells.png                         one lit cell per pixel, R: column, G: row,
                                    B: 255; texel row 0 is the icon, 1 the wordmark
and prints the wordmark's rows for logo.js.
"""
import re
import struct
import sys
import zlib
from pathlib import Path

OUT = Path(__file__).parent / "modules/Omarchy/Ambient"


def icon():
    text = (OUT / "logo.js").read_text()
    return re.findall(r'"([#.]{15})"', text)[:15]


def wordmark(svg):
    """logo.svg's paths, sampled at the centre of every 15 px module."""
    subpaths = []
    for d in re.findall(r' d="([^"]+)"', svg):
        shapes, points, x, y, start = [], [], 0.0, 0.0, (0.0, 0.0)
        for cmd, args in re.findall(r"([mlhvzMLHVZ])([^mlhvzMLHVZ]*)", d):
            n = [float(v) for v in re.findall(r"-?\d*\.?\d+", args)]
            if cmd in "zZ":
                shapes.append(points)
                points = []
                x, y = start
            elif cmd == "h":
                for v in n:
                    x += v
                    points.append((x, y))
            elif cmd == "v":
                for v in n:
                    y += v
                    points.append((x, y))
            elif cmd == "H":
                x = n[-1]
                points.append((x, y))
            elif cmd == "V":
                y = n[-1]
                points.append((x, y))
            else:
                for i in range(0, len(n), 2):
                    if cmd in "ml":
                        x, y = x + n[i], y + n[i + 1]
                    else:
                        x, y = n[i], n[i + 1]
                    if cmd in "mM" and i == 0:
                        start = (x, y)
                    points.append((x, y))
        if points:
            shapes.append(points)
        subpaths.append(shapes)

    def inside(px, py):
        for shapes in subpaths:
            odd = False
            for s in shapes:
                for (ax, ay), (bx, by) in zip(s, s[1:] + s[:1]):
                    if (ay > py) != (by > py) and px < ax + (py - ay) / (by - ay) * (bx - ax):
                        odd = not odd
            if odd:
                return True
        return False

    return ["".join("#" if inside(c * 15 + 7.5, r * 15 + 7.5) else "." for c in range(81)) for r in range(19)]


def png(path, w, h, rgb):
    raw = b"".join(b"\0" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def blur(src, w, h, r):
    """Three box passes, close enough to a Gaussian."""
    for _ in range(3):
        for horizontal in (True, False):
            dst = [0.0] * (w * h)
            outer, inner, step, line = (h, w, 1, w) if horizontal else (w, h, w, 1)
            for o in range(outer):
                base, total = o * line, 0.0
                for i in range(-r, inner):
                    if i + r < inner:
                        total += src[base + (i + r) * step]
                    if i - r - 1 >= 0:
                        total -= src[base + (i - r - 1) * step]
                    if i >= 0:
                        dst[base + i * step] = total / (2 * r + 1)
            src = dst
    return src


def mask(path, rows, scale, pad):
    """`pad` empty cells around the mark leave the wide glow room to fade."""
    w, h = (len(rows[0]) + 2 * pad) * scale, (len(rows) + 2 * pad) * scale
    sharp = [0.0] * (w * h)
    for y, row in enumerate(rows):
        for x, c in enumerate(row):
            if c == "#":
                for j in range(scale):
                    at = ((y + pad) * scale + j) * w + (x + pad) * scale
                    sharp[at:at + scale] = [1.0] * scale
    near, wide = blur(sharp, w, h, max(1, scale // 3)), blur(sharp, w, h, int(scale * 1.6))
    top = max(wide)
    out = bytearray()
    for a, b, c in zip(sharp, near, wide):
        out += bytes((round(a * 255), round(b * 255), round(c / top * 255)))
    png(path, w, h, bytes(out))


def sdf(path, rows, scale, pad, reach=4):
    """The same frame as mask(), holding how far the outline is."""
    w, h = len(rows[0]) + 2 * pad, len(rows) + 2 * pad
    lit = lambda x, y: 0 <= y - pad < len(rows) and 0 <= x - pad < len(rows[0]) and rows[y - pad][x - pad] == "#"
    grid = [[lit(x, y) for x in range(w)] for y in range(h)]
    out = bytearray()
    for j in range(h * scale):
        for i in range(w * scale):
            x, y = (i + 0.5) / scale, (j + 0.5) / scale
            cx, cy = int(x), int(y)
            here, best = grid[cy][cx], reach
            for ny in range(cy - reach, cy + reach + 1):
                for nx in range(cx - reach, cx + reach + 1):
                    if (0 <= ny < h and 0 <= nx < w and grid[ny][nx]) != here:
                        dx, dy = max(nx - x, 0, x - nx - 1), max(ny - y, 0, y - ny - 1)
                        best = min(best, (dx * dx + dy * dy) ** 0.5)
            out += bytes([max(0, min(255, round((0.5 + (-best if here else best) / (2 * reach)) * 255)))]) * 3
    png(path, w * scale, h * scale, bytes(out))


def main():
    svg = Path(sys.argv[1] if len(sys.argv) > 1 else "/usr/share/omarchy/logo.svg").read_text()
    marks = [icon(), wordmark(svg)]
    mask(OUT / "icon-mask.png", marks[0], 12, 5)
    mask(OUT / "wordmark-mask.png", marks[1], 8, 5)
    sdf(OUT / "icon-sdf.png", marks[0], 12, 5)
    sdf(OUT / "wordmark-sdf.png", marks[1], 8, 5)
    cells = [[(x, y) for y, r in enumerate(m) for x, c in enumerate(r) if c == "#"] for m in marks]
    width = max(map(len, cells))
    data = bytearray()
    # Quick 3D stores images bottom row first, so the icon goes last.
    for row in reversed(cells):
        for i in range(width):
            x, y = row[i % len(row)]
            data += bytes((x, y, 255 if i < len(row) else 0))
    png(OUT / "cells.png", width, 2, bytes(data))
    print(f"// {len(cells[0])} icon cells, {len(cells[1])} wordmark cells", file=sys.stderr)
    print("var WORDMARK = [\n" + ",\n".join(f'    "{r}"' for r in marks[1]) + "\n];")


main()
