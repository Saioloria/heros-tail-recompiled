"""Pack the built program for players, as the CI does with every push and for a release.

    python tools/package.py nightly-20261220-abc1234       build/release into dist/
    python tools/package.py test --clang DIR               with this clang instead of a download
    python tools/package.py test --out build/package       somewhere else

Windows: a folder and a zip; the CI makes the installer from the folder with Inno Setup
(packaging/windows/installer.iss). Linux: a tar.gz, and an AppImage when APPIMAGETOOL names
appimagetool. macOS: an app, in a DMG and in a zip; needs the Python package dmgbuild. The
translator goes in as well (tools/translator.py), nothing of the game does.
"""

import argparse
import json
import os
import re
import shutil
import stat
import subprocess
import tarfile
from pathlib import Path

import translator

ROOT = Path(__file__).resolve().parent.parent
PACKAGING, ICONS = ROOT / "packaging", ROOT / "assets" / "icon"
NAME, TITLE = "heros-tail-recompiled", "Hero's Tail Recompiled"
# How Linux knows the program: the desktop entry, its description and the window (runtime/main.c).
APP_ID = "io.github.fthomys.heros_tail_recompiled"
SOURCE = "https://github.com/fthomys/heros-tail-recompiled"
# How RecompLauncher sets the game up and starts it. It looks at the top of each package.
MANIFEST = "recomplauncher.json"
# License texts that packages for other systems do not need.
ONLY_ON = {"OpenSSL.txt": ["linux", "macos"], "AppImage-runtime.txt": ["linux"], "MinGW-w64.txt": ["windows"]}
SYSTEM, ARCH = translator.system()
# The height Finder counts as part of a window, above the picture.
TITLE_BAR = 28


def run(*command, **kwargs):
    subprocess.run([str(part) for part in command], check=True, **kwargs)


def filled(template, **values):
    text = (PACKAGING / template).read_text(encoding="utf-8")
    for key, value in values.items():
        text = text.replace(f"@{key}@", value)
    return text


def openssl_license():
    """OpenSSL is built into the programs on Linux and macOS (HT_STATIC_OPENSSL)."""
    candidates = [Path("/usr/share/doc/libssl-dev/copyright"), Path("/usr/share/doc/libssl3/copyright"),
                  Path("/usr/share/doc/libssl3t64/copyright"), Path("/usr/share/licenses/openssl/LICENSE.txt")]
    if shutil.which("brew"):
        prefix = subprocess.run(["brew", "--prefix", "openssl"], capture_output=True, text=True).stdout.strip()
        candidates.insert(0, Path(prefix) / "LICENSE.txt")
    found = next((path for path in candidates if path.is_file()), None)
    if not found:
        raise SystemExit("OpenSSL's license is not found; the package must carry it.")
    return found


def dependency(build, name):
    """Where CMake took a library's sources from: its download, or a folder it was given."""
    cache = build / "CMakeCache.txt"
    given = re.search(rf"^FETCHCONTENT_SOURCE_DIR_{name.upper()}:PATH=(.+)$",
                      cache.read_text(encoding="utf-8") if cache.is_file() else "", re.M)
    return Path(given[1]) if given else build / "_deps" / f"{name}-src"


def write_licenses(folder, build, parts):
    commit = subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    folder.mkdir(parents=True)
    (folder / "licenses.txt").write_text(filled("licenses.txt", SOURCE=f"{SOURCE}/tree/{commit}"), encoding="utf-8")
    copies = {
        "heros-tail-recompiled.txt": ROOT / "LICENSE",
        "CREDITS.md": ROOT / "CREDITS.md",
        "xboxrecomp.txt": ROOT / "xboxrecomp" / "LICENSE",
        "xboxrecomp-NOTICE.txt": ROOT / "xboxrecomp" / "NOTICE",
        "LGPL-2.1.txt": ROOT / "xboxrecomp" / "LICENSES" / "LGPL-2.1.txt",
        "SDL3.txt": dependency(build, "sdl3") / "LICENSE.txt",
        "glslang.txt": dependency(build, "glslang") / "LICENSE.txt",
        "SPIRV-Cross.txt": dependency(build, "spirv_cross") / "LICENSE",
        "capstone.txt": dependency(build, "capstone") / "LICENSE.TXT",
        "capstone-LLVM.txt": dependency(build, "capstone") / "LICENSE_LLVM.TXT",
        "Galindo.txt": ROOT / "third_party" / "fonts" / "menu-OFL.txt",
        "Kenney.txt": ROOT / "third_party" / "kenney" / "License.txt",
    }
    for name, path in translator.licenses(parts).items():
        if not path:
            raise SystemExit(f"No license found for {name}; the package must carry it.")
        copies[name] = path
    if SYSTEM != "windows":
        copies["OpenSSL.txt"] = openssl_license()
    if SYSTEM == "linux":
        copies["AppImage-runtime.txt"] = PACKAGING / "linux" / "appimage-runtime.txt"
    for name, source in copies.items():
        shutil.copyfile(source, folder / name)
    # Every text the list names has to be there, and the list has to name every text.
    listed = (folder / "licenses.txt").read_text(encoding="utf-8")
    named = {name for name in re.findall(r"[\w.-]+\.txt", listed) if SYSTEM in ONLY_ON.get(name, [SYSTEM])}
    there = {path.name for path in folder.glob("*.txt")} - {"licenses.txt"}
    if named != there:
        raise SystemExit(f"packaging/licenses.txt and the texts in the package differ: {sorted(named ^ there)}")


