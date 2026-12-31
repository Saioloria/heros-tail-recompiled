"""Make a saved game with everything done out of any other one, for tests of the last levels and of what comes after them.

    python tools/finished_save.py FROM.sav TO.sav
    python tools/finished_save.py --check SOME.sav      compare what a real game left behind with what this tool would write

It needs the disc of that saved game in work/ and writes only TO.sav. All objects of the levels are found, opened, freed or
destroyed, all tasks done, every shop pad stepped on, 100 %. What a finished object looks like in a saved game is in
docs/game-notes/saved-games.md#finished-objects.
"""

import argparse
import collections
import struct
import sys
import time
import zlib
from pathlib import Path

from levels import levels
from places import classes
from save_layout import bits, follow, known
from textures import archive

HEADER, STATE = 0x180, 0xB248
MAPS = {0x427FB6DA: "europe", 0x427FB5C2: "usa"}
EXPLORED = {"europe": 12300, "usa": 12020}      # bits, before those of the places and the levels
ATLAS = 20                                      # maps, two bits each: was there, the teleporter goes there
MARKS, MARK_SIZE, MARKS_MOST = 0x10, 32, 256
FIGURES, TASKS, BITS, USED, RECORDS, RECORD_SIZE = 0x2028, 0x2144, 0x21A0, 0x61A0, 0x6428, 100
VISITED, FIRST, COUNT, NONE = 0x58, 0x5C, 0x60, 0x7FFFFFFF
LEVELS = [*range(20, 26), *range(27, 49)]       # without the minigames, whose objects come anew every time
HOME = 22
LAST_TASK, CREDITS = 0x19B, (0x156, 0x157)      # the credits set and clear these two themselves
SHOP_PADS = (0x4A000012, 0x4A00000B)
EGGS, EGG_KINDS, EGGS_OF_A_KIND = 0x4200004D, 8, 10
LEARNED = 0x3C0F5
ITEMS = (0x10, 0x14, 0x18, 0x1C, 0x20)          # each how many, how many fit, how many can ever fit
GEMS = 50000

# The first bit is that the object is there, the others what its class keeps, lowest flag last.
DONE, ON, OFF = 0b11, 0b101, 0b011
FINISHED = {name: DONE for name in (
    "DarkXtal", "DarkGemShards", "LightXtal", "DragonEgg", "SingleGem", "GemChain", "FireWorks", "MorphEnvControl",
    "MetalChest", "ExplosiveChest", "Vase", "SmashBoulderICE", "DestroyMe", "FireBreathPickup", "ElecBreathPickup",
    "MrFreeze", "R4D_LaserSentinal", "R4E_AssemblyController", "R4E_WWRPlatformController",
    "XSEItemHandler_GnastyGnorc", "XSEItemHandler_Red", "XSEItemHandler_MechaRed")}
FINISHED |= {name: 0b111 for name in ("LockedChest", "StrongChest", "HorndiveChest", "Wizard_Imps", "Wizard_Skeletons")}
FINISHED |= {"EggThief": 0b1111, "DestroyMeR1C": 0b1011, "XSEItemHandler_Ineptune": 1 << 33 | 0b1011}
# What a switch that stays down has moved
MOVED = {"FlippingPlatform": 0b111, "Fan": DONE, "PoleGrabPath": DONE, "Hazard": DONE, "RisingBeachPlatform": DONE,
         "Sliding_PoleGrab": ON, "SwitchIndicator": ON, "XSEItemHandler_CannonOnPedestal": ON}
STAYS_DOWN, UNTIL_LET_GO, OPENS_BY_ITSELF, STAYS_DEAD = 0x2, 0x1, 0x2, 0x2000
OPEN, UNLOCKED = 0b1011, 0b0101                 # of a ScriptedGate
BOSSES = (25, 33, 37, 39)

Thing = collections.namedtuple("Thing", "name kind flags data links place size")


