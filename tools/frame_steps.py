"""Find what the game does by a fixed amount in every frame, and write it into config/<version>.frames.json.

    python tools/frame_steps.py                 count the places in the code that could
    python tools/frame_steps.py --watch         see in the running game which of them do, about fourteen minutes
    python tools/frame_steps.py --write         write the lists of both discs from that

Above 60 frames a second these places go too fast. recomp translates the ones in the list so that they go by the length of
the frame (docs/architecture/runtime.md#frame-rates). A place is a step that is added to a value, a part of the way to
another one, the divisor or the part that a helper gets, a part or a way that the instruction works out, a divisor that the
game multiplies by the length of the frame, something that is as old as the frame is long, a speed made of the way in one frame, a factor that makes a value smaller,
or a counter. float_flow.py finds them. A part of the way goes into the list when the code
shows that the value starts from its own last one. The others do when the value was seen to go on from one frame to the next where it had stopped, and when the step is as large
at 120 frames a second as at 60: else the game goes by the length of the frame itself there.

--watch translates the European disc with every place watched. --write puts the lists in place; translate both discs again
after it. Nothing else may use gen/europe in the meantime.
"""

import argparse
import concurrent.futures
import json
import re
import shutil
import struct
import subprocess
import sys
import threading
from collections import Counter, defaultdict

from float_flow import flow
from levels import levels
from program import VERSIONS
from run import ROOT, start

