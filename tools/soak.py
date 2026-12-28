"""Let the game run for a long time and report what grows, slows down, falls silent or stands still.

    python tools/soak.py europe --minutes 60                   Dragon Village, walked through by a script
    python tools/soak.py usa --level 0x0100003A                another level
    python tools/soak.py europe usa --tour 30 --minutes 60     through all levels in one run, 30 seconds each, again and again
    python tools/soak.py usa --settings "--frame-rate 240"     with other settings
    python tools/soak.py --judge build/runs/soak/usa           once more, of what a run left behind

A game that is played has one start and many levels, so what one level leaves behind only shows here. Every ten seconds
the tool writes down the memory the game takes. The log, memory.txt, a picture a minute and the recording of the sound
are in build/runs/soak/<version>/, for a tour in <version>-tour/. An hour of sound takes 700 MB. Needs numpy.
"""

import argparse
import ctypes
import random
import re
import shutil
import sys
import threading
import time
from pathlib import Path

import numpy as np

from levels import FAULT, KNOWN, MENU, TO_LEVEL, levels, presses
from program import VERSIONS
from run import ROOT, convert_pictures, start
from sound import find_holes, read_wav

FOLDER = ROOT / "build" / "runs" / "soak"
STEP = 10            # seconds between two looks at the memory
QUIET = -60          # dB, below it counts as silence
LONG_SILENCE = 20    # seconds
HEARD = 100          # of 32767: what fades away ends in silence, and that is no hole
SETTLES = 12         # seconds after a level begins in which frames may be late
LATE = 50            # ms
# Walks, jumps, glides, charges, breathes fire and looks round. Not BACK: in a minigame that is the pause, with a way to the title
MOVES = ["lup:2500", "lup:900", "lup:1600", "lleft:600", "lright:700", "ldown:500", "a", "a", "lup+a:400", "lup+x:1500",
         "b", "b", "rleft:700", "rright:700", "y:600", "rup:300"]
BEGINS = re.compile(r"\[MAP\] (0x[0-9A-F]{8}:0x[0-9A-F]{8}) begins at ([\d.]+) s")
SLOW = re.compile(r"\[SLOW\] frame \d+ at ([\d.]+) s: ([\d.]+) ms")


def memory(pid):
    """What the system counts for a program, in MB."""
    if sys.platform == "darwin":
        numbers = (ctypes.c_uint64 * 40)()
        if ctypes.CDLL(None).proc_pid_rusage(pid, 2, numbers):
            return 0
        return numbers[9] / 2**20      # ri_phys_footprint, after a UUID and seven numbers
    if sys.platform == "win32":
        numbers = (ctypes.c_size_t * 10)()
        kernel = ctypes.windll.kernel32
        kernel.OpenProcess.restype = ctypes.c_void_p
        handle = ctypes.c_void_p(kernel.OpenProcess(0x1000, False, pid))
        kernel.K32GetProcessMemoryInfo(handle, numbers, ctypes.sizeof(numbers))
        kernel.CloseHandle(handle)
        return numbers[9] / 2**20      # PrivateUsage
    rollup = Path(f"/proc/{pid}/smaps_rollup").read_text()
    return int(re.search(r"^Pss:\s+(\d+)", rollup, re.MULTILINE)[1]) / 1024


def place(version, args):
    return FOLDER / (version + ("-tour" if args.tour else ""))


def tour(first, each, seconds):
    """The levels of the game's own list, over and over."""
    codes = [code for _, code, name in levels() if "Realm" in name or "(MR" in name]
    return ",".join(f"{int(1000 * (first + each * i))}:{codes[(i + 1) % len(codes)]}"
                    for i in range(int((seconds - first) / each)))


def watch(process, folder, seconds, seed):
    """Plays, keeps one picture a minute, and writes the memory down."""
    dice, pad, began = random.Random(seed), folder / "pad.txt", time.monotonic()
    with open(folder / "memory.txt", "w", encoding="utf-8") as out:
        looked = 0
        while process.poll() is None and (now := time.monotonic() - began) < seconds:
            if now > TO_LEVEL + 10:
                with open(pad, "a", encoding="ascii") as live:
                    live.write("\n".join(dice.choices(MOVES, k=5)) + "\n")
            if now - looked >= STEP:
                looked = now
                out.write(f"{now:.0f} {memory(process.pid):.1f}\n")
                out.flush()
                pictures = sorted(folder.glob("shot-*.bmp"))
                for number, picture in enumerate(pictures[:-1]):
                    if int(picture.stem.split("-")[1]) % 60:
                        picture.unlink()
            time.sleep(5)


def soak(version, args):
    folder = place(version, args)
    if folder.exists():
        shutil.rmtree(folder)
    (folder / "user").mkdir(parents=True)
    seconds = 60 * args.minutes
    env = {"HT_START_MAP": args.level, "RECOMP_PAD_SCRIPT": presses(version, 0), "RECOMP_PAD_LIVE": folder / "pad.txt",
           "HT_SLOW_FRAMES": LATE, "HT_SOUND_WAV": folder / "sound.wav", "HT_SKIP": 1}
    if args.tour:
        env["HT_GO"] = tour(MENU[version] + TO_LEVEL + args.tour, args.tour, seconds)
    process = start(version, folder, ["--skip-intro", "1", *args.settings.split()], env, args.preset)
    log = []
    reader = threading.Thread(target=lambda: log.extend(process.stdout))
    reader.start()
    watch(process, folder, seconds, args.seed)
    ended = process.poll()
    process.kill()
    reader.join()
    if ended is not None:
        log.append(f"[SOAK] ended by itself, {ended & 0xffffffff:#x}\n")
    (folder / "run.log").write_text("".join(log), encoding="utf-8")
    convert_pictures(folder)


