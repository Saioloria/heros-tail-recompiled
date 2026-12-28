# The valley

Behind the menus is a valley at dusk with a village, velvet trees and a gate of dragon horns. It is close to the game's
look and made by us: `tools/launcher_scene.py` builds all of it, nothing comes from the game.

Without a disc the enemy's dark crystals stand in the gate and the land is withered. While the first disc is translated,
the crystals glow and life comes back from the gate on, as far as the translating is. At the end the crystals burst and
the gate opens.

## Light

A picture of the valley holds the light of one group of lamps only. The graphics card adds them up in every frame, in 16
bits a channel, so the light can change:

| Picture | Light |
|---|---|
| `sun`, `glow` | the evening sun and the sky; mushrooms, windows and what else shines by itself |
| `gate` | the gate, in white. The disc that is chosen gives it its colours |
| `moon`, `crystal` | the withered valley: what is left of the light, and the crystals |
| `locked` | the awake valley around the gate with the crystals still in it, by day above and in their own light below |

Others tell the shader where things are:

| Picture | Holds |
|---|---|
| `normal`, `colour` | for the small light the pointer carries |
| `masks` | what is solid awake and withered, the rest is sky; the inside of the gate |
| `fields` | how far each place is from the gate over the ground, how much the wind moves it, how near it is |
| `things` | which thing is where, for the pointer |

The valley leans with the pointer. For each place on the screen the shader looks from the front to the back for the first thing
that has moved there, so a tree covers what is behind it. What comes into view beside its edge is in no picture and is mirrored
from next to it. Between a tree and the sky behind it `fields` is soft, which would tear the edges, so it is made firm while it
is read.

The sky, what turns in the gate and the haze are drawn by the shader. A second pass develops the result: the glow around
what is bright, the tone, and the valley out of focus behind a page. SDL's renderer cannot take our shaders, so both
draw into a texture of our own, which it then shows.

What the board beside the gate says is written into a picture of its own, and the shader burns it into the wood. So it leans, is lit
and goes by on the way into the gate like everything else.

Without a graphics card for the shaders the valley is a still picture, put together once from the same files. The land wakes
up by showing through. `SDL_RENDER_DRIVER=software` shows that.

## Making the pictures

```
python tools/launcher_art.py            # everything, about seven minutes on an M4
python tools/launcher_art.py kit        # only the parts of the menus
python tools/launcher_art.py logo       # only the logo
python tools/launcher_art.py pointer    # only the mouse pointer
```

It needs Blender 5, Pillow and numpy. The build takes the finished files from `assets/launcher/`, so this is only for
changing them. `HT_ART_PERCENT=50` renders smaller, for trying things.

| Tool | Makes |
|---|---|
| `launcher_scene.py` | the valley |
| `launcher_kit.py` | the emblem, gems, stones, icons, keys and buttons, seen from the front, the leather of the boxes, the mouse pointer, and the shield of the [icon](../development/packages.md#pictures) |
| `launcher_badge.py` | the ring and the gem that stand for the shield where the icon is small |
| `launcher_shapes.py` | shapes and painted materials for both |
| `launcher_art.py` | calls the others, turns what they render into `assets/launcher/`, and writes where everything is |
