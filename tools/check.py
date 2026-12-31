"""Check what is about to be committed: python tools/check.py

Fails on em or en dashes, on relative Markdown links that lead nowhere, on
Python that does not compile, on tracked files that look like the game, and on
settings in recomplauncher.json that runtime/settings.c does not have, or whose names are not those of our menus.
"""

import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DASHES = re.compile("[\N{EN DASH}\N{EM DASH}]")
LINK = re.compile(r"\]\(([^)\s]+)\)")
GAME_FILE = re.compile(r"\.(xbe|iso|xiso|edb|sfx|xmv|xbx|bmp|wav|exe|dll)$|(^|/)Filelist\.|^(work|gen|build)/",
                       re.IGNORECASE)
# Computed by tools/launcher_sounds.py.
OUR_SOUND = re.compile(r"^assets/launcher/sounds/[a-z_]+\.wav$")
# A row of settings.c: name, lowest, highest and first value.
SETTING = re.compile(r'\{ "([a-z-]+)", (\d+), ([^,]+), ([^,]+), \{')
# The English of a text in menu_texts.c and launcher/texts.h.
MENU_TEXT = re.compile(r'(?:^    \[T_\w+\] = \{|^    X\(\w+,) "([^"]+)"', re.MULTILINE)
STYLE_PART = re.compile(r'X\(\w+, "(\w+)"\)')


def anchors(markdown):
    for line in markdown.splitlines():
        if line.startswith("#"):
            title = re.sub(r"[^\w\- ]", "", line.lstrip("#").strip().lower())
            yield title.replace(" ", "-")


def launcher_settings():
    """What RecompLauncher would write that the program does not take, and defaults that are not ours."""
    known = {name: rest for name, *rest in SETTING.findall((ROOT / "runtime/settings.c").read_text(encoding="utf-8"))}
    # The program begins without a screen, and nearly all of them are wide (settings_use_screen()).
    known["widescreen"][2] = "1"
    # Off, low and high, and high at first.
    known |= {f"style-{part}": ["0", "2", "2"] for part in STYLE_PART.findall((ROOT / "runtime/style_parts.h").read_text(encoding="utf-8"))}
    names = {name.lower() for file in ("menu_texts.c", "launcher/texts.h")
             for name in MENU_TEXT.findall((ROOT / "runtime" / file).read_text(encoding="utf-8"))}
    for setting in json.loads((ROOT / "recomplauncher.json").read_text(encoding="utf-8"))["settings"]:
        for name in (setting["label"], setting["group"]):
            if name.lower() not in names:
                yield f"recomplauncher.json: {setting['id']}: our menus have no {name}"
        slider = setting.get("slider")
        values = [choice["set"] for choice in setting.get("choices", [])]
        if slider:
            values += [{slider["key"]: slider["min"]}, {slider["key"]: slider["max"]}]
        for name, value in [pair for each in [*values, setting["defaults"]] for pair in each.items()]:
            if name not in known:
                yield f"recomplauncher.json: {setting['id']}: there is no setting {name}"
            elif int(value) < int(known[name][0]) or known[name][1].isdigit() and int(value) > int(known[name][1]):
                yield f"recomplauncher.json: {setting['id']}: {name} cannot be {value}"
        for name, value in setting["defaults"].items():
            if name in known and known[name][2].isdigit() and value != known[name][2]:
                yield f"recomplauncher.json: {setting['id']}: {name} is {known[name][2]} at first, not {value}"


def main():
    listed = subprocess.run(["git", "ls-files", "-co", "--exclude-standard"], cwd=ROOT,
                            capture_output=True, text=True, check=True).stdout.splitlines()
    problems = [f"{name}: looks like a game file" for name in listed if GAME_FILE.search(name) and not OUR_SOUND.match(name)]
    for name in listed:
        path = ROOT / name
        # Other people's files stay as they are.
        if not path.is_file() or name == "LICENSE" or name.startswith("third_party/"):
            continue
        try:
            text = path.read_text(encoding="utf-8")
        except UnicodeDecodeError:
            continue
        for number, line in enumerate(text.splitlines(), 1):
            if DASHES.search(line):
                problems.append(f"{name}:{number}: em or en dash")
        if name.endswith(".py"):
            try:
                compile(text, name, "exec")
            except SyntaxError as error:
                problems.append(f"{name}:{error.lineno}: {error.msg}")
        if name.endswith(".md"):
            for target in LINK.findall(text):
                if re.match(r"[a-z]+:", target):
                    continue
                file, _, anchor = target.partition("#")
                linked = (path.parent / file).resolve() if file else path
                if not linked.exists():
                    problems.append(f"{name}: dead link {target}")
                elif anchor and linked.suffix == ".md" and \
                        anchor not in anchors(linked.read_text(encoding="utf-8")):
                    problems.append(f"{name}: no heading for {target}")
    problems += launcher_settings()
    print("\n".join(problems) or f"{len(listed)} files checked, nothing to complain about")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
