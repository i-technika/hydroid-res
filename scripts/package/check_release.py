#!/usr/bin/env python3
"""Fails unless an XCFramework is the one that Package.swift names, of the version it is to have.

    python3 scripts/package/check_release.py <CHydroidRes.xcframework.zip>

Run it before the tag of a release, on the commit that gets the tag (README.md, "Making a release").
SwiftPM remembers what a version was, so moving the tag afterwards does not help who had it once.
"""

import hashlib
import pathlib
import plistlib
import re
import sys
import zipfile

from package import ROOT, version

NAME = "CHydroidRes.xcframework.zip"


def problems(archive, manifest, expected):
    """Why `archive` is not the file to release as version `expected` with Package.swift's text."""
    url = f"https://github.com/i-technika/hydroid-res/releases/download/v{expected}/{NAME}"
    if re.findall(r'\burl: "([^"]*)"', manifest) != [url]:
        yield f"Package.swift does not name {url}"
    checksum = hashlib.sha256(archive.read_bytes()).hexdigest()
    named = re.findall(r'\bchecksum: "([^"]*)"', manifest)
    if named != [checksum]:
        yield f"the checksum of {archive.name} is {checksum}, and Package.swift has {named}"
    if archive.name != NAME:
        yield f"the file is {archive.name}, not {NAME}"
    with zipfile.ZipFile(archive) as files:
        # That of Mac Catalyst has it in the folder of its version.
        versions = {plistlib.loads(files.read(name))["CFBundleShortVersionString"]
                    for name in files.namelist()
                    if re.search(r"\.framework/(Versions/A/Resources/)?Info\.plist$", name)}
    if versions != {expected}:
        yield f"{archive.name} is of version {sorted(versions)}, not {expected}"


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    found = list(problems(pathlib.Path(sys.argv[1]),
                          (ROOT / "Package.swift").read_text(encoding="utf-8"), version()))
    if found:
        sys.exit("\n".join(found))
    print(f"{sys.argv[1]} is what Package.swift names as {version()}")


if __name__ == "__main__":
    main()