FOLDER = ROOT / "build" / "runs" / "frames"
SEEN = FOLDER / "seen.json"
# The game's own code ends here, the engine and the XDK follow. The engine's particles go in steps of a fixed time.
END = {"europe": 0x001D0000, "usa": 0x001CF000}
LENGTH = {"europe": range(0x0034FBD4, 0x0034FC04), "usa": range(0x0034EC4C, 0x0034EC7C)}
# Which of them get larger with the frame, counted from the first; the others are upside down
LONGER = 0x10, 0x18, 0x24, 0x2C
CONSTANTS = {"europe": (0x002EF020, 0x002DE000, 365008), "usa": (0x002EE180, 0x002DD000, 364880)}
# Functions of the European disc that bring a value closer to another one, and their arguments that are for one frame
HELPERS = {0x0007E1D0: {2: "divisor", 3: "step"}, 0x0009C2F0: {2: "part", 3: "step"}, 0x00200E80: {2: "part"}, 0x0007E180: {2: "step"}}
# Brings an angle between -pi and pi
SAME_ANGLE = {"0x35fe0"}
READ = {
    # Parts of the way that these functions get from their callers as 0.03 or 0.1
    0x0007AA58: "part", 0x0007A718: "part", 0x001814A5: "part",
    # The cameras: the way to an angle or a place, which is limited or turned into another one before it is kept
    0x0013A60C: "part", 0x0013A658: "part", 0x0013F3AB: "part", 0x0013F3CF: "part", 0x0014590C: "part", 0x001466D2: "part",
    0x001477EA: "part", 0x00147800: "part", 0x00147816: "part", 0x0014782C: "part", 0x00149C12: "part", 0x00149C28: "part",
    0x00149C3E: "part", 0x00149C54: "part", 0x0014A009: "part", 0x0014A01F: "part", 0x0014A035: "part", 0x0014A04B: "part",
    # What Spyro gathers for a jump while the button is down, and the time of the legal text
    0x000F10AA: "step", 0x0001305D: "count",
    # Where the stick was in the last 32 frames, by which the game sees it let go or turned round
    0x000C5252: "count",
    # How fast a figure was in the frame before: how sharply it turns, and whether it is fast enough to turn round skidding
    0x000DDB33: "late", 0x000DDCEA: "late", 0x00102E98: "late", 0x00120A28: "late", 0x0012A08D: "late",
    0x000F5348: "late", 0x0012B05A: "late", 0x001346B9: "late",
    # Ways that belong to a speed whose change is in the list: a push that gets weaker, and falls
    0x000C7BAC: "onto", 0x000C7BC4: "onto", 0x000C7BDC: "onto", 0x000C7BF8: "onto",
    0x000F1BB3: "onto", 0x0010420C: "step", 0x00126BFC: "step",
    0x00066D24: "onto", 0x00066E11: "step", 0x00066FB4: "step", 0x00067263: "step", 0x0006727A: "onto",
    # Waits: how long a body has been off the ground, until a figure that died comes back, the first frames of a skid, a camera
    # that has just been placed
    **dict.fromkeys((0x000CD3A2, 0x000F2E7D, 0x000EC81E, 0x000EE64C, 0x000F5C07, 0x000FFF0A, 0x0010A584, 0x00123BA4,
                     0x0013167B, 0x00133ED9, 0x00139DD9, 0x001441B4), "count"),
    # Waits whose frames come from the rate measured, but which go down by the length of the frame
    **dict.fromkeys((0x0003ACA3, 0x0003F90C, 0x0004A29A, 0x0004A2B5, 0x0004A3E0, 0x0004A3FB, 0x0004AF1F, 0x0004AF3B, 0x0004B450,
                     0x001747FE, 0x001749DA, 0x00174E88), "step"),
    # A figure that is drawn to its place, a tenth of what is left in a frame: onto a ledge, a ladder, a gadget
    **dict.fromkeys((0x000EF6FC, 0x000EF714, 0x000EF72C, 0x000EF74C, 0x001016DF, 0x001016F7, 0x0010170F, 0x0010172F,
                     0x00109486, 0x00109492, 0x0010949E, 0x001094AA, 0x00109915, 0x0010992D, 0x00109945, 0x0010995D,
                     0x0010BC28, 0x0010BC40, 0x0010BC58, 0x0010BC78, 0x001268A8, 0x001268C0, 0x001268D8, 0x001268F8,
                     0x00128234, 0x0012824C, 0x00128264, 0x00128284, 0x0012C99F, 0x0012C9B5, 0x0012C9CB, 0x0012C9E1,
                     0x00101F9B, 0x00108DAE, 0x00127BFA, 0x00101B60, 0x000FFF9D), "part"),
    **dict.fromkeys((0x000EF770, 0x000EF793, 0x000EF7A5, 0x000EF7B7, 0x00101753, 0x00101776, 0x00101788, 0x0010179A,
                     0x001094E6, 0x001094FA, 0x0010950E, 0x00109522, 0x00109975, 0x00109987, 0x00109999, 0x001099AB,
                     0x0010BC9C, 0x0010BCBF, 0x0010BCD1, 0x0010BCE3, 0x0012691C, 0x0012693F, 0x00126951, 0x00126963,
                     0x001282A8, 0x001282CB, 0x001282DD, 0x001282EF, 0x00101FBA, 0x00108DC4, 0x00127C18), "decay"),
    # What a figure loses of its speed while it skids, falls, lands, swims or was hit
    **dict.fromkeys((0x000EBC6F, 0x000EBC81, 0x000EBC93, 0x000EBCA5, 0x000ED10F, 0x000ED2DC, 0x000EE87B, 0x000F518E, 0x000F51A0,
                     0x000F51B2, 0x000F51C4, 0x000F5B99, 0x000F5BA4, 0x000F5BB0, 0x000F5BBC, 0x000FC78D, 0x000FFECB, 0x0010254B,
                     0x00102556, 0x00102562, 0x0010256E, 0x00103F21, 0x00104922, 0x00105485, 0x001056B6, 0x00108078, 0x0010B55C,
                     0x0010E152, 0x0010F510, 0x00124481, 0x0012C012, 0x001335E5, 0x001335F2, 0x001335FE, 0x0013360A, 0x001339BE,
                     0x001339CB, 0x001339D7, 0x001339E3), "decay"),
    # Swinging round a pole, and the flight off it: a turn, a way and a fall in every frame, for so many frames
    0x000F3EC0: "step", 0x000F3EEF: "decay", 0x000F3F89: "step", 0x000F41C8: "part", 0x000F42B4: "onto",
    0x000F40F6: "decay", 0x000F410A: "decay", 0x000F411E: "decay", 0x000F4132: "decay",
    0x000F4677: "way", 0x000F4685: "way", 0x000F4691: "way", 0x000F469D: "way",
    0x000F4C4E: "step", 0x000F4C6A: "count", 0x000F4DE6: "step",
    # How far a figure goes on while it falls: Spyro, and two others. The first frame of those takes its fall from the way before
    0x000EC3EB: "step", 0x0010A1F7: "way", 0x00123823: "way", 0x0010A16F: "speed", 0x001237ED: "speed",
    # How much of the way to the speed it wants a figure gets
    0x000C7A7D: "share",
    # A speed that a figure keeps a part of: in water and on its surface, in rising air, under a glider, sliding, turning. What
    # lifts it is added in every frame, what it wants is mixed in
    **dict.fromkeys((0x000C59A8, 0x000F27B4, 0x000FAFFC, 0x000FB7A5, 0x000FB82F, 0x000FBE7D, 0x000FEF3C, 0x000FF28A, 0x000FF294,
                     0x000FF29E, 0x000FFA75, 0x000FFA7F, 0x000FFA8E, 0x00103CF3, 0x0010A941, 0x0010A993, 0x0010A9AC, 0x0010A9BA,
                     0x0010D9A4, 0x00124292, 0x001242E4, 0x001242FD, 0x0012430B, 0x00124F55, 0x00129D1B), "decay"),
    **dict.fromkeys((0x000FB010, 0x000FB7AF, 0x000FBE19, 0x000FEED8, 0x000FF31E, 0x000FF328, 0x000FF336, 0x0010A937, 0x00124288), "step"),
    **dict.fromkeys((0x000FF254, 0x000FF26A, 0x000FF27C, 0x000DF6AA, 0x00103796, 0x001037B2, 0x001231C4, 0x001231E0), "part"),
    # Whether a charge ends at a wall: what went against it in one frame, beside the speed of the charge
    0x000EAF98: "way", 0x00103A7F: "step",
    # The zoom of the camera, past the jump that hides it from for_helpers
    0x0014472F: "step",
    # A figure that appears and vanishes, and the way flowing water takes one
    0x000EEBF4: "onto", 0x000EEDB0: "step", 0x000E1282: "way", 0x000E128A: "way", 0x000E1292: "way", 0x000E12A1: "way",
    # The camera behind the figure and another one, on the way that float_flow.py does not take
    0x001443DC: "share", 0x00139FFE: "share",
}
# Asked for 0 by 0x0002E1D0, as if it had not begun yet
NOT = {0x0002DC98}
# Nobody adds so little only once
SMALL = 0.02
# A step of nothing goes on wherever it stops
NOTHING = 1e-6
FIELD = r"dword ptr \[(e(?!sp|bp)\w\w(?: \+ 0x[0-9a-f]+)?)\]"
ACTS = ["lup:1500", "a:300", "a:900", "x:400", "ldown:1200", "ldown+b:1200", "rright:900", "y:400", "lleft:900", "rt:600",
        "a:250", "lt:1200", "rleft:700", "lright+b:1200"]


