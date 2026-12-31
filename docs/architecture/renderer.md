# Renderer

`runtime/gpu/` draws with the GPU interface of SDL3, a thin layer over
Vulkan, Direct3D 12 and Metal, so one renderer serves all three systems.
Vulkan comes first on Windows and Linux, because Microsoft's shader compiler, which
Direct3D 12 needs, is slow enough to be seen as a stutter.

The toolkit's executor hands over each batch as the game sent it, with the
registers of the graphics chip (patch 0005). Everything runs on the
executor's thread:

| File | Does |
|---|---|
| `renderer.c` | a batch, a clear, a copy or a finished frame: reads the registers, picks shaders, textures and targets, records the draw |
| `vertex_shader.c` | a vertex program of the chip as GLSL |
| `pixel_shader.c` | the register combiners and texture stages as GLSL |
| `shader_compiler.c` | GLSL to SPIR-V with glslang, while the game runs |
| `shader_cross.c` | SPIR-V to HLSL for Direct3D 12 and to Metal's language, with SPIRV-Cross |
| `vertices.c` | the game's vertex formats and primitives as one stream and a list |
| `textures.c` | swizzled, palette, compressed and 3D textures; uploads them again when a hash says the game changed them |
| `disc_textures.c`, `texture_packs.c` | the pictures in the game's archives, and [packs](texture-packs.md) in their place |
| `wide.c` | [flat things](#widescreen) in a picture wider than 4:3 |
| `sunlight.c` | what the [sun](#sun-and-shadows) shines on, and the figures as it sees them |
| `lamps.c`, `glows.c` | the [light of fire and magic](#light), and of what [glows](#what-glows) without one |
| `grass.c` | the [grass](#grass) on the meadows |
| `water.c` | the [water](#water), and what it and ice mirror |
| `surfaces.c` | what the game draws into; lives on the card and can be larger than the game's picture |
| `pipelines.c` | blending, depth, stencil and culling as pipelines |
| `known_shaders.c` | keeps every shader and pipeline, and makes them [ahead of the game](#shaders-ahead-of-the-game) |
| `shader_list.c`, `listed_draws.h` | what the game is known to draw with, for somebody who never played |
| `timing.c` | what a slow frame spent its time on and which frames wait for shaders, for `HT_SLOW_FRAMES`, and when each frame came, for `HT_FRAME_TIMES` |
| `passes.c` | writes down the draws of a frame and arranges them in as few [passes](#passes) as possible |
| `commands.c` | the memory of vertices and uploads, and sends everything to the card, which is [never far behind](#keeping-up-with-the-card) |

Not there: the fixed vertex pipeline, logic operations, two-sided lighting, visibility
tests, window clips that draw outside. Whatever the renderer cannot do is said once in the
log as `[GPU] ... is not supported`. `--software` uses the toolkit's renderer on the CPU
instead, which is slow and good for comparing pictures.

## Positions

The chip cuts positions to 1/16 of a pixel, and Direct3D counts on that: it moves everything by 17/32, which
is the middle of a pixel only once it is cut. `vertex_shader.c` cuts the same way, or a picture as large as the
screen would leave the first row and column free.

With `--render-scale` the middle of the first pixel is elsewhere, and what was moved goes with it. That is every
program with Direct3D's transform to the screen (constant -37) and every position the game moved by 17/32 itself.
With `--anti-aliasing` it goes on to the edge between two pixels. Through the middle, two rectangles side by side would
each cover half of the samples there, and the one that ends reads its texture behind its end, where the other side
of it begins: a thin line along every tile of a menu's ground. Between the pixels each covers the same ones as a whole.

The rectangles of the glow are not moved. Their edges lie between two pixels and stay there: otherwise the draw that
replaces the last picture would miss the last row, and the draws that add to it would make it brighter with every
frame.

A texture that is laid over a rectangle once is not repeated there, whatever the game says. Its edge would take the
colour of the one opposite, which was a thin line beside every menu.

## Glow

The game blurs its [glow](../game-notes/graphics.md#glow) by laying a small picture over itself nine times, a pixel and a half
apart. Drawn six times larger, those are nine pixels, the picture is sharp, and one sees nine of them instead of a soft light. So
what the game draws into keeps its own size, whatever `--render-scale` says, when it is narrower than the screen, not swizzled and
without a depth buffer. In the title and the levels looked at, that is the glow alone.

What such a target takes from the large picture is made small first, each pixel the middle of all it was drawn with. One of them
alone would let the glow flicker.

## Small pictures and letters

Icons and letters were made for 640 by 480, where a texel is a pixel, and the game asks for no filter. With `smooth-menus`
and a larger picture `pixel_shader.c` takes them from 16 texels instead of one: a wide filter takes the steps out of their
edges, and where they end the alpha gets a steep curve that makes the edge firm again. What is drawn in black lies below
something else as its dark edge, several times and a pixel apart, as below the line about [skipping](runtime.md#skipping).
It stays soft, or the copies would add up to steps again. Pictures of a
[pack](texture-packs.md) are large enough and only get the usual filter.

The [places of the characters](../game-notes/archives.md#fonts) on the disc cut letters that are drawn larger. `font_places.c` puts the right ones into
the game's memory while the resolution is above 640 by 480, and the disc's back when it is not.

## Widescreen

The surfaces keep the game's 640 by 480 pixels and are stretched to the window. The game draws the world for that
([runtime.md](runtime.md#widescreen)), and everything else gets its shape here, on the picture itself:

| Batch | What happens |
|---|---|
| flat, with a [vertex program](../game-notes/graphics.md#vertex-programs) that takes pixels | squeezed towards the middle |
| flat, as wide as the screen and without a picture of the disc: fades, the glow | nothing |
| not flat, in a clip narrower than the screen: the shop's windows | the clip is squeezed, and the batch goes with its middle |
| the same while a [wide page](runtime.md#wide-menus) is open | the clip and the middle go outwards first. Letters in the window of the abilities go with the one they belong to |
| anything in a small clip at the corner 0, 0: [drawn for later](../game-notes/graphics.md#a-frame) | nothing |

## Sun and shadows

With the part [`style-sun`](runtime.md#the-style) land, houses, trees and rocks are lit from one side and throw shadows. The game has no lamps:
its light is [painted](../game-notes/graphics.md#the-light-of-the-land) into the corners. So the sun is worked out from the level's shape.

| Step | Where |
|---|---|
| the shape of the whole level, from its file on the disc. The game only has the pieces in memory that are near, and shadows would appear with each one that is loaded | `land.c` |
| a map of how near to the sun the first thing is that its light meets, 0.08 to 0.15 units a texel, up to 8192 by 8192 with 16 bits. It is fixed to the world, so nothing in it depends on the camera | `sun_map.c` |
| how much of the sky each corner sees, in 24 directions. Below 5 % the sun changes nothing, from 25 % on everything: caves and houses stay as they are | `sun_map.c` |
| all of this on a thread of its own, 30 to 350 ms on an M4. A level with a single map begins it behind the loading screen, others when the map is known | `sun.c` |
| which pieces are in memory, and where, in the frame they are loaded | `sun.c` |
| a batch is known by the address of its corners. Its place in the world comes back from its place on the screen, so that trees may sway | `sunlight.c` |

The colour of a corner is multiplied before the texture, so fog, glow and texture packs work as ever. Whatever is not part of a level's file,
such as figures, gems and doors, is left alone and never gets darker.

| Rule | Why |
|---|---|
| an edge is the weighted share of 6 by 6 texels, each compared with the plane of the surface | soft without a grid, and slopes do not shade themselves in stripes |
| the lowest bit of a texel says that no edge is near, the next one that nothing near throws a shadow on what lies there. One look at the map is enough then, which holds for nearly nine tenths of the land. Where the middle and the four corners agree, five are enough | the looks are most of the cost |
| the figures are looked for only in the rectangle around each, eight at most. The processor moves their corners as the game's program does to find it, 40 microseconds for 17 of them | the same |
| below a roof neither map is looked at | the same |
| land without holes in it is drawn without the alpha test | the card leaves out what lies behind something |
| a flat piece of something round that is turned away already does not count what is close to it | a hard edge would run where the light still fades |
| what is painted dark gets less shadow | it is mostly a shadow already, and a second one makes a hole |
| shade over warm colours stays warm | a cool one turns orange into grey |
| tufts and flowers take the light of the ground and throw no shadow | each blade would be lit by itself |
| lava gets neither light nor shade | it glows by itself |
| sand and snow that are nearly white already get no more light | they would lose their pattern |
| a level that is painted dark gets a milder shadow, and both light and shade are raised by how much of its land the sun reaches | the Dragon Swamp has 18 % in the sun and would go black. Dark levels stay as bright on the whole as they were, bright ones lose up to a fifth |

Figures throw their shadow from the same side. The game draws them into [a texture](../game-notes/graphics.md#shadows) as seen from above.
`sunlight.c` keeps those batches, and the first land with that texture says where it looks from. Then they are drawn once more as the sun sees
them, with how far away they are instead of a colour. Below the sky that takes the place of the game's own shadow, elsewhere the game's stays. Very near to the figure the shadow begins gradually, as
the distance is kept in 8 bits and a sharp limit would show as a line at the feet.

Where the camera is comes from the land, whose matrix is the camera's own. In Cloud City everything is placed, and some of it swings. There each
thing says where the camera would be if it stood as in the file, and the next frame believes those that agreed with most others. Until one of
them is drawn, the game's own shadows stay.

`suns` in `sun.c` has the direction for each level. It is the side to which walls are painted a little brighter. Levels that are not listed
look as in the original: those below the ground, Swamp Attack at night, the title and the credits.

| In the lists of `sun.c` | What it does |
|---|---|
| `NIGHT`: Stormy Beach and the minigame 0x010000BF | the light is that of a moon, cooler than what it falls on |
| `SHELL`: Cloud City | the sky is a shell around the level and part of it. It is left out, or it would keep the sun away |
| `rooms`: the laboratory in Dragon Village | a room that has no roof, which the camera never shows. The sun stays out |

### Two levels at once

The levels are joined by [passages](../game-notes/levels.md#passages), and what is seen beyond a seam belongs to another map. So `sun.c` follows every
map the game has loaded, the one that is played first and up to four, and makes the same for each, one after the other. Every one has a slot in
`sunlight.c` with its own map of the sun, corners, ground and lava. A batch belongs to the level in whose pieces its corners lie, and
the shader gets that level's numbers.

| Rule | Why |
|---|---|
| a neighbour that comes or goes leaves the others alone | it is loaded while one plays |
| the light of fire and what glows is the same for all | it falls across the seam |
| the shadows of figures are drawn once in a frame, for the first land that shows them, and count in every level with a sun | a figure stands in one place |
| the title and the shop are left out | they are loaded beside whatever is played, and look as on the disc |

## Light

With the part [`style-light`](runtime.md#the-style) fire and magic light up what is around them. The game has [lights of its own](../game-notes/graphics.md#lights)
for that, but they are weak and only worked out at the corners, which lie several units apart on the land.

| Step | Where |
|---|---|
| the game's list of lights is read once a frame. Each comes within a tenth of a second and fades within half a second, whatever the game does | `light.c` |
| land and what is placed on it gets them for each pixel, 2.4 times as bright and 1.7 times as far. The place and the normal are those [the sun](#sun-and-shadows) uses, so a level below the ground is read from the disc too, without a map of shadows | `lamps.c`, `pixel_shader.c` |
| the game's own light is taken out of those draws | `renderer.c` |
| figures and loose things keep the game's light, half as much again | `renderer.c` |

| Rule | Why |
|---|---|
| where the normal of a corner and the surface differ by more than 30 to 55 degrees, the surface counts | at a ledge the normals are turned halfway to the other side, which would leave a dark rim |
| what is turned away still gets a little | light comes back from everything around, and a rock beside a fire is not black behind |
| the brighter a place already is, the less is added | it keeps its colour and its pattern |
| light that reaches further than a breath is not made stronger | it is a flash over the whole place |
| a breath loses half of its light at 0.28 of its reach, what glows at 0.45 | a cave would be lit evenly up to its corners and look flat |

### What glows

Sparks, lava that shoots up, imps, lasers, dark crystals and Sparx have no light in the game. `glows.c` reads them off the draws themselves:

| What is drawn | Glows when |
|---|---|
| a particle | it is added to the picture, or it is blended and has a strong colour. Flames do; smoke, dust and water are grey |
| a beam of a laser | it is added. It counts as a light every 3 units |
| a disc that faces the camera, as the one of Sparx | it is added, or fades to its rim |
| a small thing that is no piece of the level, as a dark crystal | it is added |
| a figure whose program has no lamp | its picture is orange all over: imps and birds of fire |

Up to a thousand of them in a frame become a few lights. Each goes to the light that is nearest, within 5 units, or begins a new one.
Another colour counts as further away, so that Sparx beside a crystal does not make one beige light of the two. A light
follows the middle of its own within a tenth of a second and changes its strength within a third, so nothing flickers when single sparks
come and go. Twelve lights at once are the most, those of the game first, then the largest near the camera. White ones are weaker, as most
are the flash of a hit, and beside a light of the game a glow gives none.

Figures have [room for three lamps](../game-notes/graphics.md#the-light-of-figures) and the game uses one, so the light of glows and lava goes
into the second. Loose things only become brighter, by where their middle is. The sky is left out: its middle is at the figure.
Nothing gets darker by any of this.

### Lava

Lakes of lava stand still, so `bounce.c` works out their light once, when the level is loaded: lava is cut into pieces of 3 units, and each
corner within 16 units gets its share, by distance and by where the two surfaces look. Nothing is looked at in between, so it also goes through
thin rock. For what moves the same is worked out in every frame, where it is. It is weak on purpose: walls beside lava are painted orange already.

### Corners and the colour around them

Corners and niches are a little darker, and what stands beside bright ground takes some of its colour. That is worked out when a level is loaded
and fixed to the world, so it cannot flicker, and costs next to nothing while one plays:

| Step | Where |
|---|---|
| from every corner of the level 72 rays go out evenly in all directions, of which those on its outer side count. What they meet within 9 units closes the corner, the more the nearer it is, and gives it its colour. All corners use the same directions, so there is no noise | `rays.c`, `bounce.c` |
| the ground gets the same at every unit. Its corners can be far from the rock that stands on it. Up to four floors over each other are kept for each place | `bounce.c` |
| this runs on half of the cores after the sun is ready, 0.1 to 3 s, and comes in within one and a half seconds. When the level changes it stops | `sun.c` |
| the shader multiplies the paint by openness and tone, and adds the light of lava. Walls and ceilings take the openness from their corners, the ground from the two pictures of it. Where there is a single floor that goes on evenly, a bit in its height says so, and two looks are enough instead of eight | `vertex_shader.c`, `pixel_shader.c` |

| Rule | Why |
|---|---|
| the colour from around changes the tone of a corner, never how bright it is | else it would fill what the openness makes darker |
| everything is multiplied, except lava | what the game paints or makes black stays black |
| nothing gets darker than 45 % | niches stay friendly |
| what is open becomes brighter by two fifths of what the corners lose on the mean | the level stays about as bright, and a meadow is not bleached |
| a corner that sees the back of something is left alone | it lies in the ground or in another thing |
| leaves and grass throw nothing | they would make the ground patchy |
| figures and loose things are left alone | they must never get darker |

The changes to the paint come in as input 15, two words with four bytes each. It is the only one that none of the game's programs reads: the land needs
input 14 for its [second colour](../game-notes/graphics.md#the-light-of-the-land).

## Grass

With the part [`style-grass`](runtime.md#the-style) single blades grow on the [meadows](../game-notes/graphics.md#meadows). Where they stand is worked out
once for the whole level, when it is loaded, and all of them lie on the card from then on. Nothing is made or dropped while the camera moves.

| Step | Where |
|---|---|
| the ground is read from the disc, sheet over sheet as the game draws it. That gives each place its share of meadow and its colour | `land.c`, `meadow.c` |
| at every half unit a ray goes up: nothing grows below what lies close above, or inside a rock or a house, whose back is seen to at least three sides too | `meadow.c`, `rays.c` |
| 9 tufts stand on each square unit, unevenly but never in rows, each with the sun and the sky of its place. This takes 0.05 to 0.6 s on half of the cores, before the [corners](#corners-and-the-colour-around-them) | `meadow.c`, `sun.c` |
| squares of 8 by 8 units are drawn or left out as a whole. Tufts have 17 blades near the camera, 10 from 11 units on and 6 from 24 on | `grass.c` |
| they are drawn after the land and the shadows of figures on it, before the first smoke or light | `renderer.c` |

| Rule | Why |
|---|---|
| a blade has the colour of the ground below it, with its light, shadows and fog | the meadow goes over into the painted ground without an edge |
| it has the ground's [second colour](../game-notes/graphics.md#the-light-of-the-land) too and goes over to it as far as the meshes below do in that frame | it turns green with the land once a dark crystal is broken |
| what the next distance lacks shrinks before it is reached, and tufts go one after the other up to 70 units | nothing pops |
| grass gets lower towards paths and rocks over 2 units, but goes on to a ledge or a wall | there the ground itself ends |
| the front of a triangle is told by the order of its corners | some [normals](../game-notes/graphics.md#meadows) point the wrong way |
| pictures with holes in them, as of carpets, are asked for in the sheets and not by a ray | rays leave out leaves |
| what lies blended on the ground, as paths and flowers, counts as a third of a meadow | none grows on a path, and it is low beside flowers |
| around gems it is a seventh as high, and it bends away from the figure and stands up again within 2.4 s | they have to be seen |
| the wind goes by the time of the game and not by the clock | it stands still in a pause |

Low draws two thirds of the tufts, spread wider, up to 50 units. High costs 0.4 ms a frame on the mean while one runs and 0.8 ms at most, on an M4 at 1920x1440 with 4 samples.
Its shaders are not on [the list](#the-list): a thread of its own makes them when the part is on, and nothing grows until they are there.

## Water

With the part [`style-water`](runtime.md#the-style) [water and ice](../game-notes/graphics.md#water-and-ice) look wet. Low mirrors only the sky, high everything.

| What | How it is drawn |
|---|---|
| the sea and lakes | a shader of their own: waves, clear where it is shallow, light on the ground, foam, rings around whoever swims, sparks of the sun, and from below a bright window overhead |
| swamps, pools, brooks and ice | as before, with their colour, sun, shadows and lamps, and the mirror image on top. That of ice is blurred, and stands still |
| waterfalls | as before. The sea boils at their feet |

| Step | Where |
|---|---|
| how deep the water is at each half unit, how far the nearest land that breaks through the surface and how far a waterfall, worked out from the level's shape when it is loaded, in 2 to 170 ms | `shore.c` |
| the water is told by the address of its picture in the level's file | `land.c`, `water.c` |
| the mirror: the draws of a frame are [written down](#passes) anyway. Before the pass with the water those of the world are sent once more, upside down and at most 640 by 480 pixels large, with the samples of the picture. Their vertex shaders go from the pixel through the world to where the mirror shows it, so that no corner is worked out twice | `passes.c`, `vertex_shader.c` |
| in the mirror the height above the water takes the place of the depth, which leaves out whatever lies below | `sunlight.c` |

| Rule | Why |
|---|---|
| the mirror is level with the nearest water below the camera, in the next frame. Other heights show the sky, and a change comes in within a quarter of a second | one mirror is enough for nearly every view |
| its height is that of the corner nearest to the camera | far out the sea rises |
| it belongs to the pass that has the water in it | beside a shop pad another one comes before |
| the sky in it takes on the colour of the water, land hardly | a purple sky would make a purple sea |
| how much is mirrored follows from the angle, and far out it is less | waves too small to be seen still turn towards whoever looks |
| the waves are three layers of one picture, each turned and of another size, with smaller levels for the distance | no pattern is seen to come again, and nothing flickers |
| the light on the ground is moved by the angle of the view and the depth | it lies below and not on the surface |
| the edge of the water runs up a flat shore and back, and leaves it wet | the shore of the game is a line of straight pieces |
| fog is worked out for each pixel | the sea has triangles that are hundreds of units long |
| turquoise only below the sky, sparks too | caves keep their colour |
| the foam and the white rings of the game are left out or faint | ours take their place |

High costs 0.2 to 0.7 ms a frame on an M4 at 1920x1440 with 4 samples, most on the ice of the citadel, and low 0.1 to 0.3 ms. The sun and two layers of
foam are no longer drawn on the sea, which pays for a part of it.

## Depth

The depth buffer holds floats and is upside down: 1 is nearest, 0 farthest, and `less` becomes `greater`. For a W
buffer, which this game uses ([graphics.md](../game-notes/graphics.md#depth)), a vertex shader hands over 1 / w. That
is what a card can draw evenly across a triangle, for every sample and without the pixel shader, and it orders things
as w does. Floats are finest near 0, where 1 / w has everything that is far away. z and w in the same buffer cannot be
compared this way; that would be said in the log.

## Surfaces

With `--anti-aliasing` a surface has two textures: one with several samples a
pixel, which is drawn into, and the finished picture. `surfaces.c` brings the
picture up to date when something reads it. Pixel shaders with an alpha test run once per
sample then, as the holes in a texture would keep hard edges otherwise, but only where the texture really has some:
nearly all are DXT1, which could.

A clear value has the format of its surface, so 0xFFFF is white on one of 16 bits. The picture a flip
shows is the largest one drawn into since the last flip; swizzled surfaces are textures and never count
(patch 0022).

The game's memory does not see what was drawn, except through a copy with the 2D blitter out
of a surface, which goes back if the target is ordinary memory.

## Passes

A pass draws into one set of targets. Between two of them a card stores all of the targets' samples and loads them again, which
with smooth edges is far more memory than the drawing touches: the picture at four times the size with four samples a pixel, and its
depth, were 2 GB a frame. So nothing is sent before the frame is over. Then `passes.c` knows what comes later and arranges:

| Rule | What it saves |
|---|---|
| passes into the same targets are joined, and what came in between goes before both, unless one of them shows or changes what the other one draws | the game clears its picture in two steps with a draw in between, then draws the shadows into a texture, then the world |
| the pass that draws samples last makes their picture as well | loading them once more only for that |
| samples and depth that the next frame begins by clearing are not stored at the end of one. If it goes on with them all the same, the samples are filled from the picture and kept from then on, and the depth is empty that one time | storing them once a frame |

A frame of the game has two passes into its picture then, one before the glow and one after it. Whatever is no draw, such as a copy,
sends what there is so far.

## Keeping up with the card

After each frame the renderer waits for the ones that it sent more than 6 ms before (`commands_keep_up()`), so a card that is too slow has two frames in line, and a fast
one is never without work. SDL lets the window have two pictures on their way as well, each behind all frames that were sent before it. With up to six frames in line most
pictures never got there, while the game went on drawing. On an M4 with a screen of 120 Hz, style Awakened, in the Dragon Swamp, frames a second:

| Picture | Drawn | Shown before | Shown now |
|---|---|---|---|
| 2560x1920, 4x | 129 | 54 | 118 |
| 3200x2400, 2x | 106 | 42 | 106 |
| 3840x2880, 4x | 63 | 26 | 63 |
| 5120x3840, 8x | 32 | 12 | 32 |

## Shaders ahead of the game

A new shader takes 20 to 60 ms on a computer that has never seen it, in which the whole game would stand still. So everything the game is known to draw is
made before it runs, and the driver keeps it in a cache of its own:

| When | What |
|---|---|
| the launcher is open | `--make-shaders` makes everything on [the list](#the-list) and all that follows from it out of sight, for the samples of both styles: at every start, as the driver may be a new one, and when the smooth edges change. The gate says how far it is. Playing ends it, and the game goes on from there |
| the game starts | the same once more, now for itself. What the driver has comes back in half a second on an M4; until what was seen at work is there the game waits, and after half a second the window shows how far it is (`shader_screen.c`). Any key plays right away, and the rest is made on the side, as is what only follows from the list |
| after that | what `shaders.bin` in the user folder remembers: each pipeline this player needed that does not follow from the list. The launcher's log says how many those are, and there should be none |
| the style changes | what the list has for its parts |
| something of the world is new | it is left out until its shaders are there, mostly for one to three frames. What lies on top or is drawn into a texture is waited for. A frame that lacks something is not shown, or a scene would flash when its sky comes a frame late: the last picture stays, for a tenth of a second at most |
| the number of samples changes | every pipeline is needed anew. The picture stays as it is until those are there that the game has used so far |
| [the computer is measured](runtime.md#graphics-profiles) | nothing ahead, it would count as slow frames |

On an M4 these are about 20300 pipelines of 380 shaders for each number of samples: 7 s on a computer that has never seen them, 0.5 s from then on. A tenth of
them was seen at work and took 4.5 s of those.
What is still made while one plays and takes longer than 0.4 s is shown at the top of the game, in its own letters and with a percentage.

`shaders.bin` holds the states of the graphics chip, not finished shaders, so it stays good when
the driver changes. One from another layout of those states is started again, and a pipeline whose two shaders no longer hand
over the same is passed over. It has vertex programs from
the player's disc in it and is never published.

### The list

`listed_draws.h` has each combination of vertex program, combiners, textures, inputs, blending and depth the game was seen with. It has settings of the chip
and the names of vertex programs, which are hashes. The programs themselves are the game's and come from the player's `default.xbe`
([where](../game-notes/graphics.md#vertex-programs)).

It says what was seen, and `shader_list.c` works out what else follows from that:

| Rule | Why |
|---|---|
| everything in the world in each of the [six lights](../game-notes/graphics.md#vertex-programs) | a breath of fire changes the programs of everything it shines on, in any place, and three of them once more |
| every way to colour that was seen, with each of the game's 16 settings of a material | which ones meet is up to the makers of a level |
| alpha written and not written | that is the same for a whole level |
| what a style changes, and smooth letters, with the rules of `draw()` in `renderer.c` | a new part of a style needs its rule there and no new recording |
| everything in the world once more for the [mirror](#water), but without telling apart what is not seen there: both sides of everything, no shadows of figures | it would be twice as many otherwise |

Two things need no rule, as `renderer.c` makes one shader do for both:

- What a level draws without fog gets the shader for fog and is told that there is none (`pixel_state_with_fog()`).
- Whether a texture has alpha only counts where the combiners read it (`pixel_state_reads_alpha()`). The shadows of figures come both ways, and nothing does.

`tools/shader_list.py` writes the list from the `shaders.bin` of runs. As the game writes down only what does not follow from the list, the file of
a run with an empty user folder is the test: with nothing in it but its first 16 bytes, nothing was missing. `tools/shader_runs.py` makes such runs, with
the figure at several places of each level doing all it can do, with `--scenes` of what a level begins with,
and with `--menus` of the shop, the pause menu and the atlas.
