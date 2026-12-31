<h1 align="center">Hero's Tail Recompiled</h1>

<p align="center">
  <b>A static recompilation of <em>Spyro: A Hero's Tail</em> (Xbox, 2004) for Windows, Linux and macOS.
  The game's own code is translated to C and runs without an emulator.</b>
</p>

<p align="center">
  <a href="https://www.youtube.com/watch?v=qRacZWR1QWA"><img alt="Watch the trailer on YouTube" src="https://img.shields.io/badge/Watch%20the%20trailer-6b3fa0?style=for-the-badge&logo=youtube&logoColor=white" height="36"></a>
</p>

<p align="center">
  <img alt="Platform: Windows 10 and 11" src="https://img.shields.io/badge/platform-Windows%2010%2F11-6b3fa0?labelColor=241535">
  <img alt="Platform: Linux on x86-64" src="https://img.shields.io/badge/platform-Linux%20x86--64-6b3fa0?labelColor=241535&logo=linux&logoColor=white">
  <img alt="Platform: macOS on Apple silicon" src="https://img.shields.io/badge/platform-macOS%20arm64-6b3fa0?labelColor=241535&logo=apple&logoColor=white">
  <br>
  <a href="https://github.com/fthomys/heros-tail-recompiled/actions/workflows/build.yml"><img alt="State of the last build" src="https://github.com/fthomys/heros-tail-recompiled/actions/workflows/build.yml/badge.svg"></a>
  <a href="LICENSE"><img alt="License: GPL-3.0-or-later" src="https://img.shields.io/badge/license-GPL--3.0--or--later-6b3fa0?labelColor=241535"></a>
</p>

<p align="center">
  <a href="https://discord.gg/myfKsuTnYE"><img alt="Join our Discord server" src="https://img.shields.io/badge/Join%20our%20Discord-5865F2?style=for-the-badge&logo=discord&logoColor=white" height="36"></a>
</p>

<p align="center">
  <a href="CHANGELOG.md">Changelog</a> ·
  <a href="docs/roadmap.md">Roadmap</a> ·
  <a href="KNOWN_ISSUES.md">Known issues</a> ·
  <a href="docs/README.md">Docs</a> ·
  <a href="CONTRIBUTING.md">Contributing</a> ·
  <a href="CREDITS.md">Credits</a> ·
  <a href="PRIVACY.md">Privacy</a> ·
  <a href="LEGAL.md">Legal</a> ·
  <a href="#something-went-wrong">Issues</a>
</p>

<!-- Until the project is listed there.
<p align="center">
  <a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>
</p>
-->

> [!IMPORTANT]
> **No game files are included.** You need an image of your own Xbox disc,
> the European or the US version. The game is translated on your computer.
>
> **This is not the original game.** Hero's Tail Recompiled is an independent project, not
> affiliated with or endorsed by Activision, Eurocom or Microsoft
> ([more](LEGAL.md#not-the-original-game-not-affiliated)).

On Windows and on a Mac with an Apple chip every level, boss and minigame of both discs loads and runs, but
each was only tried for a moment. It runs on Linux too, so far played there with a keyboard and a mouse.

## Features

- Both discs are recognised, unpacked and translated to C, every code section included.
- The graphics card draws the game through Vulkan, Direct3D 12 or Metal.
- The launcher tries out what the computer can draw and sets the resolution, smooth edges and frame rate by it. Profiles
  from Original to Epic are there to choose from.
- Awakened, a look of our own with sun and shadows, light, grass and water. It is off until somebody chooses it, and F10
  switches between it and the original at any time.
- Widescreen in the shape of the window, and up to 240 frames a second or as many as there can be.
- The films play with the game's own decoder.
- A keyboard and a mouse play every figure: the mouse turns the camera and aims
  ([keys](docs/development/running.md#keys)).
- Controllers of the Xbox, the PlayStation and the Switch are passed on to the game. One has been
  played with so far.
- Settings for the picture, the sound and the controls are in the game's own options, in its six languages, and the same ones
  in the launcher. The main menu has "Exit Game", and the pause "Exit to Desktop".
- The player's Discord profile shows the level and how much is done ([what is sent](PRIVACY.md#discord)). It can be turned off.
- Each saved game is a file of its own, with backups, and goes on on either disc. Those of an Xbox and of the European
  PlayStation 2 version can be [imported](docs/architecture/saved-games.md#importing).
- [RecompLauncher](docs/launcher/recomplauncher.md) can set the game up, change its settings and start it.
- Discs, saved games and settings can lie [beside the program](docs/user/portable.md), all in one folder.
- Every texture can be written out as PNG and replaced by [texture packs](docs/user/texture-packs.md).

What comes next, and what is planned after that, is on the [roadmap](docs/roadmap.md).

## Quick start

Take the package for your system from the
[latest release](https://github.com/fthomys/heros-tail-recompiled/releases/latest): Windows 10 and 11,
Linux on x86-64 or a Mac with Apple silicon. That page says how to install it. The launcher asks for the
image of your disc and does the rest.

Every change also makes a
[nightly](https://github.com/fthomys/heros-tail-recompiled/releases/tag/nightly) with the newest fixes. It may
break things that worked.

## Something went wrong?

Have a look at the [known issues](KNOWN_ISSUES.md) first. If it is not there, choose
**Tools**, **Open the log** in the launcher and send that file with a few words on what
happened, as an [issue](https://github.com/fthomys/heros-tail-recompiled/issues/new) or on
[Discord](https://discord.gg/myfKsuTnYE). Never attach files of the game.

What a line in the log means:
[docs/development/troubleshooting.md](docs/development/troubleshooting.md)

## For developers

```
git clone --recurse-submodules https://github.com/fthomys/heros-tail-recompiled.git
cd heros-tail-recompiled
make deps
make launcher     # asks for your disc image, translates it and plays
```

More on [building](docs/development/README.md) and on [how it works](docs/architecture/README.md).

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). Code of others keeps its own
license, see [CREDITS.md](CREDITS.md). Rights holders find an address in
[LEGAL.md](LEGAL.md#rights-holders).

## AI disclosure

Most of this project was written by AI: Claude (Anthropic), working in Claude
Code. The maintainer sets the goals, plays the game and decides what goes in.
`CLAUDE.md` and `.claude/memory/` are the notes Claude works from.
