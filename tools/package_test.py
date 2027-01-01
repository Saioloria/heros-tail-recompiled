"""Try the packages of this system as a player gets them: python tools/package_test.py dist

    python tools/package_test.py dist                     every package in the folder
    python tools/package_test.py dist --disc IMAGE        and have each prepare a disc, a minute or more

Each is unpacked, mounted or installed into a folder of its own with a blank in its name, starts with --help, and has
its translator make the small library of tools/translator.py, which it then runs. Afterwards everything is gone again,
the installed one through its own uninstaller. Nothing of it needs the game but --disc.
"""

import argparse
import json
import os
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile
from contextlib import contextmanager
from pathlib import Path

import translator
from package import MANIFEST, NAME, TITLE

PROGRAM = NAME + (".exe" if sys.platform == "win32" else "")


def run(*command, **kwargs):
    return subprocess.run([str(part) for part in command], check=True, **kwargs)


@contextmanager
def opened(package, folder):
    """The folder with the program, and the one with the translator."""
    if package.name.endswith("-setup.exe"):
        target = folder / "installed here"
        run(package, "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/CURRENTUSER", f"/DIR={target}")
        yield target, target / "translator"
        run(target / "unins000.exe", "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART")
        # The uninstaller goes on in a copy of itself.
        for _ in range(60):
            if not (target / PROGRAM).exists():
                return
            time.sleep(.5)
        raise SystemExit(f"{package.name}: still there after uninstalling")
    elif package.suffix == ".dmg":
        mounted = folder / "disk image"
        run("hdiutil", "attach", package, "-nobrowse", "-readonly", "-mountpoint", mounted, stdout=subprocess.DEVNULL)
        try:
            # As dragging it into Applications does.
            run("ditto", mounted / f"{TITLE}.app", folder / f"{TITLE}.app")
        finally:
            run("hdiutil", "detach", mounted, "-force", stdout=subprocess.DEVNULL)
        contents = folder / f"{TITLE}.app" / "Contents"
        yield contents / "MacOS", contents / "Resources" / "translator"
    elif package.suffix == ".AppImage":
        package.chmod(0o755)
        run(package.resolve(), "--appimage-extract", cwd=folder, stdout=subprocess.DEVNULL)
        inside = folder / "squashfs-root" / "usr" / "bin"
        yield inside, inside / "translator"
    elif package.suffix == ".zip" and sys.platform == "darwin":
        run("ditto", "-x", "-k", package, folder)
        contents = folder / f"{TITLE}.app" / "Contents"
        yield contents / "MacOS", contents / "Resources" / "translator"
    else:
        with (zipfile.ZipFile(package) if package.suffix == ".zip" else tarfile.open(package)) as archive:
            archive.extractall(folder, **({} if package.suffix == ".zip" else {"filter": "tar"}))
        yield folder / NAME, folder / NAME / "translator"


def check_manifest(package, folder):
    """RecompLauncher finds its file at the top, and in it the program of this system. It opens neither installers nor DMGs."""
    if package.name.endswith(("-setup.exe", ".dmg")):
        return
    top = next((folder / place for place in ("squashfs-root", NAME, "") if (folder / place / MANIFEST).is_file()), None)
    if not top:
        raise SystemExit(f"{package.name}: no {MANIFEST} at the top")
    manifest = json.loads((top / MANIFEST).read_text(encoding="utf-8"))
    for part in ("start", "prepare"):
        names = manifest[part]["program"]
        if package.suffix == ".AppImage":
            found = any(name.endswith(".AppImage") for name in names) and (top / "AppRun").is_file()
        else:
            found = any((top / name).exists() for name in names)
        if not found:
            raise SystemExit(f"{package.name}: {part} in {MANIFEST} names no program in it")


def check_details(*programs):
    """Windows knows each program by name. One without looks like malware to a scanner."""
    for program in programs:
        # Not in the script, as the folder has an apostrophe in its name.
        script = "(Get-Item -LiteralPath $env:HT_PROGRAM).VersionInfo | ForEach-Object { $_.ProductName + '|' + $_.ProductVersion }"
        name, _, version = run("powershell", "-NoProfile", "-Command", script, env=os.environ | {"HT_PROGRAM": str(program)},
                               capture_output=True, text=True).stdout.strip().partition("|")
        if name.strip() != TITLE or not version.strip():
            raise SystemExit(f"{program.name}: its details say {name!r}, {version!r}")


def test(package, disc):
    began = time.monotonic()
    with tempfile.TemporaryDirectory(prefix="Hero's package ") as folder:
        folder = Path(folder).resolve()
        with opened(package, folder) as (place, parts):
            check_manifest(package, folder)
            if sys.platform == "darwin":
                run("codesign", "--verify", "--deep", "--strict", place.parent.parent)
            if sys.platform == "win32":
                setup = [package] if package.suffix == ".exe" else []
                check_details(place / PROGRAM, parts / "bin" / "recomp.exe", *setup)
            shown = run(place / PROGRAM, "--help", capture_output=True, text=True).stdout
            if "--prepare" not in shown:
                raise SystemExit(f"{package.name}: --help says nothing")
            translator.check(parts, place / PROGRAM)
            if disc:
                # Without a compiler of the system, which a player may not have.
                clean = {key: value for key, value in os.environ.items() if key not in ("HT_CLANG", "HT_HOME")}
                run(place / PROGRAM, "--prepare", f"--game={disc.resolve()}", "--home", folder / "home", "--user-dir", folder / "user", env=clean,
                    stdout=subprocess.DEVNULL)
                if not list((folder / "home").glob("gen/*/game.*")):
                    raise SystemExit(f"{package.name}: no library was made from {disc.name}")
    print(f"{package.name}: fine, {time.monotonic() - began:.0f} s", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--disc", type=Path)
    args = parser.parse_args()
    kinds = {"win32": (".zip", ".exe"), "darwin": (".dmg", ".zip")}.get(sys.platform, (".gz", ".AppImage"))
    packages = [path for path in sorted(args.folder.iterdir()) if path.is_file() and path.suffix in kinds]
    if not packages:
        raise SystemExit(f"No packages in {args.folder}")
    for package in packages:
        test(package, args.disc)


if __name__ == "__main__":
    main()
