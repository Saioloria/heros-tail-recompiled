"""Make the launcher's pictures: python tools/launcher_art.py

    python tools/launcher_art.py                  everything, some minutes with a fast graphics card
    python tools/launcher_art.py withered marks   only these parts: awake, withered, locked, marks, kit, logo, pointer
    python tools/launcher_art.py --convert        only turn what is rendered into assets/launcher/

The valley is rendered by tools/launcher_scene.py, the parts of the menus by tools/launcher_kit.py. Into
assets/launcher/:

    sun, gate, glow .jpg                the valley awake, in the light of each, added up by the launcher
    moon, crystal .jpg                  the same as the enemy left it
    locked.jpg                          the gate awake with the crystals in it: by day above, their light below
    normal.jpg, colour.jpg              for the light of the pointer
    masks.png                           what is solid awake and withered, and the inside of the gate
    fields.png                          how far each place is from the gate, how much the wind moves it, how near it is
    things.png                          which thing is where, 10 a number
    kit.jpg, kit.png                    gems, arrows, icons, keys and what else the menus are made of, and what is solid of it
    logo.jpg, logo.png                  the logo, and what is solid of it; both in one in assets/logo.png, for README.md
    panel.jpg                           the leather behind the pages
    pointer.png                         the mouse pointer: a column for each picture, a row for each size

and runtime/launcher/scene_places.h, kit_places.h and pointer_places.h, where everything is. Needs Blender 5 (on the path, in its
usual place, or named by BLENDER), Pillow and numpy. Only for changing the pictures; the build reads the files.
"""

import argparse
import json
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
WORK, ASSETS = ROOT / "build" / "launcher-art", ROOT / "assets" / "launcher"
STAGE, HALF = (1920, 1080), (1280, 720)
CAMERA, LOOK = np.array([0, -12.4, 3.55]), np.array([.4, 6, 3.35])
# The brightest number each light can hold; the shader multiplies by it.
SCALES = {"sun": 1.6, "gate": 1.0, "glow": 1.0, "moon": .16, "crystal": 3.0}
# How many units of the scene the farthest place is from the gate, as in the shader.
REACH = 32
# Twice what README.md shows, for sharp screens.
README_WIDE = 840


def blender():
    named = os.environ.get("BLENDER") or shutil.which("blender")
    usual = [Path("/Applications/Blender.app/Contents/MacOS/Blender"),
             *sorted(Path("C:/Program Files/Blender Foundation").glob("Blender */blender.exe"), reverse=True)]
    found = named or next((str(path) for path in usual if path.exists()), None)
    if not found:
        sys.exit("No Blender: put it on the path or name it with BLENDER")
    return found


def render(script, *arguments):
    log = WORK / f"{'-'.join(arguments[:2]) or script}.log"
    with open(log, "w", encoding="utf-8") as output:
        code = subprocess.run([blender(), "-b", "--python-exit-code", "3", "-P", ROOT / "tools" / script, "--", WORK, *arguments],
                              stdout=output, stderr=output).returncode
    if code:
        sys.exit(f"Blender ended with {code}, see {log}")
    print("rendered", *arguments, flush=True)


def bytes_of(x):
    return (255 * np.clip(x, 0, 1) + .5).astype("uint8")


def load(name):
    return {key: value.astype("float32") for key, value in np.load(WORK / f"{name}.npz").items()}


def places():
    return json.loads((WORK / "places.json").read_text(encoding="ascii"))


def save(name, pixels, size=None, quality=88, fine=False):
    picture = Image.fromarray(bytes_of(pixels) if pixels.dtype != np.uint8 else pixels)
    if size and size != picture.size:
        picture = picture.resize(size, Image.LANCZOS)
    options = {"quality": quality, "subsampling": 0 if fine else 2, "optimize": True} if name.endswith("jpg") else {"optimize": True}
    picture.save(ASSETS / name, **options)


def light_of(name, group):
    return (np.maximum(load(name)["Combined"][..., :3], 0) / SCALES[group]) ** (1 / 2.2)


def convert_awake():
    for group in ("sun", "gate", "glow"):
        save(f"{group}.jpg", light_of(f"awake-{group}", group), None if group == "sun" else HALF)


def convert_withered():
    save("moon.jpg", light_of("withered-sun", "moon"))
    save("crystal.jpg", light_of("withered-crystal", "crystal"))


