"""Do with recomplauncher.json what RecompLauncher does, without it and without a window.

    python tools/recomplauncher_test.py                    every case, on the first disc in work/
    python tools/recomplauncher_test.py usa prepare        only this, on this disc
    python tools/recomplauncher_test.py usa again play     these, with what `prepare` left
    python tools/recomplauncher_test.py --program DIR      with the program of an unpacked package

`wrong` offers files that are no disc. `updates` opens our launcher, which must not look for a new version then.
`prepare` sets a disc up, is cancelled on the way and goes on; it compiles the whole game. `again` asks for the same once
more, with and without the copy, and after an update. `play` starts the game with a setting changed from outside. `measure` plays as somebody new
does: the computer is measured in our window, which stays hidden here, nobody answers its question, and the game begins all the same; it takes two minutes.
Everything is written into build/recomplauncher-test/<version>, which goes away after every case.
"""

import argparse
import http.server
import json
import os
import re
import shutil
import signal
import subprocess
import threading
import time
from pathlib import Path

from launcher_test import PROGRAMS, SUFFIX, image_of
from run import ROOT, take_version

MANIFEST = json.loads((ROOT / "recomplauncher.json").read_text(encoding="utf-8"))
CASES = ["wrong", "updates", "prepare", "again", "play", "measure"]
LOG = "heros-tail-recompiled.log"


def need(condition, what):
    if not condition:
        raise SystemExit(f"recomplauncher_test: {what}")


class Player:
    """The launcher's side. {data} belongs to the game; `home` is where a system would keep its data otherwise."""

    def __init__(self, program, place):
        self.program, self.data, self.home = program, place / "game data", place / "home"
        self.home.mkdir(parents=True, exist_ok=True)
        self.data.mkdir(parents=True, exist_ok=True)
        ours = {key: value for key, value in os.environ.items() if not key.startswith(("HT_", "RECOMP", "APPIMAGE"))}
        homes = dict.fromkeys(("HOME", "XDG_DATA_HOME", "LOCALAPPDATA"), str(self.home))
        self.environment = {**ours, **homes, "HT_HIDE_WINDOW": "1", "RECOMPLAUNCHER": "1", "RECOMPLAUNCHER_DATA": str(self.data)}

    def start(self, part, copy=None, more=()):
        """The arguments of `start` or `prepare`. Without a copy those that name it are left out."""
        arguments = [argument.replace("{data}", str(self.data)).replace("{input:game}", str(copy))
                     for argument in MANIFEST[part]["args"] if copy or "{input:game}" not in argument]
        return subprocess.Popen([self.program, *arguments, *more], cwd=self.program.parent, stdin=subprocess.DEVNULL,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace",
                                env=self.environment, start_new_session=os.name != "nt")

    def finish(self, part, copy=None):
        process = self.start(part, copy)
        lines = process.communicate(timeout=900)[0].splitlines()
        return process.returncode, lines

    def is_done(self):
        return all(Path(path.replace("{data}", str(self.data))).is_file() for path in MANIFEST["prepare"]["done"])

    def log(self):
        path = self.data / LOG
        return path.read_text(encoding="utf-8", errors="replace") if path.is_file() else ""


def cancel(process):
    """The program and all it started, at once."""
    if os.name == "nt":
        subprocess.run(["taskkill", "/T", "/F", "/PID", str(process.pid)], capture_output=True)
    else:
        os.killpg(process.pid, signal.SIGKILL)
    process.communicate(timeout=20)


def case_wrong(player, version):
    for wrong in (ROOT / "README.md", ROOT / "no-such-file.iso", ROOT / "docs"):
        code, lines = player.finish("prepare", wrong)
        need(code and lines[-1].startswith("wrong-input game "), f"{wrong.name}: code {code}, {lines[-1:]}")
        need(not player.is_done(), f"{wrong.name} was refused and counts as ready")
        print(f"  {wrong.name}: {lines[-1][17:]}")
    code, _ = player.finish("start")
    need(str(code) in MANIFEST["exit_codes"], f"played without a disc, code {code}")


