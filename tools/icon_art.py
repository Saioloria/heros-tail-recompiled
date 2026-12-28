"""Make the program's icon: the first letter of the logo with the tail round it, or the whole logo on a shield.

    python tools/icon_art.py            into assets/icon/: icon.ico, icon-256.png for Linux, icon.icns and icon-mac.png
    python tools/icon_art.py --shield   the logo on a shield, laid out as the console showed its games
    python tools/icon_art.py --keep     without rendering it again
    python tools/icon_art.py --look     and all sizes side by side in build/launcher-art/icon.png

tools/launcher_badge.py renders the letter, tools/launcher_kit.py the shield. Either stands in a glow on a dark square without a
border. macOS puts an icon that has not the shape of its own ones on a grey tile, so there the same picture is cut to that
shape. icon-mac.png is for a program started without its app. Needs Blender, Pillow and numpy. Only for changing the icon; the build reads the files.
"""

import argparse
import io
import math
import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from launcher_art import ROOT, WORK, bytes_of, load, render, tone

ASSETS = ROOT / "assets" / "icon"
WINDOWS = 16, 20, 24, 32, 40, 48, 64, 128, 256
# Each kind of picture in an icns with its size. The kinds for 16 and 32 pixels on an old screen are left out: macOS puts them on
# its grey tile whatever they look like, and makes those sizes from the others when they are not there.
MAC = {"ic11": 32, "ic12": 64, "ic07": 128, "ic13": 256, "ic08": 256, "ic14": 512, "ic09": 512, "ic10": 1024}
# The tile in Apple's template for a picture of 1024. For the icons of 16 and 32 points it fills more, 14 of 16.
SIZE, TILE = 1024, 824
FULLER = "ic11", "ic12"
# The ground from the middle to the corners, and the light behind the shield
GROUND = (0, .55, .80, 1), ((.42, .17, .41), (.36, .13, .35), (.16, .05, .17), (.035, .012, .055))
GLOW = .52, .66, .92


def scaled(a, wide, high):
    return np.stack([np.asarray(Image.fromarray(a[..., i]).resize((wide, high), Image.LANCZOS)) for i in range(a.shape[-1])], -1)


def blur(a, radius):
    return np.asarray(Image.fromarray(bytes_of(a)).filter(ImageFilter.GaussianBlur(radius))).astype("f4") / 255


def cut_out(name):
    """What was rendered without what is empty round it, its colours times how solid it is."""
    found = load(name)["Combined"]
    solid = np.clip(found[..., 3], 0, 1)
    whole = np.dstack([tone(found[..., :3] / np.maximum(solid, 1e-3)[..., None]) * solid[..., None], solid]).astype("f4")
    down, across = (np.flatnonzero(solid.max(axis) > .02) for axis in (1, 0))
    return whole[down[0]:down[-1] + 1, across[0]:across[-1] + 1]


def picture(front, wide, side=SIZE):
    """What was cut out so wide in the middle of its ground, which fills a square of `side` in one of SIZE."""
    high = round(front.shape[0] * wide / front.shape[1])
    left, top = (SIZE - wide) // 2, (SIZE - high) // 2
    whole = np.pad(np.clip(scaled(front, wide, high), 0, 1), ((top, SIZE - top - high), (left, SIZE - left - wide), (0, 0)))
    y, x = (np.mgrid[:SIZE, :SIZE] + .5 - SIZE / 2) / side
    back = np.stack([np.interp(np.hypot(x, y) * math.sqrt(2), GROUND[0], [colour[c] for colour in GROUND[1]]) for c in range(3)], -1)
    solid = np.asarray(Image.fromarray(bytes_of(whole[..., 3])).filter(ImageFilter.MaxFilter(11))).astype("f4") / 255
    light = np.clip(blur(solid, wide * .0113) * .80 + blur(solid, wide * .035) * .42, 0, 1) * .80
    # The glow is around it. What is seen through a gap in it stays dark.
    around = Image.fromarray(np.where(solid > .5, 255, 0).astype("uint8"))
    ImageDraw.floodfill(around, (0, 0), 128)
    gap = blur((np.asarray(around) == 0).astype("f4"), wide * .004)
    light = light * (1 - .88 * gap)
    back += (np.array(GLOW) - back) * light[..., None]
    return back * (1 - whole[..., 3:]) + whole[..., :3]


