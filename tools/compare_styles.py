"""Play one level in the style Awakened and in the original by turns, and compare picture, brightness and time.

    python tools/compare_styles.py europe 0x01000039                              where the level begins
    python tools/compare_styles.py europe 0x01000037 --place 100:-2:-82:0         somewhere else in it, x:y:z:facing
    python tools/compare_styles.py usa 0x01000037 --settings "--render-scale 3 --anti-aliasing 4"
    python tools/compare_styles.py europe 0x01000037 --walk                       forward and turning instead of standing

F10 switches in one run, so place and computer are the same. Each stretch is measured against the ones before and after
it, so that a computer that gets warm does not count. Nothing else may run meanwhile. The pictures are side by side in
build/runs/styles/<version>.png, the original on the left.
"""

import argparse
import shutil
import statistics
import threading

from program import VERSIONS
from run import ROOT, read_bmp, start, write_png

FOLDER = ROOT / "build" / "runs" / "styles"
# When a level is there and has nothing more to load, in ms
BEGINS = 38000
STRETCH, SETTLES = 1500, 450


def script(args):
    """What is pressed: the way into the level, then F10 again and again."""
    ends = BEGINS + STRETCH * args.stretches
    pads = [f"{t}000:start" for t in range(2, 17)] + [f"{7500 + 1000 * i}:a" for i in range(18)]
    pads += [f"{t}000:a:1600" for t in range(26, 32, 2)]
    keys = [(BEGINS + STRETCH * i, "F10:80") for i in range(1, args.stretches)]
    if args.walk:
        keys += [(BEGINS, f"W:{ends - BEGINS}"), (BEGINS + 5, f"Right:{ends - BEGINS}")]
    env = {"HT_START_MAP": args.level, "HT_SKIP": "1", "RECOMP_PAD_SCRIPT": ",".join(pads),
           "HT_KEYS": ",".join(f"{at}:{what}" for at, what in sorted(keys))}
    if args.place:
        env["HT_PLACE"] = f"33000:{args.place},34000:{args.place}"
    return env, ends


def stretches(path, count):
    """Milliseconds a frame in each stretch."""
    drawn = [float(p[2]) for p in (line.split() for line in open(path)) if len(p) == 4 and p[0] == "d"]
    result = []
    for i in range(count):
        begins = BEGINS + STRETCH * i + SETTLES
        frames = [t for t in drawn if begins <= t < BEGINS + STRETCH * (i + 1) - 50]
        if len(frames) < 10:
            raise SystemExit("too few frames: is something else running, or did the level not begin?")
        # Not the mean: the frame that writes a picture takes twenty times as long
        result.append(statistics.median(b - a for a, b in zip(frames, frames[1:])))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("version", choices=VERSIONS)
    parser.add_argument("level", help="its hash, as HT_START_MAP takes it")
    parser.add_argument("--place", help="x:y:z:facing")
    parser.add_argument("--walk", action="store_true")
    parser.add_argument("--stretches", type=int, default=9)
    parser.add_argument("--settings", default="--render-scale 3 --anti-aliasing 4 --anisotropy 16")
    args = parser.parse_args()

    folder = FOLDER / args.version
    if folder.exists():
        shutil.rmtree(folder)
    (folder / "user").mkdir(parents=True)
    env, ends = script(args)
    options = ["--mute", "--skip-intro", "1", "--frame-rate", "1000", "--vsync", "0", *args.settings.split()]
    process = start(args.version, folder, options, env | {"HT_FRAME_TIMES": folder / "times.txt"})
    timer = threading.Timer(ends / 1000 + 1, process.kill)
    timer.start()
    log = process.stdout.read()
    (folder / "run.log").write_text(log, encoding="utf-8")
    process.wait()
    timer.cancel()
    # What is not drawn costs nothing
    if "shader: ERROR" in log:
        raise SystemExit(f"a shader does not compile, see {(folder / 'run.log').relative_to(ROOT)}")

    times = stretches(folder / "times.txt", args.stretches)
    more = [(times[i] - (times[i - 1] + times[i + 1]) / 2) * (1 if i % 2 == 0 else -1) for i in range(1, args.stretches - 1)]
    print(f"Awakened {statistics.mean(times[::2]):.2f} ms a frame, original {statistics.mean(times[1::2]):.2f} ms")
    print(f"more: {statistics.mean(more):.2f} ms, from {min(more):.2f} to {max(more):.2f}")
    # A picture a second: the last one in a stretch of each style
    sides = []
    for style, first in (("original", 1), ("Awakened", 2)):
        shots = [folder / f"shot-{(BEGINS + STRETCH * (i + 1) - 100) // 1000:04}.bmp" for i in range(first, args.stretches, 2)]
        width, rows = read_bmp(next(s for s in shots if s.exists()))
        light = [0.3 * r + 0.59 * g + 0.11 * b for row in rows[::4] for r, g, b in zip(row[::12], row[1::12], row[2::12])]
        print(f"{style}: brightness {statistics.mean(light):.0f} of 255")
        sides.append(rows)
    picture = FOLDER / f"{args.version}.png"
    write_png(picture, 2 * width, [a + b for a, b in zip(*sides)])
    shutil.rmtree(folder / "user")
    for shot in folder.glob("shot-*.bmp"):
        shot.unlink()
    print(f"side by side in {picture.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
