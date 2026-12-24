#!/usr/bin/env python3
"""Archives an app for devices with the CHydroidRes.xcframework.zip that xcframework.py made.

    python3 scripts/package/test_archive.py <CHydroidRes.xcframework.zip>

The app, tests/swift/App, is of Objective-C and has the XCFramework by a Swift package. It links
every object of the library for devices, which no test runs. Then this looks at what the App Store
would get: the privacy manifest of the library is to be there, and nothing that it refuses. The
Xcode is that of DEVELOPER_DIR.
"""

import pathlib
import plistlib
import shutil
import subprocess
import sys

from package import ROOT, fresh, run


def output(*command):
    return subprocess.run([str(part) for part in command], check=True, stdout=subprocess.PIPE,
                          text=True).stdout


def numbers(version):
    return [int(part) for part in version.split(".")]


def problems(app):
    """What is wrong with the archived app."""
    # Else the rest says nothing of the library.
    if "_fstat" not in output("nm", "-u", app / "App").split():
        yield "the app has not the code of the library"
    for path in sorted(app.rglob("*")):
        kind = output("file", "-b", path).strip() if path.is_file() else "folder"
        print(f"{path.relative_to(app)}: {kind}")
        if "ar archive" in kind:
            yield f"{path.name} is a static library, which the App Store refuses"

    framework = app / "Frameworks" / "CHydroidRes.framework"
    manifest = framework / "PrivacyInfo.xcprivacy"
    if not manifest.is_file():
        yield "there is no privacy manifest of the library"
        return
    reasons = {entry["NSPrivacyAccessedAPIType"]: entry["NSPrivacyAccessedAPITypeReasons"]
               for entry in plistlib.loads(manifest.read_bytes())["NSPrivacyAccessedAPITypes"]}
    if reasons != {"NSPrivacyAccessedAPICategoryFileTimestamp": ["C617.1"]}:
        yield f"the privacy manifest has {reasons}"

    info = plistlib.loads((framework / "Info.plist").read_bytes())
    print(info)
    for key in ["CFBundleExecutable", "CFBundleIdentifier", "CFBundleShortVersionString",
                "CFBundleVersion", "MinimumOSVersion"]:
        if not info.get(key):
            yield f"the Info.plist of the framework has no {key}"
            return
    # The empty library that Xcode puts in place of ours.
    binary = framework / info["CFBundleExecutable"]
    if not binary.is_file():
        yield "the framework has no executable"
        return
    minimum = [line.split()[1] for line in output("otool", "-l", binary).splitlines()
               if line.split()[:1] == ["minos"]]
    print("minos", *minimum)
    if len(minimum) != 1 or numbers(minimum[0]) > numbers(info["MinimumOSVersion"]):
        yield (f"the framework is for iOS {minimum}, and its Info.plist says "
               f"{info['MinimumOSVersion']} (ITMS-90208)")


def main():
    archive = pathlib.Path(sys.argv[1]).resolve()
    work = fresh(ROOT / "build" / "archive-trial")
    shutil.copytree(ROOT / "tests" / "swift", work)
    run("unzip", "-q", archive, "-d", work)
    run("xcodebuild", "-version")

    # The app has the header as a module. Objective-C++ mostly has it as a file.
    for language in ["objective-c", "objective-c++"]:
        run("xcrun", "--sdk", "iphoneos", "clang", "-x", language, "-fsyntax-only", "-target",
            "arm64-apple-ios13.0", "-F", work / "CHydroidRes.xcframework" / "ios-arm64", "-Wall",
            "-Wextra", "-Wquoted-include-in-framework-header", "-Werror", work / "App" / "main.m")

    run("xcodebuild", "archive", "-project", work / "App" / "App.xcodeproj", "-scheme", "App",
        "-destination", "generic/platform=iOS", "-archivePath", work / "App.xcarchive",
        "-derivedDataPath", work / "derived", "CODE_SIGNING_ALLOWED=NO")
    found = list(problems(work / "App.xcarchive" / "Products" / "Applications" / "App.app"))
    if found:
        sys.exit("\n".join(found))


if __name__ == "__main__":
    main()
