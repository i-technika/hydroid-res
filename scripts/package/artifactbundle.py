#!/usr/bin/env python3
"""Makes hydroid-rc.artifactbundle.zip, what HydroidResPlugin of Package.swift runs, on a Mac.

    python3 scripts/package/artifactbundle.py <hydroid-rc> [--out dist]

<hydroid-rc> is that of the macOS package, for both kinds of Mac. In the bundle are

  bin/hydroid-res-build  scripts/xcode/hydroid-res-build, the tool as Swift packages know it
  bin/hydroid-rc         without the symbols that only a debugger reads
  bin/framework.hrt      the framework's resources, as that hydroid-rc compiles them
  bin/NOTICE             AOSP's notice, which an app with framework.hrt ships

The files that framework.hrt names, as its images, are not in it. They are larger than all the rest,
every app that has the package downloads the bundle, and hydroid-res-<version>-framework.zip has
them.

It prints the SHA-256 that Package.swift names, as xcframework.py does.
"""

import argparse
import hashlib
import json
import pathlib
import shutil
import sys

from package import ROOT, fresh, run, version
from xcframework import output, pack

NAME = "hydroid-rc.artifactbundle"
TOOL = "hydroid-res-build"
EXECUTABLES = [TOOL, "hydroid-rc"]
ARCHS = ["arm64", "x86_64"]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("rc", type=pathlib.Path)
    parser.add_argument("--out", type=pathlib.Path, default=ROOT / "build" / "dist")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)

    found = output("lipo", "-archs", args.rc).split()
    if sorted(found) != sorted(ARCHS):
        sys.exit(f"{args.rc} is for {found}, not {ARCHS}")
    bundle = fresh(ROOT / "build" / "artifactbundle" / NAME)
    tools = bundle / "bin"
    tools.mkdir(parents=True)
    rc = tools / "hydroid-rc"
    run("strip", args.rc, "-o", rc)
    # A Mac with Apple silicon runs no code without a signature, if one that names nobody.
    run("codesign", "--force", "--sign", "-", rc)
    run("codesign", "--verify", "--strict", rc)
    if output(rc, "--version").split()[-1] != version():
        sys.exit(f"{args.rc} is not of {version()}")
    run(rc, "compile", ROOT / "framework" / "res", "-o", tools / "framework.hrt", "android")
    shutil.copy(ROOT / "framework" / "NOTICE", tools)
    shutil.copy(ROOT / "scripts" / "xcode" / TOOL, tools)
    for name in ["LICENSE", "THIRD_PARTY_NOTICES.txt"]:
        shutil.copy(ROOT / name, bundle)
    (bundle / "info.json").write_text(json.dumps({
        "schemaVersion": "1.0",
        "artifacts": {TOOL: {
            "type": "executable",
            "version": version(),
            "variants": [{
                "path": f"bin/{TOOL}",
                "supportedTriples": [f"{arch}-apple-macosx" for arch in ARCHS],
            }],
        }},
    }, indent=2) + "\n", encoding="utf-8")

    archive = out / f"{NAME}.zip"
    pack(bundle, archive, [tools / name for name in EXECUTABLES])
    print(f"{hashlib.sha256(archive.read_bytes()).hexdigest()}  {archive.name}")


if __name__ == "__main__":
    sys.exit(main())