class Game:
    def __init__(self, version):
        self.version, self.functions, name = version, defaultdict(list), None
        self.program = (ROOT / "work" / version / "default.xbe").read_bytes()
        for line in open(ROOT / "gen" / version / "analysis" / "disasm" / "asm" / "text.asm", encoding="utf-8"):
            if begin := re.match(r"^sub_(\w+):", line):
                name = int(begin[1], 16)
            elif name and line.startswith("  0x"):
                self.functions[name].append((int(line[2:12], 16), re.sub(r" +", " ", line[36:].split(";")[0].strip())))
        self.functions = {f: code for f, code in self.functions.items() if f < END[version]}
        self.length = LENGTH[version]
        self.longer = {self.length.start + offset for offset in LONGER}
        self.flow, self.sums = flow(self, SAME_ANGLE)

    def constant(self, address):
        first, place, size = CONSTANTS[self.version]
        return struct.unpack_from("<f", self.program, place + address - first)[0] if first <= address < first + size else None

    def by_length(self, *lines):
        return any(int(a, 16) in LENGTH[self.version] for line in lines for a in re.findall(r"\[0x(\w+)\]", line))


def stores(lines, field):
    return any(re.match(r"fstp? " + re.escape(f"dword ptr [{field}]"), line) for line in lines)


