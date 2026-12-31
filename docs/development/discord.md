# The game on Discord

The player's Discord profile can show the level and, one after another, how much is done, the light gems, the dark gems and the dragon eggs.
`activity.c` asks the game every two seconds, `discord.c` passes it to the Discord app on the same computer, over the pipe that app opens.
`tools/discord_test.py` stands in for the app, so nobody's profile changes.

## The application

Discord shows it under the name and with the pictures of an application, which belongs to the owner's account:

| Step | Where |
|---|---|
| New Application, named "Hero's Tail Recompiled", as profiles say "Playing" before it | <https://discord.com/developers/applications> |
| the five pictures of `assets/discord/`, each under the name of its file | Rich Presence, Art Assets |
| `logo.png` as its icon | General Information |
| its Application ID into `APPLICATION` in `runtime/discord.c` | here |

Until that number is there, nothing is sent and the launcher has no switch for it. Together with it come:

- `"handles_discord_presence": true` and the setting `discord` in `recomplauncher.json`, so that
  [RecompLauncher](https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md) leaves the profile to us
- what is told to whom in [PRIVACY.md](../../PRIVACY.md)

`tools/discord_art.py` makes the pictures. They are our own art, on the ground of the program's icon.
