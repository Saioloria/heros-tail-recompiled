# ROG Ally

Not tested yet. It is the first Windows computer and the first small one for the
[automatic graphics](../architecture/runtime.md#graphics-profiles), which have only been tried on a Mac with an M4.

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
| 2 | Choose Awakened while the disc is translated, then wait for "Testing the graphics" | does it come by itself, how long does it take; what the result says for both styles |
| 3 | Play for ten minutes, plugged in, in Dragon Village and in one level after it | is it smooth, is it sharp, does anything stop for a moment |
| 4 | Pull the plug, "Measure again" under Settings, Graphics | does it choose less than before |
| 5 | Plug it in, measure again, pull the plug and play for five minutes | does the picture go down by itself, and is it smooth afterwards |
| 6 | The same with "Adjust while playing" off | does it stay as it was measured |
| 7 | Try Low, High and Epic | which one is the last that is smooth |
| 8 | Play with the Ally's own sticks and buttons | do they all work, are the buttons in the texts the right ones |
| 9 | Look at the launcher and the menus | can everything be read on the small screen |
| 10 | Start the game, press the power button, wake the Ally up | does the game go on, with sound |

If Automatic was not measured by itself because an older build has been there, "Measure again" does it.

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

- Whether 55 % of a frame's time is the right limit for a small computer.
- Whether pictures smaller than the screen need a better way to be enlarged, such as FSR 1. Automatic can choose at most
  1920x1440 here; if it chooses less, that would help.
