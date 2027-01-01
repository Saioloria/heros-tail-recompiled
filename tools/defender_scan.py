"""Ask Microsoft Defender about files, on Windows: python tools/defender_scan.py dist

    python tools/defender_scan.py FILE_OR_FOLDER ...     everything in them, zips unpacked, each program by itself

Changes nothing and sends no file. Ends with 1 when something was found. The harmless test file of the scanners' makers has to be
found first, so that "clean" means something. The CI runs it on a release (.github/workflows/defender.yml).
"""

import argparse
import os
import re
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

SCANNER = Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "Windows Defender" / "MpCmdRun.exe"
# The EICAR test file in two parts, or this file would be found itself.
EICAR = r"X5O!P%@AP[4\PZX54(P^)7CC)7}$EICAR-STANDARD-" + "ANTIVIRUS-TEST-FILE!$H+H*"
PROGRAMS = (".exe", ".dll")


def scan(path):
    """The names of what was found, none when it is clean."""
    # With -DisableRemediation exclusions do not count, and CI computers exclude their whole disk.
    done = subprocess.run([SCANNER, "-Scan", "-ScanType", "3", "-File", str(path), "-DisableRemediation"],
                          capture_output=True, text=True, errors="replace")
    names = sorted(set(re.findall(r"^Threat\s*:\s*(.+?)\s*$", done.stdout, re.MULTILINE)))
    if done.returncode not in (0, 2) or (done.returncode == 2 and not names):
        raise SystemExit(f"{path.name}: the scan failed with {done.returncode}\n{done.stdout}{done.stderr}")
    return names


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("paths", type=Path, nargs="+")
    args = parser.parse_args()
    if sys.platform != "win32":
        raise SystemExit("Only Windows has Defender")
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / "test.com").write_text(EICAR, encoding="ascii")
        if not scan(folder / "test.com"):
            raise SystemExit("Defender does not find even its test file")
        files = []
        # Defender finds nothing at a relative path.
        for path in (path.resolve() for path in args.paths):
            files += sorted(file for file in path.rglob("*") if file.is_file()) if path.is_dir() else [path]
        for package in [file for file in files if file.suffix == ".zip"]:
            inside = folder / package.stem
            with zipfile.ZipFile(package) as archive:
                archive.extractall(inside)
            files += sorted(file for file in inside.rglob("*") if file.suffix in PROGRAMS)
        found = 0
        print("| File | Defender says |\n|---|---|")
        for file in files:
            names = scan(file)
            found += bool(names)
            print(f"| {file.name} | {', '.join(names) or 'clean'} |", flush=True)
    sys.exit(bool(found))


if __name__ == "__main__":
    main()
