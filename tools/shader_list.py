"""Add what runs of the game drew to the list of shaders that are made ahead of it, runtime/gpu/listed_draws.h.

    python tools/shader_list.py build/runs/levels              every shaders.bin below a folder
    python tools/shader_list.py "USERDIR/shaders.bin"          what somebody needed who played
    python tools/shader_list.py --check build/runs/levels      only say what the list lacks

The list holds settings of the graphics chip and the names of vertex programs, which are hashes. The programs
themselves are the game's: the renderer takes them from the player's disc. What a style adds to a draw is taken
off again here, runtime/gpu/shader_list.c adds it anew. The list is made from its first line on, so what a run needs
first comes first: a file has everything in the order in which it was needed. With --anew the list begins again.
The game itself writes down only what is not in the list yet. Land that was only seen in a style cannot be added:
let the game run there with --style 0.
"""

import argparse
import collections
import re
import statistics
import struct
import sys
from pathlib import Path

from vertex_program import hash_bytes, inputs, programs

LIST = Path(__file__).resolve().parent.parent / "runtime" / "gpu" / "listed_draws.h"
# known_shaders.c: the header with the sizes of PixelState and PipelineState
HEADER = struct.pack("<8sII", b"HTSHADE3", 180, 312)
VERTEX, PIXEL, PIPELINE = range(3)
# shaders.h
FLAT, SUNLIT, PAINTED, PAINT = 1, 2, 4, 15
SUN_SEES, SMOOTHED = 4, 8
GREATER, ONE, SAMPLES_1 = 0x204, 1, 0
LOOK = [("color_icw", 8), ("alpha_icw", 8), ("color_ocw", 8), ("alpha_ocw", 8), ("final0", 1), ("final1", 1), ("control", 1),
        ("stage_program", 1), ("clip_planes", 1), ("alpha_func", 1), ("flat", 1), ("sun", 1), ("every_sample", 1)]
STATE = ["primitive", "lines", "cull", "front", "has_depth", "depth_test", "depth_write", "depth_func", "depth_clamp", "biased",
         "bias_slope", "stencil_test", "stencil_func", "stencil_fail", "stencil_zfail", "stencil_zpass", "stencil_read",
         "stencil_write", "blend", "blend_source", "blend_target", "blend_equation", "color_mask", "samples"]
PLAIN = {"primitive", "lines", "has_depth", "depth_test", "depth_write", "depth_clamp", "biased", "stencil_test", "blend", "color_mask",
         "flat", "sun", "every_sample"}
HEAD = """#ifndef HT_GPU_LISTED_DRAWS_H
#define HT_GPU_LISTED_DRAWS_H

/* Written by tools/shader_list.py: what the game draws with, as settings of the graphics chip. For shader_list.c only. */
"""


def without_unread(look):
    """The look as renderer.c has it: whether a texture has alpha only counts where something reads it (pixel_state_reads_alpha)."""
    words, textures = look[0], bytearray(look[1])
    at = {name: sum(size for _, size in LOOK[:i]) for i, (name, size) in enumerate(LOOK)}
    inputs = [*words[at["color_icw"]:at["color_ocw"]], words[at["final0"]], words[at["final1"]] & ~0xFF]
    for stage in range(1, 4):
        if not textures[4 * stage + 2] and not any(word >> shift & 0x1F == 0x18 + stage for word in inputs for shift in (0, 8, 16, 24)):
            textures[4 * stage + 1] = 0
    return words, bytes(textures)


def records(path):
    """The vertex programs, pixel states and pipelines of a shaders.bin, None for one from another layout."""
    data, at, found = path.read_bytes(), len(HEADER), ([], [], [])
    if data[:at] != HEADER:
        return None
    while at + 8 <= len(data):
        kind, size = struct.unpack_from("<II", data, at)
        if kind > PIPELINE or at + 8 + size > len(data):
            break
        found[kind].append(data[at + 8:at + 8 + size])
        at += 8 + size
    return found


def draws(path):
    """(program, its kind, look, inputs, state) for each pipeline of a file. A look is words and bytes, inputs are places and formats."""
    found = records(path)
    if found is None:
        return
    names, looks = {}, {}
    for body in found[VERTEX]:
        kind, = struct.unpack_from("<I", body)
        names[hash_bytes(body[4:], kind) | 1] = hash_bytes(body[4:]), kind
    for body in found[PIXEL]:
        looks[hash_bytes(body) | 1] = without_unread((struct.unpack("<41I", body[:164]), body[164:]))
    for body in found[PIPELINE]:
        vertex, pixel = struct.unpack_from("<QQ", body)
        if vertex not in names or pixel not in looks:
            continue
        words = struct.unpack_from("<74I", body, 32)
        yield *names[vertex], looks[pixel], tuple((words[2 + 3 * i], words[3 + 3 * i]) for i in range(words[1])), words[50:]


