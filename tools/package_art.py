"""Make the pictures of the Windows installer and the Mac disk image: python tools/package_art.py

    python tools/package_art.py                    all of them, with the program in build/release
    python tools/package_art.py disk --preset DIR  only the disk image's, with the one in build/DIR

The launcher shows its valley for them, hidden (docs/launcher/testing.md); boxes, letters and parts are drawn as
runtime/launcher/ui.c does. Into assets/package/:

    installer-start.png, installer-end.png    the first page and the last one, withered and awake
    installer-page.png                        behind the pages between them
    installer-wake-01.png and so on           how far the valley is awake as the installation goes on
    disk-image.jpg, disk-image@2x.jpg         the way through the gate

Needs Pillow and numpy; only for changing the pictures, the packages read the files.
"""

import argparse
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
ASSETS, OUT, PLACES = ROOT / "assets" / "launcher", ROOT / "assets" / "package", ROOT / "runtime" / "launcher" / "kit_places.h"
FONT = ROOT / "third_party" / "fonts" / "menu.ttf"
# Drawn larger and scaled down at the end, for smooth edges.
OVER = 2
EDGES = {"white": (1, .97, .92), "violet": (.80, .50, 1), "green": (.50, 1, .26)}
WHITE, GOLD, BURNT = (255, 255, 255), (255, 204, 77), (41, 14, 8)
# How far the life has come from the gate in each picture, up to SCENE_AWAKE in runtime/launcher/scene.h.
WAKING = (.8, 1.8, 2.8, 3.8, 5, 6.3, 7.7, 9.2, 10.8, 12.4, 14, 16, 18.5, 21.5, 26)
AWAKE = 40
# What of the stage of 1920x1080 is to be seen: left, top, width and height, and how many pixels that is at 100 %. The
# first is the size of Inno Setup's window, with its row of buttons at the bottom.
INSTALLER, DISK = ((430, 0, 1490, 1080), (596, 432)), ((430, 40, 1490, 972.6), (720, 470))
GATE = (1275, 492)


def speck(x, seed):
    """From 0 to 1, the same as in ui.c."""
    h = (x * 374761393 + seed * 2246822519 + 668265263) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535


def crooked(x, y, w, h, seed):
    """The outline of a box and which way is out at each point."""
    corners, points = [(x, y), (x + w, y), (x + w, y + h), (x, y + h), (x, y)], []
    for side in range(4):
        (ax, ay), (bx, by) = corners[side], corners[side + 1]
        length = abs(bx - ax) + abs(by - ay)
        dx, dy, parts = (bx - ax) / length, (by - ay) / length, max(2, min(39, int(length / 54)))
        for i in range(parts):
            number = 64 * side + i
            along = (i + (.6 * (speck(number, seed) - .5) if i else 0)) / parts * length
            off = 9.5 * (speck(number, seed + 1) - .5) if i else 4 + 5 * speck(number, seed + 2)
            back = 0 if i else 4 + 5 * speck(number, seed + 3)
            points.append((ax + dx * (along - back) + dy * off, ay + dy * (along - back) - dx * off))
    points = np.array(points)
    way = np.roll(points, -1, 0) - np.roll(points, 1, 0)
    way /= np.hypot(*way.T)[:, None]
    return points, np.stack([way[:, 1], -way[:, 0]], 1)


