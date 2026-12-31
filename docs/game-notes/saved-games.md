# Saved games

What we make of it is in [architecture](../architecture/saved-games.md). On the Xbox everything is in one file, `UDATA/56550034/<folder>/Saved Games`, 138240 bytes. The PlayStation 2 version
(`BESLES-52569` on the memory card, Europe) has the same in `DATA0`, 137412 bytes. `tools/saves.py` shows what is in both.

## The file

| Offset | What | Xbox | PlayStation 2, Europe |
|---|---|---|---|
| 0x00 | time the program was built, text of 32 bytes, filled up with 0x51 | `17:19:28`, USA `17:19:54` | `12:39:42` |
| 0x20 | the day, the same way | `Sep 24 2004`, USA `Sep 10 2004` | `Oct  6 2004` |
| 0x40 | 3, the number of places | | |
| 0x44 | the number of each place, three words. 0 for an empty one | | |
| 0x50 | size of a game's state | 0xB248 | 0xB270 |
| 0x54 | 16 minigames of 12 bytes: the map's hash ([levels.md](levels.md#the-maps)) and two words | | |
| 0x118 | [the options](#the-options) | 9 words | 10 words |
| | the three places, one after the other | from 0x13C, 0xB250 bytes each | from 0x140, 0xB280 bytes each |
| | the end | rests of memory up to 0x21A00, then its signature: HMAC-SHA1 over everything before, with the key the kernel gives the game, zeros in ours | 4 bytes |

### The options

In memory they are at 0x00348524 (USA 0x00347604). Loading a game brings them along, saving one is the only way the original keeps them.

| Offset | What | At first |
|---|---|---|
| 0x00 | the language ([discs.md](discs.md#language)) | |
| 0x04 | the volume of the effects, a float up to 100 | 90 |
| 0x08 | the volume of the music, up to 100 | 50 |
| 0x0C, 0x10, 0x14 | [up and down](controls.md#up-and-down) through a figure's eyes, as Sgt. Byrd, as Sparx: 1 is the other way round | 0 |
| 0x18 | the camera, 1 for [active](controls.md#cameras) | 0 |
| 0x1C | 1 without vibration. While the game runs that counts which each controller has at +0xB6C of the block at 0x00470F68 (USA 0x0046FF98), as a byte, with the number at 0x0044DC60 (USA 0x0044CC90) added | 0 |
| 0x20 | 1 at first, not looked into | 1 |

### The places

| In a place | Xbox | PlayStation 2 |
|---|---|---|
| its number, drawn by lot when a game is saved into it | 0x0 | 0x0 |
| 1 when there is a game in it, a byte | 0x4 | 0x4 |
| the state | 0x8 | 0x10 |

| In the state | What |
|---|---|
| 0x0000 | a checksum of the names and hashes of all maps (0x00021FE0): 0x427FB6DA, USA 0x427FB5C2, PlayStation 2 0x41B44FCE |
| 0x0008 | the map, by its place in the list ([levels.md](levels.md#the-maps)), in another order on the [PlayStation 2](#the-playstation-2) |
| 0x0010 | how many marks there are, then 256 of them of 32 bytes: an object of a level (the map in the lower half of the word, the object's number in the upper), its place and a text |
| 0x2018 | when the game was begun: the year in 2 bytes, then month, day, hour and minute in one each |
| 0x2020 | seconds played, a float |
| 0x2028 | [the figures](#the-figures) |
| 0x2144 | 512 bits, one for each [task](#tasks) |
| 0x2184 | what the atlas says about its tasks |
| 0x21A0 | 0x4000 bytes of [bits](#objects), then how many of them are in use, then 0xFFFFFFFF |
| 0x6428 | 200 records of 100 bytes, one for each map |

| In a map's record | What |
|---|---|
| +0x00 | where the figure starts: a hash such as 0x4A000003, or an object of the level by its number. 0xFFFFFFFF before the first visit |
| +0x08, +0x0C, +0x10 | how many dark gems, light gems and eggs there are in it. 0xFFFFFFFF in a level that does not count |
| +0x30, +0x34 | how many dark and light gems were found |
| +0x38 | how many eggs were found, a word for each of the eight kinds |
| +0x58 | 1 once it was visited |
| +0x5C, +0x60 | the first of its bits and how many. 0x7FFFFFFF before the first visit |

| In a mark | What |
|---|---|
| +0x04 | its place, three floats |
| +0x14 | bit 1: this shop pad was stepped on |
| +0x18 | 0x4A000012 a shop pad, 0x4A00000B the shop of a first level, 0x4A000000 another place |
| +0x1C | the text with its name |

0x000165D0 copies a state and shows how it is divided.

## The figures

| At 0x2028 | What |
|---|---|
| +0x00 | [the breath](controls.md#what-the-buttons-do) |
| +0x04 | health, 0xA0 when full |
| +0x08, +0x0C | gems, now and all that were ever found |
| +0x10 | lock picks, 4 bytes: how many, how many fit, how many can ever fit, how often more room was bought |
| +0x14, +0x18, +0x1C, +0x20 | the same for the shots of the breaths |
| +0x24, +0x26 | 2 bytes each: fire arrows, how many fit |
| +0x28 | what was learned |
| +0x56, +0x57, +0x58 | light gems, dark gems and eggs, a byte each |
| +0x59 | a bit for each kind of egg of which all ten were found |
| +0x60, +0x88 | where they stood last, and on which map |

0x00021BB0 makes the percentage: light gems, dark gems, eggs and task 0x84, of 221.

## Tasks

Task n is bit n - 1, and 0x44000000 + n in the levels and in the code. A task is something that happened: a talk, a hint that was
shown, a dark gem that broke. 0x000CCBB0 sets one, 0x000CCD90 asks for it. The bosses are 0x81 to 0x84. The highest one in use is
0x19B; the credits set and clear 0x156 and 0x157.

## Objects

The bits begin with the explored parts of 15 maps, one bit for a square, row by row along x. The table at 0x0034EF68 has 30 rows of
52 bytes with the edges of a map and the size of a square; the size of a map is the length divided by the square, rounded down,
and 1. Then come 2 bits for each of 40 maps, of which the table at 0x0034F5A8 (USA 0x0034E620) names 20: the first that somebody was
there, so that the atlas and a teleport pass show it, the second that the teleporters go there. A visit sets both (0x00024110), a
beaten boss the second for the next realm. The second entry is the first map again and stays 0.

Behind them each level gets its bits at the first visit (0x00029F10), so they lie in the order the levels were visited in, without
gaps. Every object of a level has some, in the order of the level's list: as many as its kind says, and one more. A kind that
needs none has none. In a new game each object has 1, whatever its kind.

| In a level's archive | What |
|---|---|
| 0x84 | the maps in it: how many, then where they are. 16 bytes each, with the hash at 0x0 and the place of the map at 0x8 |
| +0x58 of a map | its objects: how many, where their list is, and at 0xC where the kinds are |
| an object | the number of its kind in 2 bytes, at 0xC its place, and [more](#finished-objects) |
| a kind | two words, looked up by 0x00028750 in the table at `[0x004474A4]`. An entry there has 40 bytes, with the record of its class at 0x10 and its bits at 0x18 |

The discs have the same maps and kinds. They differ in 33 places of 11 levels, where the US disc has 34 objects the
other one lacks and the European one 23, and in the squares of one map (row 8 of the table), 16 instead of 20 units wide on the European disc. That is 280 bits, and also
the difference between their checksums. The PlayStation 2 version for Europe has the objects and squares of the European disc.

### Finished objects

Behind the bit that says that an object is there come the flags its class keeps, written by its function at +0x50. The lowest flag
comes last (0x0001E070), so the bits below begin with the highest.

| Class | Bits | When |
|---|---|---|
| `DarkXtal`, `LightXtal`, `DragonEgg`, `SingleGem`, `Vase`, `MetalChest`, `DestroyMe` and most others | 11 | taken, opened, broken |
| `GemChain` | 11 | taken. Before it a bit for each gem of the chain |
| `LockedChest`, `StrongChest`, `HorndiveChest` | 111 | opened and empty |
| `EggThief` | 1111 | caught. Before it where that was, three floats |
| `Switch_...`, `WeightSwitch` and what looks like them | 011, 101 | at rest, pressed. One that does not stay down is always at rest |
| `GenericGate` | 011, 101 | closed, open |
| `ScriptedGate` | 0111, 1011, 0101 | locked, open, opens by itself when somebody is near |
| `FlippingPlatform` | 111 | turned by its switch |
| enemies with 0x2000 in their flags | 11 | dead for good |
| `XSEItemHandler_GnastyGnorc`, `..._Red`, `..._MechaRed` | 0011 | beaten |

001 is an object that was never loaded. An object of a level's list has its links to others as numbers in that list: which gate a
switch opens, or an enemy when it is dead. `tools/finished_save.py` goes by these.

| In the list | What |
|---|---|
| +0x00 | the number of its kind, 2 bytes |
| +0x04, +0x08 | its flags, and which of the words below it has |
| +0x0C | place, angles and size, three floats each |
| +0x30 | up to 16 words for its class (bits 0 to 15 of +0x08), then up to 8 links (bits 16 to 23) |

## The PlayStation 2

The version for Europe has the objects and squares of the European Xbox disc. Its state is 40 bytes longer, because places in it
begin at multiples of 16:

| On the Xbox | Farther behind by |
|---|---|
| 0x0000 to 0x2027 | 0 |
| 0x2028 to 0x213F, the figures | 8 |
| 0x2140 | 16 |
| from 0x2144 on | 28, with 12 bytes more at the end |

It counts its maps in another order. These are certain, by what there is to collect, by the number of bits and by the places of marks:

| PlayStation 2 | Xbox | PlayStation 2 | Xbox | PlayStation 2 | Xbox |
|---|---|---|---|---|---|
| 17 | 32 | 24 | 24 | 42 | 41 |
| 18 | 30 | 28 | 38 | 43 | 27 |
| 19 | 31 | 29 | 34 | 44 | 28 |
| 20 | 20 | 30 | 25 | 45 | 29 |
| 21 | 21 | 31 | 35 | 58 | 45 |
| 22 | 22 | 33 | 36 | 59 | 46 |
| 23 | 23 | 38 | 40 | 62 | 33 |

The others were not visited in the games we have. Most can be told by their number of bits, which `save_layout.h` lists.

### Memory cards

The image of a card (`.ps2`) has pages of 512 bytes, two to a cluster, with 16 bytes of checks behind each page or without.
A card of 8 MB has 8192 clusters, which makes 8,650,752 or 8,388,608 bytes.

| In the first page | What |
|---|---|
| 0x00 | `Sony PS2 Memory Card Format ` |
| 0x28, 0x2A | bytes of a page, pages of a cluster, 2 bytes each |
| 0x30 | how many clusters |
| 0x34 | where those of files begin. The clusters of files and folders, and the words of the table, count from there |
| 0x3C | the root folder |
| 0x50 | up to 32 clusters, counted from the beginning of the card, with the numbers of those that hold the table |

The table has a word for each cluster: 0xFFFFFFFF at the end of a file, else the next one with the highest bit set. A folder
is a file of entries of 512 bytes: 0x00 the mode (0x8000 there, 0x20 a folder, 0x10 a file), 0x04 its length, in entries for
a folder, 0x10 its first cluster, 0x40 its name. The root has its own length only in its first entry.

## Loading

The file goes to 0x28C of the object at `[0x004472FC]`, so that the places begin at 0x3C8. 0x00016980 goes through the steps of
saving and loading, and takes a file only if

- there are 3 places at 0x40,
- the checksum of the maps is the program's in every place, the empty ones too,
- the number of each place is the one at the beginning of the file.

The day and time of the program are not compared. A game of the other disc fails at the checksum. Then the game says "Old
save incompatible writing new save" and does so without asking, as soon as "Load Game" is chosen.

0x00026BD0 draws what is known of a place: a picture and the name of the map, the start and the time played.
