"""Compare how the objects of the levels move at two frame rates.

    python tools/compare_objects.py europe                      every level with objects at 60 and 240 frames a second
    python tools/compare_objects.py europe Swamp --hz 60 120    only the levels with this in their name
    python tools/compare_objects.py europe Swamp --each 99      beside every object, not only two of each class in a level
    python tools/compare_objects.py usa Swamp --read --list     the last runs again without playing, with every object

The figure is held beside the objects for a few seconds (HT_PLACE) while HT_OBJECTS writes down where each of them is. A line
is a class: how far its objects go and turn in a second while they do, in the middle and in the fastest tenth of the time, at both rates,
and how many times faster that is. 1 is right. Things have their turn at other times in each run, and enemies and animals go where they like,
so only a factor that both have says something. Those that differ most come first. Logs are in build/runs/objects/.
"""

import argparse
import concurrent.futures
import math
import re
import shutil
import threading
from collections import defaultdict

from levels import levels
from places import classes, objects
from program import VERSIONS
from run import ROOT, start

FOLDER = ROOT / "build" / "runs" / "objects"
OBJECT = re.compile(r"\[OBJECT\] (\S+) (\w+) (\S+) at (\S+) (\S+) (\S+) turned (\S+) (\S+) (\S+)")
# Milliseconds until the figure is in the level, with several games at once
READY = 34000
# The figure holds on for so long, and is put back so often
STAY, AGAIN = 3600, 400
NEAR = 24
# Speeds are taken over so many milliseconds, and slower than this in a second is standing still
HALF, LEAST = 500, .1
# Fewer halves of a second than these say nothing
SEEN = 6
# One game goes to so many places, and several share a level
PART = 28
# These are the figures that are played, what follows them, and what is no thing in the world
NOT = re.compile(r"Camera|Handler_(Spyro|Sparx|Hunter|Blinky|Treena|SgtBird|Ember|Flame|BallGadget|Player)|Projectile|StartPoint|Efx")


def stations(places, each):
    """Few places from which so many objects of each class are near."""
    wanted, found = {kind: min(each, sum(k == kind for k, _ in places)) for kind, _ in places}, []
    left = list(places)
    while any(wanted.values()):
        near = {place: [k for k, q in left if math.dist(place, q) < NEAR] for _, place in left}
        best = max(near, key=lambda place: sum(min(wanted[k], near[place].count(k)) for k in set(near[place])))
        found.append(best)
        for kind in near[best]:
            wanted[kind] = max(0, wanted[kind] - 1)
        left = [(k, q) for k, q in left if math.dist(best, q) >= NEAR]
    # On a short way, so that less has to be loaded
    way = [found.pop(0)] if found else []
    while found:
        way.append(found.pop(min(range(len(found)), key=lambda i: math.dist(found[i], way[-1]))))
    return way


def ways(version, preset, each=2):
    """Number, hash and name of each level with its places, in parts of one game."""
    kinds, seen = classes(version, preset), []
    for number, code, name in levels():
        try:
            places = [(kind, place) for kind, place in objects(version, int(code.split(":")[0], 16), kinds) if not NOT.search(kind)]
        except KeyError:
            continue        # a level of the developers, whose archive is not on the disc
        # Some maps are the same level at another time
        if places and places not in seen:
            seen.append(places)
            way = stations(places, each)
            yield number, code, name, [(part, way[part:part + PART]) for part in range(0, len(way), PART)]


def visit(folder, version, code, places, rate, preset, env=()):
    """The log of a game that holds the figure at one of these places after the other."""
    shutil.rmtree(folder, ignore_errors=True)
    (folder / "user").mkdir(parents=True)
    held = [(READY + STAY * i + t, x + 2, y + 2, z + 2) for i, (x, y, z) in enumerate(places) for t in range(0, STAY, AGAIN)]
    env = {**dict(env), "HT_START_MAP": code, "HT_PLACE": ",".join(":".join(f"{v:.6g}" for v in h) for h in held),
           "RECOMP_PAD_SCRIPT": ",".join([f"{t}000:start" for t in range(2, 17)] + [f"{t}500:a" for t in range(6, 26)])}
    process = start(version, folder, ["--skip-intro", "1", "--frame-rate", str(rate)], env, preset, shots=False)
    timer = threading.Timer((READY + STAY * len(places)) / 1000, process.kill)
    timer.start()
    log = process.stdout.read()
    timer.cancel()
    return log