def in_the_code(game):
    """address: step, onto, part, inverse, decay or count. The patterns see some values that float_flow.py loses at a jump."""
    found = {at: "part" if kind == "limited" else kind for at, kind in game.flow.items() if kind not in ("hidden", "mixed")}
    for code in game.functions.values():
        text = [line for _, line in code]
        for i, (at, line) in enumerate(code):
            before, after = text[max(0, i - 7):i], text[i + 1:i + 7]
            if (m := re.match(r"f(add|sub|mul) dword ptr \[0x(\w+)\]$", line)) and not game.by_length(line):
                value = game.constant(int(m[2], 16))
                if value is None:
                    continue
                if m[1] == "mul":
                    for k, other in enumerate(after[:5]):
                        field = re.match(r"fadd " + FIELD + "$", other)
                        if field and 0 < value < 1 and stores(after[k + 1:k + 5], field[1]) and any(
                                line.startswith(f"fsub dword ptr [{field[1]}]") for line in before) \
                                and not game.by_length(*before[-4:], *after[:k + 4]):
                            found.setdefault(at, "part")
                            break
                else:
                    field = next((s[1] for s in (re.match(r"fstp? " + FIELD + "$", a) for a in after[:4]) if s), None)
                    if field and f"fld dword ptr [{field}]" in text[max(0, i - 6):i] and not game.by_length(*before[-4:], *after[:4]):
                        found.setdefault(at, "step")
            elif (m := re.match(r"f(add|sub) " + FIELD + "$", line)) and not game.by_length(*before[-6:], *after[:4]):
                # by a speed of its own
                to = next((s[1] for s in (re.match(r"fstp? " + FIELD + "$", a) for a in after[:4]) if s), None)
                source = next((s[1] for s in (re.match(r"fld " + FIELD + "$", b) for b in reversed(before[-4:])) if s), None)
                if not to or not source or before[-1].startswith(("fmul", "fdiv")) or before[-2:-1] and before[-2].startswith(("fmul", "fdiv")):
                    continue
                if to == source and m[2] != to:
                    found.setdefault(at, "step")
                elif to == m[2] and source != to and m[1] == "add":
                    found.setdefault(at, "onto")
            elif re.match(r"(inc|dec) " + FIELD + "$", line):
                found[at] = "count"
            elif m := re.match(r"(?:inc|dec) (e\w\w)$", line):
                field = next((s[1] for s in (re.match(rf"mov {m[1]}, " + FIELD + "$", b) for b in reversed(before[-6:])) if s), None)
                if field and f"mov dword ptr [{field}], {m[1]}" in after:
                    found[at] = "count"
    return found


def for_helpers(game):
    """The pushes of fixed numbers, and of what is in a register, for the arguments of the helpers."""
    fixed, handed = {}, {}
    for code in game.functions.values():
        for i, (at, line) in enumerate(code):
            m = re.match(r"call 0x(\w+)", line)
            wanted = HELPERS.get(int(m[1], 16)) if m else None
            if not wanted:
                continue
            depth, j = 0, i - 1
            while j >= 0 and depth <= max(wanted) and not re.match(r"call|ret|(add|sub) esp", code[j][1]):
                if code[j][1].startswith("push"):
                    if depth in wanted:
                        (fixed if " 0x" in code[j][1] else handed)[code[j][0]] = wanted[depth]
                    depth += 1
                j -= 1
    return fixed, handed


def candidates(game):
    fixed, handed = for_helpers(game)
    sums = {at: kind for _, kind, at in game.sums.values() if kind != "hidden"}
    return {**sums, **in_the_code(game), **handed, **fixed}


