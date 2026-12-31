# RecompLauncher

[RecompLauncher](https://recomplauncher.com) installs and starts recompiled games. What it does with ours is in
`recomplauncher.json`, by [its guide](https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md).
`tools/package.py` puts the file where it is looked for:

| Package | Place |
|---|---|
| Windows zip, Linux tar.gz | in the folder, beside the program |
| Linux AppImage | at the top, beside `AppRun` |
| macOS zip | beside the app |

It opens neither the installer nor the DMG.

| Step | Command |
|---|---|
| Set up | `heros-tail-recompiled --prepare --game=IMAGE --user-dir DATA` |
| Play | `heros-tail-recompiled --play --user-dir DATA` |

`DATA` is the folder it keeps for the game, `recompdata` in the game's own. Everything is written there: the unpacked disc
and its translation, saved games, settings, texture packs and the log. What the two commands do is in the
[overview](README.md#setting-up).

- After every new release it sets up again. From the unpacked disc in `work/` that works without the image as well, and
  only what changed is compiled.
- Our window opens once, before the first game: there the computer is [measured](window.md#measuring) and the player is asked for the style. Then the game begins by
  itself. Whoever does not touch anything for 30 seconds gets what we recommend, so Play needs no second press, as their guide wants it for `"opens": "game"`. Who
  cancels plays as on the Xbox and is not asked again. "Graphics Test" among the settings there does it once more (`measure-next`).
- Up to v0.1.4 nobody was measured there. Whoever still has the Xbox's 640x480 from then counts as a new player once.
- Somebody who has changed the picture there before the first game is not measured. In Big Picture mode our window fills the screen.

| Variable it sets | What we do with it |
|---|---|
| `RECOMPLAUNCHER=1` | our launcher neither looks for [updates](updates.md) nor has the row for them. `--play` measures a new player's computer first |
| `RECOMPLAUNCHER_DATA` | the user folder, unless `--user-dir` or `HT_USER_DIR` names one |
| `RECOMPLAUNCHER_MODE=bigpicture` | our window fills the screen |

## What is in the file

- The rows stand in the groups of [our own menus](../architecture/runtime.md#options), in their order and with their English names. Keys,
  buttons and the profile are left to the game. A settings file that RecompLauncher makes itself begins with the profile Automatic, or it would count as one from before there
  were profiles. A setting that gets another name, range or default is changed there too;
  `tools/check.py` compares both, the names of rows and groups too.
- The checksums of the discs are Redump's, for images of the whole disc. A smaller image (`.xiso.iso`) works the same, only without
  the launcher's note that it is a known one. Which disc it is, `--prepare` finds out.
- Exit code 3 has no text of its own there: a Windows program that crashes can end with it too.

## Testing

`tools/recomplauncher_test.py` goes through a wrong file, setting up, Cancel, an update, playing and the first game of a new player with the arguments in the
file. `tools/package_test.py` looks whether each package has the file and the program it names.

The file fits their [schema](https://recomplauncher.com/schema/recomplauncher.json). In RecompLauncher itself nobody has tried it
yet.
