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
| `surfaces.c` | what the game draws into; lives on the card and can be larger than the game's picture |
| `pipelines.c` | blending, depth, stencil and culling as pipelines |
| `shape.c`, `look.c`, `look_shaders.h` | what a [style](#styles) draws over the world, and the depth and camera it needs for that |
| `grass.c` | [blades of grass](#grass) |
| `known_shaders.c` | keeps every shader and pipeline, and makes them [ahead of the game](#shaders-ahead-of-the-game) |
| `timing.c` | what a slow frame spent its time on, for `HT_SLOW_FRAMES`, and when each frame came, for `HT_FRAME_TIMES` |
| `passes.c` | writes down the draws of a frame and arranges them in as few [passes](#passes) as possible |
| `commands.c` | the memory of vertices and uploads, and sends everything to the card |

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
| anything in a small clip at the corner 0, 0: [drawn for later](../game-notes/graphics.md#a-frame) | nothing |

## Depth

The depth buffer holds floats and is upside down: 1 is nearest, 0 farthest, and `less` becomes `greater`. For a W
buffer, which this game uses ([graphics.md](../game-notes/graphics.md#depth)), a vertex shader hands over 1 / w. That
is what a card can draw evenly across a triangle, for every sample and without the pixel shader, and it orders things
as w does. Floats are finest near 0, where 1 / w has everything that is far away. SDL lets no shader read a texture with
several samples, so with `--anti-aliasing` nothing can look at this buffer afterwards. z and w in the same buffer cannot be
compared this way; that would be said in the log.

## Styles

Without a [style](runtime.md#styles) none of this runs, and the card gets the same passes as before.

What draws over the world has to read its depth, which cannot be done with several samples a pixel. So everything of the world that
writes depth is drawn once more with one sample, into a pass beside the others that is sent before them: only the depth, and in two bytes
what stands there (`WorldKind`) and how bright its painted light is. The camera comes from
[the matrix most draws share](../game-notes/graphics.md#the-camera). The world is finished when the [glow](#glow) begins, with the first draw into its small target; a frame without
one gets nothing.

| Pass | What it does |
|---|---|
| distance | the depth of every second to sixth pixel, so that there are about 850 by 640 at most resolutions |
| corners | how much of the half circle above a place is free. Rays go along the depth in one or two planes. What they meet is taken to have a thickness, or a blade of grass would darken all behind it. Steps below 0.2 units do not count: paths float |
| steady | goes on with what up to 15 earlier frames found for the same place of the world. Only the camera's way is known, so where the distance does not fit, it begins anew: Spyro leaves no trail |
| calm | takes out the noise that is left, among neighbours on the same surface |
| shade | at the end of the pass that drew the world: the picture times twice this one. The darkest is a tone of the level's haze and not black. Where the painted light is dark already it holds back, and figures and small things, up to 1.7 units long, such as gems, stay as they are |

## Grass

Land with one of the [grass textures](../game-notes/graphics.md#grass-and-paths) gets blades, planted once for each mesh and kept on the card. A blade has the place, the painted
light and the place on the texture of where it grows, so it has the colour of its ground, also with a [texture pack](texture-packs.md), and lies in
the figures' shadow like it.

- Nothing grows where other level land lies up to 0.55 units above: paths, slabs, steps. To know that, the level parts of all other
  meshes are kept in a grid, at the place in the world that their matrix has against the land's.
- A mesh is cut into fields of 10 units. Only those in the picture are drawn, thinner with the distance and with 7, 5 or 3 vertices a blade, up to
  48 units.
- It is not in the depth the corners are made from. The shade of the ground lies on the blades too.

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

## Shaders ahead of the game

A new shader takes 20 to 60 ms on a computer that has never seen it, in which the whole game would stand still. So threads of our
own make them:

| When | What |
|---|---|
| the game starts | everything that `shaders.bin` in the user folder remembers: each shader and pipeline the game has ever needed |
| something of the world is new | it is left out until its shaders are there, mostly for one to three frames. What lies on top or is drawn into a texture is waited for. A frame that lacks something is not shown, or a scene would flash when its sky comes a frame late: the last picture stays, for a tenth of a second at most |
| the number of samples changes | every pipeline is needed anew. The picture stays as it is until all are there |

The file holds the states of the graphics chip, not finished shaders, so it stays good when
the driver changes. One from another layout of those states is started again. It comes from
the player's disc and is never published.
