#!/usr/bin/env python3
"""Makes CHydroidRes.xcframework.zip, the C API of hydroid-res for Swift, on a Mac with Xcode.

    python3 scripts/package/xcframework.py [--out dist]

It holds a static framework for each of SLICES: devices and simulators of iOS and watchOS, and Mac
Catalyst, which is iOS on a Mac. Each has the library, the C header as the Clang module CHydroidRes,
which Swift imports, and a privacy manifest, which a library alone cannot have. The C++ API is not
in it: that of one compiler is not that of another.

It prints the SHA-256 that Package.swift names. Two runs need not give the same bytes, so a release
has the very file whose SHA-256 is there.
"""

import argparse
import dataclasses
import hashlib
import os
import pathlib
import plistlib
import re
import shutil
import subprocess
import sys
import zipfile

from package import ROOT, version

NAME = "CHydroidRes"

@dataclasses.dataclass(frozen=True)
class Slice:
    name: str
    sdk: str
    # Each architecture, and the oldest system its code is for, or those it may be, as the compiler
    # raises what it is given to the first system that has the architecture.
    archs: dict
    # The number that the code has for its platform (mach-o/loader.h).
    platform: str
    # Of the Info.plist: CFBundleSupportedPlatforms, and the oldest system.
    bundle_platform: str
    minimum: tuple
    # For CMake.
    options: tuple

    @property
    def mac(self):
        return self.sdk == "macosx"


def for_system(system, minimum):
    return (f"-DCMAKE_SYSTEM_NAME={system}", f"-DCMAKE_OSX_DEPLOYMENT_TARGET={minimum}")


# Package.swift and README.md, "Using a package", name the same systems.
#
# arm64_32, 64-bit code with pointers of 32 bits, is what every Apple Watch runs before watchOS 26.
# From then on the newer ones run arm64, which Xcode 26 makes for watchOS 26, and an older Xcode for
# the system it is asked. Mac Catalyst begins with 13.1, on macOS 10.15, and on arm64 with 14.0, on
# macOS 11. CMake has no name for it, so it is macOS with the target of the compiler set.
CATALYST = "arm64-apple-ios13.1-macabi"
SLICES = [
    Slice("ios", "iphoneos", {"arm64": {"13.0"}}, "2", "iPhoneOS", ("MinimumOSVersion", "13.0"),
          for_system("iOS", "13.0")),
    Slice("ios-simulator", "iphonesimulator", {"arm64": {"14.0"}, "x86_64": {"13.0"}}, "7",
          "iPhoneSimulator", ("MinimumOSVersion", "13.0"), for_system("iOS", "13.0")),
    Slice("maccatalyst", "macosx", {"arm64": {"14.0"}, "x86_64": {"13.1"}}, "6", "MacOSX",
          ("LSMinimumSystemVersion", "10.15"),
          ("-DCMAKE_OSX_DEPLOYMENT_TARGET=", f"-DCMAKE_C_COMPILER_TARGET={CATALYST}",
           f"-DCMAKE_CXX_COMPILER_TARGET={CATALYST}")),
    Slice("watchos", "watchos", {"arm64": {"9.0", "26.0"}, "arm64_32": {"9.0"}}, "4", "WatchOS",
          ("MinimumOSVersion", "9.0"), for_system("watchOS", "9.0")),
    Slice("watchos-simulator", "watchsimulator", {"arm64": {"9.0"}, "x86_64": {"9.0"}}, "9",
          "WatchSimulator", ("MinimumOSVersion", "9.0"), for_system("watchOS", "9.0")),
]
HEADERS = ["hydroid_res.h", "hydroid/res/Export.h", "hydroid/res/VersionNumber.h"]
# Every header is named, as Xcode refuses one of a framework that its module does not have.
MODULE_MAP = "\n".join([
    f"framework module {NAME} {{", *(f'  header "{header}"' for header in HEADERS), "  export *",
    '  link "c++"', "}", ""
])
# The library asks for the size of the files it reads, by calls that Apple counts among those that
# tell their dates. C617.1: of files in the containers of the app.
PRIVACY = {
    "NSPrivacyTracking": False,
    "NSPrivacyTrackingDomains": [],
    "NSPrivacyCollectedDataTypes": [],
    "NSPrivacyAccessedAPITypes": [{
        "NSPrivacyAccessedAPIType": "NSPrivacyAccessedAPICategoryFileTimestamp",
        "NSPrivacyAccessedAPITypeReasons": ["C617.1"],
    }],
}
# The other C functions that Apple wants a reason for, of the disk space and of the time since boot.
OTHER_REASONS = {
    "statfs", "statvfs", "fstatfs", "fstatvfs", "getattrlist", "fgetattrlist", "getattrlistat",
    "getattrlistbulk", "mach_absolute_time"
}


def run(*command):
    print("+", *command, flush=True)
    # ar and ranlib put no date into the archive then.
    env = dict(os.environ, ZERO_AR_DATE="1")
    subprocess.run([str(part) for part in command], check=True, env=env)


def output(*command):
    return subprocess.run([str(part) for part in command], check=True, stdout=subprocess.PIPE,
                          text=True).stdout


def load_commands(library, arch):
    """The platforms and the oldest systems that the code of `library` for `arch` is for."""
    words = [line.split() for line in output("otool", "-arch", arch, "-l", library).splitlines()]
    return tuple({found[1] for found in words if found[:1] == [key]} for key in
                 ["platform", "minos"])


