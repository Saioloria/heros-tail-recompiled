"""Try the folder `portable` beside the program, and the switch in the launcher that moves everything there and back.

    python tools/portable_test.py                    the program that is built
    python tools/portable_test.py --other D:/scratch   with this folder on another drive, where files have to be copied
    ... --only beside there-and-back taken locked copied cancelled full    only these

Without --other, a Mac makes drives of its own for the last three, Linux takes /dev/shm and Windows the folder for temporary
files, when that is on another drive. Nothing of the game is needed: the files that move are made here. The player's own folders are never looked at, as the program is told of others.
The windows stay hidden. Pictures of the box are kept in build/portable-test/.
"""

import argparse
import contextlib
import os
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build" / "portable-test"
NAME = "heros-tail-recompiled"
WINDOWS, MAC = sys.platform == "win32", sys.platform == "darwin"
SUFFIX = ".exe" if WINDOWS else ""
PROGRAM = ROOT / "build" / "release" / "bin" / (NAME + SUFFIX)
USUAL = {"win32": "Heros Tail Recompiled", "darwin": "Library/Application Support/Heros Tail Recompiled"}.get(sys.platform, NAME)
LOGS = (f"{NAME}.log", f"{NAME}-previous.log", "xbox_kernel.log", "settings.ini", "prepared.txt")
SWITCH = ("until main", "wait 100", "choose SETTINGS", "until settings", "wait 100", "choose SYSTEM", "wait 100", "choose PORTABLE", "until portable")
LONG_AGO = 1_000_000_000


