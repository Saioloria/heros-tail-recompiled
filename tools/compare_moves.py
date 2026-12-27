"""Compare what a figure does in special places at several frame rates: at a pole, in water, against a wall.

    python tools/compare_moves.py europe                     everything at 60 and 240 frames a second, and at 60 once more
    python tools/compare_moves.py usa pole dive --hz 60 144  only these

Spyro is put beside a pole in Dragon Swamp or into the pond of Dragon Shores (HT_PLACE) with everything learned, and gets the same
presses at each rate. A line has the states he goes through (docs/game-notes/controls.md#states), each with its milliseconds,
how far he got over the ground, and how much higher and lower. The second run at 60 shows how much differs by itself.
tools/pace.py measures the moves on open ground.
"""

import argparse
import concurrent.futures
import math
import re
import shutil
import threading

from program import VERSIONS
from run import ROOT, start

FOLDER = ROOT / "build" / "runs" / "moves"
FIGURE = re.compile(r"\[FIGURE\] (\S+) at (\S+) (\S+) (\S+) facing \S+ state (\w+)")
# Milliseconds until he can move in either level
READY = 32000
SWAMP, SHORES = "0x01000039", "0x0100003A"
# The first time the land is not there yet and carries him elsewhere.
POLE = [(500, 239.34, -19.6, 482.06), (1500, 239.34, -20.6, 482.06), (2500, 239.34, -18.1, 482.06)]
POND = [(200, 967.5, -21.5, -600), (1300, 967.5, -21.5, -600)]
FORWARD = [(3000, 0), (3030, 1), (4600, 1), (4640, 0)]
# Level, places, stick forward, presses, from when to look and how long
MOVES = {
    "pole": (SWAMP, POLE, [], [(4000, "a", 200)], 2500, 6500),
    "swing": (SWAMP, POLE, [(3600, 0), (3630, 1), (6000, 1), (6040, 0)], [(5500, "a", 200)], 2500, 8000),
    "swim": (SHORES, POND, FORWARD, [], 2900, 6500),
    "dive": (SHORES, POND, [(3600, 0), (3630, .8), (5200, .8), (5240, 0)], [(3000, "b", 150), (4200, "a", 150), (4800, "a", 150)], 2900, 7000),
    "ram": (SHORES, POND, [], [(3000, "b", 150), (3900, "b", 1500)], 2900, 7000),
    "wall": (SHORES, [], [(500, 0), (530, 1), (3400, 1), (3440, 0)], [(700, "b", 2700)], 400, 4500),
}


def play(run):
    number, version, move, rate, preset = run
    level, places, stick, presses, begin, end = MOVES[move]
    folder = FOLDER / f"{version}-{move}-{number}-{rate}"
    shutil.rmtree(folder, ignore_errors=True)
    (folder / "user").mkdir(parents=True)
    pad = ["4000:start", "5000:start"] + [f"{t}000:a" for t in range(7, 27)] + [f"{READY + at}:{button}:{hold}" for at, button, hold in presses]
    env = {"HT_START_MAP": level, "HT_FIGURE": 1, "HT_LEARNED": "0x1C0F1", "RECOMP_PAD_SCRIPT": ",".join(pad)}
    if places:
        env["HT_PLACE"] = ",".join(f"{READY + at}:{x}:{y}:{z}" for at, x, y, z in places)
    if stick:
        env["HT_STICK"] = "0:0:0," + ",".join(f"{READY + at}:0:{y}" for at, y in stick) + ",99999:0:0"
    process = start(version, folder, ["--skip-intro", "1", "--frame-rate", str(rate)], env, preset, shots=False)
    timer = threading.Timer((READY + end) / 1000, process.kill)
    timer.start()
    log = process.stdout.read()
    timer.cancel()
    (folder / "run.log").write_text(log, encoding="utf-8")
    frames = [(float(m[1]) - READY, *map(float, m.group(2, 3, 4)), m[5]) for m in FIGURE.finditer(log)]
    return describe([frame for frame in frames if frame[0] >= begin])


def describe(frames):
    states = []
    for frame in frames:
        if not states or states[-1][-1][4] != frame[4]:
            states.append([])
        states[-1].append(frame)
    shown = []
    for state, after in zip(states, [*states[1:], [frames[-1]]] if states else []):
        first, last, heights = state[0], after[0], [frame[2] for frame in (*state, after[0])]
        # A state of a frame or two is on the way to another.
        if last[0] - first[0] >= 40:
            shown.append(f"{first[4]:>2} {last[0] - first[0]:4.0f} ms {math.dist(first[1:4:2], last[1:4:2]):5.2f} "
                         f"{max(heights) - first[2]:+.2f} {min(heights) - first[2]:+.2f}")
    return " | ".join(shown) or "did not get to the level"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("version", choices=VERSIONS)
    parser.add_argument("moves", nargs="*", metavar="MOVE", help=", ".join(MOVES))
    parser.add_argument("--hz", nargs="+", type=int, default=[60, 240, 60])
    parser.add_argument("--jobs", type=int, default=3, help="games at once, two cores each")
    parser.add_argument("--preset", default="release", help="which build of the program")
    args = parser.parse_args()
    if unknown := set(args.moves) - set(MOVES):
        parser.error(f"no such move: {', '.join(unknown)}")
    runs = [(n, args.version, move, rate, args.preset) for move in args.moves or MOVES for n, rate in enumerate(args.hz)]
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for run, line in zip(runs, pool.map(play, runs)):
            if not run[0]:
                print(f"{run[2]}: state, time, way over the ground, higher, lower")
            print(f"  {run[3]:4}  {line}", flush=True)


if __name__ == "__main__":
    main()