def build(part):
    folder = ROOT / "build" / "xcframework" / part.name
    # So that no path of this machine is in the library.
    flags = f"-ffile-prefix-map={ROOT}=hydroid-res"
    run("cmake", "-S", ROOT, "-B", folder, "-G", "Ninja", *part.options,
        f"-DCMAKE_OSX_SYSROOT={part.sdk}", f"-DCMAKE_OSX_ARCHITECTURES={';'.join(part.archs)}",
        "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_INSTALL_LIBDIR=lib", "-DHYDROID_RES_BUILD_TESTS=OFF",
        "-DHYDROID_RES_BUILD_TOOLS=OFF", "-DHYDROID_RES_INSTALL=ON",
        "-DHYDROID_RES_WARNINGS_AS_ERRORS=ON", f"-DCMAKE_C_FLAGS={flags}",
        f"-DCMAKE_CXX_FLAGS={flags}")
    run("cmake", "--build", folder)
    prefix = folder / "prefix"
    shutil.rmtree(prefix, ignore_errors=True)
    run("cmake", "--install", folder, "--prefix", prefix, "--component", "hydroid-res")

    library = prefix / "lib" / "libhydroid-res.a"
    found = output("lipo", "-archs", library).split()
    if sorted(found) != sorted(part.archs):
        sys.exit(f"{library} is for {found}, not {list(part.archs)}")
    for arch, allowed in part.archs.items():
        platforms, minimums = load_commands(library, arch)
        if platforms != {part.platform} or not minimums or not minimums <= allowed:
            sys.exit(f"{library} on {arch} is for the platforms {platforms} from {minimums}, not "
                     f"{part.platform} from {allowed}")
    # On x86_64 some have a suffix: _stat$INODE64.
    calls = {line.strip().lstrip("_").split("$")[0]
             for line in output("nm", "-u", "-j", "-arch", "all", library).splitlines()}
    if "stat" not in calls or calls & OTHER_REASONS:
        sys.exit(f"PRIVACY is not of what {library} calls: {calls & OTHER_REASONS or 'no stat'}")
    run("cmake", f"-DLIBRARY={library}", f"-DBUILD={folder}", "-P", ROOT / "tests/CheckSymbols.cmake")
    return library, prefix


def make_framework(part, library, include, folder):
    """A static framework of the library in `folder`, and its path."""
    framework = folder / f"{NAME}.framework"
    shutil.rmtree(framework, ignore_errors=True)
    # On a Mac a framework has all it is in a folder for its version, and links to that. Xcode does
    # not sign another.
    content = framework / "Versions" / "A" if part.mac else framework
    resources = content / "Resources" if part.mac else content
    resources.mkdir(parents=True)
    for header in HEADERS:
        target = content / "Headers" / header
        target.parent.mkdir(parents=True, exist_ok=True)
        # As one header of a framework includes another. Xcode's template for a project turns on a
        # warning of any other way, which the app would then see.
        text = (include / header).read_text(encoding="utf-8")
        text = re.sub(r'#include "(hydroid/[^"]+)"', rf"#include <{NAME}/\1>", text)
        target.write_text(text, encoding="utf-8")
    (content / "Modules").mkdir()
    (content / "Modules" / "module.modulemap").write_text(MODULE_MAP, encoding="utf-8")
    shutil.copy(library, content / NAME)
    (resources / "PrivacyInfo.xcprivacy").write_bytes(plistlib.dumps(PRIVACY))
    minimum_key, minimum = part.minimum
    (resources / "Info.plist").write_bytes(plistlib.dumps({
        "CFBundleDevelopmentRegion": "en",
        "CFBundleExecutable": NAME,
        "CFBundleIdentifier": f"com.itechnika.hydroid.{NAME}",
        "CFBundleInfoDictionaryVersion": "6.0",
        "CFBundleName": NAME,
        "CFBundlePackageType": "FMWK",
        "CFBundleShortVersionString": version(),
        # Xcode puts the framework into the app with an empty library in place of ours. That is for
        # the MinimumOSVersion below only where this names the platform. Else it is for the minimum
        # of the app, and the App Store refuses one higher than MinimumOSVersion (ITMS-90208).
        "CFBundleSupportedPlatforms": [part.bundle_platform],
        "CFBundleVersion": version(),
        minimum_key: minimum,
    }))
    if part.mac:
        (framework / "Versions" / "Current").symlink_to("A")
        for name in [NAME, "Headers", "Modules", "Resources"]:
            (framework / name).symlink_to(f"Versions/Current/{name}")
    return framework


def pack(folder, archive, executables=()):
    """A zip of the folder, with its files in one order and without their dates."""
    archive.unlink(missing_ok=True)
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as out:
        for path in sorted(folder.rglob("*")):
            info = zipfile.ZipInfo(path.relative_to(folder.parent).as_posix())
            if path.is_symlink():
                # What the link names is what the zip has as the text of its file.
                info.external_attr = 0o120755 << 16
                out.writestr(info, os.readlink(path))
            elif path.is_file():
                info.external_attr = (0o100755 if path in executables else 0o100644) << 16
                info.compress_type = zipfile.ZIP_DEFLATED
                out.writestr(info, path.read_bytes())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=pathlib.Path, default=ROOT / "build" / "dist")
    out = parser.parse_args().out.resolve()
    out.mkdir(parents=True, exist_ok=True)

    command = ["xcodebuild", "-create-xcframework"]
    for part in SLICES:
        library, prefix = build(part)
        framework = make_framework(part, library, prefix / "include", prefix / "framework")
        command += ["-framework", framework]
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