def play(version, number, code, part, places, rate, preset):
    folder = FOLDER / version / f"{number:02}-{part}-{rate}"
    log = visit(folder, version, code, places, rate, preset, {"HT_OBJECTS": 1})
    (folder / "run.log").write_text(log, encoding="utf-8")


def read(version, number, rate):
    """Each object with its lines, by its class and first place. The same address can be another object later."""
    found = []
    for path in sorted((FOLDER / version).glob(f"{number:02}-*-{rate}/run.log")):
        now = {}
        for line in path.read_text(encoding="utf-8").splitlines():
            if not (m := OBJECT.search(line)) or NOT.search(m[3]):
                continue
            values = tuple(map(float, m.groups()[3:]))
            if m[2] not in now or now[m[2]][0][0] != m[3]:
                now[m[2]] = (m[3], tuple(round(v, 1) for v in values[:3])), []
                found.append(now[m[2]])
            now[m[2]][1].append((float(m[1]), values))
    return found


def turn(a, b):
    return abs((b - a + math.pi) % (2 * math.pi) - math.pi)


def speeds(lines):
    """How far it went and how far it turned in each half of a second in which it moved, for a whole second."""
    parts = defaultdict(lambda: [0.0, 0.0])
    # Steps of a twentieth of a second, so that a tremble counts the same at any rate
    last = lines[0]
    for line in lines[1:]:
        if line[0] - last[0] < 50:
            continue
        way = math.dist(last[1][:3], line[1][:3])
        # Put somewhere else, or not lived for a while
        if line[0] - last[0] < 500 and way < 20:
            part = parts[int(line[0] // HALF)]
            part[0] += way * 1000 / HALF
            part[1] += sum(turn(p, q) for p, q in zip(last[1][3:], line[1][3:])) * 1000 / HALF
        last = line
    return [way for way, _ in parts.values() if way > LEAST], [turned for _, turned in parts.values() if turned > LEAST]


def high(values, share):
    return sorted(values)[int(share * (len(values) - 1))]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("version", choices=VERSIONS)
    parser.add_argument("names", nargs="*", help="words in the names of the levels")
    parser.add_argument("--hz", nargs=2, type=int, default=[60, 240])
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--each", type=int, default=2, help="objects of each class in a level")
    parser.add_argument("--list", action="store_true", help="every object as well")
    parser.add_argument("--preset", default="release", help="which build of the program")
    parser.add_argument("--read", action="store_true", help="only compare what is there from the last time")
    args = parser.parse_args()
    chosen, runs = [], []
    for number, code, name, parts in ways(args.version, args.preset, args.each):
        if not args.names or any(word in name for word in args.names):
            chosen.append((number, name))
            runs += [(args.version, number, code, part, places, rate, args.preset) for part, places in parts for rate in args.hz]
    if not args.read:
        for number, _ in chosen:
            for old in (FOLDER / args.version).glob(f"{number:02}-*"):
                shutil.rmtree(old)
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            list(pool.map(lambda run: play(*run), sorted(runs, key=lambda run: -len(run[4]))))
    classes_of = defaultdict(lambda: [([], []), ([], [])])
    for number, name in chosen:
        for k, rate in enumerate(args.hz):
            for (kind, place), lines in read(args.version, number, rate):
                goes, turns = speeds(lines)
                classes_of[kind][k][0].extend(goes)
                classes_of[kind][k][1].extend(turns)
                if args.list and (goes or turns):
                    print(f"{number:3} {kind:28} {place[0]:8.1f} {place[1]:7.1f} {place[2]:8.1f} at {rate:3}: "
                          + ", ".join(f"{what} {high(v, .5):.2f} and {high(v, .9):.2f} in {len(v)} halves" for what, v in (("goes", goes), ("turns", turns)) if v))
    print(f"{'class':32}  goes in a second, middle and fast        turns in a second, middle and fast")
    rows = []
    for kind, (slow, fast) in classes_of.items():
        cells, worst = [], 0
        for a, b in zip(slow, fast):
            if min(len(a), len(b)) < SEEN:
                cells.append(" " * 40)
                continue
            pairs = [(high(a, share), high(b, share)) for share in (.5, .9)]
            worst = max(worst, min(abs(math.log(y / x)) for x, y in pairs))
            cells.append(" ".join(f"{x:6.2f} {y:6.2f} {y / x:5.2f}" for x, y in pairs).ljust(40))
        if any(cell.strip() for cell in cells):
            rows.append((worst, f"{kind:32} {cells[0]}  {cells[1]}"))
    for _, row in sorted(rows, reverse=True):
        print(row.rstrip())


if __name__ == "__main__":
    main()
