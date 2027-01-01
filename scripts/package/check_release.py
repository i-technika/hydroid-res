#!/usr/bin/env python3
"""Fails unless the files of a release that Package.swift names are those, of the version it is to
have.

    python3 scripts/package/check_release.py [--write] <folder>

<folder> has them, NAMES below. With --write their checksums are put into Package.swift first.

Run it before the tag of a release, on the commit that gets the tag (README.md, "Making a release").
SwiftPM remembers what a version was, so moving the tag afterwards does not help who had it once.
"""

import argparse
import hashlib
import json
import pathlib
import plistlib
import re
import sys
import zipfile

from package import ROOT, version

MANIFEST = ROOT / "Package.swift"
XCFRAMEWORK = "CHydroidRes.xcframework.zip"
BUNDLE = "hydroid-rc.artifactbundle.zip"
NAMES = [XCFRAMEWORK, BUNDLE]
# What Package.swift says of a file: its url, and then its checksum.
BINARY = re.compile(r'\burl: "([^"]*)",(\s*)checksum: "([^"]*)"')


def checksum(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def versions(archive):
    """Those that the file says it is of."""
    with zipfile.ZipFile(archive) as files:
        if archive.name == BUNDLE:
            return {tool["version"]
                    for name in files.namelist() if name.endswith(".artifactbundle/info.json")
                    for tool in json.loads(files.read(name))["artifacts"].values()}
        # That of Mac Catalyst has it in the folder of its version.
        return {plistlib.loads(files.read(name))["CFBundleShortVersionString"]
                for name in files.namelist()
                if re.search(r"\.framework/(Versions/A/Resources/)?Info\.plist$", name)}


def problems(folder, manifest, expected):
    """Why the files in `folder` are not those to release as version `expected` with Package.swift's
    text."""
    base = f"https://github.com/i-technika/hydroid-res/releases/download/v{expected}"
    named = {url: of for url, _, of in BINARY.findall(manifest)}
    urls = [f"{base}/{name}" for name in NAMES]
    if sorted(re.findall(r'\burl: "([^"]*)"', manifest)) != sorted(urls):
        yield f"Package.swift does not name {' and '.join(urls)} alone"
    for name, url in zip(NAMES, urls):
        archive = folder / name
        if not archive.is_file():
            yield f"there is no {name} in {folder}"
            continue
        if url in named and named[url] != checksum(archive):
            yield (f"the checksum of {name} is {checksum(archive)}, and Package.swift has "
                   f"{named[url]}")
        if versions(archive) != {expected}:
            yield f"{name} is of version {sorted(versions(archive))}, not {expected}"


def with_checksums(folder, manifest):
    """Package.swift's text, with the checksums of the files in `folder`."""
    def name(found):
        url, space, _ = found.groups()
        return f'url: "{url}",{space}checksum: "{checksum(folder / url.rsplit("/", 1)[-1])}"'
    return BINARY.sub(name, manifest)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--write", action="store_true")
    parser.add_argument("folder", type=pathlib.Path)
    args = parser.parse_args()
    manifest = MANIFEST.read_text(encoding="utf-8")
    if args.write:
        manifest = with_checksums(args.folder, manifest)
        MANIFEST.write_bytes(manifest.encode())
    found = list(problems(args.folder, manifest, version()))
    if found:
        sys.exit("\n".join(found))
    print(f"{' and '.join(NAMES)} are what Package.swift names as {version()}")


if __name__ == "__main__":
    main()
