# Archives

`Spyro/Binary/_bin_xb/BuildData` holds everything but the films. `Filelist.bin` says where a file lies in
`Filelist.000` and the ones after it. `tools/textures.py` reads both.

| `Filelist.bin` | |
|---|---|
| 0x08 | how many files, 432 on the US disc and 643 on the European one |
| 0x14 | the files: length, hash, version, a word of flags, number of places, then offset and number of the `Filelist` for each place |

`Filelist.cfi` has their names, from 0x0E on: the length in a byte, the path on the computer the game was made on, then nine
words, the seventh of which is the hash. The number of names is at 0x0A. The US disc has the same as text in
`Filelist.txt`. The hashes are the same on both discs. European files that are not on the US disc are German and French
voices.

A level's file is longer than the length there: the word at 0x14 of the file says how long, and the rest follows behind it. Places in the
file count on into that.

[eurochef](https://github.com/cohaereo/eurochef) reads the files of this engine on other consoles.

## Pictures

A file `.edb` begins with `GEOM` (as `MOEG`), version 240. Its table of pictures is at 0xC4: number as 16 bits, 16 bits
that were not looked into, then an offset counted from 0xC8. A row has 28 bytes: hash, two halves of 16 bits, and the
place of the picture's header. A place behind the end of the file belongs to a picture that is somewhere else. A hash
that begins with 0x86 counts within its file, and the same picture can have another one on the other disc.

| Header of a picture | |
|---|---|
| 0x00, 0x02 | width and height, 16 bits each |
| 0x06 | what it shows, in 16 bits: 1 and 0x21 ice, 2 water, 0x40 lava, 0 for nearly everything. The same picture can have 0 in one level and its kind in another, and brooks, waterfalls and foam always have 0 |
| 0x0C | number of frames: 1, or 2 to 24 in the 37 pictures that move |
| 0x12 | number of levels |
| 0x13 | format |
| 0x18 | about the average colour: red, green, blue, alpha |
| 0x24 | size of the first level in bytes |
| 0x28 | for each frame where its pixels begin, counted from this word itself |

The smaller levels follow each first one. The table at 0x00426648 turns the format into that of the graphics chip:

| Format | On the chip | Pictures on the US disc |
|---|---|---|
| 0 | 0x05, R5G6B5 | 1 |
| 1 | 0x03, X1R5G5B5 | 6 |
| 2, 3 | 0x0C, DXT1 | 4690 and 108 |
| 4 | 0x0E, DXT3 | 525 |
| 5 | 0x04, A4R4G4B4, swizzled | 4 |
| 6 | 0x06, A8R8G8B8, swizzled | 407 |

Formats 0 and 1 lie in the file row by row, but these formats of the chip are swizzled. The original therefore draws these
seven pictures scrambled: `realm1a` 0x86000039, `realm2a` 0x86000002, 0x8600004D and 0x860000AD, `realm2b` 0x86000002 and
0x86000015, `realm3a` 0x86000093. Two of them are the same, so there are six: sand, stars, a red and white stripe, a dark green
ground, a petal and a leaf. With `repair-textures` they are drawn as they lie in the file.

The boxes of menus and talks in `panel.edb` are put together from pieces. The edges 0x06000004 to 0x06000007, 0x06000009,
0x0600000A, 0x06000011 and 0x06000012 have an alpha of 8 of 15 on their inside, the middle 0x06000010 and the upper edge below a
name, 0x06000040 to 0x06000044, have 7. So the original shows a paler rectangle inside every box. With `repair-textures` those
six have 8 too.

Most pictures are in several archives: the 5741 rows of the US disc have 2282 different ones, 2390 with all frames, and 2382
of those are on the European disc too.

## Maps

A file has tables of its pieces and its maps, each with the number of rows (16 bits), and 4 bytes on how far from there the rows begin:

| Table | Rows |
|---|---|
| 0x5C | 16 bytes, pieces of land and what other models stand for |
| 0x64 | 20 bytes, models |
| 0x84 | 16 bytes, maps, beginning with their hash such as 0x0500000A or 0x85000000 |

In each row the place in the file is at +0x08, and in memory at +0x0C the address once the piece is loaded, else 0. Models are loaded with the
file. Land comes when the figure is near, and goes again. A level can have several maps, of which the game plays the one whose hash is at
[+0xE0](levels.md) of the level.

| In a map | What, first how many (16 bits) |
|---|---|
| +0x48 | placed things. 4 bytes on stands how far from there they begin, less 4 |
| +0x84 | zones, right behind it, 0x84 bytes each |

| In a zone | What |
|---|---|
| +0x00 | the row of its land |
| +0x04 | how far from here its settings are. At +0x38 they have the number of the sky that is seen from it, or -1 for none. Cloud City names none, as its sky is a placed model |

| In a placed thing, 60 bytes | What |
|---|---|
| +0x00 | where it is: x, y, z |
| +0x10 | its angles about x, y and z in radians. The turn about y comes first, then x, then z |
| +0x1C | its size along each axis |
| +0x2C | its model, 0x82 and the row in the table of models |

Land is in the coordinates of the world and needs no matrix. A model begins with its kind. In memory a pointer stands in its place:

| In the file | Europe | USA | What |
|---|---|---|---|
| 0x601 | 0x00339788 | 0x003388B0 | one mesh, as [below](#floating-buttons) |
| 0x603 | 0x003397C4 | 0x003388EC | a group: their number at +0x54, from +0x5C on how far each is from there |
| 0x608 | 0x003398A0 | 0x003389C8 | stands for another one, the row in the table at 0x5C is at +0x58 |

A mesh has a normal at each corner, on land too, though its [program](graphics.md#vertex-programs) does not read it. The corners of the land are
6.4 units apart (half of the ground in Dragon Village has longer edges), where Spyro is about 1.5 high.

Both discs have the same maps but for a few triangles in the Dragon Swamp, Sunken City and three minigames.

## Button pictures

`panel.edb` (0x01000028) has the display's pictures, and the buttons of all three consoles, on both discs:

| Console | Pictures |
|---|---|
| PlayStation 2 | 0x0600005C circle, 5D cross, 5E L1, 5F L2, 60 R1, 61 R2, 62 square, 63 triangle |
| Xbox | 0x06000064 A, 65 B, 66 L, 67 R, 68 X, 69 Y, 7D BACK, 7E black, 7F white |
| GameCube | 0x06000075 A, 76 B, 77 L, 78 R, 79 X, 7A Y, 7B Z |
| none | 0x06000080, a plate of stone like that of L1 with nothing on it |

A loaded archive is found through the list at `[0x0034FC2C]`, pairs of a hash and an object, their number before it. The
object's word at +0x14 is where the file lies, as it is on the disc. The American list is at `[0x0034ECA4]`.

## Floating buttons

The coin that floats over shop pads and over whoever can be talked to is a `TalkIndicator`. It shows the script 0x04000294 of
`panel.edb`, which turns one model round. The file has three of them, on both discs:

| Model | What | Used |
|---|---|---|
| 0x020002C3 | a green triangle | no |
| 0x020002C4 | a yellow coin with a Y | by 0x04000294 |
| 0x020002C5 | a red coin with a B | by 0x04000295, which nothing names |

The table of models has its number of rows at 0x64 (16 bits) and its place at 0x68. A row has 20 bytes: hash, a word of flags, the
place in the file, and in memory at +0x0C where the model is; the game goes by that. Such a small model has one strip of triangles,
and all places in it are counted from the word itself:

| Model | What |
|---|---|
| 0x10, 0x20 | the lowest and the highest x, y, z |
| 0x30 | middle and radius |
| 0x54 | the list of pictures: how many, then their rows in the table, 16 bits each |
| 0x58 | the strips, 20 bytes each: triangles, the picture's row in the table, corners at +0x0A, and at +0x0C how it is drawn: 0x08 seen through, 0x04 light that is only added, else solid but for the holes in its picture |
| 0x5C | the corners, 24 bytes each: x to the left, y, z, the normal packed in 11, 11 and 10 bits, two floats for the picture |
| 0x60 | a colour for each corner, `0xAARRGGBB`. Land that can be [healed](graphics.md#the-light-of-the-land) has as many again, from the next multiple of 32 bytes behind the first on, and what 0x64 leads to begins right after them |
| 0x64, 0x6C | a word for each index that is not 0 where a triangle has no area, and the indices, 16 bits each |
| 0x78, 0x7C, 0x80 | how many corners, triangles with an area, indices |

## Fonts

The lower half of the word at 0xB4 is how many fonts there are, and the word at 0xB8 says how far behind itself their table lies. A row has 16
bytes: the number at +0x0, at +0x8 where the font lies in the file, and at +0xC its address once it is loaded. The object of a loaded archive
has the address of its data at +0x24. `panel.edb` has the font of all
texts (0x07000001, picture 0x8600008E) and one of digits (0x07000002). From +4 on there is a word for each 256
characters of UTF-16, then one for each character; each says how far it is from itself to what it means, 0 for
nothing. A character has its place in the picture as four floats from 0 to 1, then width, height and the space after it
as 16 bits each.

The floats are texels divided by the size of the picture less one: 255 and 127, or 255 and 63 for the digits. So a character begins up to a
whole texel too far right and down. Where a texel is a pixel, that makes no difference. Drawn larger, it cuts the left and upper edges, most of all
those of what lies far right in the picture, such as the colon.

## Buttons in texts

The texts only name a button by a letter behind `~`, such as `~A Select ~E Exit`. The table at 0x00348E78 turns it into a picture, ten rows of 20 bytes: letter,
picture, archive, width, height. Only the middle of the picture is shown, as much as that.

| Letter | Picture |
|---|---|
| A, B, X, Y, L, R | that button |
| E | B |
| W, K, S | white, black, BACK (32 x 24, all others 16 x 16) |

Two functions look a letter up, 0x0001B2F0 to measure a character and 0x0001B4F0 to draw it, both with the place in the text as their
first argument. They compare only the lower byte of the letter.

One text tells what to press on a page while the player still walks about: 0x28000750, about the task list, with `~S` for the atlas and
then `~X` for the tasks in it. That is so on both discs and in all languages.

No text of either disc has `~W`. START has no letter and is written out, on the title, in the pause menu and in the text about a
controller that is gone, in every language; the American Spanish and Italian explain it, as in "START (inicio)".

## Texts that name the console

Four texts of the interface name the Xbox, with the same numbers on both discs. 0x00017860 finds them like all others. A new line in
a text is a backslash and an n.

| Number | When |
|---|---|
| 0x22020006 | there is no room for a saved game. The German one does not name the console |
| 0x22020007 | while a game is saved |
| 0x280005EE | the page about saving by itself, once a new game was saved |
| 0x28000897 | another figure was chosen in the extras to play the game with |
