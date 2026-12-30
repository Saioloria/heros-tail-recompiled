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
- Our window does not open, so nobody's computer is [measured](window.md#measuring). Nobody is asked for the style either. The picture
  begins as on the Xbox, and the player chooses from there.

| Variable it sets | What we do with it |
|---|---|
| `RECOMPLAUNCHER=1` | our launcher neither looks for [updates](updates.md) nor has the row for them |
| `RECOMPLAUNCHER_DATA` | the user folder, unless `--user-dir` or `HT_USER_DIR` names one |

## What is in the file

- The rows are those of the menu in the game, with their English names ([running.md](../development/running.md#settings)). Keys,
  buttons and the profile are left to the game. A setting that gets another name, range or default is changed there too;
  `tools/check.py` compares both.
- The checksums of the discs are Redump's, for images of the whole disc. A smaller image (`.xiso.iso`) works the same, only without
  the launcher's note that it is a known one. Which disc it is, `--prepare` finds out.
- Exit code 3 has no text of its own there: a Windows program that crashes can end with it too.

## Testing

`tools/recomplauncher_test.py` goes through a wrong file, setting up, Cancel, an update and playing with the arguments in the
file. `tools/package_test.py` looks whether each package has the file and the program it names.

The file fits their [schema](https://recomplauncher.com/schema/recomplauncher.json). In RecompLauncher itself nobody has tried it
yet.