def check_alone(program):
    """A player has neither Visual Studio's runtime nor Homebrew."""
    if SYSTEM == "windows":
        found = re.findall(rb"(?i)\b(?:vcruntime|msvcp|ucrtbased)\w*\.dll", program.read_bytes())
    elif SYSTEM == "macos":
        shown = subprocess.run(["otool", "-L", program], capture_output=True, text=True, check=True).stdout
        found = [line.strip() for line in shown.splitlines()[1:] if not re.match(r"\s*(/usr/lib|/System)/", line)]
    else:
        shown = subprocess.run(["ldd", program], capture_output=True, text=True, check=True).stdout
        found = re.findall(r"lib(?:ssl|crypto|SDL)\S*", shown)
    if found:
        raise SystemExit(f"{program.name} needs what a player may not have: {found}")


def stage(folder, build, version, clang):
    """The program, the translator, the README and the licenses in one folder."""
    program = build / "bin" / (NAME + (".exe" if SYSTEM == "windows" else ""))
    if not program.is_file():
        raise SystemExit(f"Not built: {program}. Run tools/build.py --program first.")
    recomp = translator.translator_program(build)
    for each in (program, recomp):
        check_alone(each)
    folder.mkdir(parents=True)
    shutil.copy2(program, folder / program.name)
    (folder / "README.txt").write_text(filled("README.txt", VERSION=version), encoding="utf-8")
    # By it the launcher knows that it can look for updates, and where.
    (folder / "version.txt").write_text(version + "\n", encoding="utf-8")
    write_manifest(folder / MANIFEST, build)
    translator.build(folder / "translator", clang, recomp)
    write_licenses(folder / "licenses", build, folder / "translator")
    translator.check(folder / "translator", folder / program.name)


def write_manifest(path, build):
    """Without the settings this build does not offer."""
    text = (ROOT / MANIFEST).read_text(encoding="utf-8")
    if "HT_AWAKENED:BOOL=OFF" in (build / "CMakeCache.txt").read_text(encoding="utf-8"):
        manifest = json.loads(text)
        manifest["settings"] = [setting for setting in manifest["settings"] if setting["id"] != "style"]
        text = json.dumps(manifest, indent=2, ensure_ascii=False) + "\n"
    path.write_text(text, encoding="utf-8", newline="\n")