def case_updates(player, version):
    asked = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            asked.append(self.path)
            self.send_error(404)

        def log_message(self, *unused):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    script = player.home / "script.txt"
    script.write_text("until main\nuntil looked\nwait 500\nquit\n", encoding="utf-8")
    for managed in ("1", "0"):
        asked.clear()
        ended = subprocess.run([player.program], cwd=player.home, timeout=120, capture_output=True, env={
            **player.environment, "RECOMPLAUNCHER": managed, "HT_LAUNCHER_SCRIPT": str(script),
            "HT_UPDATE_URL": f"http://127.0.0.1:{server.server_port}"})
        need(ended.returncode == 0, f"our launcher ended with {ended.returncode}")
        need(player.log(), "our launcher did not take the folder from RECOMPLAUNCHER_DATA")
        need(bool(asked) == (managed == "0"), f"RECOMPLAUNCHER={managed}: asked for {asked or 'nothing'}")
    server.shutdown()


def case_prepare(player, version):
    image, seen = image_of(version), 0.0
    process = player.start("prepare", image)
    for line in process.stdout:
        if line.startswith("progress "):
            now = float(line.split()[1])
            need(now >= seen, f"goes back from {seen} to {now}")
            seen = now
        if seen > 0.4:
            break
    need(seen > 0.4, "ended before it could be cancelled")
    cancel(process)
    need(not player.is_done(), "cancelled, and counts as ready")
    begin = time.monotonic()
    code, lines = player.finish("prepare", image)
    need(code == 0 and player.is_done(), f"after Cancel: code {code}, {lines[-3:]}")
    print(f"  goes on after Cancel: {time.monotonic() - begin:.0f} s")


def case_again(player, version):
    image = image_of(version)
    need(player.is_done(), "the case again needs prepare before it")
    for what, copy, updated in (("with the copy", image, False), ("without the copy", None, False),
                                ("after an update, with the copy", image, True),
                                ("after an update, without the copy", None, True)):
        if updated:
            (player.data / "prepared.txt").write_text(f"0000000 {version}\n", encoding="utf-8")
        begin = time.monotonic()
        code, lines = player.finish("prepare", copy)
        need(code == 0 and player.is_done() and lines[-1].startswith("progress 1.000 "), f"{what}: {code}, {lines[-3:]}")
        print(f"  {what}: {time.monotonic() - begin:.1f} s, {lines[-1][15:]}")


def case_play(player, version):
    need(player.is_done(), "the case play needs prepare before it")
    settings = player.data / "settings.ini"
    # As it writes a key, in the style of the file, and one without blanks, as in a file it makes itself.
    text = re.sub(r"(?m)^render-scale = .*$", "render-scale = 2", settings.read_text(encoding="utf-8"))
    settings.write_text(re.sub(r"(?m)^widescreen = .*$", "widescreen=1", text), encoding="utf-8")
    (player.data / LOG).unlink(missing_ok=True)
    process = player.start("start", more=["--headless", "--mute"])
    # Unread, it would fill up and stop the game.
    threading.Thread(target=process.stdout.read, daemon=True).start()
    end = time.monotonic() + 60
    while time.monotonic() < end and process.poll() is None and "SetDisplayMode" not in player.log():
        time.sleep(0.2)
    running = process.poll() is None
    if os.name == "nt":
        cancel(process)
    else:
        os.killpg(process.pid, signal.SIGKILL)
        process.wait()
    text = player.log()
    need(running and "SetDisplayMode" in text, f"the game did not get to its picture:\n{text[-1500:]}")
    need(f"[BOOT] {version} version" in text, "another disc was played")
    need(re.search(r"\] settings: .* widescreen 1 .*render-scale 2 ", text), "the settings did not arrive")


