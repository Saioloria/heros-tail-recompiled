"""Look at every level with one part of the style Awakened and without it, in the same run.

    python tools/compare_part.py light europe                 every level where it begins, three games at a time
    python tools/compare_part.py sun usa --only Realm2 Boss   the levels with one of these words in their name
    python tools/compare_part.py light usa --settings "--render-scale 2 --anti-aliasing 4"

F10 takes the part away in between, so place and moment are nearly the same. The pictures are in build/runs/parts/, three levels
in a line, with the part above and without it below: PART-VERSION-1.png and so on. What the log complains about, and how much the
part changes the picture, is printed for each level.
"""

import argparse
import concurrent.futures
import re
import shutil
import statistics
import threading

from levels import FAULT, KNOWN, levels
from program import VERSIONS
from run import ROOT, read_bmp, start, write_png

FOLDER = ROOT / "build" / "runs" / "parts"
# Seconds: with the part, F10, without it, the end
WITH, SWITCH, WITHOUT, ENDS = 42, 43, 45, 46.5
IN_A_LINE, LINES = 3, 4


def play(part, version, number, code, settings):
    folder = FOLDER / version / f"{number:02}"
    if folder.exists():
        shutil.rmtree(folder)
    (folder / "user").mkdir(parents=True)
    pads = [f"{t}000:start" for t in range(2, 17)] + [f"{7500 + 1000 * i}:a" for i in range(26)]
    env = {"HT_START_MAP": code, "HT_SKIP": "1", "RECOMP_PAD_SCRIPT": ",".join(pads), "HT_KEYS": f"{SWITCH}000:F10:80",
           "HT_GPU_FRAMES": f"{WITH}:1,{WITHOUT}:1"}
    process = start(version, folder, ["--mute", "--skip-intro", "1", f"--style-{part}", "0", "--style", "1", *settings.split()], env)
    timer = threading.Timer(ENDS, process.kill)
    timer.start()
    log = process.stdout.read()
    process.wait()
    ended = timer.is_alive()
    timer.cancel()
    shutil.rmtree(folder / "user")
    for shot in folder.glob("shot-*.bmp"):
        shot.unlink()
    said = sorted({line.strip()[:110] for line in log.splitlines()
                   if (FAULT.search(line) and not KNOWN.search(line)) or "shader: ERROR" in line})
    if ended:
        said.append("ended by itself")
    (folder / "run.log").write_text(log, encoding="utf-8")
    pictures = [folder / f"frame-{second:03}-0000.bmp" for second in (WITH, WITHOUT)]
    if not all(p.exists() for p in pictures):
        return said + ["no pictures"], None
    return said, [read_bmp(p) for p in pictures]


def change(pictures):
    """How much brighter the part makes the picture, and how many of its places differ clearly."""
    (_, with_it), (_, without) = pictures
    pairs = [(a[i:i + 3], b[i:i + 3]) for a, b in zip(with_it[::8], without[::8]) for i in range(0, len(a) - 2, 24)]
    light = [statistics.mean(sum(p[side]) / 3 for p in pairs) for side in (0, 1)]
    return light[0] - light[1], 100 * statistics.mean(max(abs(x - y) for x, y in zip(*p)) > 12 for p in pairs)


def smaller(rows, wide):
    step = max(1, len(rows[0]) // 3 // wide)
    return [b"".join(row[x:x + 3] for x in range(0, 3 * step * wide, 3 * step)) for row in rows[::step]]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("part", help="as in runtime/style_parts.h")
    parser.add_argument("versions", nargs="+", choices=VERSIONS)
    parser.add_argument("--only", nargs="+", default=[], metavar="WORD")
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--settings", default="--anti-aliasing 4")
    args = parser.parse_args()
    wanted = [level for level in levels() if not args.only or any(word.lower() in level[2].lower() for word in args.only)]
    for version in args.versions:
        done = []
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            games = [pool.submit(play, args.part, version, number, code, args.settings) for number, code, _ in wanted]
            for (number, _, name), game in zip(wanted, games):
                said, pictures = game.result()
                if pictures:
                    done.append(pictures)
                    brighter, differs = change(pictures)
                    said.insert(0, f"{brighter:+.1f} of 255, {differs:.0f} % of the picture")
                    said.insert(0, f"sheet {(len(done) - 1) // (IN_A_LINE * LINES) + 1}, place {(len(done) - 1) % (IN_A_LINE * LINES) + 1}")
                print(f"{version} {number:3} {name}: {'; '.join(said)}", flush=True)
        for sheet in range(0, len(done), IN_A_LINE * LINES):
            lines = []
            for at in range(sheet, min(sheet + IN_A_LINE * LINES, len(done)), IN_A_LINE):
                for side in (0, 1):
                    lines += [b"".join(row) for row in zip(*(smaller(p[side][1], 640) for p in done[at:at + IN_A_LINE]))]
            wide = max(map(len, lines))
            picture = FOLDER / f"{args.part}-{version}-{sheet // (IN_A_LINE * LINES) + 1}.png"
            write_png(picture, wide // 3, [line.ljust(wide, b"\0") for line in lines])
            print(picture.relative_to(ROOT))


if __name__ == "__main__":
    main()
