# The window

It opens in front of a [valley](valley.md), has 1920x1080 design pixels and keeps its shape at every size. The menus are
crooked boxes of dark leather with a ragged edge; what is chosen has a violet light behind it and a gem beside it.

| Page | What it holds |
|---|---|
| Main | playing, or choosing a disc image while there is no disc; the ways to the other pages; a [newer version](updates.md) when there is one; the Discord server of the project behind its logo at the bottom right; the build |
| Discs | a tab for each disc somebody has: playing it, translating it again, how far it is while it is translated, cancelling. The last tab adds one |
| Saved games | a tab for each of the three places: level, playing time and dates, importing a game, and what was saved over there, to be brought back. What it takes the place of goes to the backups ([saved-games.md](../architecture/saved-games.md)) |
| Settings | the pages of the menu in the game with all their rows ([running.md](../development/running.md#settings)), both keys of each act, all buttons of the controller, and System with the language, the updates and what the log keeps |
| Textures | the texture packs with their size, choosing and deleting one; the [remaster](remaster.md); writing out the game's own textures |
| Tools | the log, the user folder, the project's page, its Discord server |
| What went wrong | the reason in plain words, the exact one below it, and the log. For an unknown version of the game a report instead |

In the valley, the gate plays the disc that is named on the board beside it; the board says so while the gate is pointed
at. With more than one disc there is a stone for each in front of the gate: choosing one gives the gate its colours,
choosing it again plays it. While the first disc is translated, the gate shows the percentage, while another one is, its
stone does. The first one leads back to the valley from whatever page it was added on, as the valley wakes up meanwhile.

Playing closes whatever page is open. A disc that has to be translated again for it, as after an update, leads to the valley too:
it withers and wakes up as for a first disc, and then the way goes on through the gate into the game, unless somebody has gone
to another page meanwhile.

## Measuring

Once a new player has a disc and the valley is awake, a box shows how the computer is tried out for the profile
[Automatic](../architecture/runtime.md#graphics-profiles): each step with its resolution, smooth edges and pictures a second as it
comes in, the chosen one in gold at the end. It takes 15 to 20 seconds and can be cancelled; then it comes again with the next start.
"Measure again" in the settings under Graphics does the same at any time and chooses that profile.

The valley stands almost still meanwhile, because both use the same graphics card. While the remaster works, nothing can be
measured.

## Choosing

An entry is chosen with the mouse, with the arrow keys or Tab and Enter, or with a controller; the hints at the bottom
show the keys or buttons of what was used last. Left and right change a value. Escape, the right mouse button or a click
on the wooden button at the bottom right go back.
Lists that do not fit are moved by the wheel, and follow what is chosen.

The settings are those of the menu in the game and lie in the same `settings.ini`, so a change in one shows in the
other. Both take their rows from `more_options.c`.

The mouse pointer is a dragon's paw. Its gem sparkles over whatever can be clicked, in the menus of the game too.

## Sounds

A click sounds like wood: choosing something, going back, changing a value, a switch going on or off. Pointing at
something makes no sound. The slider at the top right of every page is the volume (`launcher-volume`); the loudspeaker beside it
turns it off and on. It is for the pointer, keys and controllers have the same in the settings under Sound.
The slider says "Launcher", because the game has a volume of its own.
`tools/launcher_sounds.py` computes the sounds in `assets/launcher/sounds/`; nothing is recorded or taken from the game.

## Texts

In the six languages of the game, in `texts.h`; what the menu in the game says as well comes from `menu_texts.c`. The
window starts in the language of the computer, the choice is kept as `language`.

## Files

| File in `runtime/launcher/` | Does |
|---|---|
| `launcher.c` | the main page, tools, what went wrong, the file dialog, hiding while the game runs, test scripts |
| `discs.c` | the discs somebody has, how each looks, their page |
| `saves_page.c` | the saved games |
| `settings_page.c` | the settings, and asking for a key or a button |
| `measure_box.c` | the box in which the computer is [measured](#measuring) |
| `update.c`, `update_box.c` | finds, loads and installs a [newer version](updates.md); the box about it |
| `textures_page.c` | the texture packs, the remaster, writing out |
| `pack_list.c` | counts the texture packs, compares them with the disc, deletes them |
| `remaster.c`, `upscale.c`, `checkpoint.c` | the remaster: the way through it, a texture before and after the upscaler, a model from PyTorch |
| `system_tools.c` | programs every system has, such as `curl`, unpacking, deleting a folder |
| `boxes.c` | what pages are made of: boxes, tabs, lines, lists, buttons, hints |
| `ui.c` | the window, the text, input, and drawing the parts of the menus |
| `scene.c`, `scene_shaders.h` | the valley |
| `sounds.c` | plays the sound of a click |
| `art.c` | the pictures and sounds of `assets/launcher/` and the font, built into the program |
| `texts.h` | the texts |
| `scene_places.h`, `kit_places.h`, `pointer_places.h` | where everything is in the pictures, written by `tools/launcher_art.py`. Discord's logo is made by `tools/launcher_discord.py` |