def convert_locked():
    lights = [light_of(f"locked-{group}", group) for group in ("sun", "crystal")]
    save("locked.jpg", np.concatenate(lights), quality=90)


def seen_by_camera(normal):
    """With x to the right, y down as on the screen, and z towards the player."""
    back = (CAMERA - LOOK) / np.linalg.norm(CAMERA - LOOK)
    right = np.cross([0, 0, 1], back)
    right /= np.linalg.norm(right)
    return np.stack([normal @ right, -(normal @ np.cross(back, right)), normal @ back], -1) * .5 + .5


def tone(x):
    """The development of runtime/launcher/scene_shaders.h."""
    x = np.maximum(x, 0)
    x = np.clip(x * (2.51 * x + .03) / (x * (2.43 * x + .59) + .14), 0, 1)
    return np.where(x <= .0031308, x * 12.92, 1.055 * np.maximum(x, 1e-5) ** (1 / 2.4) - .055)


def save_cut_out(name):
    """The colours of a render in a .jpg, and what is solid of it in a .png."""
    found = load(name)["Combined"]
    solid = np.clip(found[..., 3], 0, 1)
    colour = Image.fromarray(bytes_of(tone(found[..., :3] / np.maximum(solid, 1e-3)[..., None]) * (solid > .5)[..., None]))
    # The colours go on past the edge, or it would have a dark seam.
    for _ in range(3):
        wide = colour.filter(ImageFilter.MaxFilter(3))
        colour = Image.composite(colour, wide, Image.fromarray(np.where(np.asarray(colour).max(-1) > 0, 255, 0).astype("uint8")))
    colour.save(ASSETS / f"{name}.jpg", quality=90, subsampling=0, optimize=True)
    save(f"{name}.png", solid)


def convert_logo():
    save_cut_out("logo")
    write_readme_logo()


def write_readme_logo():
    """Both in one file, for the top of README.md."""
    whole = Image.open(ASSETS / "logo.jpg")
    whole.putalpha(Image.open(ASSETS / "logo.png"))
    whole.resize((README_WIDE, round(README_WIDE * whole.height / whole.width)), Image.LANCZOS).save(ROOT / "assets" / "logo.png", optimize=True)


def convert_kit():
    save_cut_out("kit")
    about = json.loads((WORK / "kit.json").read_text(encoding="ascii"))
    save("panel.jpg", tone(load("panel")["Combined"][..., :3]), (1280, 960), 86)
    names = [f"KIT_{name.upper().replace(' ', '_')}" for name in about["parts"]]
    lines = ["#ifndef HEROS_TAIL_KIT_PLACES_H", "#define HEROS_TAIL_KIT_PLACES_H", "", "/* Written by tools/launcher_art.py: the parts of the menus and where each is in kit.jpg, in pixels of the",
             " * stage: left, top, width, height. */", "typedef enum {", *[f"    {name}," for name in names], "    KIT_PARTS", "} KitPart;", "",
             f"#define KIT_W {about['size'][0]}", f"#define KIT_H {about['size'][1]}", "#define KIT_PLACES { \\", *[f"    {row(place)}, \\" for place in about["parts"].values()], "}", "", "#endif", ""]
    (ROOT / "runtime" / "launcher" / "kit_places.h").write_text("\n".join(lines), encoding="ascii", newline="\n")


# The part of the render with the paw in it, the place it points at, and the sizes for screens of 100 to 300 percent.
POINTER_PART, POINTER_TIP, POINTER_SIZES, SPARKLES = 366, (34, 28), (48, 72, 96, 144), 12


def star(size, x, y, reach):
    """A sparkle with four rays."""
    down, across = np.mgrid[:size, :size] + .5
    dx, dy = np.abs(across - x), np.abs(down - y)
    far = np.hypot(dx, dy)
    rays = np.exp(-dx * dy / (reach * .22) ** 2 * 1.6) * np.clip(1 - far / reach, 0, 1) ** 1.5
    return np.clip(rays + np.exp(-(far / (reach * .20)) ** 2), 0, 1)


