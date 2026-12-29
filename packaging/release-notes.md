## Install

Hero's Tail Recompiled plays Spyro: A Hero's Tail from the original Xbox as a native program. The game is not included:
you need the image of your own disc, the European or the US version. This is not the original game but an independent
project, not affiliated with or endorsed by Activision, Eurocom or Microsoft.

| System | Take |
|---|---|
| Windows 10 and 11 | `-windows-x86_64-setup.exe`, or the zip, which runs from any folder |
| Linux on a PC | `-linux-x86_64.AppImage`, made executable (`chmod +x`), or the `.tar.gz`, unpacked anywhere |
| Mac with Apple silicon (M1 or newer) | `-macos-arm64.dmg` |

`checksums.txt` has the SHA-256 of every file. `sha256sum -c --ignore-missing checksums.txt` checks what lies beside it, on a Mac
`shasum -a 256 -c --ignore-missing checksums.txt`; on Windows `Get-FileHash FILE` shows the one to compare.

The programs are not signed. Windows: "More info", then "Run anyway". macOS: open it once, then allow it under System
Settings, Privacy & Security.

The launcher asks for the disc image and prepares it once, which takes some minutes. If something goes wrong, "Open the
log" under "Tools" shows what happened; please add that file to a report, as an
[issue](https://github.com/fthomys/heros-tail-recompiled/issues/new) or on [Discord](https://discord.gg/myfKsuTnYE).