def pack_linux(dist, folder, base):
    with tarfile.open(dist / f"{base}.tar.gz", "w:gz") as archive:
        archive.add(folder, arcname=folder.name)
    tool = os.environ.get("APPIMAGETOOL")
    if not tool:
        print("no AppImage: APPIMAGETOOL is not set")
        return
    appdir = dist / "AppDir"
    shutil.copytree(folder, appdir / "usr" / "bin", symlinks=True)
    (appdir / "usr" / "bin" / MANIFEST).rename(appdir / MANIFEST)
    start = appdir / "AppRun"
    start.write_text(f'#!/bin/sh\nhere="$(dirname "$(readlink -f "$0")")"\nexec "$here/usr/bin/{NAME}" "$@"\n', encoding="utf-8")
    start.chmod(start.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    for part, end in (("", "desktop"), ("usr/share/applications", "desktop"), ("usr/share/metainfo", "appdata.xml")):
        (appdir / part).mkdir(parents=True, exist_ok=True)
        shutil.copyfile(PACKAGING / "linux" / f"{APP_ID}.{end}", appdir / part / f"{APP_ID}.{end}")
    shutil.copyfile(ICONS / "icon-256.png", appdir / f"{NAME}.png")
    # A desktop that takes it into its menus finds each size here.
    for size in (32, 48, 64, 128, 256):
        place = appdir / "usr" / "share" / "icons" / "hicolor" / f"{size}x{size}" / "apps"
        place.mkdir(parents=True)
        shutil.copyfile(ICONS / f"icon-{size}.png", place / f"{NAME}.png")
    run(tool, appdir, dist / f"{base}.AppImage", env={**os.environ, "ARCH": "aarch64" if ARCH == "arm64" else ARCH})
    shutil.rmtree(appdir)


def pack_macos(dist, folder, base, version):
    app = dist / "app" / f"{TITLE}.app"
    contents = app / "Contents"
    resources = contents / "Resources"
    (contents / "MacOS").mkdir(parents=True)
    resources.mkdir()
    for item in folder.iterdir():
        if item.name == MANIFEST:
            shutil.copyfile(item, app.parent / MANIFEST)
            continue
        target = (contents / "MacOS" if item.name == NAME else resources) / item.name
        if item.is_dir():
            shutil.copytree(item, target, symlinks=True)
        else:
            shutil.copy2(item, target)
    shutil.copyfile(ICONS / "icon.icns", resources / "icon.icns")
    # The oldest macOS it was built for, from its load commands.
    shown = subprocess.run(["vtool", "-show-build", contents / "MacOS" / NAME], capture_output=True, text=True).stdout
    minimum = re.search(r"minos\s+([0-9.]+)", shown)
    short = re.sub(r"[^0-9.]", "", version.split("-")[0].lstrip("v")) or "0.0.0"
    (contents / "Info.plist").write_text(filled("macos/Info.plist", VERSION=version, SHORT_VERSION=short, EXECUTABLE=NAME,
                                                MINIMUM=minimum[1] if minimum else "11.0"), encoding="utf-8")
    run("codesign", "--force", "--deep", "--sign", "-", app)
    run("codesign", "--verify", "--deep", "--strict", app)

    disk_image(dist / f"{base}.dmg", app)
    # The folder's content: the app, and the file for RecompLauncher beside it.
    run("ditto", "-c", "-k", "--norsrc", "--noextattr", app.parent, dist / f"{base}.zip")
    shutil.rmtree(app.parent)


def disk_image(target, app):
    """The app and the Applications folder in the valley."""
    import dmgbuild

    size = sum(path.lstat().st_size for path in app.rglob("*"))
    dmgbuild.build_dmg(str(target), TITLE, settings={
        "files": [str(app)], "symlinks": {"Applications": "/Applications"}, "icon": str(ICONS / "icon.icns"),
        # From tools/package_art.py; dmgbuild takes the @2x picture beside it for sharp displays.
        "background": str(ROOT / "assets" / "package" / "disk-image.jpg"), "window_rect": ((200, 160), (720, 470 + TITLE_BAR)),
        "icon_locations": {app.name: (170, 224), "Applications": (408, 214)}, "icon_size": 112, "text_size": 13, "format": "ULMO",
        # Its own reckoning can be too little for a package with a compiler in it.
        "size": str(size * 6 // 5 + (64 << 20))})


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("version")
    parser.add_argument("--preset", default="release")
    parser.add_argument("--out", type=Path, default=ROOT / "dist")
    parser.add_argument("--clang", type=Path, help="for tools/translator.py")
    args = parser.parse_args()

    dist, base = args.out.resolve(), f"{NAME}-{args.version}-{SYSTEM}-{ARCH}"
    folder = dist / NAME
    shutil.rmtree(folder, ignore_errors=True)
    stage(folder, ROOT / "build" / args.preset, args.version, args.clang)
    if SYSTEM == "windows":
        shutil.make_archive(str(dist / base), "zip", folder.parent, folder.name)
    else:
        pack_linux(dist, folder, base) if SYSTEM == "linux" else pack_macos(dist, folder, base, args.version)
        shutil.rmtree(folder)
    for path in sorted(dist.iterdir()):
        print(f"{path}: {path.stat().st_size >> 20} MB" if path.is_file() else path)


if __name__ == "__main__":
    main()
