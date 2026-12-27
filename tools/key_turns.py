"""Let Spyro change his direction quickly with the keyboard, and count how often he goes round the long way.

    python tools/key_turns.py europe                 four rounds of 25 seconds at 60 frames a second, two of them with the mouse
    python tools/key_turns.py usa --hz 60 240        at other rates
    python tools/key_turns.py europe --seeds 7 8     other directions

He has to reach any direction within half a turn, and a little more for what he still turned when the key came. The game's rule for
a stick that is rolled round (docs/game-notes/controls.md#where-the-stick-was) made full circles of it.
"""

import argparse
import concurrent.futures
import math
import random
import re
import shutil
import threading

from program import VERSIONS
from run import ROOT, start

FOLDER = ROOT / "build" / "runs" / "turns"
FIGURE = re.compile(r"\[FIGURE\] (\S+) at \S+ \S+ \S+ facing (\S+) ")
# Milliseconds until he can move in Dragon Shores, and how long he is steered
READY, LONG = 32000, 25000
AROUND = ["W", "W+A", "A", "A+S", "S", "S+D", "D", "D+W"]
TOO_FAR = 250


def keys(seed, mouse):
    """When which keys go down and for how long, and the mouse's way in between."""
    dice, at, now, walk, look = random.Random(seed), 500, 0, [], []
    while at < LONG - 1000:
        hold = dice.choice([120, 200, 300, 450, 700])
        walk.append((at, AROUND[now], hold + dice.choice([-60, -20, 0, 20])))
        at += hold
        now = (now + dice.choice([-3, -2, -1, 1, 2, 3, 4, 4])) % 8
    if mouse:
        look = [(t, "mouse", f"{30 if t // 900 % 2 else -30}:0") for t in range(500, LONG - 1000, 40)]
    return walk, look


def play(run):
    version, seed, rate, preset = run
    walk, look = keys(seed, seed % 2)
    folder = FOLDER / f"{version}-{seed}-{rate}"
    shutil.rmtree(folder, ignore_errors=True)
    (folder / "user").mkdir(parents=True)
    pad = ["4000:start", "5000:start"] + [f"{t}000:a" for t in range(7, 27)]
    env = {"HT_START_MAP": "0x0100003A", "HT_FIGURE": 1, "RECOMP_PAD_SCRIPT": ",".join(pad),
           "HT_KEYS": ",".join(f"{READY + at}:{what}:{more}" for at, what, more in sorted(walk + look))}
    process = start(version, folder, ["--skip-intro", "1", "--frame-rate", str(rate)], env, preset, shots=False)
    timer = threading.Timer((READY + LONG) / 1000, process.kill)
    timer.start()
    log = process.stdout.read()
    timer.cancel()
    (folder / "run.log").write_text(log, encoding="utf-8")
    faces = [(float(m[1]) - READY, float(m[2])) for m in FIGURE.finditer(log)]
    far = []
    for (at, what, _), (then, _, _) in zip(walk, walk[1:]):
        seen = [face for t, face in faces if at + 20 <= t <= then + 60]
        turned = math.degrees(sum((b - a + math.pi) % (2 * math.pi) - math.pi for a, b in zip(seen, seen[1:])))
        if abs(turned) > TOO_FAR:
            far.append(f"{turned:+.0f} to {what} at {at} ms")
    return len(walk) - 1 if faces else 0, far


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("version", choices=VERSIONS)
    parser.add_argument("--seeds", nargs="+", type=int, default=[2, 3, 4, 5], help="odd ones have the mouse")
    parser.add_argument("--hz", nargs="+", type=int, default=[60])
    parser.add_argument("--jobs", type=int, default=3, help="games at once, two cores each")
    parser.add_argument("--preset", default="release", help="which build of the program")
    args = parser.parse_args()
    runs = [(args.version, seed, rate, args.preset) for rate in args.hz for seed in args.seeds]
    bad = 0
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for (_, seed, rate, _), (count, far) in zip(runs, pool.map(play, runs)):
            print(f"{rate:4} Hz, seed {seed}: {count} changes, {len(far)} the long way{': ' if far else ''}{', '.join(far)}", flush=True)
            bad += not count or len(far)
    return bool(bad)


if __name__ == "__main__":
    raise SystemExit(main())