def without_style(files, land=()):
    """The draws of the game itself, those that are needed early in a run first. `land` are programs that a style is known to change."""
    seen, formats, land, reads = {}, collections.defaultdict(collections.Counter), set(land), {}
    for path in files:
        seen[path] = list(draws(path))
        if seen[path]:
            reads |= {hash_bytes(struct.pack(f"<{4 * len(words)}I", *sum(words, ()))): inputs(words) for words in programs(path).values()}
        for program, kind, _, given, _ in seen[path]:
            if kind & SUNLIT:
                land.add(program)
            for place, form in given:
                if not ours(kind, place):
                    formats[program, place][form] += 1
    places, lacking = collections.defaultdict(list), set()
    for found in seen.values():
        plain = {}
        for program, kind, (words, textures), given, state in found:
            if any((program, place) not in formats for place in reads[program]):
                lacking.add(program)
                continue
            words, textures = list(words), bytearray(textures)
            sun = LOOK.index(("sun", 1)) + 28
            if words[sun] != SUN_SEES:
                if words[sun] and not words[sun - 2]:
                    words[sun - 2] = GREATER
                words[sun] = 0
            textures[3] &= ~SMOOTHED
            own = tuple((place, formats[program, place].most_common(1)[0][0] if ours(kind, place) else form)
                        for place, form in given if place in reads[program])
            state = (*state[:-1], SAMPLES_1)
            blends_in = state[STATE.index("blend_target")] != ONE and state[STATE.index("has_depth")]
            plain.setdefault((program, (tuple(words), bytes(textures)), own, state, int(program in land and blends_in)), len(plain))
        for draw, place in plain.items():
            places[draw].append(place)
    for program in lacking:
        print(f"{program:016X} was only seen in a style")
    return sorted(places, key=lambda draw: (statistics.median(places[draw]), draw))


def ours(kind, place):
    return kind & SUNLIT and place == 1 or kind & PAINTED and place == PAINT


def number(name, value):
    return str(value) if name in PLAIN else f"0x{value:X}"


def look_text(look):
    words, textures = look
    parts, at = [], 0
    for name, size in LOOK:
        part = words[at:at + size]
        at += size
        if any(part):
            part = part[:max(i for i, word in enumerate(part) if word) + 1]
            text = ", ".join(number(name, word) for word in part)
            parts.append(f".{name} = {text if size == 1 else '{ ' + text + ' }'}")
    stages = [textures[i:i + 4] for i in range(0, 16, 4)]
    while stages and not any(stages[-1]):
        stages.pop()
    if stages:
        parts.append(".texture = { " + ", ".join("{ " + ", ".join(map(str, stage)) + " }" for stage in stages) + " }")
    return "{ " + (", ".join(parts) or "0") + " }"


def state_text(state):
    return "{ " + (", ".join(f".{name} = {number(name, value)}" for name, value in zip(STATE, state) if value) or "0") + " }"


def inputs_text(given):
    return f"{{ {len(given)}, {{ " + ", ".join(f"{{ {place}, {form} }}" for place, form in given) + " } }"


def numbers(text):
    return [int(word, 0) for word in re.findall(r"0x[0-9A-Fa-f]+|\b\d+", text)]


def read_look(text):
    words, at = [], 0
    for name, size in LOOK:
        found = re.search(rf"\.{name} = (\{{[^}}]*\}}|\w+)", text)
        part = numbers(found[1]) if found else []
        words += part + [0] * (size - len(part))
    found = re.search(r"\.texture = (.*)", text)
    textures = numbers(found[1]) if found else []
    return without_unread((tuple(words), bytes(textures + [0] * (16 - len(textures)))))


def read_state(text):
    found = dict(re.findall(r"\.(\w+) = (\w+)", text))
    return tuple(int(found.get(name, "0"), 0) for name in STATE)


def read_inputs(text):
    count, *rest = numbers(text)
    return tuple(zip(rest[:2 * count:2], rest[1:2 * count:2]))


def read_list():
    """Every draw of the list once."""
    if not LIST.exists():
        return []
    tables = {name: [line.strip().rstrip(",") for line in body.strip().splitlines()]
              for name, body in re.findall(r"listed_(\w+)\[\] = \{\n(.*?)\n\};", LIST.read_text(encoding="utf-8"), re.DOTALL)}
    names = [int(line.removesuffix("ull"), 16) for line in tables["programs"]]
    looks, given, states = (list(map(read, tables[name])) for read, name in
                             ((read_look, "looks"), (read_inputs, "inputs"), (read_state, "states")))
    listed = {}
    for p, l, i, s, land in map(numbers, tables["draws"]):
        draw = names[p], looks[l], given[i], states[s]
        listed[draw] = max(land, listed.get(draw, 0))
    return [(*draw, land) for draw, land in listed.items()]


def write_list(listed):
    tables = [list(dict.fromkeys(draw[part] for draw in listed)) for part in range(4)]
    if max(map(len, tables)) > 256:
        sys.exit("more than 256 rows in a table: a draw in shader_list.c has one byte for each")
    places = [{row: at for at, row in enumerate(table)} for table in tables]
    rows = ["{ " + ", ".join(str(places[part][draw[part]]) for part in range(4)) + f", {draw[4]} }}" for draw in listed]
    text = HEAD
    for kind, name, lines in (("uint64_t", "programs", [f"0x{name:016X}ull" for name in tables[0]]),
                              ("PixelState", "looks", map(look_text, tables[1])),
                              ("ListedInputs", "inputs", map(inputs_text, tables[2])),
                              ("PipelineState", "states", map(state_text, tables[3])),
                              ("ListedDraw", "draws", rows)):
        text += f"\nstatic const {kind} listed_{name}[] = {{\n" + "".join(f"    {line},\n" for line in lines) + "};\n"
    LIST.write_text(text + "\n#endif\n", encoding="utf-8", newline="\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("paths", type=Path, nargs="+")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--anew", action="store_true")
    args = parser.parse_args()
    files = [file for path in args.paths for file in (sorted(path.rglob("shaders.bin")) if path.is_dir() else [path])]
    other = [file for file in files if file.read_bytes()[:len(HEADER)] != HEADER]
    listed = [] if args.anew else read_list()
    known = {draw[:4] for draw in listed}
    new = [draw for draw in without_style(files, {draw[0] for draw in listed if draw[4]}) if draw[:4] not in known]
    print(f"{len(files)} files, {len(other)} of them from another version; {len(listed)} draws in the list, {len(new)} new")
    if new and not args.check:
        write_list(listed + new)
    return 1 if new and args.check else 0


if __name__ == "__main__":
    sys.exit(main())
