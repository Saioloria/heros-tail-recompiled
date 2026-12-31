"""Play every level and do all a figure can do there, to find what the list of shaders lacks.

    python tools/shader_runs.py europe                   every level, three at a time, about 15 minutes
    python tools/shader_runs.py usa --only Swamp Ice     the ones with one of these words in their name
    python tools/shader_runs.py europe --style 1         in Awakened, to see whether it lacks something there
    python tools/shader_runs.py usa --places 18 --other  at twice as many places, and at those the run without --other leaves out
    python tools/shader_runs.py europe --scenes          let the scenes play that a level begins with, instead of going anywhere
    python tools/shader_runs.py europe usa --menus       the shop, the pause menu and the atlas, once for each disc
    python tools/shader_list.py build/runs/shaders       then this adds what was found

`levels.py` only looks at where a level begins. Here the figure is put to several places of each level, beside enemies, chests, pads and
dark crystals, and breathes fire, lightning, ice and water there, charges, jumps, glides and turns round. build/runs/shaders/<version>/<number>/
has a shaders.bin with what the game needed and the list did not have, and the log.
"""

import argparse
import concurrent.futures
import re
import shutil
import subprocess
import sys
import threading

from levels import levels
from program import VERSIONS
from run import ROOT, start

FOLDER = ROOT / "build" / "runs" / "shaders"
# The figure is there, how long it stays at a place, and the length of a round of all it can do
FIRST, STAYS = 14, 5
# Classes with something that shines, breaks or fights beside them
WORDS = ["Gnorc", "Sentry", "Enem", "StartPoint", "ShopPad", "Chest", "Vase", "Xtal", "Morph", "Fodder", "NPC", "Thief", "Egg", "Lava", "Fire", "Pole",
         "Water", "Cannon", "Boss", "Golem", "Imp", "Rhyno", "Ice", "Club"]
EMPTY = 16
SCENES = 75
# The menus are looked at in the Dragon Swamp, whose first shop pad is one that opens the shop
MENUS, SHOP = 21, (197.8, -22.1, 471.1)


def spots(version, code, count, other):
    """Places beside such things, spread over the level."""
    text = subprocess.run([sys.executable, ROOT / "tools" / "places.py", version, code.split(":")[0], *WORDS], stdout=subprocess.PIPE, text=True, check=True).stdout
    found = re.findall(r"^\s+\S+\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)$", text, re.M)
    return [(float(x) + 1.5, float(y) + 1, float(z) + 1.5) for x, y, z in found[len(found) // count // 2 if other else 0::max(1, len(found) // count)][:count]]


def presses(end):
    script = [(t, "start", 80) for t in range(1500, 9000, 500)] + [(3000 + 200 * i, "a", 80) for i in range(50)]
    for i, t in enumerate(range(FIRST * 1000, end * 1000, STAYS * 1000)):
        breath = ("left", "up", "right", "down")[i % 4]
        script += [(t + 300, breath, 80), (t + 500, "x", 900), (t + 1500, "lup", 900), (t + 1700, "a", 120), (t + 2000, "a", 500), (t + 2600, "b", 700),
                   (t + 3400, "a", 100), (t + 3700, "y", 200), (t + 4000, "r", 500), (t + 4100, "x", 400), (t + 4600, "l", 200)]
    return ",".join(f"{t}:{button}:{long}" for t, button, long in sorted(script))


def menu_presses():
    """The shop, the pause menu with its options and the question before it ends, never answered with yes, and the atlas."""
    script = [(t, "start", 80) for t in range(1500, 9000, 500)] + [(3000 + 200 * i, "a", 80) for i in range(110)]
    script += [(38000, "y", 150), (58000, "start", 80), (82000, "start", 80), (84000, "back", 80)]
    for start_at, end, step, row in ((44000, 52000, 1100, "right left right a a"), (60000, 78000, 800, "down a down right down up b down a b"),
                                     (86500, 104000, 800, "x right down a left up y")):
        script += [(t, row.split()[i % len(row.split())], 80) for i, t in enumerate(range(start_at, end, step))]
    script += [(t + 500 * i, "b", 80) for t in (52500, 78500) for i in range(6)]
    return 106, ",".join(f"{t}:{button}:{long}" for t, button, long in sorted(script))


def play(version, level, args):
    number, code, name = level
    folder = FOLDER / version / f"{number:02}"
    if folder.exists():
        shutil.rmtree(folder)
    (folder / "user").mkdir(parents=True)
    # A minigame has a figure of its own, which stays where it is
    places = [] if args.scenes or args.menus or re.search("MiniGame|MR1_|Credits", name) else spots(version, code, args.places, args.other)
    end = FIRST + STAYS * max(len(places), 6)
    env = {"HT_START_MAP": code, "HT_SKIP": "1", "HT_LEARNED": "0x1C0F1", "RECOMP_PAD_SCRIPT": presses(end)}
    if args.scenes:
        end = FIRST + SCENES
        env = {"HT_START_MAP": code, "RECOMP_PAD_SCRIPT": presses(FIRST) + "".join(f",{t}000:a:80" for t in range(FIRST + 6, end, 6))}
    if args.menus:
        end, env["RECOMP_PAD_SCRIPT"] = menu_presses()
        env |= {"HT_MENUS": "1", "HT_PLACE": ",".join(f"{t}:{SHOP[0]}:{SHOP[1]}:{SHOP[2]}" for t in (33000, 33400))}
    elif places:
        env["HT_PLACE"] = ",".join(f"{(FIRST + STAYS * i) * 1000 + late}:{x:.1f}:{y:.1f}:{z:.1f}" for i, (x, y, z) in enumerate(places) for late in (0, 250))
    process = start(version, folder, ["--mute", "--skip-intro", "1", "--frame-rate", "60", "--widescreen", "1", "--style", str(args.style)], env, args.preset, shots=False)
    timer = threading.Timer(end, process.kill)
    timer.start()
    log = process.stdout.read()
    process.wait()
    said = "ended by itself, " if timer.is_alive() else ""
    timer.cancel()
    (folder / "run.log").write_text(log, encoding="utf-8")
    known = folder / "user" / "shaders.bin"
    size = known.stat().st_size - EMPTY
    known.rename(folder / "shaders.bin")
    shutil.rmtree(folder / "user")
    if args.menus:
        said += f"menus seen: {', '.join(sorted(set(re.findall(r'GUI_ShopList|GUI_PauseMenu|OptionsMenu|GUI_StatusItem', log))))}, "
    print(f"{version:6} {number:3} {name:38} {said}{f'{size} bytes new' if size else 'nothing new'}", flush=True)
    return size


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("versions", nargs="+", choices=VERSIONS)
    parser.add_argument("--only", nargs="+", default=[], metavar="WORD")
    parser.add_argument("--style", type=int, default=0)
    parser.add_argument("--places", type=int, default=9)
    parser.add_argument("--other", action="store_true")
    parser.add_argument("--scenes", action="store_true")
    parser.add_argument("--menus", action="store_true")
    parser.add_argument("--jobs", type=int, default=3, help="games at once, two cores each")
    parser.add_argument("--preset", default="release", help="which build of the program")
    args = parser.parse_args()
    chosen = [level for level in levels() if not args.only or any(w.lower() in level[2].lower() for w in args.only)]
    if args.menus:
        chosen = [level for level in chosen if level[0] == MENUS]
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        sizes = list(pool.map(lambda job: play(*job, args), [(v, level) for v in args.versions for level in chosen]))
    return 1 if any(sizes) else 0


if __name__ == "__main__":
    sys.exit(main())