def grows(folder, begins):
    """The memory of each ten minutes, and for a tour that of each level in each round."""
    looks = np.loadtxt(folder / "memory.txt", ndmin=2)
    said = ["memory in MB, the middle of every ten minutes: "
            + " ".join(f"{np.median(looks[(looks[:, 0] >= t) & (looks[:, 0] < t + 600), 1]):.0f}"
                       for t in range(0, int(looks[-1, 0]), 600))]
    rounds = {}
    for (code, at), (_, end) in zip(begins, [*begins[1:], (None, looks[-1, 0])]):
        there = looks[(looks[:, 0] > at + 5) & (looks[:, 0] < end), 1]
        if len(there):
            rounds.setdefault(code, []).append(float(np.median(there)))
    more = [later - earlier for sizes in rounds.values() for earlier, later in zip(sizes, sizes[1:])]
    if more:
        said.append(f"a round later the same level takes {np.median(more):+.1f} MB, {min(more):+.1f} to {max(more):+.1f}")
    return said


def falls_silent(folder, begins):
    rate, samples = read_wav(folder / "sound.wav")
    count = len(samples) // rate
    loud = np.array([np.sqrt(np.mean(np.square(samples[s * rate:(s + 1) * rate].astype(np.float32)))) for s in range(count)])
    quiet = np.concatenate(([0], 20 * np.log10(loud / 32768 + 1e-9) < QUIET, [0])).astype(np.int8)
    edges = np.flatnonzero(np.diff(quiet))
    said = [f"silent for {end - at} s from {at} s on, {where(begins, at)}"
            for at, end in zip(edges[::2], edges[1::2]) if end - at >= LONG_SILENCE]
    holes = [int(h / rate) for h in find_holes(samples, rate) if np.abs(samples[max(0, h - rate // 1000):h].astype(int)).max() > HEARD]
    minutes = np.bincount([h // 60 for h in holes]) if holes else []
    return [f"{count} s of sound, {len(holes)} holes, by minute: {' '.join(map(str, minutes))}", *said]


def where(begins, at):
    before = [code for code, t in begins if t <= at]
    return f"in {before[-1]}" if before else "before the first level"


def judge(folder):
    log = (folder / "run.log").read_text(encoding="utf-8", errors="replace").splitlines()
    begins = [(m[1], float(m[2])) for line in log if (m := BEGINS.search(line))]
    late = [(float(m[1]), float(m[2])) for line in log if (m := SLOW.search(line))]
    late = [(at, ms) for at, ms in late if begins and all(not b - 5 < at < b + SETTLES for _, b in begins)]
    asked = [float(line.split(" at ")[1].split()[0]) for line in log if "[MAP] on to" in line]
    faults = {}
    for line in log:
        if (FAULT.search(line) or "[SOAK]" in line) and not KNOWN.search(line):
            text = re.sub(r"0x[0-9a-fA-F]+|\d+", "#", line.strip())[:120]
            faults.setdefault(text, [0, line.strip()[:160]])[0] += 1
    print(f"\n== {folder.name}: {len(begins)} times a level began, {len({c for c, _ in begins})} different ones"
          + (f", {len(asked)} asked for, the last one at {asked[-1]:.0f} s" if asked else ""))
    print("  " + "\n  ".join(grows(folder, begins) + falls_silent(folder, begins)))
    print(f"  {len(late)} frames above {LATE} ms while playing"
          + (f", the longest {max(ms for _, ms in late):.0f} ms, by ten minutes: "
             + " ".join(map(str, np.bincount([int(at / 600) for at, _ in late]))) if late else ""))
    pictures = [path.read_bytes() for path in sorted(folder.glob("shot-*.png"))]
    still = sum(a == b for a, b in zip(pictures, pictures[1:]))
    print(f"  {len(pictures)} pictures, a minute apart" + (f", {still} the same as the one before" if still else ""))
    for count, line in sorted(faults.values(), reverse=True)[:20]:
        print(f"  {count:5}x {line}")
    return bool(faults)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("versions", nargs="*", choices=[*VERSIONS, []])
    parser.add_argument("--minutes", type=float, default=30)
    parser.add_argument("--level", default="0x01000037", help="where a new game begins (docs/game-notes/levels.md)")
    parser.add_argument("--tour", type=float, default=0, metavar="SECONDS", help="how long to stay in each level")
    parser.add_argument("--settings", default="", help="more options for the program, in one word")
    parser.add_argument("--preset", default="release", help="which build of the program")
    parser.add_argument("--seed", type=int, default=1, help="another one walks another way")
    parser.add_argument("--judge", type=Path, nargs="+", default=[], metavar="FOLDER")
    args = parser.parse_args()

    if args.judge:
        return max(judge(folder) for folder in args.judge)
    threads = [threading.Thread(target=soak, args=(version, args)) for version in args.versions]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()
    return max((judge(place(version, args)) for version in args.versions), default=0)


if __name__ == "__main__":
    sys.exit(main())