def things(version, hashes, kinds, names):
    """The objects of a map in their order. Several maps can be in one archive, then the largest without a name is meant."""
    name, second = hashes
    data = archive(version, name)
    any_of = {kind: title for (kind, _), title in reversed(names.items())}
    first, found = follow(data, 0x88), {}
    for i in range(struct.unpack_from("<h", data, 0x84)[0]):
        key, _, at, _ = struct.unpack_from("<4I", data, first + 16 * i)
        table, row = follow(data, at + 0x58), []
        if table is not None:
            starts, kind_table = follow(data, table + 4), follow(data, table + 0xC)
            for k in range(struct.unpack_from("<i", data, table)[0]):
                row.append(thing(data, follow(data, starts + 8 * k), kind_table, kinds, names, any_of))
        found[key] = row
    return found.get(second) or max(found.values(), key=lambda row: sum(t.size for t in row))


def thing(data, at, kind_table, kinds, names, any_of):
    number, _, flags, given = struct.unpack_from("<HHII", data, at)
    kind = struct.unpack_from("<II", data, kind_table + 16 * number)
    place, at = struct.unpack_from("<3f", data, at + 0xC), at + 0x30
    values, links = {}, {}
    for i in range(24):
        if given >> i & 1:
            if i < 16:
                values[i], = struct.unpack_from("<I", data, at)
            else:
                links[i - 16], = struct.unpack_from("<i", data, at)
            at += 4
    return Thing(names.get(kind) or any_of.get(kind[0], ""), kind, flags, values, links, place, bits(kinds, kind))


def is_switch(name):
    return name.startswith("Switch_") or name.endswith("WeightSwitch")


def finish(level, number):
    """The bits of each object once all is done, None for those that stay as they are."""
    values = [FINISHED.get(t.name) if t.size else None for t in level]
    for i, t in enumerate(level):
        if t.name == "EggThief":        # and where it ended
            values[i] |= int.from_bytes(struct.pack("<3f", *t.place), "little") << 4
    if number in BOSSES:
        return values

    def linked(i, test):
        return [k for k in level[i].links.values() if 0 <= k < len(level) and test(level[k])]

    down = set()
    for i, t in enumerate(level):
        controller = t.name in ("Switch_Controller", "Switch_Timed_Controller")
        by_weight = t.name.endswith("WeightSwitch")
        if controller or t.name == "Switch_LightGem" or is_switch(t.name) and t.flags & (UNTIL_LET_GO if by_weight else STAYS_DOWN):
            # A platform that goes to and fro takes its switch with it
            if not linked(i, lambda other: other.name == "SwitchActivatedPlatform"):
                down.add(i)
                down.update(linked(i, lambda other: controller and is_switch(other.name)))
    for i in down:
        values[i] = ON
        for k in linked(i, lambda other: other.name in MOVED):
            values[k] = MOVED[level[k].name]
    for i, t in enumerate(level):
        asleep = is_switch(t.name) and i not in down
        if asleep or t.name in ("LiftPlatform", "GenericGate", "ScriptedGate", "TimedDoorSwitch", "MineCart"):
            continue
        for k in linked(i, lambda other: other.name in ("GenericGate", "ScriptedGate")):
            values[k] = ON if level[k].name == "GenericGate" else UNLOCKED if level[k].flags & OPENS_BY_ITSELF else OPEN
            if t.flags & STAYS_DEAD and t.size == 2:
                values[i] = DONE
    for i, t in enumerate(level):
        if t.name == "ScriptedGate" and values[i] is None and t.flags & OPENS_BY_ITSELF:
            values[i] = UNLOCKED
    return values


