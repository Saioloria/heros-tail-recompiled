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
| 7 | the picture | when the screen fades: one rectangle in the [fade](program.md#a-frame)'s colour over everything |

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

## Lights

A script can bring a light along, an `EXItemAnimator_DynLight`. Of what was looked at, the breaths of fire, lightning and ice have one, and a flash
when Spyro is lost. Water, lava, sparks and lasers have none. The scene that is played, at `[0x00471560]`, has at +0x7C where they are kept:

| Offset | What |
|---|---|
| +0x04 | eight pointers to blocks of 16 lights |
| +0x24 | how many there are, 128 at most |

| In a light, 0x44 bytes | What |
|---|---|
| +0x00 | where it is in the world |
| +0x20, +0x30 | its colour as four floats, and as bytes, red in the lowest |
| +0x38 | how far it reaches: 10 for a breath, 20 for the flash |
| +0x3C | 1 for one that only has a direction, at +0x10 |
| +0x40, +0x41 | whether it changed, and whether it is in use |

Whatever a light reaches is drawn with [other programs](#vertex-programs), which take two of them:

| Constant | What |
|---|---|
| 14, 18 | where it is, as seen from the thing that is drawn |
| 15, 19 | its colour |
| 17 | 1 / how far it reaches, x for the first one and y for the second |

A corner gets the colour times max(0, cosine to its normal) times (1 - distance / reach), added to its paint.

| Breath | Colour |
|---|---|
| fire | 1, 0.42, 0 |
| lightning | 1, 0.5, 1 |
| ice | 0.02, 0.98, 0.98 |

## The light of the land

No level has a lamp or a sun. Its light is painted: each corner has a colour, with shade and the glow of lava already in it, and the vertex
program only hands it on. Land that a large dark crystal has spoiled has a second one, input 14, for when that is broken: the program goes over to
it by the first number of the constant 68, colour and alpha, and stays there. Everywhere else that is 0 and input 14 is not sent. In a level that
begins with the crystal broken already, as from a saved game, the constant is 0 too, and input 2 reads the second colours from the start. A
`MorphEnvControl` with bit 0 at +0x3FC is such a place that is healed, bit 1 says that it is about to be. 0x0008EAA0 begins it.

Walls are painted a little brighter on one side, in degrees, 0 along x and 90 along z:

| Level | Side | | Level | Side |
|---|---|---|---|---|
| Dragon Village | -34 | | Frostbite Village | -112 |
| Dragon Swamp | 76 | | Mountain Pass | -110 |
| Dragon Shores | 114 | | Ice Citadel | 127 |
| The Beach | -60 | | Stormy Beach | -91 |
| Watery Tomb | -42 | | Volcano Ascent | -87 |

Of the minigames below an open sky: 0x01000093 99, 0x01000098 -113, 0x010000D7 -177, 0x010000BE -120, 0x0100009A 31, 0x010000BF -95,
0x010000A3 -13. Cloud City has no such side. Swamp Attack plays at night.

Half of the corners below the sky are painted brighter than 0.96 of the texture in Dragon Village, 0.38 in the Dragon Swamp and 0.27 in the Ice
Citadel.

The black around a dark crystal is no paint: a yellow disc is taken away from the picture (blend equation 0x800B, with the factors of light
that is added), which leaves a dark violet.

The professor's laboratory in Dragon Village, around x 173 and z -17, has no roof, which no camera shows.

## Meadows

Which pictures show a meadow, by their number in [texture packs](../architecture/texture-packs.md), the same on both discs:

| Picture | Level |
|---|---|
| `34179A01` | Dragon Village |
| `BCB2C543`, `C5B3A2D6` | Dragon Swamp |
| `C33B5372` | Dragon Shores |
| `B9126184`, `CFA19ECE` | The Beach |
| `175C06B8` | Swamp Attack |
| `FEC7F8C0` | the first minigame of Sgt. Byrd |
| `90305C1A` | the first one of the turtles |

No meadows, though green: `8884854A` is the crowns of trees in Dragon Shores, `EE4AF062` mud in Dragon Swamp, `CEEB67AB` tiles in Sunken City,
`47FCCD38` slime in Ice Citadel and `9FF5BD1D` moss below ground.

The ground often lies in several sheets over the same corners. The meadow can be any of them, and a later one covers it by its alpha.
`31667B74` only shades what lies below. The normals of a tenth of the meadows in Dragon Shores point into
the ground. Which side is the front is certain only by the order of the corners, where every second triangle of a strip runs the other way. What lies on the ground has sheets of its own a little higher: a carpet 0.03 to 0.06 units, a
path, which is a model of its own and blended at its sides (`0A909E12` in Dragon Village), 0.05.

## Water and ice

All of it is land or a placed model with a moving picture. By their numbers in [texture packs](../architecture/texture-packs.md), the same on both discs:

| Picture | What | Where |
|---|---|---|
| `5B7C10C8`, 24 frames | the sea and lakes | Dragon Shores, The Beach, Stormy Beach, small ones in Sunken City and Watery Tomb, seven minigames |
| `E7E59613` | swamp | Dragon Swamp, Swamp Attack, the first minigame of Blinky |
| `DE497B20` | pools | The Beach |
| `8B830E3F`, 16 frames | waves | alone in Sunken City and Mine & Foundry, as a second layer over swamps and pools |
| `2171D5F0` | brooks | Dragon Village |
| `F07FB083` | waterfalls, and what flows away from them | Dragon Village, Dragon Shores, the second minigame of Sparx |
| `917A92FF`, `020DAEF0` | ice | the levels of the snow |
| `FA6826F2`, `998EAA53` | foam over the corners of the sea, or falling down a wall | The Beach, the first minigame of the turtles, Sunken City |
| `BD430A95`, `DF3935CD`, 24 frames | light on the ground below water, added | The Beach, Sunken City |

Water lies level everywhere, but far out the sea can rise to the horizon: 10 units in one mesh in Dragon Shores. A level has up to a dozen
heights of it. Near the shore the sea is blended, writes no depth and comes after the land. Farther out it is drawn like land, sometimes
before the ground below it, and where the two meet the paint of the blended one is solid.

Whoever swims has up to four white rings around: flat quads from -1 to 1 at the height of the water, added, with their brightness in
the fourth number of the constant 11.

The sky is a ball of 500 units around the figure, drawn without fog.

## Shadows

Figures are drawn into the shadow texture as seen from straight above, from 52 units over the figure that is played and a few units beside
it, so that their shadows lean a little to one side. With the constants 25 to 27 the land finds its place on it: two rows for the place and
one for what to divide them by. They begin at the middle of the thing that is drawn, as its matrix does. The square is about 54 units wide on the
ground.

## Depth

Everything that is tested against depth uses the W buffer (`SET_CONTROL0`, bit 16), 24 bits deep: it holds the
distance itself. The matrix multiplies it by 16777.2, so that 1000 units fill the buffer. The near plane is 0.001
units away, which as ordinary z would leave steps of 0.024 units at a distance of 20. Shadows and moss lie on
other surfaces without a depth offset and would flicker.

## Vertex programs

What is flat has a program of a few instructions that takes pixels. All others end with Direct3D's own transform to the
screen, which reads its constants -38 and -37.

`default.xbe` has 528 of them on both discs. Each lies behind a word with 0x2078 in its lower half and the number of
instructions in its upper half, 16 bytes for each instruction, just as the chip gets them. 31 were seen in use.

The first 512 are a table, in the order in which they lie there. What a program does is in the bits of its place, and half of them are there twice:

| Bit | What |
|---|---|
| 0x01 | it sways: more than one place for each corner, inputs 6 to 13 |
| 0x02 | it has bones, inputs 4 and 5 |
| 0x04 | lamps shine on it |
| 0x08 | a [light](#lights) shines on it, with the constants 14 to 19, or two |
| 0x18 | three lights and more |
| 0x20 | the same for a second kind of light, which was not seen in use |
| 0x60 | three and more of those. The programs are the same as without 0x40 |
| 0x80 | a shadow can fall on it, with the constants 25 to 27 |
| 0x100 | it reads its normal, input 1, for a material with the bit 0x10000 |

The game puts the place together at 0x00425070 and takes the program from the table of handles at 0x00424870 (0x002300EB). For each object 0x0022EBB0 sets the bits
of its lamps (0x0022EF4A), of the two kinds of light by how many there are (0x0022F265, 0x0022F2C3) and of its shadow (0x0022F52A), and for each material 0x100
(0x0022FDD7). A material can turn off all lights (0x0022FE2F) and the shadow (0x002300BC). So the same thing is drawn in one of six lights: with lamps or without,
and with no light, up to two, or more.

Its settings are one of 16: seen from both sides or not, and not blended, not blended with holes, or one of three ways to blend (as smoke, added, taken off), each with
depth or without.

All but those with 0x40 differ. They read the second colour, input 14, and end with Direct3D's transform. The 16 behind the table are for what is flat, particles, beams and
the shadow texture.

Known by the name `HT_GPU_BATCHES` gives them ([testing.md](../development/testing.md#environment)).

| Program | Draws |
|---|---|
| `6C207AB0` | the world and characters: constants 0 to 3 are the columns of the matrix from the model to the screen, 13 the fog |
| `B9F392BB` | everything flat: positions are pixels, and the depth is the third number. Input 2 is the colour, 3 the place on the texture |
| `CCCB4C72` | land that a shadow can fall on: as `6C207AB0`, with the constants 25 to 27 for the shadow texture |
| `EE54264C` | the same for what sways: up to eight places for each corner, mixed by the constants 44 and 48 |
| `6F90C3EC`, `18E2AC76` | figures: four bones for each corner, and lamps that shine on the normal |
| `483480FE`, `464D8462` | as `6C207AB0` and `CCCB4C72`, while a [light](#lights) shines on them |
| `7E462041`, `75A29284` | the same for figures |
| `31C8C6BE` | figures no lamp shines on, such as imps |
| `FF5D5FA5` | particles, one quad each. Its middle is in the world at the constant 40 and what 25 to 27 make of the last numbers of 36 to 38. Flames are blended as smoke is, sparks are added |
| `B11A53FA` | the beams of lasers, with corners that are places in the world |
| `EC13D694` | characters into the shadow texture. Each corner moves with one bone: three rows, the first of them the constant with the number z + w * (third byte of input 5) / 255, with z and w of the constant 8. Then the matrix 0 to 3 |