def convert_pointer():
    day, gem = (load(name)["Combined"] for name in ("pointer", "pointer-glow"))
    size, big = day.shape[0], 4 * POINTER_SIZES[-1]
    part = round(size * POINTER_PART / 420)

    def picture(shine, twinkle=0.0, pressed=False):
        solid = np.clip(day[..., 3], 0, 1)
        colour = tone((day[..., :3] + shine * gem[..., :3]) / np.maximum(solid, 1e-3)[..., None]) * (solid > .02)[..., None]
        paw = Image.fromarray(np.dstack([bytes_of(colour), bytes_of(solid)])).crop((0, 0, part, part)).resize((big, big), Image.LANCZOS)
        if pressed:
            # It dips towards the thing it points at, around its tip.
            tip = tuple(big * place / POINTER_PART for place in POINTER_TIP)
            paw = paw.rotate(9, Image.BICUBIC, center=tip)
            small = paw.resize((round(big * .93),) * 2, Image.LANCZOS)
            paw = Image.new("RGBA", (big, big))
            paw.paste(small, tuple(round(place * .07) for place in tip))
        # A dark edge, so that it can be seen on anything.
        alpha = np.asarray(paw)[..., 3].astype("float32") / 255
        wide = Image.fromarray(bytes_of(alpha)).filter(ImageFilter.MaxFilter(2 * round(big / 64) + 1)).filter(ImageFilter.GaussianBlur(big / 260))
        edge = np.asarray(wide).astype("float32") / 255 * .92
        both = edge + alpha * (1 - edge)
        dark = np.array([.075, .020, .110])
        seen = (np.asarray(paw)[..., :3] / 255 * alpha[..., None] + dark * (edge * (1 - alpha))[..., None]) / np.maximum(alpha + edge * (1 - alpha), 1e-3)[..., None]
        if twinkle > 0:
            light = twinkle * star(big, big * .318, big * .392, big * .36 * twinkle)
            seen = seen + (np.array([1, .93, 1]) - seen) * light[..., None]
            both = np.maximum(both, light)
        return Image.fromarray(np.dstack([bytes_of(seen), bytes_of(both)]))

    frames = [picture(.12)]
    for i in range(SPARKLES):
        t = i / SPARKLES
        frames.append(picture(.75 + .45 * np.sin(2 * np.pi * t), max(0, np.sin(2 * np.pi * (t - .08)) - .25) / .75))
    frames.append(picture(1.2, pressed=True))
    sheet = Image.new("RGBA", (POINTER_SIZES[-1] * len(frames), sum(POINTER_SIZES)))
    top = 0
    for wide in POINTER_SIZES:
        for i, frame in enumerate(frames):
            sheet.paste(frame.resize((wide, wide), Image.LANCZOS), (i * wide, top))
        top += wide
    sheet.save(ASSETS / "pointer.png", optimize=True)
    tip = [round(POINTER_SIZES[0] * place / POINTER_PART) for place in POINTER_TIP]
    (ROOT / "runtime" / "launcher" / "pointer_places.h").write_text("\n".join([
        "#ifndef HEROS_TAIL_POINTER_PLACES_H", "#define HEROS_TAIL_POINTER_PLACES_H", "",
        "/* Written by tools/launcher_art.py: pointer.png has a row for each size, one below the other, and in each row the",
        " * pointer at rest, those that sparkle, and the one that is pressed. */",
        f"#define POINTER_SIZES {row(POINTER_SIZES)}",
        f"enum {{ POINTER_SPARKLES = {SPARKLES}, POINTER_TIP_X = {tip[0]}, POINTER_TIP_Y = {tip[1]} /* in the first size */ }};", "", "#endif", ""]),
        encoding="ascii", newline="\n")