class Stage:
    """A part of the launcher's stage as a picture; everything is placed in the stage's pixels."""

    def __init__(self, view, scale, valley):
        (self.left, self.top, width, height), size = view
        self.size = tuple(round(v * scale) for v in size)
        self.k = self.size[0] * OVER / width
        whole = valley.width / 1920
        part = valley.crop(tuple(round(v * whole) for v in (self.left, self.top, self.left + width, self.top + height)))
        self.image = part.convert("RGBA").resize(tuple(v * OVER for v in self.size), Image.LANCZOS)

    def at(self, x, y):
        return (x - self.left) * self.k, (y - self.top) * self.k

    def fill(self, points, colour, alpha=1.0, soft=0.0):
        mask = Image.new("L", self.image.size)
        ImageDraw.Draw(mask).polygon([self.at(*point) for point in points], fill=round(255 * alpha))
        self.lay(colour, mask.filter(ImageFilter.GaussianBlur(soft * self.k)) if soft else mask)

    def lay(self, colour, mask):
        layer = Image.new("RGBA", self.image.size, (*(round(255 * c) for c in colour), 0))
        layer.putalpha(mask)
        self.image.alpha_composite(layer)

    def box(self, x, y, w, h, edge, seed):
        points, out = crooked(x, y, w, h, seed * 7919)
        thick = np.array([.62 + .80 * speck(i, seed + 9) for i in range(len(points))])[:, None]
        self.fill([(x + 6, y + 12), (x + w - 6, y + 12), (x + w - 6, y + h + 12), (x + 6, y + h + 12)], (0, 0, 0), .55, 20)
        self.fill(points + out * 9 * thick, (.03, .005, .05), .85)
        self.fill(points + out * 4.4 * thick, EDGES[edge])
        self.fill(points - out * 4.6 * thick, (.03, .005, .05))
        # The leather comes from another place for each box.
        wide = max(1280, w + 60)
        high, leather = wide * .75, Image.open(ASSETS / "panel.jpg").convert("RGB")
        u, v = (.02 + (.96 - part / whole) * speck(n, seed) for part, whole, n in ((w, wide, 1), (h, high, 2)))
        pixel = leather.width / wide
        leather = leather.crop(tuple(round(n) for n in (u * leather.width, v * leather.height, u * leather.width + w * pixel, v * leather.height + h * pixel)))
        mask = Image.new("L", self.image.size)
        ImageDraw.Draw(mask).polygon([self.at(*point) for point in points - out * 8.5 * thick], fill=255)
        light = np.asarray(mask.filter(ImageFilter.GaussianBlur(17 * self.k))).astype("float32") / 255
        layer = Image.new("RGB", self.image.size)
        layer.paste(leather.resize((round(w * self.k), round(h * self.k)), Image.LANCZOS), tuple(round(n) for n in self.at(x, y)))
        layer = np.asarray(layer).astype("float32") * (.38 + .62 * np.clip((light - .5) * 2, 0, 1))[..., None]
        self.image.paste(Image.fromarray(layer.astype("uint8")), (0, 0), mask)

    def part(self, name, x, y, size=1.0, turn=0.0, wide=None, light=1.0):
        """A part of kit.jpg, or the logo, around x, y, its middle stretched to `wide`."""
        sheet = LOGO if name == "LOGO" else KIT
        left, top, w, h = (0, 0, *LOGO_SIZE) if name == "LOGO" else PARTS[name]
        grain = LOGO.width / w if name == "LOGO" else KIT.width / 1500
        piece = sheet.crop(tuple(round(v * grain) for v in (left, top, left + w, top + h)))
        if light != 1:
            solid = piece.getchannel("A")
            piece = piece.convert("RGB").point(lambda v: 255 * (v / 255) ** (1 / light))
            piece.putalpha(solid)
        k = self.k * size
        if wide:
            end = round(min(h * .62, w / 2 - 1) * grain)
            whole, tall = round(wide * self.k), round(h * k)
            ends, grown = round(end / grain * k), Image.new("RGBA", (whole, tall))
            for cut, place, room in (((0, end), 0, ends), ((end, piece.width - end), ends, whole - 2 * ends), ((piece.width - end, piece.width), whole - ends, ends)):
                grown.paste(piece.crop((cut[0], 0, cut[1], piece.height)).resize((room, tall), Image.LANCZOS), (place, 0))
            piece = grown
        else:
            piece = piece.resize((round(w * k), round(h * k)), Image.LANCZOS)
        if turn:
            piece = piece.rotate(-turn, Image.BICUBIC, expand=True)
        cx, cy = self.at(x, y)
        layer = Image.new("RGBA", self.image.size)
        layer.paste(piece, (round(cx - piece.width / 2), round(cy - piece.height / 2)))
        self.image.alpha_composite(layer)

    def text(self, x, y, text, size, colour=WHITE, anchor="mm", between=1.25, edge=True):
        """Letters with their dark edge, `size` and all else in the stage's pixels."""
        font, (px, py), draw = ImageFont.truetype(str(FONT), round(size * self.k)), self.at(x, y), ImageDraw.Draw(self.image)
        lines = text.split("\n")
        for i, line in enumerate(lines):
            row = py + (i - (len(lines) - 1) / 2) * size * between * self.k
            if edge:
                draw.text((px, row + 2.4 * self.k), line, (0, 0, 0), font, anchor, stroke_width=round(size * .085 * self.k), stroke_fill=(0, 0, 0))
                draw.text((px, row), line, colour, font, anchor, stroke_width=round(size * .085 * self.k), stroke_fill=(20, 5, 31))
            else:
                draw.text((px, row), line, colour, font, anchor)

    def spot(self, x, y, reach, colour, strength):
        """A soft glow, or a soft shadow."""
        (cx, cy), r = self.at(x, y), reach * self.k
        ys, xs = np.mgrid[:round(2 * r), :round(2 * r)] + .5
        light = np.clip(1 - np.hypot(xs - r, ys - r) / r, 0, 1) ** 1.6 * strength
        mask = Image.new("L", self.image.size)
        mask.paste(Image.fromarray((255 * light).astype("uint8")), (round(cx - r), round(cy - r)))
        self.lay(colour, mask)

    def pull(self, control):
        """What is drawn into the gate: a trail of light that gets wider and brighter, with gems in it."""
        points = np.array([control[0], *control, control[-1]], "float64")
        way = np.array([.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t ** 2 + (3 * b - a - 3 * c + d) * t ** 3)
                        for a, b, c, d in zip(points, points[1:], points[2:], points[3:]) for t in np.linspace(0, 1, 24, endpoint=False)])
        run = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(way, axis=0).T))])
        way = np.stack([np.interp(np.linspace(0, run[-1], 120), run, way[:, i]) for i in (0, 1)], 1)
        ahead = np.gradient(way, axis=0)
        ahead /= np.hypot(*ahead.T)[:, None]
        side, far = np.stack([-ahead[:, 1], ahead[:, 0]], 1), np.linspace(0, 1, len(way))
        for wide, soft, colour, strength in ((30, 13, (.16, .02, .26), .80), (20, 9, (.80, .34, 1), .95), (8.5, 3, (1, .80, 1), 1), (3.4, 1, (1, 1, 1), 1)):
            half = (wide * (.12 + .88 * far ** .8))[:, None] * side
            layer = Image.new("L", self.image.size)
            draw = ImageDraw.Draw(layer)
            edge = [(self.at(*a), self.at(*b)) for a, b in zip(way + half, way - half)]
            for i, ((a, b), (c, d)) in enumerate(zip(edge, edge[1:])):
                draw.polygon([a, b, d, c], fill=round(255 * strength * min(1, .10 + 1.5 * far[i])))
            self.lay(colour, layer.filter(ImageFilter.GaussianBlur(soft * self.k)))
        for i, t in enumerate((.17, .40, .63, .86)):
            n = round(t * (len(way) - 1))
            (x, y), size = way[n], .52 + .52 * t
            self.spot(x, y, 78 * size, (.12, .01, .20), .75)
            self.spot(x, y, 66 * size, (.95, .55, 1), .80)
            # A gem points down by itself; here its tip is behind it.
            self.part(f"GEM_{i * 5 % 12}", x, y, size, np.degrees(np.arctan2(ahead[n][1], ahead[n][0])) + 90)

    def save(self, name, scale=1.0, dots=False):
        """Inno Setup takes no JPEG, but 256 colours are enough, at a quarter of the size; `dots` hide the steps in a sky."""
        picture = self.image.convert("RGB").resize(tuple(round(v * scale) for v in self.size), Image.LANCZOS)
        if name.endswith(".jpg"):
            picture.save(OUT / name, quality=90, subsampling=0, optimize=True)
            return
        colours = picture.quantize(256, Image.Quantize.MEDIANCUT, kmeans=2)
        (picture.quantize(palette=colours, dither=Image.Dither.FLOYDSTEINBERG) if dots else colours).save(OUT / name, optimize=True)


