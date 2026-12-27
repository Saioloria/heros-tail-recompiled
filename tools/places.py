"""List where the objects of a level are, by the names of their classes.

    python tools/places.py europe 0x01000039              how many of each class
    python tools/places.py europe 0x01000039 Pole Water   those with one of these words in their name, with their places
    python tools/places.py usa all PoleGrab               which levels have them

The places are read from the disc in work/ (docs/game-notes/saved-games.md#objects). Which class a kind of object has, only the
running game knows: one short run with HT_OBJECT_KINDS=1 writes that down in build/runs/kinds/. HT_PLACE puts the figure there.
"""

import argparse
import collections
import re
import struct

from levels import NOTES
from program import VERSIONS
from save_layout import FOLDER, follow, run
from textures import archive

LEVEL = re.compile(r"\| \d+ \| `(0x[0-9A-F]{8})(?::0x[0-9A-F]{8})?` \| (.+?) \|")


def classes(version, preset):
    log = FOLDER / version / "run.log"
    if not log.exists():
        run(version, preset)
    return {(int(a, 16), int(b, 16)): name for a, b, name in re.findall(r"^\[KIND\] (\w+) (\w+) \d+ (\w+)", log.read_text(encoding="utf-8"), re.M)}


def objects(version, level, names):
    """Class and place of each object. A level says 0x42000001 and the like for any object of a kind."""
    data = archive(version, level)
    first = follow(data, 0x88)
    any_of = {kind: name for (kind, _), name in reversed(names.items())}
    for i in range(struct.unpack_from("<h", data, 0x84)[0]):
        _, _, at, _ = struct.unpack_from("<4I", data, first + 16 * i)
        table = follow(data, at + 0x58)
        if table is None:
            continue
        rows, kinds = follow(data, table + 4), follow(data, table + 0xC)
        for k in range(struct.unpack_from("<i", data, table)[0]):
            row = follow(data, rows + 8 * k)
            kind = struct.unpack_from("<II", data, kinds + 16 * struct.unpack_from("<H", data, row)[0])
            yield names.get(kind) or any_of.get(kind[0], f"{kind[0]:08X}"), struct.unpack_from("<3f", data, row + 0xC)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("version", choices=VERSIONS)
    parser.add_argument("level", help="its hash, or all")
    parser.add_argument("words", nargs="*")
    parser.add_argument("--preset", default="release", help="which build of the program")
    args = parser.parse_args()
    names = classes(args.version, args.preset)
    for level, title in LEVEL.findall(NOTES.read_text(encoding="utf-8")):
        if args.level != "all" and int(args.level, 16) != int(level, 16):
            continue
        try:
            found = [o for o in objects(args.version, int(level, 16), names) if not args.words or any(word in o[0] for word in args.words)]
        except KeyError:
            continue        # a level of the developers, whose archive is not on the disc
        if found:
            count = collections.Counter(name for name, _ in found)
            print(level, title + ":", ", ".join(f"{n} {name}" for name, n in count.most_common()))
        if args.level != "all" and args.words:
            for name, place in found:
                print(f"    {name:32} {place[0]:9.2f} {place[1]:9.2f} {place[2]:9.2f}")


if __name__ == "__main__":
    main()
