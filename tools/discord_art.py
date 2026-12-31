"""Make the pictures for the application at Discord: python tools/discord_art.py

    python tools/discord_art.py            into assets/discord/: logo, progress, light-gem, dark-gem, egg
    python tools/discord_art.py --keep     without rendering them again

They are uploaded by hand under "Rich Presence, Art Assets" (docs/development/discord.md) and belong to no build. runtime/activity.c calls
them by these names. tools/launcher_kit.py renders what stands on them, on the ground of the program's icon. All of it is our own
art, none of the game's. Needs Blender, Pillow and numpy.
"""

import argparse

from icon_art import SIZE, cut_out, picture, small
from launcher_art import ROOT, WORK, render

OUT = ROOT / "assets" / "discord"
# What is rendered under which name, and how wide it stands on a ground of SIZE. Discord cuts the small ones round.
PICTURES = {"logo": ("crest", 960), "progress": ("star", 700), "light-gem": ("light-gem", 480), "dark-gem": ("dark-gem", 480), "egg": ("egg", 500)}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--keep", action="store_true")
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    for name, (thing, wide) in PICTURES.items():
        if not args.keep:
            render("launcher_kit.py", thing)
        small(picture(cut_out(thing), wide), SIZE if name == "logo" else SIZE // 2).save(OUT / f"{name}.png", optimize=True)


if __name__ == "__main__":
    main()