def cut_out(name):
    picture = Image.open(ASSETS / f"{name}.jpg").convert("RGBA")
    picture.putalpha(Image.open(ASSETS / f"{name}.png").convert("L"))
    return picture


def kit():
    """The parts of the menus and where each is."""
    text = PLACES.read_text(encoding="ascii")
    names = re.findall(r"^    KIT_(\w+),$", text, re.M)
    places = [tuple(float(n) for n in row.split(",")) for row in re.findall(r"^    \{ ([\d., ]+) \}", text, re.M)]
    return cut_out("kit"), dict(zip(names, places))


def valleys(preset, stages):
    """The launcher's valley at each stage: how far it is awake, and whether a page hangs in front."""
    program = ROOT / "build" / preset / "bin" / ("heros-tail-recompiled" + (".exe" if sys.platform == "win32" else ""))
    if not program.is_file():
        raise SystemExit(f"Not built: {program}. Run tools/build.py --program first.")
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        steps = [f"valley {front} {dark}\nwait 40\nshot {folder / f'{i}.bmp'}\nwait 40\n" for i, (front, dark) in enumerate(stages)]
        (folder / "script.txt").write_text("wait 200\n" + "".join(steps) + "quit\n", encoding="utf-8")
        subprocess.run([program, "--home", folder, "--user-dir", folder / "user"], check=True, timeout=120, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       env={**os.environ, "HT_HIDE_WINDOW": "1", "HT_LAUNCHER_SCRIPT": str(folder / "script.txt")})
        return [Image.open(folder / f"{i}.bmp").convert("RGB") for i in range(len(stages))]