class Place:
    """A copy of the program in a folder of its own, and a computer whose player has nothing yet."""

    def __init__(self, name, drive=OUT):
        self.shots, self.beside = OUT / name, drive / f"{name} ü"
        self.shots.mkdir(parents=True)
        self.beside.mkdir(parents=True)
        self.program = self.beside / PROGRAM.name
        shutil.copy2(PROGRAM, self.program)
        self.home, self.portable = self.shots / "home", self.beside / "portable"
        self.home.mkdir()
        self.usual, self.script = self.home / USUAL, self.shots / "script.txt"

    def start(self, *steps):
        self.script.write_text("\n".join(steps) + "\n", encoding="utf-8")
        environment = {key: value for key, value in os.environ.items() if not key.startswith(("HT_", "RECOMPLAUNCHER"))}
        environment |= dict.fromkeys(("HOME", "XDG_DATA_HOME", "LOCALAPPDATA"), str(self.home))
        environment |= {"HT_HIDE_WINDOW": "1", "HT_LAUNCHER_SCRIPT": str(self.script), "RECOMP_MUTE": "1"}
        if not WINDOWS and not MAC:
            environment |= {"SDL_VIDEO_DRIVER": "dummy", "SDL_RENDER_DRIVER": "software"}
        return subprocess.Popen([self.program], env=environment, cwd=self.shots, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def run(self, *steps):
        need(not self.start(*steps).wait(60), "it ended with an error")

    def shot(self, name):
        return f"shot {(self.shots / name).as_posix()}.bmp"

    def switch(self, name, *then):
        """The switch is pressed and "Move" chosen. The program that comes back then has these steps."""
        process = self.start(*SWITCH, "wait 100", self.shot(name), "wait 900", "choose MOVE", "until never")
        picture = self.shots / f"{name}.bmp"
        until(picture.exists, "the box did not come")
        self.script.write_text("\n".join(["until main", "wait 100", *then, self.shot(f"{name}-back"), "wait 100", "quit"]) + "\n", encoding="utf-8")
        need(not process.wait(120), "it ended with an error")
        until((self.shots / f"{name}-back.bmp").exists, "it did not come back")
        until(self.has_ended, "it did not end")

    def has_ended(self):
        """Of the program that another one started. Windows writes into none that runs."""
        if not WINDOWS:
            return subprocess.run(["pgrep", "-f", f"/{self.shots.name} [^/]*/{NAME}"], stdout=subprocess.DEVNULL).returncode == 1
        try:
            self.program.open("r+b").close()
        except OSError:
            return False
        return True


def need(condition, what):
    if not condition:
        raise RuntimeError(what)


def until(ask, what, seconds=60):
    end = time.monotonic() + seconds
    while not ask():
        need(time.monotonic() < end, what)
        time.sleep(0.1)


def fill(folder, megabytes=3):
    """What a player has, as far as it matters here: names, times, a program, folders in folders, one that is empty."""
    piece = os.urandom(1 << 20)
    files = {"Saved games/1 - Dragon Village.spyro": b"level", "Texture packs/Größer/characters/a-0EE31E2C.png": os.urandom(5000),
             "work/europe/Filelist.000": piece * megabytes, "Upscaler/program": b"#!/bin/sh\n", "empty.txt": b""}
    for name, data in files.items():
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        os.utime(path, (LONG_AGO, LONG_AGO))
    (folder / "Upscaler" / "program").chmod(0o755)
    (folder / "Backups").mkdir()
    (folder / "settings.ini").write_text("language = 1\nlauncher-volume = 35\n", encoding="utf-8")


def seen(folder):
    found = {}
    for path in sorted(folder.rglob("*")):
        name = path.relative_to(folder).as_posix()
        if name not in LOGS and not name.startswith("update"):
            about = path.stat()
            found[name] = path.is_dir() or (path.read_bytes(), int(about.st_mtime), about.st_mode & 0o100)
    return found


def log(folder):
    path = folder / LOGS[0]
    return path.read_text(encoding="utf-8", errors="replace") if path.is_file() else ""


def moved(before, old, new):
    need(seen(new) == before, "not everything arrived as it was")
    need(not old.exists(), f"{old} is still there: {[path.name for path in old.rglob('*')][:9]}" if old.exists() else "")
    need("launcher-volume = 35" in (new / "settings.ini").read_text(encoding="utf-8"), "the settings are others")
    need("user folder" in log(new), "it did not come back with the new folder")


def beside(place):
    place.portable.mkdir()
    place.run("until main", "wait 100", "quit")
    need("user folder" in log(place.portable), "the folder beside the program is not used")
    need(not place.usual.exists(), "something was written into the usual folder")


def there_and_back(place):
    fill(place.usual)
    before = seen(place.usual)
    place.switch("there")
    moved(before, place.usual, place.portable)
    place.switch("back")
    moved(before, place.portable, place.usual)


def taken(place):
    """Another copy of the program has its files where these would go."""
    fill(place.portable)
    fill(place.usual, 1)
    before = seen(place.portable), seen(place.usual)
    place.run(*SWITCH, "wait 100", place.shot("taken"), "wait 100", "choose CLOSE", "wait 100", place.shot("closed"), "wait 100", "quit")
    need(before == (seen(place.portable), seen(place.usual)), "something changed")


def locked(place):
    fill(place.usual)
    before = seen(place.usual)
    place.beside.chmod(0o555)
    try:
        place.run(*SWITCH, "wait 100", place.shot("locked"), "wait 100", "choose CLOSE", "wait 100", "quit")
    finally:
        place.beside.chmod(0o755)
    need(before == seen(place.usual) and not place.portable.exists(), "something changed")


def copied(place):
    there_and_back(place)


def cancelled(place):
    fill(place.usual, 1000)
    before = seen(place.usual)
    process = place.start(*SWITCH, "wait 100", place.shot("asked"), "wait 900", "choose MOVE", "wait 20", "choose CANCEL", "wait 1500",
                          place.shot("cancelled"), "wait 100", "quit")
    until((place.shots / "asked.bmp").exists, "the box did not come")
    # For the one that would come back if it was too late to cancel.
    place.script.write_text("until main\nquit\n", encoding="utf-8")
    need(not process.wait(120), "it ended with an error")
    need(place.usual.exists(), "it was moved before it could be cancelled")
    need("moves to" in log(place.usual), "the log has a gap")
    need([path.name for path in place.beside.iterdir()] == [place.program.name], "a piece of the copy was left behind")
    need(before == seen(place.usual), "something changed")


def full(place):
    fill(place.usual, 100)
    before = seen(place.usual)
    place.run(*SWITCH, "wait 100", "choose MOVE", "wait 1500", place.shot("full"), "wait 100", "choose CLOSE", "wait 100", "quit")
    need(before == seen(place.usual) and not place.portable.exists(), "something changed")


@contextlib.contextmanager
def drive(name, megabytes):
    """A small drive of a Mac, where Finder does not show it."""
    image, at = OUT / f"{name}.dmg", OUT / f"drive {name}"
    subprocess.run(["hdiutil", "create", "-quiet", "-size", f"{megabytes}m", "-fs", "APFS", "-volname", name, image], check=True)
    subprocess.run(["hdiutil", "attach", "-quiet", "-nobrowse", "-mountpoint", at, image], check=True)
    try:
        yield at
    finally:
        subprocess.run(["hdiutil", "detach", "-quiet", "-force", at], check=False)
        image.unlink()


def keep_pictures():
    try:
        from PIL import Image
    except ImportError:
        return
    for path in OUT.glob("*/*.bmp"):
        Image.open(path).save(OUT / f"{path.parent.name}-{path.stem}.png")
        path.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--other", type=Path, help="an empty folder on another drive")
    parser.add_argument("--only", nargs="+", metavar="CASE")
    options = parser.parse_args()
    need(PROGRAM.exists(), f"Not built: {PROGRAM}")
    shutil.rmtree(OUT, ignore_errors=True)
    OUT.mkdir(parents=True)
    # Who may do everything can write everywhere, and Windows has no such folders.
    near = [beside, there_and_back, taken] + ([] if WINDOWS or os.geteuid() == 0 else [locked])
    far = [copied, cancelled]
    failed = False

    def tried(case, at):
        name = case.__name__.replace("_", "-")
        if options.only and name not in options.only:
            return name, "left out"
        try:
            case(Place(name, at))
        except (RuntimeError, OSError, subprocess.TimeoutExpired) as error:
            return name, error
        return name, None

    with contextlib.ExitStack() as drives, ThreadPoolExecutor(4) as pool:
        other = options.other
        near_by = Path(tempfile.gettempdir() if WINDOWS else "/dev/shm")
        if not other and MAC:
            other = drives.enter_context(drive("large", 1500))
        elif not other and near_by.is_dir() and near_by.stat().st_dev != OUT.stat().st_dev:
            other = near_by / "portable-test"
            shutil.rmtree(other, ignore_errors=True)
            drives.callback(shutil.rmtree, other, True)
        jobs = [pool.submit(tried, case, OUT) for case in near] + [pool.submit(tried, case, other) for case in far if other]
        if MAC:
            jobs.append(pool.submit(tried, full, drives.enter_context(drive("small", 150))))
        for job in jobs:
            name, error = job.result()
            failed |= bool(error) and error != "left out"
            print(f"{name}: {error or 'as it should be'}", flush=True)
    if not other:
        print("Nothing was copied to another drive: --other names one")
    keep_pictures()
    return failed


if __name__ == "__main__":
    sys.exit(main())