def small(a, size):
    return Image.fromarray(bytes_of(scaled(a.astype("f4"), size, size)))


def tile(a, times=4):
    """Cut to the shape of a Mac's icons, with the shadow they have."""
    q = np.linspace(0, 2 * math.pi, 720, endpoint=False)
    points = SIZE / 2 + TILE / 2 * np.stack([np.sign(np.cos(q)) * np.abs(np.cos(q)) ** .4, np.sign(np.sin(q)) * np.abs(np.sin(q)) ** .4], 1)
    image = Image.new("L", (SIZE * times, SIZE * times))
    ImageDraw.Draw(image).polygon([tuple(p * times) for p in points], fill=255)
    solid = np.asarray(image.resize((SIZE, SIZE), Image.BOX)).astype("f4") / 255
    below = np.roll(blur(solid, 11), 8, 0) * .40 * (1 - solid)
    return np.dstack([a * solid[..., None], solid + below])


def small_tile(a, size):
    """Smaller, with the colours counting by how solid they are, or what is empty would darken the edges."""
    a = scaled(a.astype("f4"), size, size)
    return Image.fromarray(bytes_of(np.dstack([a[..., :3] / np.maximum(a[..., 3:], 1e-4), a[..., 3]])))


def png(image):
    out = io.BytesIO()
    image.save(out, "PNG", optimize=True)
    return out.getvalue()


def bitmap(image):
    """As an icon holds it: twice the height in the header, the rows from below, then a mask that leaves everything."""
    side = image.width
    rows = np.asarray(image.convert("RGBA"))[::-1][..., (2, 1, 0, 3)]
    return struct.pack("<IiiHHIIiiII", 40, side, 2 * side, 1, 32, 0, 0, 0, 0, 0, 0) + rows.tobytes() + bytes((side + 31) // 32 * 4 * side)


def write_ico(path, images):
    head, body = struct.pack("<HHH", 0, 1, len(images)), b""
    for image in images:
        data, side = png(image) if image.width == 256 else bitmap(image), image.width % 256
        head += struct.pack("<BBBBHHII", side, side, 0, 0, 1, 32, len(data), 6 + 16 * len(images) + len(body))
        body += data
    path.write_bytes(head + body)


def write_icns(path, images):
    parts = b"".join(kind.encode() + struct.pack(">I", len(data) + 8) + data for kind, data in ((kind, png(image)) for kind, image in images.items()))
    path.write_bytes(b"icns" + struct.pack(">I", len(parts) + 8) + parts)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--shield", action="store_true")
    parser.add_argument("--keep", action="store_true")
    parser.add_argument("--look", action="store_true")
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    name = "crest" if args.shield else "badge"
    if not args.keep:
        render(*(("launcher_kit.py", "crest") if args.shield else ("launcher_badge.py", "badge")))
    front = cut_out(name)
    whole, close = picture(front, round(SIZE * .94)), picture(front, SIZE)
    plain = {size: small(close if size < 48 else whole, size) for size in WINDOWS}
    solid = tile(picture(front, round(TILE * .90), TILE))
    margin = round(SIZE / 2 - TILE / 2 * 16 / 14)
    mac = {kind: small_tile(solid[margin:SIZE - margin, margin:SIZE - margin] if kind in FULLER else solid, size) for kind, size in MAC.items()}
    ASSETS.mkdir(parents=True, exist_ok=True)
    write_ico(ASSETS / "icon.ico", plain.values())
    write_icns(ASSETS / "icon.icns", mac)
    plain[256].save(ASSETS / "icon-256.png", optimize=True)
    mac["ic08"].save(ASSETS / "icon-mac.png", optimize=True)
    if args.look:
        sheet = Image.new("RGB", (1460, 640), (238, 238, 244))
        ImageDraw.Draw(sheet).rectangle((0, 320, 1460, 640), fill=(32, 31, 40))
        for y in (20, 340):
            x = 20
            for image in (*reversed(plain.values()), mac["ic13"], mac["ic07"], mac["ic12"], mac["ic11"]):
                sheet.paste(image, (x, y), image if image.mode == "RGBA" else None)
                x += image.width + 24
        sheet.save(WORK / "icon.png")
        print(WORK / "icon.png")


if __name__ == "__main__":
    main()