def installer(preset):
    """packaging/windows/installer.iss writes the words into the boxes, in two languages."""
    start, page, end, *waking = valleys(preset, [(0, 0), (0, 1), (AWAKE, 0), *((front, 0) for front in WAKING)])
    for valley, name in ((start, "start"), (end, "end")):
        stage = Stage(INSTALLER, 2, valley)
        stage.box(478, 372, 610, 562, "white", 3)
        stage.part("LOGO", 786, 196, .62)
        stage.save(f"installer-{name}.png", dots=True)
    stage = Stage(INSTALLER, 2, page)
    stage.box(478, 118, 1394, 774, "violet", 11)
    stage.save("installer-page.png")
    for old in OUT.glob("installer-wake-*.png"):
        old.unlink()
    for i, valley in enumerate(waking):
        stage = Stage(INSTALLER, 1.5, valley)
        stage.box(GATE[0] - 260, 818, 520, 84, "green", 41)
        stage.save(f"installer-wake-{i + 1:02}.png")


def disk_image(preset):
    """tools/package.py puts the app at (170, 224) and the Applications folder at (408, 214) of the picture."""
    stage = Stage(DISK, 2, valleys(preset, [(AWAKE, 0)])[0])
    # It stands in front of the signpost, which says something in the launcher only. Nothing is to be read further down:
    # Finder lays its path and its status bar over the last 60 pixels when the player has them on.
    stage.box(536, 316, 492, 548, "white", 3)
    stage.part("LOGO", 782, 180, .53)
    # Finder writes the names below the icons, always in black.
    stage.part("BUTTON", 782, 658, .92, wide=416, light=1.45)
    stage.part("BUTTON", GATE[0], 637, .72, wide=276, light=1.45)
    stage.pull([(884, 560), (930, 470), (1000, 408), (1080, 400), (1150, 440), (1178, 486)])
    stage.text(782, 744, "Will not open the first time?", 26, GOLD)
    stage.text(782, 798, "System Settings, Privacy &\nSecurity, Open Anyway", 25, between=1.42)
    stage.save("disk-image@2x.jpg")
    stage.save("disk-image.jpg", scale=.5)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("what", nargs="*", choices=["installer", "disk", []], help="installer or disk")
    parser.add_argument("--preset", default="release")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    KIT, PARTS = kit()
    LOGO, LOGO_SIZE = cut_out("logo"), (860, 570)
    for name, make in (("installer", installer), ("disk", disk_image)):
        if not args.what or name in args.what:
            make(args.preset)
    print(f"{sum(path.stat().st_size for path in OUT.iterdir()) / 1e6:.1f} MB in {OUT}")