def begins(player, seconds):
    """Whether Play gets to the game by itself, and what the log says then."""
    (player.data / LOG).unlink(missing_ok=True)
    process = player.start("start", more=["--mute"])
    threading.Thread(target=process.stdout.read, daemon=True).start()
    end = time.monotonic() + seconds
    while time.monotonic() < end and process.poll() is None and "[game]" not in player.log():
        time.sleep(0.5)
    time.sleep(5)
    running = process.poll() is None and "[game]" in player.log()
    cancel(process)
    return running, player.log()


def case_measure(player, version):
    need(player.is_done(), "the case measure needs prepare before it")
    settings = player.data / "settings.ini"

    def write(**values):
        text = settings.read_text(encoding="utf-8")
        for name, value in values.items():
            text = re.sub(rf"(?m)^{name.replace('_', '-')} = .*$", f"{name.replace('_', '-')} = {value}", text)
        settings.write_text(text, encoding="utf-8")

    fresh = {"profile": 1, "style_asked": 0, "auto_scale": 0, "awakened_scale": 0, "render_scale": 1, "anti_aliasing": 1, "anisotropy": 1, "style": 0}
    write(**fresh)
    running, text = begins(player, 200)
    need("measuring for a screen" in text and "[MEASURE] done" in text, f"nobody was measured:\n{text[-1500:]}")
    need(running, f"the game did not follow by itself:\n{text[-1500:]}")
    need(re.search(r"(?m)^style-asked = 1$", settings.read_text(encoding="utf-8")), "it would be asked again")
    running, text = begins(player, 30)
    need(running and "measuring for a screen" not in text, "measured a second time")
    write(measure_next=1)
    process = player.start("start", more=["--mute"])
    time.sleep(8)
    cancel(process)
    need("measuring for a screen" in player.log(), "Graphics Test did not begin")
    need(re.search(r"(?m)^measure-next = 0$", settings.read_text(encoding="utf-8")), "it would be measured at every start")
    # A file from v0.1.4, which knew neither of the two: with the Xbox's picture, and with one that somebody chose.
    for scale, wanted in ((1, True), (3, False)):
        write(**fresh | {"render_scale": scale})
        text = re.sub(r"(?m)^(profile|style-asked) = .*\n", "", settings.read_text(encoding="utf-8"))
        settings.write_text(text, encoding="utf-8")
        process = player.start("start", more=["--mute"])
        time.sleep(8)
        cancel(process)
        need(("measuring for a screen" in player.log()) == wanted, f"an old file with resolution {scale} was {'not ' * wanted}measured")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("cases", nargs="*", metavar="[VERSION] CASE", help=", ".join(CASES))
    parser.add_argument("--program", type=Path, default=PROGRAMS, help="the folder with the program")
    args = parser.parse_args()
    version, cases = take_version(args.cases)
    need(set(cases) <= set(CASES), f"the cases are {', '.join(CASES)}")
    place = ROOT / "build" / "recomplauncher-test" / version
    if not cases or "prepare" in cases:
        shutil.rmtree(place, ignore_errors=True)
    program = args.program.resolve() / f"heros-tail-recompiled{SUFFIX}"
    beside = {path.name: path.stat().st_mtime_ns for path in program.parent.iterdir()}
    player = Player(program, place)
    for case in cases or CASES:
        begin = time.monotonic()
        print(case, flush=True)
        globals()[f"case_{case}"](player, version)
        print(f"  fine, {time.monotonic() - begin:.0f} s", flush=True)
    written = [path.name for path in program.parent.iterdir() if beside.get(path.name) != path.stat().st_mtime_ns]
    need(not written, f"written beside the program: {written}")
    elsewhere = [path.name for path in player.home.rglob("*") if re.search("heros.tail", path.name, re.IGNORECASE)]
    need(not elsewhere, f"written outside the game's folder: {elsewhere}")
    if not cases:
        shutil.rmtree(place)


if __name__ == "__main__":
    main()
