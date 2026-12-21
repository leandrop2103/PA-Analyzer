#!/usr/bin/env python3
"""
PA Analyzer — Custom Version Bumper
Rule:
  Increments +0.0.1 from x.y.1 up to x.y.9.
  After x.y.9, rolls to x.(y+1).1 (and after x.9.9 rolls to (x+1).0.1).
Updates Version.hpp, CMakeLists.txt, resources/app.rc, resources/app.manifest, and installer/PAAnalyzer.iss.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
VERSION_HPP = ROOT / "include" / "pa_analyzer" / "core" / "Version.hpp"


def next_version(major: int, minor: int, patch: int) -> tuple[int, int, int]:
    if patch < 9:
        return major, minor, patch + 1
    if minor < 9:
        return major, minor + 1, 1
    return major + 1, 0, 1


def main() -> int:
    text = VERSION_HPP.read_text(encoding="utf-8")
    maj = int(re.search(r"kVersionMajor\s*=\s*(\d+)", text).group(1))
    min_ = int(re.search(r"kVersionMinor\s*=\s*(\d+)", text).group(1))
    pat = int(re.search(r"kVersionPatch\s*=\s*(\d+)", text).group(1))

    if len(sys.argv) == 2 and re.match(r"^\d+\.\d+\.\d+$", sys.argv[1]):
        nmaj, nmin, npat = (int(x) for x in sys.argv[1].split("."))
    else:
        nmaj, nmin, npat = next_version(maj, min_, pat)

    ver_str = f"{nmaj}.{nmin}.{npat}"
    ver_comma = f"{nmaj},{nmin},{npat},0"

    # 1. Version.hpp
    text = re.sub(r"kVersionMajor\s*=\s*\d+", f"kVersionMajor = {nmaj}", text)
    text = re.sub(r"kVersionMinor\s*=\s*\d+", f"kVersionMinor = {nmin}", text)
    text = re.sub(r"kVersionPatch\s*=\s*\d+", f"kVersionPatch = {npat}", text)
    text = re.sub(r'kAppVersion\s*=\s*"[^"]+"', f'kAppVersion = "{ver_str}"', text)
    VERSION_HPP.write_text(text, encoding="utf-8")

    # 2. CMakeLists.txt
    cmake = ROOT / "CMakeLists.txt"
    ctext = cmake.read_text(encoding="utf-8")
    ctext = re.sub(r"project\(PAAnalyzer VERSION [0-9.]+", f"project(PAAnalyzer VERSION {ver_str}", ctext)
    cmake.write_text(ctext, encoding="utf-8")

    # 3. resources/app.rc
    rc = ROOT / "resources" / "app.rc"
    rctext = rc.read_text(encoding="utf-8")
    rctext = re.sub(r"FILEVERSION\s+\d+,\d+,\d+,\d+", f"FILEVERSION {ver_comma}", rctext)
    rctext = re.sub(r"PRODUCTVERSION\s+\d+,\d+,\d+,\d+", f"PRODUCTVERSION {ver_comma}", rctext)
    rctext = re.sub(r'VALUE "FileVersion",\s*"[^"]+"', f'VALUE "FileVersion", "{ver_str}.0"', rctext)
    rctext = re.sub(r'VALUE "ProductVersion",\s*"[^"]+"', f'VALUE "ProductVersion", "{ver_str}"', rctext)
    rc.write_text(rctext, encoding="utf-8")

    # 4. resources/app.manifest
    man = ROOT / "resources" / "app.manifest"
    mtext = man.read_text(encoding="utf-8")
    mtext = re.sub(r'version="\d+\.\d+\.\d+\.\d+"', f'version="{ver_str}.0"', mtext, count=1)
    man.write_text(mtext, encoding="utf-8")

    # 5. installer/PAAnalyzer.iss
    iss = ROOT / "installer" / "PAAnalyzer.iss"
    itext = iss.read_text(encoding="utf-8")
    itext = re.sub(r'#define MyAppVersion "[^"]+"', f'#define MyAppVersion "{ver_str}"', itext)
    iss.write_text(itext, encoding="utf-8")

    print(f"Bumped PA Analyzer version: {maj}.{min_}.{pat} -> {ver_str}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
