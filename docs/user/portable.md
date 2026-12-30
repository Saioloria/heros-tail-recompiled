# Everything in one folder

Discs, saved games, settings, texture packs and the log are normally in the [user folder](texture-packs.md#where-they-go) of
the computer. With "Portable" they are in a folder `portable` beside the program, so that the program's folder has everything
and can be copied to another drive or taken along.

## Turning it on

In the launcher under Settings, System, "Portable". It moves what is there already and starts again. On the same drive that is
done at once, to another one it copies first and deletes the old files only once all of them have arrived. Turning it off moves
everything back.

Or make an empty folder with the name `portable` before the first start. Then the program begins with nothing in it, and what
is in the user folder stays there.

| Package | Where `portable` goes |
|---|---|
| Windows, installer or zip | into the folder of the program |
| Linux tar.gz | into the folder of the program |
| Linux AppImage | beside the `.AppImage` file |
| macOS | beside the app. Give the app a folder of its own first, and drag it there with the Finder: before that macOS may run it from a hidden place |

## Good to know

- [Updates](../launcher/updates.md) leave the folder alone. The zip for Windows does not update itself: unpack the new one over
  the old one. The installer can put the program into any folder, also on a stick, and does update itself there.
- A program that somebody puts into a folder without the right to write, such as `C:\Program Files`, cannot be portable.
- On another computer choose "Measure again" in the settings under Graphics, as the graphics were chosen for the first one.
- Windows, Linux and macOS each need the disc translated for themselves. The launcher does that from the same folder, without
  the disc image.
- When both places have files, the folder beside the program counts, and the launcher moves nothing.
