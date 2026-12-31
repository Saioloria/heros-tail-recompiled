"""Check what the game tells Discord, without Discord.

    python tools/discord_test.py                 every disc there is, one after another; it takes about two minutes
    python tools/discord_test.py usa             only this one

A stand-in takes the place of the Discord app on a pipe of its own (HT_DISCORD), so nobody's profile changes. The game runs without a
window from the title into Dragon Village. The stand-in hangs up once on the way, and a second game has the setting off. What was
said is printed; something missing or wrong is an error.
"""

import json
import os
import queue
import re
import shutil
import socket
import struct
import sys
import tempfile
import threading
import time

from run import ROOT, start, unpacked

FOLDER = ROOT / "build" / "runs"
APPLICATION = re.search(r'define APPLICATION "(\d*)"', (ROOT / "runtime" / "discord.c").read_text(encoding="utf-8"))[1]
PICTURES = {path.stem for path in (ROOT / "assets" / "discord").glob("*.png")}
HANDSHAKE, FRAME = 0, 1
# Presses that lead from the title into a new game, in milliseconds
TITLE, LEVEL = 9, 34
PADS = [f"{t}:start:80" for t in range(1500, 7000, 500)] + [f"{t}:a:80" for t in range(TITLE * 1000 + 3000, LEVEL * 1000, 700)]


class StandIn:
    """Answers like the Discord app and keeps what it was told: an activity, or "gone"."""

    def __init__(self, folder, name):
        self.start = rf"\\.\pipe\ht-test-{name}-" if os.name == "nt" else f"{folder}/"
        self.said, self.hang_up = queue.Queue(), False
        self.ready = threading.Event()
        threading.Thread(target=self.serve, daemon=True).start()
        self.ready.wait(10)

    def connections(self):
        """Files to read from and write to, one after another."""
        path = self.start + "discord-ipc-0"
        if os.name == "nt":
            import _winapi
            import msvcrt
            while True:
                pipe = _winapi.CreateNamedPipe(path, _winapi.PIPE_ACCESS_DUPLEX, _winapi.PIPE_WAIT, 1, 65536, 65536, 0, 0)
                self.ready.set()
                try:
                    _winapi.ConnectNamedPipe(pipe)
                except OSError as error:
                    if error.winerror != _winapi.ERROR_PIPE_CONNECTED:
                        raise
                yield os.fdopen(msvcrt.open_osfhandle(pipe, os.O_BINARY), "r+b", buffering=0)
        listener = socket.socket(socket.AF_UNIX)
        listener.bind(path)
        listener.listen()
        self.ready.set()
        while True:
            yield listener.accept()[0].makefile("rwb", buffering=0)

    def serve(self):
        for pipe in self.connections():
            try:
                while (message := self.read(pipe)) is not None:
                    kind, body = message
                    if kind == HANDSHAKE:
                        if body != {"v": 1, "client_id": APPLICATION}:
                            self.said.put(f"wrong handshake {body}")
                        self.write(pipe, {"cmd": "DISPATCH", "evt": "READY", "data": {"v": 1}})
                    else:
                        self.said.put(body["args"]["activity"])
                        self.write(pipe, {"cmd": body["cmd"], "evt": None, "nonce": body["nonce"]})
                    if kind == FRAME and self.hang_up:
                        self.hang_up = False
                        break
            except OSError:
                pass
            try:
                pipe.close()
            except OSError:
                pass
            self.said.put("gone")

    @staticmethod
    def read(pipe):
        def exactly(size):
            data = b""
            while len(data) < size:
                if not (part := pipe.read(size - len(data))):
                    return None
                data += part
            return data
        if not (head := exactly(8)):
            return None
        kind, length = struct.unpack("<II", head)
        return kind, json.loads(exactly(length).decode("utf-8"))

    @staticmethod
    def write(pipe, body):
        data = json.dumps(body).encode()
        pipe.write(struct.pack("<II", FRAME, len(data)) + data)


def keep(game, path):
    with open(path, "w", encoding="utf-8") as log:
        for line in game.stdout:
            log.write(line)


def play(version, name, on):
    """A game and the stand-in it talks to."""
    folder = FOLDER / f"discord-{version}{name}"
    shutil.rmtree(folder, ignore_errors=True)
    (folder / "user").mkdir(parents=True)
    # The path of a pipe may not be longer than about 100 characters.
    stand_in = StandIn(tempfile.mkdtemp(prefix="ht"), f"{os.getpid()}-{version}{name}")
    env = {"HT_DISCORD": stand_in.start, "HT_START_MAP": "0x01000037", "HT_SKIP": 1, "RECOMP_PAD_SCRIPT": ",".join(PADS)}
    game = start(version, folder, ["--skip-intro", "1", "--language", "1", "--discord", str(on)], env, shots=False)
    threading.Thread(target=keep, args=(game, folder / "run.log"), daemon=True).start()
    return game, stand_in


def check(version):
    game, stand_in = play(version, "", 1)
    off, silent = play(version, "-off", 0)

    def told(what, right, seconds):
        """The next thing the stand-in hears that is `right`."""
        end = time.monotonic() + seconds
        heard = []
        while time.monotonic() < end:
            try:
                said = stand_in.said.get(timeout=max(.1, end - time.monotonic()))
            except queue.Empty:
                break
            line = said if isinstance(said, str) else f"{said.get('details')} | {said.get('state')} | {said['assets'].get('small_image')}"
            print(f"{version}: {line}", flush=True)
            heard.append(line)
            if right(said):
                return said
        raise SystemExit(f"{version}: {what} was never said, but {heard}")

    def activity(test):
        return lambda said: isinstance(said, dict) and test(said)

    try:
        first = told("the title", activity(lambda said: said["details"] == "In the main menu" and "state" not in said), 30)
        if first["assets"]["large_image"] not in PICTURES or not 0 <= time.time() - first["timestamps"]["start"] < 60:
            raise SystemExit(f"{version}: {first}")
        seen = {}
        stand_in.hang_up = True
        told("the level", activity(lambda said: said["details"] == "Dragon Village" and said["assets"]["small_image"] in PICTURES), 50)
        told("the end of a connection", lambda said: said == "gone", 10)
        # A new game has nothing yet, and each of the four has its turn.
        while len(seen) < 4:
            said = told("all four", activity(lambda said: said["assets"].get("small_image") not in seen), 50)
            seen[said["assets"]["small_image"]] = said["state"]
        wanted = {"progress": "0 % done", "light-gem": "Light Gems: 0 of 100", "dark-gem": "Dark Gems: 0 of 40", "egg": "Dragon Eggs: 0 of 80"}
        if seen != wanted:
            raise SystemExit(f"{version}: {seen}")
        if not silent.said.empty():
            raise SystemExit(f"{version}: with the setting off it said {silent.said.get()}")
    finally:
        game.kill()
        off.kill()
    print(f"{version}: as it should be")


def main():
    versions = sys.argv[1:] or unpacked()
    if not versions:
        raise SystemExit("no disc is unpacked in work/")
    # Four games at once can be too slow for the presses.
    for version in versions:
        check(version)


if __name__ == "__main__":
    main()
