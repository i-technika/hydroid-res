#!/usr/bin/env python3
"""Run the golden dump on a connected device/emulator and copy the JSON into golden/data/.

Usage: python scripts/golden/pull_golden.py [--serial SERIAL] [--skip-run] [--app APP]
Needs adb on PATH (or ANDROID_HOME set) and a debuggable build of the golden app.
--app localeconfig dumps the app with a LocaleConfig into golden/localeconfig/data/ (#249), and
--app nolocale the app with no locales but the pseudo-locales into golden/nolocale/data/ (#252).
localeconfig needs an emulator whose AVD has hw.keyboard=no, which is checked first (#289).
"""

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GOLDEN_PROJECT = ROOT / "golden"
# By --app: the Gradle module, its package, and where its JSON goes.
APPS = {
    "app": ("app", "com.itechnika.hydroid.golden", GOLDEN_PROJECT / "data"),
    "localeconfig": ("localeconfig", "com.itechnika.hydroid.golden.localeconfig",
                     GOLDEN_PROJECT / "localeconfig" / "data"),
    "nolocale": ("nolocale", "com.itechnika.hydroid.golden.nolocale",
                 GOLDEN_PROJECT / "nolocale" / "data"),
}


def find_adb() -> str:
    adb = shutil.which("adb")
    if adb:
        return adb
    sdks = [os.environ.get(env) for env in ("ANDROID_HOME", "ANDROID_SDK_ROOT")]
    # Android Studio's default SDK locations on Windows, macOS and Linux.
    sdks += [os.path.join(os.environ.get("LOCALAPPDATA", ""), "Android", "Sdk"),
             str(Path.home() / "Library" / "Android" / "sdk"),
             str(Path.home() / "Android" / "Sdk")]
    for sdk in filter(None, sdks):
        candidate = Path(sdk) / "platform-tools" / ("adb.exe" if os.name == "nt" else "adb")
        if candidate.exists():
            return str(candidate)
    sys.exit("adb not found: add platform-tools to PATH or set ANDROID_HOME")


def check_no_dpad(adb: list[str]) -> None:
    """Stops unless the device has no navigation keys, which the dumps of an app's own Resources
    record as they are; an emulator with hw.keyboard=yes has a keyboard with a d-pad (#289)."""
    # Not capture_output: this is the first use of the device, and adb says on stderr if it has none.
    output = subprocess.run(adb + ["shell", "am", "get-config"],
                            check=True, stdout=subprocess.PIPE, text=True).stdout
    # "config: mcc310-mnc260-en-rUS-...-qwerty-navhidden-nonav-...", then lines of other things.
    config = next((line for line in output.splitlines() if line.startswith("config:")), "")
    if not {"navhidden", "nonav"} <= set(config.split("-")):
        sys.exit("the device must be navhidden-nonav, or the dump differs from the golden data: use an "
                 "AVD with hw.keyboard=no in its config.ini\n"
                 f"am get-config: {config or output.strip() or 'no output'}")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--serial", help="adb device serial")
    parser.add_argument("--skip-run", action="store_true", help="only pull existing dump")
    parser.add_argument("--app", choices=sorted(APPS), default="app", help="which golden app")
    args = parser.parse_args()
    module, package, out_dir = APPS[args.app]

    adb = [find_adb()] + (["-s", args.serial] if args.serial else [])

    if not args.skip_run:
        if args.app == "localeconfig":  # the others set the navigation of every condition
            check_no_dpad(adb)
        gradlew = GOLDEN_PROJECT / ("gradlew.bat" if os.name == "nt" else "gradlew")
        # Not connectedDebugAndroidTest: it uninstalls the app afterwards, deleting the dump.
        env = dict(os.environ)
        if args.serial:
            env["ANDROID_SERIAL"] = args.serial  # otherwise Gradle installs on every connected device
        subprocess.run([str(gradlew), f":{module}:installDebug", f":{module}:installDebugAndroidTest"],
                       cwd=GOLDEN_PROJECT, env=env, check=True)
        if args.app == "localeconfig":
            # A dump that was cut short leaves the app's own languages set on the device. They are
            # cleared before the app starts: a process that starts with them has its Resources
            # choose by the LocaleConfig, which clearing them afterwards does not undo (#357).
            subprocess.run(adb + ["shell", "cmd", "locale", "set-app-locales", package, "--locales", "''"],
                           check=True)
        result = subprocess.run(
            adb + ["shell", "am", "instrument", "-w",
                   f"{package}.test/androidx.test.runner.AndroidJUnitRunner"],
            check=True, capture_output=True, text=True)
        print(result.stdout.strip())
        if "OK (" not in result.stdout:
            sys.exit("golden dump test failed")

    listing = subprocess.run(
        adb + ["shell", "run-as", package, "ls", "files/golden"],
        check=True, capture_output=True, text=True).stdout.split()
    # The JSON of the dump, and system_locales.txt of the app with no locales (#252).
    names = [n for n in listing if n.endswith((".json", ".txt"))]
    if not names:
        sys.exit("no golden JSON on device; run the dump first")

    out_dir.mkdir(parents=True, exist_ok=True)
    for old in [*out_dir.glob("*.json"), *out_dir.glob("*.txt")]:  # keep README.md and the rest
        old.unlink()
    for name in names:
        data = subprocess.run(
            adb + ["exec-out", "run-as", package, "cat", f"files/golden/{name}"],
            check=True, capture_output=True).stdout
        (out_dir / name).write_bytes(data)
    print(f"pulled {len(names)} files into {out_dir.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
