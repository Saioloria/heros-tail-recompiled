# The game on Discord

The player's Discord profile can show the level and, one after another, how much is done, the light gems, the dark gems and the dragon eggs.
`activity.c` asks the game every two seconds, `discord.c` passes it to the Discord app on the same computer, over the pipe that app opens.
`tools/discord_test.py` stands in for the app, so nobody's profile changes.

## The application

Discord shows it under the name and with the pictures of an application, which belongs to the owner's account. Its Application ID is
`APPLICATION` in `runtime/discord.c`; without one nothing is sent and the launcher has no switch for it.

| At <https://discord.com/developers/applications> | What is there |
|---|---|
| General Information | the name, which profiles show after "Playing", and `logo.png` as the icon |
| Rich Presence, Art Assets | the five pictures of `assets/discord/`, each under the name of its file |

`https://discord.com/api/v10/oauth2/applications/<Application ID>/assets` lists the pictures that are there.

`"handles_discord_presence": true` in `recomplauncher.json` makes
[RecompLauncher](https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md) leave the profile to us. What is told to whom is in
[PRIVACY.md](../../PRIVACY.md).

`tools/discord_art.py` makes the pictures. They are our own art, on the ground of the program's icon.
