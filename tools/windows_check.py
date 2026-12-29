"""Check on a Mac or Linux that the runtime still compiles for Windows.

    python tools/windows_check.py                          every file of the runtime
    python tools/windows_check.py runtime/skip.c ...       only these
    python tools/windows_check.py --preset release         with the settings of build/release

Needs the compiler of MinGW (x86_64-w64-mingw32-gcc) and a build with its compile_commands.json. Nothing is written, only
the syntax is looked at. Windows' own headers take names such as near, far and small, which only fail there. Microsoft's
compiler also wants a number, a macro or an enum where a static value begins, and not another constant. It warns of a union
without a name that takes the result of a call, and of values from two enums joined by | or &, which ends the build there.
No other compiler says so, and all three are looked for in the text.
"""

import argparse
import concurrent.futures
import functools
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
COMPILER = "x86_64-w64-mingw32-gcc"
# What the other system's compiler was told that this one does not know, with how many words follow.
DROPPED = {"-arch": 1, "-isysroot": 1, "-o": 1, "-MF": 1, "-MT": 1, "-MQ": 1, "-include": 1, "-Xclang": 1, "-MD": 0, "-c": 0}
OTHER_SYSTEMS = (".m", "_mac.c", "_linux.c", "_android.c")
COMMENTS_AND_TEXTS = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"', re.S)
CONSTANTS = re.compile(r"\bstatic const (?:float|double|int|unsigned|size_t|u?int\d+_t) ([^;\[\](){}]*);")
UNNAMED = re.compile(r"\((?:union|struct) \{[^}]*\}\)\{[^}]*\(")
ENUM = re.compile(r"\benum\b[^{};()]*\{([^}]*)\}")
JOINED = re.compile(r"(?<![\w.>])([A-Z][A-Z0-9_]+) [|&] ([A-Z][A-Z0-9_]+)\b(?!\()")
STATIC = re.compile(r"\bstatic\b[^;(){}=]*=([^;]*);")


def arguments(entry):
    given = shlex.split(entry["command"]) if "command" in entry else entry["arguments"]
    kept, skip = [], 0
    for word in given[1:]:
        if skip:
            skip -= 1
        elif word in DROPPED:
            skip = DROPPED[word]
        elif word.startswith(("-I", "-D", "-U", "-std", "-isystem")) or not word.startswith("-"):
            kept.append(word)
    return kept


def without_comments(name):
    return COMMENTS_AND_TEXTS.sub(lambda found: re.sub(r"[^\n]", " ", found[0]), Path(name).read_text(encoding="utf-8"))


def enums_of(code, name):
    """Each value of an enum with the enums that have one of that name."""
    known = {}
    for found in ENUM.finditer(code):
        for word in re.findall(r"(?:^|,)\s*([A-Z][A-Z0-9_]*)", found[1]):
            known.setdefault(word, set()).add((str(name), found.start()))
    return known


@functools.cache
def enums_of_headers():
    known = {}
    for header in sorted((ROOT / "runtime").rglob("*.h")):
        for word, enums in enums_of(without_comments(header), header).items():
            known.setdefault(word, set()).update(enums)
    return known


def only_there(name):
    """What only Microsoft's compiler minds: static values made of a `static const` number that stands before them, unnamed types."""
    code = without_comments(name)
    known = {word: found.start() for found in CONSTANTS.finditer(code) for word in re.findall(r"(\w+)\s*=", found[1])}
    for found in STATIC.finditer(code):
        for word in re.finditer(r"(?<![.\w])[A-Za-z_]\w*(?!\s*=[^=])", found[1]):
            if known.get(word[0], len(code)) <= found.start():
                yield f"{code.count(chr(10), 0, found.start(1) + word.start()) + 1}: {word[0]} is no constant for Microsoft's compiler"
    for found in UNNAMED.finditer(code):
        yield f"{code.count(chr(10), 0, found.start()) + 1}: Microsoft's compiler warns of a type without a name here"
    own, shared = enums_of(code, name), enums_of_headers()
    for found in JOINED.finditer(code):
        first, second = (own.get(word) or shared.get(word) for word in found.groups())
        if first and second and not first & second:
            yield f"{code.count(chr(10), 0, found.start()) + 1}: {found[1]} and {found[2]} are of different enums, of which Microsoft's compiler warns"


def check(entry):
    command = [COMPILER, "-fsyntax-only", "-w", *arguments(entry)]
    result = subprocess.run(command, cwd=entry["directory"], capture_output=True, text=True)
    wrong = list(only_there(entry["file"]))
    return entry["file"], result.returncode or len(wrong), "\n".join([result.stderr, *wrong])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="*")
    parser.add_argument("--preset", default="release")
    args = parser.parse_args()
    listing = ROOT / "build" / args.preset / "compile_commands.json"
    if not shutil.which(COMPILER):
        raise SystemExit(f"{COMPILER} is missing: brew install mingw-w64, or apt install gcc-mingw-w64")
    if not listing.exists():
        raise SystemExit(f"{listing} is missing: build once")
    wanted = {str(Path(name).resolve()) for name in args.files}
    entries = [entry for entry in json.loads(listing.read_text(encoding="utf-8"))
               if entry["file"].startswith(str(ROOT / "runtime")) and not entry["file"].endswith(OTHER_SYSTEMS)
               and (not wanted or entry["file"] in wanted)]
    with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 2) * 3 // 4)) as pool:
        results = list(pool.map(check, entries))
    failed = [result for result in results if result[1]]
    for name, _, message in failed:
        print(f"{Path(name).relative_to(ROOT)}\n{message}", file=sys.stderr)
    print(f"{len(results)} files looked at, {len(failed)} do not compile for Windows")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
