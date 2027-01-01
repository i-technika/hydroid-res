#!/usr/bin/env python3
"""Archives an app for iOS, watchOS and Mac Catalyst with the CHydroidRes.xcframework.zip that
xcframework.py made.

    python3 scripts/package/test_archive.py <CHydroidRes.xcframework.zip>

The app, tests/swift/App, is of Objective-C and has the XCFramework by a Swift package. It links
every object of the library for devices, which no test runs: for an Apple Watch of arm64_32 there is
nothing here that could. Then this looks at what the App Store would get: the privacy manifest of
the library is to be there, and nothing that it refuses. The Xcode is that of DEVELOPER_DIR.
"""

import dataclasses
import pathlib
import plistlib
import shutil
import subprocess
import sys

from package import ROOT, fresh, run


@dataclasses.dataclass(frozen=True)
class Platform:
    name: str
    sdk: str
    target: str
    # Of the XCFramework.
    folder: str
    destination: str
    # Those the app is built for, and the first system that has one, where Xcode goes by that.
    archs: dict


PLATFORMS = [
    Platform("ios", "iphoneos", "arm64-apple-ios13.0", "ios-arm64", "platform=iOS",
             {"arm64": None}),
    Platform("watchos", "watchos", "arm64_32-apple-watchos9.0", "watchos-arm64_arm64_32",
             "platform=watchOS", {"arm64_32": None, "arm64": "26.0"}),
    Platform("maccatalyst", "macosx", "arm64-apple-ios14.0-macabi", "ios-arm64_x86_64-maccatalyst",
             "platform=macOS,variant=Mac Catalyst", {"arm64": None, "x86_64": None}),
]


def output(*command):
    return subprocess.run([str(part) for part in command], check=True, stdout=subprocess.PIPE,
                          text=True).stdout


def numbers(version):
    return [int(part) for part in version.split(".")]


def problems(app, archs):
    """What is wrong with the archived app."""
    # That of a Mac has its files in other places.
    mac = (app / "Contents").is_dir()
    executable = app / "Contents" / "MacOS" / "App" if mac else app / "App"
    # Else the rest says nothing of the library. On x86_64 it is _fstat$INODE64.
    for arch in archs:
        calls = output("nm", "-u", "-arch", arch, executable).split()
        if "_fstat" not in [name.split("$")[0] for name in calls]:
            yield f"the app has not the code of the library for {arch}"
    for path in sorted(app.rglob("*")):
        if path.is_symlink():
            continue
        kind = output("file", "-b", path).strip() if path.is_file() else "folder"
        print(f"{path.relative_to(app)}: {kind}")
        if "ar archive" in kind:
            yield f"{path.name} is a static library, which the App Store refuses"

    framework = (app / "Contents" if mac else app) / "Frameworks" / "CHydroidRes.framework"
    resources = framework / "Versions" / "A" / "Resources" if mac else framework
    manifest = resources / "PrivacyInfo.xcprivacy"
    if not manifest.is_file():
        yield "there is no privacy manifest of the library"
        return
    reasons = {entry["NSPrivacyAccessedAPIType"]: entry["NSPrivacyAccessedAPITypeReasons"]
               for entry in plistlib.loads(manifest.read_bytes())["NSPrivacyAccessedAPITypes"]}
    if reasons != {"NSPrivacyAccessedAPICategoryFileTimestamp": ["C617.1"]}:
        yield f"the privacy manifest has {reasons}"

    info = plistlib.loads((resources / "Info.plist").read_bytes())
    print(info)
    for key in ["CFBundleExecutable", "CFBundleIdentifier", "CFBundleShortVersionString",
                "CFBundleVersion", "LSMinimumSystemVersion" if mac else "MinimumOSVersion"]:
        if not info.get(key):
            yield f"the Info.plist of the framework has no {key}"
            return
    # The empty library that Xcode puts in place of ours.
    binary = framework / info["CFBundleExecutable"]
    if not binary.is_file():
        yield "the framework has no executable"
        return
    for arch, first in archs.items():
        commands = output("otool", "-arch", arch, "-l", binary).splitlines()
        minimum = [line.split()[1] for line in commands if line.split()[:1] == ["minos"]]
        print(arch, "minos", *minimum)
        # On a Mac the one is of iOS, and the other of macOS. arm64 on a watch is for watchOS 26 by
        # Xcode 26, whatever the Info.plist says, as there is none older with it.
        if len(minimum) != 1 or not mac and minimum[0] != first and (
                numbers(minimum[0]) > numbers(info["MinimumOSVersion"])):
            yield (f"the framework is for {minimum} on {arch}, and its Info.plist says "
                   f"{info.get('MinimumOSVersion')} (ITMS-90208)")


def main():
    archive = pathlib.Path(sys.argv[1]).resolve()
    work = fresh(ROOT / "build" / "archive-trial")
    shutil.copytree(ROOT / "tests" / "swift", work)
    run("unzip", "-q", archive, "-d", work)
    run("xcodebuild", "-version")

    for platform in PLATFORMS:
        # The app has the header as a module. Objective-C++ mostly has it as a file.
        sdk = pathlib.Path(output("xcrun", "--sdk", platform.sdk, "--show-sdk-path").strip())
        folder = work / "CHydroidRes.xcframework" / platform.folder
        for language in ["objective-c", "objective-c++"]:
            run("xcrun", "--sdk", platform.sdk, "clang", "-x", language, "-fsyntax-only", "-target",
                platform.target, "-F", folder, "-iframework",
                sdk / "System" / "iOSSupport" / "System" / "Library" / "Frameworks", "-Wall",
                "-Wextra", "-Wquoted-include-in-framework-header", "-Werror",
                work / "App" / "main.m")

        archived = work / f"{platform.name}.xcarchive"
        run("xcodebuild", "archive", "-project", work / "App" / "App.xcodeproj", "-scheme", "App",
            "-destination", f"generic/{platform.destination}", "-archivePath", archived,
            "-derivedDataPath", work / "derived", "CODE_SIGNING_ALLOWED=NO")
        found = list(problems(archived / "Products" / "Applications" / "App.app", platform.archs))
        if found:
            sys.exit("\n".join(f"{platform.name}: {problem}" for problem in found))


if __name__ == "__main__":
    main()
