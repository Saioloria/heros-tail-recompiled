# Graphics

Direct3D 8 with vertex programs of the game's own; the fixed vertex pipeline has not been seen yet.

## A frame

As on the title screen, in this order. Beside a shop pad it begins with the shopkeeper alone, 128 by 128 pixels in the upper left
corner. That is copied to a texture and the corner cleared; a board above the pad, turned to the camera, shows it as a hologram:

| Step | Target | What |
|---|---|---|
| 1 | the picture, 640x480 | colour cleared, then a rectangle that only writes alpha, then depth and stencil cleared |
| 2 | shadow texture, 1024x1024, 16 bits (R5G6B5), swizzled, no depth buffer | cleared to white, 0xFFFF; the characters drawn dark |
| 3 | the picture | the world with fog. Where a shadow can fall, the shadow texture is the second texture |
| 4 | 160x120, 160x120, 80x60, 40x30, 20x15, 10x7 | the [glow](#glow): bright parts of the picture, then nine draws for each size |
| 5 | 320x240, then the picture | the five sizes added up, then added to the picture |
| 6 | the picture | display, menus and text, with the depth test on at a depth of 17.8 of 16777215 |
| 7 | the picture | when the screen fades: one rectangle in the fade's colour over everything |

In the frames looked at, everything in the world took the shadow texture on the European disc, and only a
tenth of it on the US one. Whether the discs differ or the moment did is not known.

Colours and alpha count to 0x80, not 0xFF: vertices have 0x80 for full brightness, and the register combiners
double the product with the texture. The alpha test for things with holes is "greater than 0x96".

## Glow

The same on both discs. None of these targets has a depth buffer, and none is swizzled:

| Target | From | Draws |
|---|---|---|
| 160x120 | the picture | one, only the bright parts |
| 160x120, 80x60, 40x30, 20x15, 10x7 | each from the one before | nine, moved by -1.5, 0 and 1.5 pixels to the side and down, each 0x12 of 0x80 bright. The one in the middle comes first and replaces what was there, the others are added |
| 320x240 | those five | five, each stretched over all of it: the first replaces, the others are added |
| the picture | 320x240 | one, added with 0x3C of 0x80 |

## The camera

0x001E12D0 makes all matrices of a camera, and it alone looks at the shape of the picture. What cannot be seen is left out by
three tests:

| Test | Of what | How |
|---|---|---|
| 0x001D1DE0 | figures and objects (0x001D5910), pieces of the map (0x00237540), effects (0x002043A0) | the eight corners of a box, with these matrices. Right for any shape |
| 0x001D1FF0 | what is placed in the map, such as plants and rocks (0x001EE930) | a ball, with these matrices. It counts as wide as its radius times the scale s of the matrix, but the side of what the camera sees runs at a slant, and that takes the root of 1 + s². So a thing goes while a part of it is still in the picture, and the earlier the wider that is: with 60 degrees from top to bottom the last 21 % of the radius in 4:3, 40 % in 21:9 |
| 0x0014D000, with this = the object at +0x4B8 of `[0x0042CAE8]` | gems on the ground (0x001792B0) and two more lists of small things (0x001703F0, 0x001707B0) | a place: closer than 4 units always, otherwise by four planes that 0x0014C990 makes from the camera's angle alone, for 4:3: 0.6 of it up and down, 0.75 to the sides. The console's own wide screen has the same fault |

| Camera | What |
|---|---|
| +0x4 to +0x10 | its part of the screen: x, y, width and height in pixels. The shop has two small ones |
| +0x18 | the angle from top to bottom, in radians |
| +0x1C, +0x2C | where it is, and the place it looks at |
| +0x4C, +0x50 | the nearest and the farthest it sees |
| +0x75 | 1 for one that shows the world. The width then counts 0.75, which with the 640 by 480 of the picture makes it 4:3 |

The width over the height of the picture is that of the words at +0xA and +0xC of `[0x004713C0]`. With the console's
[wide screen](discs.md#tv-standard-and-picture) the byte at 0x004714EC is set, and the width counts 0.75 once more: 16:9, with
more of the world to the left and right. Menus and the display would come out too wide: of them
only 0x001B6B90, which places the eggs and power-ups in the atlas, asks for that byte and moves them 1.34 times as far apart.

It leaves the matrices apart from each other, as Direct3D has them, with a place as a row in front:

| Where | What |
|---|---|
| 0x00471068 | the view, from the world to the camera |
| 0x00471028, and the camera's +0x78 | the projection. With 60 degrees from top to bottom its first and sixth number are 1.7321 times 16777.2 ([depth](#depth)) |

The constants 0 to 3 of a draw are both and the model's own matrix in one. The land has none, so the four
that most draws of a frame share are the camera's: 17 to 96 % of them in the frames looked at. View and projection can be told apart
in them again: the numbers for w, divided by 16777.2, are the direction the camera looks in, and how long those for x and y are is
the projection. That fits the draw also when the game is a frame ahead already.

0x001C2710 answers with the pixel at which a place of the world is. Only the display asks, for numbers beside a thing.

## The light of figures

A figure has the light of the ground it stands on. `XExtRenderInfo_MapLight` works it out in every frame (0x0002AC80):

| Function | What |
|---|---|
| 0x0002B340 | every 31 frames the colour of the map where a line from 2 units above the figure to 20 below it meets the ground, times 0.7. Each part stays between 0.25 and 0.7, and is 0.5 where nothing is met |
| 0x0002B540 | goes over to that colour, by 0.025 of the way in a frame and 0.05 more for each unit the figure has moved |
| 0x0002B170 | makes the light all around of it: 0.3 + 0.875 * (mean of the parts - 0.2), and half of what each part differs from the mean |
| 0x0002B050 | near healed land that light goes over to white: from 90 units on, wholly from 30. Healed is a `MorphEnvControl` with bit 0 at +0x3FC |
| 0x0002AC80 | adds one lamp from the side of the camera and above, as bright as the mean + 0.1. A second and a third one are handed over without any light |

## The light of the land

It is painted: each corner of a mesh has a colour, which already holds light, shade and the glow of lava, and the vertex
program only hands it on. It can blend in a second one, input 14, by the constant 68, which no frame looked at did.

Every mesh has normals all the same, as input 1, on both discs. The programs of figures and of what mirrors something read them, that of the
land does not, though they are in the memory every one of its draws names.

No level has a lamp or a sun as an object. The list of a [map](archives.md#maps) that is for them is empty in all but `test_dp`.

## Grass and paths

The grounds that are grass, by the number of their texture [in packs](../architecture/texture-packs.md), the same on both discs:

| Texture | Where |
|---|---|
| 34179A01 | Dragon Village, half of its level ground |
| BCB2C543 | Dragon Swamp |
| C33B5372 | Dragon Shores |
| B9126184, CFA19ECE | The Beach |

A path is not in the ground but a mesh of its own, with a matrix of its own, about 0.17 units above the grass. Its middle is drawn like any land, its
rim blended and without depth, with an alpha of 0 at the outer corners. Other grounds have a second layer instead: the same
corners once more with another texture, whose alpha says how much of it there is.

## Shadows

Figures are drawn into the shadow texture as seen from above and to the side, and what lies below takes it as its second texture, with
the constants 25 to 27. That light came from the same side in the five levels looked at, one of them on the US disc: x 0.419,
y 0.805, z -0.419, which is 54 degrees high. It has nothing to do with the sky.

## Skies

A zone of a map says which sky is seen from it, or none. Skies are models round the camera. In the levels, directions seen from the
middle of the model, 0 along x and 90 along z:

| Level | What is in the sky |
|---|---|
| Dragon Swamp | half a sun on the horizon at 90, a crescent moon at -67, 35 high |
| Volcano Ascent | a moon, 11 high, at -170, 161 or 141, depending on the zone |
| Stormy Beach | stars |
| Dragon Village, Dragon Shores, The Beach, Watery Tomb, Frostbite Village, Mountain Pass, Ice Citadel | clouds, no sun |
| Cloud City | clouds in the map of the ball gadget, the other one names no sky |
| Volcano Descent | one plain colour, in its second part only |
| Gnasty Gnorc, Sunken City, Red's Chamber, Mine & Foundry, Professors Laboratory, MechaRed | none |

The painted light has hardly a side it comes from: a corner's normal explains an eighth of its brightness at most, in the
smaller map of Dragon Village a sixth. What there is of it fits the shadows in Dragon Village, whose brighter walls look to -29 and -59
where the light of the shadows is at -45, and the sun in the Dragon Swamp, where they look to 86. The skies of the minigames were not
looked at.

## Depth

Everything that is tested against depth uses the W buffer (`SET_CONTROL0`, bit 16), 24 bits deep: it holds the
distance itself. The matrix multiplies it by 16777.2, so that 1000 units fill the buffer. The near plane is 0.001
units away, which as ordinary z would leave steps of 0.024 units at a distance of 20. Shadows and moss lie on
other surfaces without a depth offset and would flicker.

## Vertex programs

What is flat has a program of a few instructions that takes pixels. All others end with Direct3D's own transform to the
screen, which reads its constants -38 and -37.

Known by the name `HT_GPU_BATCHES` gives them ([testing.md](../development/testing.md#environment)).

| Program | Draws |
|---|---|
| `6C207AB0` | the world and characters: constants 0 to 3 are the columns of the matrix from the model to the screen, 13 the fog |
| `B9F392BB` | everything flat: positions are pixels, and the depth is the third number. Input 2 is the colour, 3 the place on the texture |
| `CCCB4C72` | land that a shadow can fall on: as `6C207AB0`, and constants 25 to 27 make the place on the shadow texture |
| `6F90C3EC`, `18E2AC76` | figures: four bones for each corner, and three lamps from the constants 4, 5 and 42 that shine on the normal |
| `A913D076` | what mirrors something: the normal chooses the place on the texture |
| `EC13D694` | characters into the shadow texture |
