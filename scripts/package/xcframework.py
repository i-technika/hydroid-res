#!/usr/bin/env python3
"""Makes CHydroidRes.xcframework.zip, the C API of hydroid-res for iOS, on a Mac with Xcode.

    python3 scripts/package/xcframework.py [--out dist]

It holds the static library for devices (arm64) and simulators (arm64 and x86_64), from iOS 13, and
the C header as the Clang module CHydroidRes, which Swift imports. The C++ API is not in it: that of
one compiler is not that of another.

It prints the SHA-256 that Package.swift names. Two runs need not give the same bytes, so a release
has the very file whose SHA-256 is there.
"""

import argparse
import hashlib
import os
import pathlib
import shutil
import subprocess
import sys
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
NAME = "CHydroidRes"
SLICES = {"iphoneos": ["arm64"], "iphonesimulator": ["arm64", "x86_64"]}
MIN_IOS = "13.0"
HEADERS = ["hydroid_res.h", "hydroid/res/Export.h", "hydroid/res/VersionNumber.h"]
MODULE_MAP = f"""module {NAME} {{
  header "hydroid_res.h"
  export *
  link "c++"
}}
"""


def run(*command):
    print("+", *command, flush=True)
    # ar and ranlib put no date into the archive then.
    env = dict(os.environ, ZERO_AR_DATE="1")
    subprocess.run([str(part) for part in command], check=True, env=env)


def output(*command):
    return subprocess.run([str(part) for part in command], check=True, stdout=subprocess.PIPE,
                          text=True).stdout


def build(sdk, archs):
    folder = ROOT / "build" / "xcframework" / sdk
    # So that no path of this machine is in the library.
    flags = f"-ffile-prefix-map={ROOT}=hydroid-res"
    run("cmake", "-S", ROOT, "-B", folder, "-G", "Ninja", "-DCMAKE_SYSTEM_NAME=iOS",
        f"-DCMAKE_OSX_SYSROOT={sdk}", f"-DCMAKE_OSX_ARCHITECTURES={';'.join(archs)}",
        f"-DCMAKE_OSX_DEPLOYMENT_TARGET={MIN_IOS}", "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_INSTALL_LIBDIR=lib", "-DHYDROID_RES_BUILD_TESTS=OFF",
        "-DHYDROID_RES_BUILD_TOOLS=OFF", "-DHYDROID_RES_INSTALL=ON",
        "-DHYDROID_RES_WARNINGS_AS_ERRORS=ON", f"-DCMAKE_C_FLAGS={flags}",
        f"-DCMAKE_CXX_FLAGS={flags}")
    run("cmake", "--build", folder)
    prefix = folder / "prefix"
    shutil.rmtree(prefix, ignore_errors=True)
    run("cmake", "--install", folder, "--prefix", prefix, "--component", "hydroid-res")

    library = prefix / "lib" / "libhydroid-res.a"
    found = output("lipo", "-archs", library).split()
    if sorted(found) != sorted(archs):
        sys.exit(f"{library} is for {found}, not {archs}")
    minimums = {line.split()[1] for line in output("otool", "-l", library).splitlines()
                if line.split()[:1] == ["minos"]}
    # An arm64 simulator is there only since iOS 14, which the compiler makes of a lower minimum.
    allowed = {MIN_IOS} if sdk == "iphoneos" else {MIN_IOS, "14.0"}
    if not minimums or not minimums <= allowed:
        sys.exit(f"{library} needs iOS {minimums}, not {MIN_IOS}")
    run("cmake", f"-DLIBRARY={library}", f"-DBUILD={folder}", "-P", ROOT / "tests/CheckSymbols.cmake")
    return library, prefix


def pack(xcframework, archive):
    """A zip of the folder, with its files in one order and without their dates."""
    archive.unlink(missing_ok=True)
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as out:
        for path in sorted(xcframework.rglob("*")):
            if path.is_file():
                info = zipfile.ZipInfo(path.relative_to(xcframework.parent).as_posix())
                info.external_attr = 0o100644 << 16
                info.compress_type = zipfile.ZIP_DEFLATED
                out.writestr(info, path.read_bytes())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=pathlib.Path, default=ROOT / "build" / "dist")
    out = parser.parse_args().out.resolve()
    out.mkdir(parents=True, exist_ok=True)

    command = ["xcodebuild", "-create-xcframework"]
    for sdk, archs in SLICES.items():
        library, prefix = build(sdk, archs)
        # In a folder of the module's name, as Xcode copies the headers of every XCFramework of an
        # app into one folder, where two module.modulemap files would be one too many.
        headers = prefix / "xcframework-headers"
        for header in HEADERS:
            target = headers / NAME / header
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(prefix / "include" / header, target)
        (headers / NAME / "module.modulemap").write_text(MODULE_MAP, encoding="utf-8")
        command += ["-library", library, "-headers", headers]
    xcframework = ROOT / "build" / "xcframework" / f"{NAME}.xcframework"
    shutil.rmtree(xcframework, ignore_errors=True)
    run(*command, "-output", xcframework)
    for name in ["LICENSE", "THIRD_PARTY_NOTICES.txt"]:
        shutil.copy(ROOT / name, xcframework)

    archive = out / f"{NAME}.xcframework.zip"
    pack(xcframework, archive)
    print(f"{hashlib.sha256(archive.read_bytes()).hexdigest()}  {archive.name}")


if __name__ == "__main__":
    sys.exit(main())
