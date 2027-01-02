# Controls

What the game asks its controllers for. The addresses for both discs are in [addresses.md](addresses.md#controls).

## The controller

0x001D2FA0 reads all controllers into the object at `[0x00470F68]`, once a frame. The byte at 0x0044DC60 says which one
plays. For each of them it has:

| Offset | What |
|---|---|
| +0x04, +0x24 | the buttons that are down, now and in the frame before; a word for each controller |
| +0x44, +0x64 | those just pressed, just let go |
| +0x84 | 16 floats for each controller: left stick x and y, right stick x and y, then the buttons that feel pressure. Forwards is negative |

| Bits | Button | Bits | Button |
|---|---|---|---|
| 0x1 to 0x8 | directional pad: up, down, left, right | 0x10000, 0x20000 | the sticks pressed, left and right |
| 0x10 to 0x80 | left stick past 0.4: up, down, left, right | 0x40000, 0x80000 | START, BACK |
| 0x100 to 0x800 | right stick | 0x100000, 0x400000 | L, R |
| 0x1000, 0x2000, 0x4000, 0x8000 | Y, A, X, B | 0x200000, 0x800000 | white, black |

A figure (`XSEItemHandler_Player`) has a table from +0x77C on with the buttons of its nine actions, and asks "is action
n held" (0x000C51C0) and "was it just pressed" (0x000C81D0): 0 and 2 A, 1, 5 and 6 B, 3 Y, 4 X, 7 L, 8 R. About 110
functions do. Two words keep them from counting twice, in the bits of the buttons: +0x7A0 has what was let go since it
was used, +0x7A4 what does not count until it is pressed again (0x000C5200).

0x000C5240 takes the direction from the left stick; it runs in every frame in which a figure can be moved, and the bits
0x90 at +0x54C hold it still.

## Where the stick was

0x000C5240 also puts the stick into a ring of the last 32 frames in the figure. +0xD04 has the number of the newest, and
each takes 0x1C bytes from +0x984 on:

| Offset | What |
|---|---|
| +0x00 to +0x0C | left stick x and y, right stick x and y |
| +0x10 | the direction of the left stick in radians, 0 while it rests |
| +0x14 | how far it is out, 1 at most |
| +0x18 | the buttons that are down |

0x000C1F90 answers with the one of so many frames ago. 0x000C3500 empties the ring. A figure follows the stick of two frames ago: 0x000C3440 puts its
direction at +0x6A8 and how far it is out at +0x6AC. +0x6B0 is how fast the figure wants to go, from 0 to 1, and goes a part
of the way to +0x6AC in every frame, 0.3 for Spyro on foot. 0x000C2400 changes the state at +0x7EC, by what became of the
stick:

| Function | When | State |
|---|---|---|
| 0x000F5270 | the last three frames are below 0.025 and +0x6B0 is still above 0.95: it was let go at once | 0x16, he skids to a stop |
| | it took longer to come back, so that +0x6B0 went down with it | stays 0x10, he slows down within a quarter of a second |
| 0x000F5320, for others 0x0012B020 and 0x001346A0 | he is to go more than 120 degrees another way than he faces and runs, and in the last 23 frames the stick went there straight through the middle | 0x17, he turns round skidding |

0x000C2BC0 turns a figure towards where it is to go, by the short way (0x0009C2F0) or on purpose by the long one: as long as the
stick was rolled round in the last three frames the way the figure turns already, it goes on that way (0x000C2860 and 0x000C28C0),
so that it does not turn back halfway. The camera's angle counts as the stick's here. A stick that jumps, as keys make it, looks the
same and gives a full circle. The bit 0x40 at +0x54C asks for the short way once; the game sets it when a skidding turn ends.

## States

A figure's state is at +0x7EC. 0x000DE7A0 calls Spyro's function for it once a frame, found through the bytes at 0x000DEDA4 and the
table at 0x000DEC94. Seen in the game:

| State | Function | What he does |
|---|---|---|
| 0x1, 0x10 | 0x000EDB50, 0x000F6060 | stands, walks and runs |
| 0x5, 0x6 | 0x000EC310, 0x000EC1E0 | falls, lands |
| 0x8, 0xB | 0x000F0D10, 0x000F1420 | jumps, jumps again in the air |
| 0x11, 0x18 | 0x000EB290, 0x000F5D00 | charges, staggers back from a wall |
| 0x13 | 0x000ED1C0 | glides |
| 0x16, 0x17 | 0x000F6460, 0x000F5980 | skids to a stop, turns round skidding |
| 0x1E | 0x000F3B70 | is at a pole, and flies off it |
| 0x30, 0x31 | 0x000FEB20, 0x000FF5E0 | swims on the water, dives and charges below it |
| 0x3A | 0x000ED520 | is carried by rising air |
| 0x19 | 0x000FB9F0 | staggers back from a wall under water |

Not reached by a script yet: 0xC (0x000EF5B0), pulling himself up at a ledge. 0x000F0010 asks for one while he jumps or glides:
the ground has to be 2 below him, and the ledge within 0.5 of the height of a bone in his front.

A pole counts only for somebody who learned it, 0x10 at 0x0043DD08.

## Who looks at the controller

Everything else that reads the object itself. Most other functions that touch it only make it rumble (0x001C1620).

| Function | What for |
|---|---|
| 0x000C53B0 | an axis by its number, for the gun and the cannon |
| 0x000C5A80 | whether to look through the figure's eyes, L |
| 0x000C8A50 | how long R is held |
| 0x000E0A10 | choosing a breath with the directional pad |
| 0x000EEE20, 0x000F37E0, 0x000FC4B0, 0x001058A0, 0x00107190, 0x001131D0, 0x00113DE0, 0x00131900 | the left stick, in some states of the figures |
| 0x0011B420, 0x0011F690, 0x0011F950, 0x00120490 | the ball: B and R boost, X and L brake, A jumps |
| 0x001425A0 | whether nothing is used |
| 0x001444E0, 0x0013A0F0, 0x0014BB80, 0x0014C320 | cameras |
| 0x0008F930, 0x00098DA0, 0x00099320 | Y to talk. The first takes the press away from the others in the frame |
| 0x00021010 | the game's loop: black for the counts |
| 0x00012450 | sets the time at +0x8C to 0 when anything is pressed |
| 0x00033550 | the title: START |
| 0x00158060, 0x00158030 | [menus and pages](menus.md#pages-without-a-menu) |
| 0x00014D60, 0x00015980, 0x00014B70, 0x00016980 | rows of menus |
| 0x0019E780, 0x001A3D90, 0x001A3E50, 0x001A54C0, 0x001A7AB0, 0x001A9620, 0x001B2430, 0x001B6FC0 | pages, the shop, texts |
| 0x001C9410, 0x001F3390 | A on port 1 |
| 0x000C7ED0, 0x0011C580 | A and Y by pressure and the sticks, not seen in the game |

## Up and down

What the game calls "Normal" is not the same everywhere, measured with the stick held for a second:

| | Normal | Reversed |
|---|---|---|
| through a figure's eyes, stick up | looks up | looks down |
| Sgt. Byrd, stick up | dives | climbs |
| Sparx, stick up | climbs | dives |
| right stick to the right, for which the original has no option | looks to the left | |

## What the buttons do

From the hints of the game:

| | Spyro | Hunter | Blink | Sgt. Byrd | Sparx | in the ball |
|---|---|---|---|---|---|---|
| A | jump, twice for higher, hold to glide | the same without gliding | the same, let go of a ceiling | thrust | fire | jump |
| B | charge, after a double jump horn dive, dive | dash punch, stomp | claws, dig, stomp | | | boost |
| X | breath | bow | laser | booster | missile | brake |
| Y | talk and use, hold for the wing shield | the bow as a shield | crouch | | smart bomb | |
| L, held | through his eyes, to aim | the same | the same with goggles | bombs | brake | brake |
| R | the strong breath, farther the longer it is held | explosive arrow | bomb | missiles | boost | boost |
| directional pad | breath: left fire, up electric, right water, down ice | | | | | |
| black | counts | | | | | |
| BACK | atlas, then X for the tasks and A for help | | | | | |
| right stick | turns the camera and zooms, pressed: behind the figure | | | | | |

0x0043DCE0 has the breath: 1 fire, 2 water, 4 ice, 8 electric. 0x0043DD08 has what was learned: 0x80 water, 0x20 ice,
0x40 electric.

## Breathing

X held is action 4 (0x000C51C0 asks for it). Each breath is an object in Spyro, with a table of its own:

| At | Breath | Starts and stops | A frame | Effect |
|---|---|---|---|---|
| +0x13F0 | fire | 0x000E2720 | 0x000E3980 | 0x040000B7, at the end 0x040000BD |
| +0x1428 | ice | 0x000E2950 | 0x000E3980 | 0x0400007A, at the end 0x0400019C |
| +0x1460 | water | 0x000E2B10 | 0x000E3980 | 0x04000183, at the end 0x0400019D |
| +0x1498 | electric | 0x000E90A0 | 0x000EA510 | made by its frame: 0x040001A7, 0x040001A8 |

| In one | What |
|---|---|
| +0x4 | the number of its effect. While that is there, +0x20 is set to 30, and the next one begins only when it got to 0 |
| +0x38, +0x5FC | electric only: 1 while it lasts, 3 as it ends; how long it still lasts, from 90 down |

An effect lasts 100 sixtieths of a second. So a breath held while walking stops for half a second after each. Standing, in state 0x1A (0x000F6EC0), Spyro
goes through animations instead: 0x0900002C breathes in, then 0x0900006B, or for electric, ice and water 0x090001AB to 0x090001AD, breathes out with a
turn of the head, 0x0900006C ends it. Then all begins anew while X is held. +0x7A8 has what the animation came to in this frame: 1 its end, 4 from where
on X may be let go, 8 where the breath begins.

## Cameras

Every camera is a class of its own. These two follow the player:

| Camera | How it turns |
|---|---|
| `XItemHandler_Camera_Follow` | 0x001444E0 answers with two numbers for this frame: a zoom, and how far to turn in radians. +0x238 is the angle from straight above it wants, 1.414 by itself; it goes there by a tenth of the way and at most 1/64 radian a frame (0x0007E1D0). +0x23C is the distance |
| `XItemHandler_Camera_FirstPerson` | 0x0013EDA0. +0x3F0 is the direction and +0x3E8 the height, both in radians, the second between -1.03 and 1.03 |

When the follow camera goes behind the figure by itself depends on the option "Camera" at 0x0034853C (USA 0x0034761C):

| Option | Behind the figure |
|---|---|
| 0, passive, as on the disc | after 120 frames without any button or stick, counted at +0x38C |
| 1, active | 60 frames, counted down at +0x3E8, after the last turn of more than 0.00125 radian a frame, when it is more than 0.4 radian from there, by at most 0.02 radian a frame (0x00146562). Turns of up to 0.025 radian a frame, 86 degrees a second, are left out. The right stick asks for no more than that unless it zooms too, so by itself it turns nothing |

What 0x001444E0 answers does not always count. 0x00145240, the camera's frame, looks at the bits at +0x388:

| Bits | What happens to the turn |
|---|---|
| 0x1, 0x40 | replaced: the camera goes behind the figure, after the 120 frames or because the right stick was pressed |
| 0x23300 | replaced: a tenth of the way behind the figure in every frame |
| 0x400 | replaced as long as it is below 0.0025 radian a frame |

Spyro's charge (0x000EB290) sets 0x100 of these as long as it lasts. 0x001444E0 then only moves the distance towards 2 and
answers nothing, so the right stick does not turn the camera. He himself still runs where the left stick points as the
camera sees it.

0x000FC970 sets 0x200. There B is held too, and the left stick tilts and turns him by his own direction: probably the
charge under water.

### What is in the camera's way

The follow camera has these numbers, and three places with three floats each:

| Offset | What |
|---|---|
| +0x23C | the distance it wants. 0x001444E0 moves it a fifteenth of the way to +0x240, 7 by itself, unless the stick zooms |
| +0x254 | the place that is seen. 0x00143F10 brings it closer to +0x2A4 by 1 / +0x2F8 |
| +0x2A4 | the camera's place. Its angles are not kept anywhere: each frame takes them from this place |
| +0x2B4 | the center it turns round. Function +0x88 of its table makes it and may be called once a frame, because it moves +0x248 and +0x2D4 on. It is half of +0x2EC above the figure's place, and up to three times as much when the camera is far away |
| +0x2E4 | the least distance, 3 by itself |

0x0014BED0 makes a place from the center, two angles and a distance. 0x0014C8D0 follows a way through the level, without its
objects: it takes a place and a way of four floats each, the address for the part of the way that is free, and a 0. The
game starts it half of +0x2EC above the figure.

0x00145240 first works out where the turn and a tenth of the way to the wanted distance lead. If that is not free, the
distance to what is in the way decides:

| Distance | What happens |
|---|---|
| within 0.2 of the camera's, and above +0x2E4 - 0.25 | the camera goes there |
| not above +0x2E4 | the turn is dropped. The camera stays at its old angle and comes no closer, so it stands still for as long as the stick asks |
| anything else, while it turns | +0x23C goes down by 0.04 times +0x240. The camera goes there if the distances are within 0.5, else the turn of this frame is dropped |

After a dropped turn 0x00142940 looks for a free place beside the old one. At the end of the frame 0x00144C20 pushes the
camera out of objects within 12 of the center, by the shortest way, which can be back to where it came from. The bit 0x200000 at
+0x388 switches the first part off.

With the right stick held for four seconds the camera makes 330 degrees in the open, 260 beside a rock of Dragon
Village and 43 before a cliff.

## Guns, cannons and Sparx

| What | How it is aimed |
|---|---|
| `XSEItemHandler_Turret`, the gun of Spyro's four minigames | 0x000F9570 is the figure's frame at it. 0x000A9AE0 says where a part of it points: 0 the one that turns, with the angle at +0x4 of the answer, 1 the one that tilts, at +0x0. The stick's speed at +0x6D4 and +0x6D0, times how fast this gun turns, is added in every frame, whatever its length (0x000FA03D, 0x000FA052). Then the limits count. X fires |
| `XSEItemHandler_Cannon` and those that come from it, such as `XSEItemHandler_CannonOnPedestal` | 0x000F7490 and 0x0007E500, the same way (0x000F7AD1): 138 degrees a second at 60 frames. Y gets in and out, X fires. The height is the figure's number at +0x6D8, which the stick moves in steps of 0.05 between -0.1 and a limit of the cannon |
| Sparx in his own levels | 0x00115160. Each frame turns him by the stick times 0.025 and tilts him by the stick times 0.0225, both times the length of the frame at 0x0034FBE4, 1 at 60 Hz. The stick has no limit there. [0x00348538] turns up and down around |

Each class of the game begins its table of functions with one that only returns the record of the class
([levels.md](levels.md#classes)), which has its name. That tells who is played.