def write_list(version, places, watch=False):
    lines = [f'  {{ "at": "0x{at:08X}", "as": "{places[at]}"{", " + chr(34) + "watch" + chr(34) + ": true" if watch else ""} }}'
             for at in sorted(places)]
    (ROOT / "config" / f"{version}.frames.json").write_text("[\n" + ",\n".join(lines) + "\n]\n", encoding="utf-8", newline="\n")


def play(run):
    """What went on in one level at one rate: how often it did and did not, and by how much."""
    number, place, rate = run
    folder = FOLDER / f"{number:02}-{rate}"
    shutil.rmtree(folder, ignore_errors=True)
    (folder / "user").mkdir(parents=True)
    at, presses = 28000, ["4000:start", "5000:start"] + [f"{t}000:a" for t in range(7, 28)]
    for act in ACTS * 2:
        button, hold = act.split(":")
        presses.append(f"{at}:{button}:{hold}")
        at += int(hold) + 250
    process = start("europe", folder, ["--skip-intro", "1", "--frame-rate", str(rate)], shots=False,
                    env={"HT_START_MAP": place, "RECOMP_PAD_SCRIPT": ",".join(presses)})
    timer = threading.Timer(52, process.kill)
    timer.start()
    log = process.stdout.read()
    timer.cancel()
    shutil.rmtree(folder)
    seen = {}
    for m in re.finditer(r"\[WATCH\] (\w{8}) goes on (\d+), not (\d+), twice (\d+), by (\S+)$", log, re.M):
        seen[m[1]] = [int(m[2]), int(m[3]) + int(m[4]), float(m[5])]
    return seen


def watch():
    write_list("europe", {at: kind for at, kind in candidates(Game("europe")).items()
                          if kind not in ("share", "inverse")}, watch=True)
    for tool in (["recompile.py", "europe"], ["build.py", "--no-test"]):
        subprocess.run([sys.executable, ROOT / "tools" / tool[0], *tool[1:]], check=True, stdout=subprocess.DEVNULL)
    places = [(number, place) for number, place, _ in levels()]
    # Every level at 60, and at 120 the first of them and one of each figure
    runs = [(*level, 60) for level in places] + [(*level, 120) for level in places[:12] + places[-12:]]
    seen = {60: defaultdict(lambda: [0, 0, 0.0]), 120: defaultdict(lambda: [0, 0, 0.0])}
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        for run, found in zip(runs, pool.map(play, runs)):
            print(f"level {run[0]} at {run[2]}: {len(found)} places", flush=True)
            for at, (on, off, size) in found.items():
                total = seen[run[2]][at]
                total[2] = (total[2] * (total[0] + total[1]) + size * (on + off)) / max(total[0] + total[1] + on + off, 1)
                total[0] += on
                total[1] += off
    SEEN.write_text(json.dumps(seen), encoding="utf-8")