def convert_marks():
    found, where = load("marks"), places()
    solid, withered = (np.clip(alpha, 0, 1) for alpha in (found["Combined"][..., 3], load("withered-sun")["Combined"][..., 3]))
    save("normal.jpg", seen_by_camera(found["Normal"]), HALF, 90, True)
    save("colour.jpg", np.maximum(found["colour"], 0) ** (1 / 2.2), HALF, 86)
    marks = np.clip(found["marks"], 0, 1)
    save("masks.png", np.stack([solid, withered, marks[..., 2]], -1))

    high, wide = solid.shape
    y, x = np.mgrid[:high, :wide]
    x, y = (x + .5) * STAGE[0] / wide, (y + .5) * STAGE[1] / high
    there, depth = solid > .5, found["Depth"]
    # Over the ground; the sky follows from the place in the picture.
    away = np.linalg.norm((found["Position"] - np.array(where["centre"])) * [1, .62, 1], axis=-1)
    away = np.where(there, away, np.hypot(x - where["gate"][0], (y - where["gate"][1]) * 1.2) / 62 + 6) / REACH
    # A tip that moves by a tenth of a unit moves by fewer pixels the farther it is.
    wind = bytes_of(marks[..., 0] ** 1.4 * np.clip(13 / np.maximum(depth, 1), 0, 1) * there)
    wind = Image.fromarray(wind).resize(HALF, Image.BILINEAR).filter(ImageFilter.MaxFilter(7)).filter(ImageFilter.GaussianBlur(2.5))
    near, far = np.percentile(depth[there], (1, 97))
    nearness = np.where(there, 1 - np.clip((depth - near) / (far - near), 0, 1), 0)
    away, nearness = (Image.fromarray(bytes_of(layer)).resize(HALF, Image.BILINEAR) for layer in (away, nearness))
    Image.merge("RGB", (away, wind, nearness)).save(ASSETS / "fields.png", optimize=True)
    things = Image.fromarray((found["Index"] * 10).astype("uint8"))
    things.resize(STAGE, Image.NEAREST).save(ASSETS / "things.png", optimize=True)


def row(numbers):
    return "{ " + ", ".join(f"{number:g}" for number in np.ravel(numbers)) + " }"


def write_places():
    found = places()
    names = [f"THING_{name.upper()}" for name in found["things"]]
    lines = ["#ifndef HEROS_TAIL_SCENE_PLACES_H", "#define HEROS_TAIL_SCENE_PLACES_H", "",
             "/* Written by tools/launcher_art.py: where everything in the launcher's valley is, in a picture of",
             " * 1920x1080. The things are in the order of their numbers in assets/launcher/things.png. */",
             f"typedef enum {{ THING_NONE, {', '.join(names)}, THING_COUNT }} SceneThing;", "",
             "/* The brightest number in each picture of light. */",
             *[f'#define {name.upper()}_SCALE "{scale:.2f}"' for name, scale in SCALES.items()], "",
             "/* The gate: the middle and how far it reaches to the side and up; left, top, right and bottom of the part in",
             " * locked.jpg. */",
             f"#define SCENE_GATE {row(found['gate'])}", f"#define SCENE_BOX {row(found['box'])}", "",
             "/* The corners of the board that is written on: top left, top right, bottom left, bottom right. */",
             f"#define SCENE_BOARD {row(found['board'])}", "", "#endif", ""]
    (ROOT / "runtime" / "launcher" / "scene_places.h").write_text("\n".join(lines), encoding="ascii", newline="\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    steps = {"awake": convert_awake, "withered": convert_withered, "locked": convert_locked, "marks": convert_marks, "kit": convert_kit, "logo": convert_logo, "pointer": convert_pointer}
    jobs = {"awake": [("awake", "sun", "gate", "glow")], "withered": [("withered", "sun", "crystal")], "locked": [("locked",)], "marks": [("marks",)],
            "kit": [("kit",), ("panel",)], "logo": [("logo",)], "pointer": [("pointer",)]}
    parser.add_argument("parts", nargs="*", metavar="PART", help=", ".join(steps))
    parser.add_argument("--convert", action="store_true")
    args = parser.parse_args()
    if unknown := set(args.parts) - set(steps):
        parser.error(f"no part {unknown.pop()}")
    wanted = args.parts or list(steps)
    for folder in (WORK, ASSETS):
        folder.mkdir(parents=True, exist_ok=True)
    if not args.convert:
        with ThreadPoolExecutor(2) as pool:
            list(pool.map(lambda job: render("launcher_kit.py" if job[0] in ("kit", "logo", "panel", "pointer") else "launcher_scene.py", *job), [job for part in wanted for job in jobs[part]]))
    with ThreadPoolExecutor(4) as pool:
        list(pool.map(lambda part: steps[part](), wanted))
    if set(wanted) - {"kit", "logo", "pointer"}:
        write_places()
    print(f"{sum(file.stat().st_size for file in ASSETS.glob('*.*')) / 1e6:.1f} MB in {ASSETS}")


if __name__ == "__main__":
    main()
