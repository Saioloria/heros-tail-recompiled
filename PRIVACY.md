# Privacy

Hero's Tail Recompiled collects nothing. It goes online for two things, both with `curl`. Whoever is asked sees your address
and what is asked for, as with every download:

- The launcher of a package asks GitHub at every start whether there is a [newer version](docs/launcher/updates.md), and fetches
  it when you choose "Install". Nothing about you or your computer is sent along. "Updates" in the settings under System
  switches it off. A program you built yourself never asks, and neither does one that RecompLauncher started: that launcher looks
  for new versions itself.
- "Download and test" for the [remaster of the textures](docs/launcher/remaster.md) fetches an upscaler and a model from GitHub
  and Hugging Face. Your textures stay on your computer.

Building it downloads four libraries from GitHub the first time: SDL3, glslang, SPIRV-Cross and Capstone.

What the game saves, your settings, the shaders it needed and textures you let it
write out go to one folder on your computer ([where](docs/development/running.md)). When you report a problem,
you choose what to attach; a log contains the folder paths you started the
program with.

The launcher and the two buttons in the title's menu open a page of this project on GitHub, or the invitation to its Discord server, in your browser when you ask for it. For a version of the disc it does
not know, that page is a new report with the day the game was built, its region, its version and its hash filled in.
Nothing is sent before you send it there.

## Discord

If the Discord app runs on your computer, the game tells it what your profile shows: the name of the game, the level, how much is done, how many
gems and eggs you have, and since when you play. It hands this to the app on the same computer and to nobody else; what Discord does with it is up to
Discord and your settings there. "Discord Presence" in the launcher's settings, under System, turns it off. Without the app nothing happens.

This page changes together with every feature that goes online.
