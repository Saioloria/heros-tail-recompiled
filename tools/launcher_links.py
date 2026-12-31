"""Make the pictures that lead to Discord and GitHub, in the launcher and in the title's menu: python tools/launcher_links.py

Draws the symbols in third_party/simple-icons/, which are their owners' own unchanged, in white on a disc of Discord's blue and of
GitHub's black into assets/launcher/. Neither allows other shapes or colours (https://discord.com/branding,
https://brand.github.com), so what makes Discord's fit the launcher is only the ring that ui_discord() lays around it. Needs
nothing but Python. Only for changing the pictures; the build reads the files.
"""

import math
import re
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SIDE, FINE = 192, 6                  # pixels, samples a pixel each way
WHITE = (255, 255, 255)
# How wide the symbol is on its disc, and the colour of that
PICTURES = {"discord": (.62, (0x58, 0x65, 0xF2)), "github": (.86, (0x24, 0x29, 0x2F))}
TOKEN = re.compile(r"[A-Za-z]|[-+]?(?:\d+\.\d*|\.\d+|\d+)")
COUNT = {"m": 2, "l": 2, "h": 1, "v": 1, "c": 6, "s": 4, "a": 7, "z": 0}


def arc(x0, y0, radius, large, sweep, x1, y1):
    """Points of a circle's arc, as SVG describes one."""
    dx, dy = x1 - x0, y1 - y0
    apart = math.hypot(dx, dy)
    if not apart:
        return []
    radius = max(radius, apart / 2)
    off = math.sqrt(max(radius ** 2 - (apart / 2) ** 2, 0)) * (1 if large != sweep else -1)
    cx, cy = (x0 + x1) / 2 - off * dy / apart, (y0 + y1) / 2 + off * dx / apart
    start, end = math.atan2(y0 - cy, x0 - cx), math.atan2(y1 - cy, x1 - cx)
    turn = (end - start) % (2 * math.pi) if sweep else -((start - end) % (2 * math.pi))
    steps = max(2, int(abs(turn) * 12))
    return [(cx + radius * math.cos(start + turn * i / steps), cy + radius * math.sin(start + turn * i / steps)) for i in range(1, steps + 1)]


def curve(p, q, r, s):
    points = []
    for i in range(1, 17):
        t = i / 16
        a, b, c, d = (1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3
        points.append((a * p[0] + b * q[0] + c * r[0] + d * s[0], a * p[1] + b * q[1] + c * r[1] + d * s[1]))
    return points


def flags_apart(path):
    """The two flags of an arc can stand without a gap before the next number."""
    number = r"[-+]?(?:\d+\.\d*|\.\d+|\d+)"
    one = rf"({number})[\s,]*({number})[\s,]*({number})[\s,]+([01])[\s,]*([01])[\s,]*({number})[\s,]*({number})"
    return re.sub(r"([aA])([^A-Za-z]*)", lambda m: m[1] + re.sub(one, r"\1 \2 \3 \4 \5 \6 \7 ", m[2]), path)


def outlines(path):
    tokens, at, found, line = TOKEN.findall(flags_apart(path)), 0, [], []
    x = y = 0.0
    letter, handle = "", None
    while at < len(tokens):
        if tokens[at].isalpha():
            letter, at = tokens[at], at + 1
        kind, near = letter.lower(), letter.islower()
        n = [float(t) for t in tokens[at:at + COUNT[kind]]]
        at += COUNT[kind]
        ox, oy = (x, y) if near else (0.0, 0.0)
        before, handle = handle, None
        if kind == "z":
            x, y = line[0]
            found.append(line)
            line = [(x, y)]
        elif kind == "m":
            x, y = ox + n[0], oy + n[1]
            if len(line) > 1:
                found.append(line)
            line, letter = [(x, y)], "l" if near else "L"
        elif kind in "lhv":
            x, y = (ox + n[0], oy + n[1]) if kind == "l" else (ox + n[0], y) if kind == "h" else (x, oy + n[0])
            line.append((x, y))
        elif kind == "a":
            end = ox + n[5], oy + n[6]
            line += arc(x, y, n[0], n[3] != 0, n[4] != 0, *end)
            x, y = end
        else:
            first = (ox + n[0], oy + n[1]) if kind == "c" else (2 * x - before[0], 2 * y - before[1]) if before else (x, y)
            rest = [(ox + n[i], oy + n[i + 1]) for i in range(len(n) - 4, len(n), 2)]
            line += curve((x, y), first, *rest)
            handle, (x, y) = rest
    # The last line can stand without a z.
    return [*found, line] if len(line) > 1 else found


def covered(lines, side):
    """How much of each pixel lies inside, 0 to 1. A hole is where a second line goes round."""
    rows = [[0] * side for _ in range(side)]
    for sample in range(side * FINE):
        y = (sample + .5) / FINE
        cuts = sorted(a[0] + (y - a[1]) / (b[1] - a[1]) * (b[0] - a[0])
                      for line in lines for a, b in zip(line, line[1:] + line[:1]) if (a[1] <= y) != (b[1] <= y))
        row = rows[sample // FINE]
        for left, right in zip(cuts[::2], cuts[1::2]):
            for i in range(max(0, math.ceil(left * FINE - .5)), min(side * FINE, math.ceil(right * FINE - .5))):
                row[i // FINE] += 1
    return [[value / FINE ** 2 for value in row] for row in rows]


def disc():
    return [[(SIDE / 2 * (1 + math.cos(i * math.pi / 60)), SIDE / 2 * (1 + math.sin(i * math.pi / 60))) for i in range(120)]]


def write_png(path, rows):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    data = b"".join(b"\0" + bytes(value for pixel in row for value in pixel) for row in rows)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", len(rows[0]), len(rows), 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(data, 9)) + chunk(b"IEND", b""))


def draw(name, wide, colour):
    symbol = (ROOT / "third_party" / "simple-icons" / f"{name}.svg").read_text(encoding="utf-8")
    lines = outlines(re.search(r'<path d="([^"]+)"', symbol)[1])
    xs, ys = [x for line in lines for x, _ in line], [y for line in lines for _, y in line]
    scale = SIDE * wide / (max(xs) - min(xs))
    middle = (max(xs) + min(xs)) / 2, (max(ys) + min(ys)) / 2
    placed = [[(SIDE / 2 + (x - middle[0]) * scale, SIDE / 2 + (y - middle[1]) * scale) for x, y in line] for line in lines]
    symbol, ground = covered(placed, SIDE), covered(disc(), SIDE)
    write_png(ROOT / "assets" / "launcher" / f"{name}.png", [[(*(round(b + (w - b) * inside) for b, w in zip(colour, WHITE)), round(255 * solid)) for inside, solid in zip(*both)]
                    for both in zip(symbol, ground)])


def main():
    for name, (wide, colour) in PICTURES.items():
        draw(name, wide, colour)


if __name__ == "__main__":
    main()
