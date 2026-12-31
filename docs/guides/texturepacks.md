# How to use texture packs

There are two ways to get new textures. For both, your own disc has to be set up in the launcher first.

| Way | What you get | What you do |
|---|---|---|
| [Remaster](#the-quick-way-remaster) | every texture of your disc, four times as large | press a few buttons and wait |
| [Your own pack](#your-own-pack) | the textures you want, as you want them | edit PNG files |

No finished pack for the Xbox version is known to us. One made for the GameCube or PlayStation 2 version
[does not work as it is](#packs-for-the-gamecube-or-playstation-2).

## The quick way: Remaster

1. Open **Textures** in the launcher, then the tab **Remaster**.
2. Choose a model. HDCube 3 is the one recommended for this game.
3. Press **Download and test**. The launcher loads the upscaler and tries out your graphics card.
4. The launcher now says about how long it will take. Press **Begin**.
5. Wait for "The remaster is ready", then play. The pack is already switched on.

You can cancel at any time. What is done stays, and the next time goes on from there.
[remaster.md](../launcher/remaster.md) has the details.

## Your own pack

This example gives Spyro another colour.

### 1. Write out the textures

Open **Textures**, **The originals** in the launcher and choose **Write out every texture**. When it says "Done",
**Open the folder** shows more than 2000 PNG files.

### 2. Find the right one

A file is called something like `spyro-E1591C99.png`. The first part is the file on the disc that the picture comes from:

| Begins with | What is in it |
|---|---|
| `spyro` | Spyro. `spyro-E1591C99` is his body, `spyro-DCA99341` his horns, wings and belly |
| `panel` | icons, the letters and other parts of the display |
| `realm1a`, `realm2c` and so on | the levels, by the [names in the game's files](../game-notes/levels.md#the-maps) |

If you cannot find a texture, let the game show you:

1. Move everything out of the folder `Textures of the game`.
2. Switch on **Write out while playing** under **The originals**.
3. Play to the place where the texture can be seen, then quit. Only what the game has shown is in the folder now.
4. Switch it off again.

Some pictures are there twice, in two sizes. If yours does not change in the game, change the other one too.

### 3. Make a pack

1. Open **Textures**, **Texture packs** in the launcher and choose **Open the folder**.
2. Make a folder there. Its name is the name of your pack.
3. Copy the pictures you want to change into it, and only those. The game draws its own texture for everything else.

```
Texture packs/
    Blue Spyro/
        spyro-DCA99341.png
        spyro-E1591C99.png
```

### 4. Change the pictures

Any image editor will do.

- Save as PNG. Other formats are ignored.
- Keep the shape. A picture of 256 by 256 can become 1024 by 1024, but not 1024 by 512. 4096 pixels a side is the most.
- Leave everything where it is in the picture. Spyro's eye has to stay where the eye was.
- Keep what is transparent transparent.
- Keep the eight letters and digits at the end of the name. They tell the game which texture it is.
  `Spyro in blue-E1591C99.png` works, `Spyro in blue.png` does not.

### 5. Switch it on

Leave the page Textures and open it again, then choose your pack in the list. You can also do it while you play:

- **F9** goes to the next pack, and after the last one to the game's own textures. On a Mac it may be Fn and F9.
- Without a keyboard: **Options**, **More Options**, **Graphics**, **Texture pack**. A pack that was added while the game
  runs is only there after F9 or a restart.

After changing a picture, press F9 until your pack is on again. The game then reads it anew, without a restart.

## A pack from somebody else

Unpack it and put its folder into `Texture packs`, as in step 3. The PNG files may lie in folders of their own inside it.
It has to be made for Hero's Tail Recompiled, and then works with the European and the American disc.

## Packs for the GameCube or PlayStation 2

Those packs are made for an emulator, which names the files by its own numbers. The game does not know these names and
ignores the files.

A single picture can be used by hand if it is laid out like the one of the Xbox version: find the same texture in
`Textures of the game`, save the other picture as PNG and give it the name of the Xbox file. Whether the pictures of
the versions are laid out alike has not been checked. Ask the author before you pass on anything made from their pack.

## It does not work

| What you see | What to do |
|---|---|
| the pack is not in the list | it has to be a folder in `Texture packs`, not a ZIP file. Open the page Textures again |
| the pack is on, but nothing changes | look at the end of the file names: a hyphen, eight letters and digits, `.png`. An image editor may have added something, such as `-E1591C99 copy.png` |
| a folder in a folder | a ZIP file often unpacks to `My pack/My pack`. That works, up to four folders deep |
| one texture stays as it was | it may be there twice (step 2), or the picture is larger than 4096 pixels |
| dark edges around leaves, hair or icons | the hidden colour under the transparent parts is black. Give it the colour of what is next to it |
| the game stutters with a pack | make the pictures smaller. How much memory they take is in [texture-packs.md](../user/texture-packs.md#graphics-memory) |

Still stuck? Ask on [Discord](https://discord.gg/myfKsuTnYE) and send the log: **Tools**, **Open the log** in the
launcher.

## Before you share a pack

What you drew yourself is yours to share. The game's own textures are not, and neither is a remaster or any other pack
made from them: [keep those on your computer](../user/texture-packs.md#sharing).