def by_frame(game):
    """The places that belong into the list, and why others that went on do not."""
    seen = json.loads(SEEN.read_text(encoding="utf-8"))
    at_60, at_120 = ({int(at, 16): v for at, v in seen[rate].items()} for rate in ("60", "120"))
    code, (fixed, handed) = in_the_code(game), for_helpers(game)
    lines = {at: line for function in game.functions.values() for at, line in function}
    chosen, left = {**fixed, **READ}, {}

    def constant(at):
        m = re.search(r"\[0x(\w+)\]", lines[at])
        return game.constant(int(m[1], 16)) if m else None

    def goes_on(at, share=0.85):
        on, off, _ = at_60.get(at, (0, 0, 0))
        return on >= 20 and on / (on + off) >= share

    def by_length(at):
        """True as well when nobody saw it at 120: then nothing is known."""
        return at not in at_120 or at_120[at][2] / max(at_60[at][2], 1e-30) < 0.75

    def proven(at, kind):
        if kind in ("count", "decay"):
            return goes_on(at)
        if constant(at):
            # A short one begins anew all the time.
            return goes_on(at, 0.2)
        return goes_on(at) and at_60[at][2] > NOTHING and not by_length(at)

    ends = {at: (kind, end) for at, (_, kind, end) in game.sums.items() if kind != "hidden"}
    for at, kind in {**code, **handed}.items():
        limit = game.flow.get(at) == "step" and lines[at].startswith(("fld", "fcomp"))
        if at in handed:
            if at in at_60 and not by_length(at):
                chosen[at] = kind
        elif kind in ("part", "share", "inverse") or limit or kind == "step" and constant(at) and abs(constant(at)) <= SMALL or proven(at, kind):
            chosen[at] = kind
        elif at_60.get(at, (0,))[0]:
            on, off, _ = at_60[at]
            left[at] = f"{kind}, went on {on} times of {on + off}"
    chosen.update({at: "part" for at, (kind, end) in ends.items() if proven(end, kind)})
    # Of a place in space one coordinate can stand still while the others show what happens.
    for at, kind in [*code.items(), *((at, "part") for at in ends)]:
        end = ends.get(at, (0, at))[1]
        if at not in chosen and goes_on(end) and at_60[end][2] <= NOTHING and any(
                abs(other - at) < 0x40 and chosen[other] == kind and other not in READ for other in list(chosen)):
            chosen[at] = kind
    for at in NOT:
        chosen.pop(at, None)
    return chosen, left


def same_on(game, other, places):
    """The same instructions of the other disc, by those around them with the addresses left out."""
    def listing(of):
        code = sorted(pair for function in of.functions.values() for pair in function)
        return [at for at, _ in code], [re.sub(r"0x[0-9a-f]{5,8}", "*", line) for _, line in code]
    (at_here, here), (at_there, there) = listing(game), listing(other)
    index = {at: i for i, at in enumerate(at_here)}
    starts = {}
    found, missing = {}, []
    for around in (24, 12, 7):
        if around not in starts:
            starts[around] = defaultdict(list)
            for i in range(around, len(there) - around):
                starts[around][tuple(there[i - around:i + around])].append(i)
        for at in places:
            if at in found:
                continue
            i = index[at]
            near = starts[around].get(tuple(here[i - around:i + around]), [])
            if len(near) == 1:
                found[at] = near[0]
    # Near one that is certain the code is in the same order on both discs
    own = in_the_code(other)
    certain = sorted((index[at], i) for at, i in found.items())
    for at in places:
        if at not in found:
            i = index[at]
            close = min(certain, key=lambda pair: abs(pair[0] - i))
            options = next((o for n in (3, 1) if (o := [
                k for k in range(close[1] + i - close[0] - 60, close[1] + i - close[0] + 60)
                if n < k < len(there) - n and there[k - n:k + n + 1] == here[i - n:i + n + 1]])), [])
            if not options:
                options = [k for k in range(close[1] + i - close[0] - 60, close[1] + i - close[0] + 60)
                           if there[k] == here[i] and own.get(at_there[k]) == places[at]]
            if options:
                found[at] = min(options, key=lambda k: abs(k - (close[1] + i - close[0])))
            else:
                missing.append(at)
    return {at_there[i]: places[at] for at, i in found.items()}, missing


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--watch", action="store_true")
    parser.add_argument("--write", action="store_true")
    args = parser.parse_args()
    if args.watch:
        FOLDER.mkdir(parents=True, exist_ok=True)
        watch()
        return
    game = Game("europe")
    print("could:", dict(Counter(candidates(game).values())))
    if not args.write:
        return
    places, left = by_frame(game)
    there, missing = same_on(game, Game("usa"), places)
    for at, why in sorted(left.items()):
        print(f"  {at:08X} left out: {why}")
    for at in sorted(missing):
        print(f"  {at:08X} is not in a function that the US disc has too")
    write_list("europe", places)
    write_list("usa", there)
    print("written:", dict(Counter(places.values())), "and for the US disc", len(there))


if __name__ == "__main__":
    main()