def share_eggs(wanted, known):
    """How many of each kind every level had. Those in chests and of minigames are shared out so that all sums are right."""
    shares = {level: list(kinds) for level, kinds in known.items()}
    missing = [EGGS_OF_A_KIND - sum(row[k] for row in shares.values()) for k in range(EGG_KINDS)]
    for level in sorted(wanted, key=lambda n: sum(shares[n]) - wanted[n]):
        for _ in range(wanted[level] - sum(shares[level])):
            kind = max(range(EGG_KINDS), key=lambda k: missing[k])
            shares[level][kind] += 1
            missing[kind] -= 1
    if any(missing):
        raise SystemExit(f"the eggs do not add up, {missing} are left over")
    return shares


class Save:
    def __init__(self, path):
        self.data = bytearray(path.read_bytes())
        if self.data[:8] != b"HTSAVE01" or len(self.data) != HEADER + STATE:
            raise SystemExit(f"{path} is no saved game of this program")
        self.state = bytearray(self.data[HEADER:])
        if self.word(0) not in MAPS:
            raise SystemExit(f"{path} belongs to no known disc")
        self.version = MAPS[self.word(0)]

    def word(self, at):
        return struct.unpack_from("<I", self.state, at)[0]

    def put(self, at, value):
        struct.pack_into("<I", self.state, at, value)

    def record(self, level, field):
        return RECORDS + RECORD_SIZE * level + field

    def read(self, at, count):
        whole = int.from_bytes(self.state[BITS:BITS + 0x4000], "little")
        return whole >> at & (1 << count) - 1

    def write(self, at, count, value):
        whole = int.from_bytes(self.state[BITS:BITS + 0x4000], "little")
        whole = whole & ~((1 << count) - 1 << at) | value << at
        self.state[BITS:BITS + 0x4000] = whole.to_bytes(0x4000, "little")

    def visit(self, number, level):
        """Give a level its bits as the first visit does."""
        if self.word(self.record(number, FIRST)) != NONE:
            return
        used, count = self.word(USED), sum(t.size for t in level)
        self.put(self.record(number, FIRST), used)
        self.put(self.record(number, COUNT), count)
        self.put(self.record(number, VISITED), 1)
        at = used
        for t in level:
            if t.size:
                self.write(at, t.size, 1)
                at += t.size
        self.put(USED, used + count)

    def objects(self, number, level):
        """Each object with where its bits are."""
        at = self.word(self.record(number, FIRST))
        if sum(t.size for t in level) != self.word(self.record(number, COUNT)):
            raise SystemExit(f"map {number} has another number of bits in this saved game")
        for t in level:
            yield t, at
            at += t.size

    def mark(self, number, level):
        """Every shop pad was stepped on."""
        count = self.word(MARKS)
        marks = {self.word(MARKS + 4 + MARK_SIZE * i): MARKS + 4 + MARK_SIZE * i for i in range(count)}
        for i, t in enumerate(level):
            if t.name != "XSEItemHandler_StartPoint" or t.data.get(0) not in SHOP_PADS:
                continue
            if (name := i << 16 | number) not in marks:
                if count == MARKS_MOST:
                    raise SystemExit("no room for another shop pad")
                marks[name] = MARKS + 4 + MARK_SIZE * count
                count += 1
            struct.pack_into("<I3f4I", self.state, marks[name], name, *t.place, 1, 1, t.data[0], t.data[1])
        self.put(MARKS, count)

    def store(self, path, title):
        struct.pack_into("<I", self.data, 0x14, self.word(8))
        struct.pack_into("<q", self.data, 0x18, time.time_ns())
        self.data[0x20:0x80] = title.encode().ljust(0x60, b"\0")
        self.data[HEADER:] = self.state
        struct.pack_into("<I", self.data, 0x10, zlib.crc32(self.data[0x14:]))
        path.write_bytes(self.data)


