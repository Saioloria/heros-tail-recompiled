# ROG Ally

The first small computer for the [automatic graphics](../architecture/runtime.md#graphics-profiles), which have otherwise only been tried on a Mac with an M4.
The steps are for Windows, where it was not tested yet. On Linux the owner played on it with its own sticks and buttons.

Seen on 2026-12-30 on an Ally with a Z1 Extreme, on Linux with Gamescope, screen at 120 Hz, style Awakened, without a limit, in the Dragon Swamp:

| Picture | Pictures a second |
|---|---|
| 640x480 | 140 |
| 640x480, 4x smooth edges | 126 |

So the processor needs about 7 ms for a frame there, and the card is not what the rest waits for. The limits of the measurement have allowed for that since then. Measured
again the same day, with 98c9754 and in 51 seconds:

| Style | Chosen | Ms a frame |
|---|---|---|
| Original | 1280x960, 2x, 120 | 6.7 |
| Awakened | 1280x960, 120 | 6.2 |

With far too much of everything Gamescope showed 17 pictures a second where the game said 48. Since then the game
[keeps up with the card](../architecture/renderer.md#keeping-up-with-the-card), which was not tried there yet.

## Before

- Take the newest `-windows-x86_64-setup.exe` from the
  [nightly](https://github.com/fthomys/heros-tail-recompiled/releases/tag/nightly) and note the build at the lower right of the
  launcher.
- Have the image of the disc on the Ally. Translating it takes a while, so plug it in.
- Set the screen to 1920x1080 at 120 Hz.

## Steps

| | Do | Look at |
|---|---|---|
| 1 | Install, open the launcher, choose the disc image | does it get through, how long does it take |
| 2 | Wait for "Testing the graphics" after the valley has woken up | does it come by itself, how long does it take; what the question after it says for both styles |
| 3 | Play for ten minutes, plugged in, in Dragon Village and in one level after it | is it smooth, is it sharp, does anything stop for a moment |
| 4 | Pull the plug, "Graphics test" under Settings, Graphics | does it choose less than before |
| 5 | Plug it in, measure again, pull the plug and play for five minutes | does the picture go down by itself, and is it smooth afterwards |
| 6 | The same with "Adjust while playing" off | does it stay as it was measured |
| 7 | Try Low, High and Epic | which one is the last that is smooth |
| 8 | Play with the Ally's own sticks and buttons | do they all work, are the buttons in the texts the right ones |
| 9 | Look at the launcher and the menus | can everything be read on the small screen |
| 10 | Start the game, press the power button, wake the Ally up | does the game go on, with sound |

If Automatic was not measured by itself because an older build has been there, "Graphics test" does it.

## What to send

The log: Tools, "Open the log". It holds the graphics card, each step as `[MEASURE]`, and each time the picture went down as
`[GRAPHICS]`. The log of the start before lies beside it as `heros-tail-recompiled-previous.log`, and older ones are gone, so save
it after the steps 3, 4 and 5.

## Results

| | Plugged in | On battery |
|---|---|---|
| Build, date | | |
| Power mode of the Ally | | |
| Chosen: resolution, smooth edges, frame rate | | |
| Pictures a second in the gold line | | |
| Smooth while playing | | |
| Went down by itself, to what | | |
| Last profile that is smooth | | |

Other things that were noticed:

## What depends on it

- Whether the [limits](../architecture/runtime.md#graphics-profiles) are right for a small computer, at 60 and at 120.
- Whether pictures smaller than the screen need a better way to be enlarged, such as FSR 1. Automatic can choose at most
  1920x1440 here; if it chooses less, that would help.