def finish_figures(save, sums):
    for item in ITEMS:
        most = save.state[FIGURES + item + 2]
        before = save.state[FIGURES + item + 1]
        save.state[FIGURES + item:FIGURES + item + 2] = bytes((most, most))
        if before != most:
            save.state[FIGURES + item + 3] = 2 if item == ITEMS[0] else 4
    struct.pack_into("<HH", save.state, FIGURES + 0x24, 20, 20)
    save.put(FIGURES + 0x4, 0xA0)
    save.put(FIGURES + 0x8, GEMS)
    save.put(FIGURES + 0xC, max(GEMS, save.word(FIGURES + 0xC)))
    save.put(FIGURES + 0x28, save.word(FIGURES + 0x28) | LEARNED)
    dark, light, eggs = sums
    save.state[FIGURES + 0x56:FIGURES + 0x5A] = bytes((light, dark, eggs, 0xFF))


def finish_save(save, maps, kinds, names):
    every = {number: things(save.version, maps[number], kinds, names) for number in LEVELS}
    wanted, eggs, sums = {}, {}, [0, 0, 0]
    for number, level in every.items():
        save.visit(number, level)
        for (t, at), value in zip(save.objects(number, level), finish(level, number)):
            if value is not None:
                save.write(at, t.size, value)
        save.mark(number, level)
        there = [save.word(save.record(number, field)) for field in (0x8, 0xC, 0x10)]
        if there[0] == 0xFFFFFFFF:
            continue
        sums = [a + b for a, b in zip(sums, there)]
        save.put(save.record(number, 0x30), there[0])
        save.put(save.record(number, 0x34), there[1])
        wanted[number] = there[2]
        eggs[number] = [sum(t.kind[1] == EGGS + k for t in level) for k in range(EGG_KINDS)]
    for number, share in share_eggs(wanted, eggs).items():
        struct.pack_into(f"<{EGG_KINDS}I", save.state, save.record(number, 0x38), *share)
    for task in range(1, LAST_TASK + 1):
        if task not in CREDITS:
            save.state[TASKS + (task - 1) // 8] |= 1 << (task - 1) % 8
    save.write(0, EXPLORED[save.version], (1 << EXPLORED[save.version]) - 1)
    # The second entry is the first level once more, and the game never uses it
    save.write(EXPLORED[save.version], 2 * ATLAS, (1 << 2 * ATLAS) - 1 & ~0b1100)
    finish_figures(save, sums)
    save.put(8, HOME)
    return sums


def check(save, maps, kinds, names):
    """What the game itself wrote for the objects this tool changes: each value it had, and how often."""
    seen = collections.defaultdict(collections.Counter)
    for number in LEVELS:
        if save.word(save.record(number, FIRST)) == NONE:
            continue
        level = things(save.version, maps[number], kinds, names)
        for (t, at), value in zip(save.objects(number, level), finish(level, number)):
            if value is not None:
                # Chains also keep which gems are gone, thieves where they are
                most = 0xF if t.name == "EggThief" else 0x3 if t.name == "GemChain" else -1
                seen[t.name, value & most][save.read(at, t.size) & most] += 1
    for (name, value), counts in sorted(seen.items()):
        found = ", ".join(f"{v:b}: {n}" for v, n in counts.most_common(5))
        print(f"{name:34} {value:>6b}  {'as in the game' if counts[value] else 'not seen':15} {found}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="+", type=Path)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--preset", default="release", help="which build of the program")
    args = parser.parse_args()
    if not args.check and len(args.files) != 2:
        parser.error("name the saved game to begin with and the one to make")
    for path in args.files if args.check else args.files[:1]:
        save = Save(path)
        names = classes(save.version, args.preset)
        maps, kinds = known(save.version, args.preset)
        if args.check:
            check(save, maps, kinds, names)
            continue
        dark, light, eggs = finish_save(save, maps, kinds, names)
        title = next(name for number, _, name in levels() if number == HOME).split(" (")[0]
        save.store(args.files[1], title)
        print(f"{args.files[1]}: {dark} dark gems, {light} light gems, {eggs} eggs, {save.word(USED)} bits in use")
    return 0


if __name__ == "__main__":
    sys.exit(main())
