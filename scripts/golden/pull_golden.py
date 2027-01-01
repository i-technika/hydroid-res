#!/usr/bin/env python3
"""Run the golden dump on a connected device/emulator and copy the JSON into golden/data/, that of
its themes and views into golden/styles/data/, and that of its font scales into golden/fontscale/data/.

Usage: python scripts/golden/pull_golden.py [--serial SERIAL] [--skip-run] [--app APP]
Needs adb on PATH (or ANDROID_HOME set) and a debuggable build of the golden app.
--app localeconfig dumps the app with a LocaleConfig into golden/localeconfig/data/ (#249),
--app nolocale the app with no locales but the pseudo-locales into golden/nolocale/data/ (#252),
--app trees the app of colors, fonts and plurals into golden/trees/data/ (#100), --app spans the app
of texts with tags into golden/spans/data/ (#477), and --app libraries the app of AppCompat and
Material Components into golden/libraries/data/ (#470).
localeconfig needs an emulator whose AVD has hw.keyboard=no, which is checked first (#289). All
first wait for the device to have an mcc and mnc, which it has not just after it boots (#322).
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GOLDEN_PROJECT = ROOT / "golden"
# By --app: the Gradle module, its package, and where the JSON of each folder of its files/ goes.
APPS = {
    "app": ("app", "com.itechnika.hydroid.golden",
            {"golden": GOLDEN_PROJECT / "data", "golden-styles": GOLDEN_PROJECT / "styles" / "data",
             "golden-fontscale": GOLDEN_PROJECT / "fontscale" / "data"}),
    "localeconfig": ("localeconfig", "com.itechnika.hydroid.golden.localeconfig",
                     {"golden": GOLDEN_PROJECT / "localeconfig" / "data"}),
    "nolocale": ("nolocale", "com.itechnika.hydroid.golden.nolocale",
                 {"golden": GOLDEN_PROJECT / "nolocale" / "data"}),
    "spans": ("spans", "com.itechnika.hydroid.golden.spans",
              {"golden": GOLDEN_PROJECT / "spans" / "data"}),
    "trees": ("trees", "com.itechnika.hydroid.golden.trees",
              {"golden": GOLDEN_PROJECT / "trees" / "data"}),
    "libraries": ("libraries", "com.itechnika.hydroid.golden.libraries",
                  {"golden": GOLDEN_PROJECT / "libraries" / "data"}),
}
# How long to wait for the mcc and mnc; an emulator has them some seconds after sys.boot_completed.
MCC_TIMEOUT_SECONDS = 60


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


def wait_for_config(adb: list[str]) -> str:
    """The device's configuration, as the qualifiers of a folder name, once it has an mcc and mnc.
    They come from the SIM, which is read only some seconds after the device has booted, and the
    dumps record them wherever a condition does not set its own (#322)."""
    deadline = time.monotonic() + MCC_TIMEOUT_SECONDS
    waiting = False
    while True:
        # Not capture_output: this is the first use of the device, and adb says on stderr if it has none.
        output = subprocess.run(adb + ["shell", "am", "get-config"],
                                check=True, stdout=subprocess.PIPE, text=True).stdout
        # "config: mcc310-mnc260-en-rUS-...-qwerty-navhidden-nonav-...", then lines of other things.
        config = next((line for line in output.splitlines() if line.startswith("config:")), "")
        if re.match(r"config: mcc\d+-mnc\d+-", config):
            return config
        if time.monotonic() >= deadline:
            sys.exit(f"the device has no mcc and mnc after {MCC_TIMEOUT_SECONDS} seconds, and the dump "
                     "would differ from the golden data without them: it needs a SIM, as an emulator has\n"
                     f"am get-config: {config or output.strip() or 'no output'}")
        if not waiting:
            print("waiting for the device to have an mcc and mnc", flush=True)
            waiting = True
        time.sleep(1)


def check_no_dpad(config: str) -> None:
    """Stops unless the device has no navigation keys, which the dumps of an app's own Resources
    record as they are; an emulator with hw.keyboard=yes has a keyboard with a d-pad (#289)."""
    if not {"navhidden", "nonav"} <= set(config.split("-")):
        sys.exit("the device must be navhidden-nonav, or the dump differs from the golden data: use an "
                 "AVD with hw.keyboard=no in its config.ini\n"
                 f"am get-config: {config}")


def pull(adb: list[str], package: str, folder: str, out_dir: Path) -> None:
    """Replaces the JSON of `out_dir` with that in `folder` of the app's files/."""
    listing = subprocess.run(
        adb + ["shell", "run-as", package, "ls", f"files/{folder}"],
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
            adb + ["exec-out", "run-as", package, "cat", f"files/{folder}/{name}"],
            check=True, capture_output=True).stdout
        (out_dir / name).write_bytes(data)
    print(f"pulled {len(names)} files into {out_dir.relative_to(ROOT)}")


def pull_overlaid(adb: list[str], out_dir: Path) -> None:
    """Writes to overlaid.txt the framework resources in the JSON of `out_dir` that an overlay (RRO)
    of the device gives another value than the framework has: those of the emulator's own look and of
    the colors of its wallpaper. Where Android gave the value of one, GoldenStyleTest wants the one
    AOSP has for it, and GoldenTreeTest leaves the colors that are of one out."""
    named = set()
    for file in out_dir.glob("*.json"):
        text = file.read_text("utf-8").replace("\\/", "/")
        named |= set(re.findall(r"android:[a-z]+/[\w.]+", text))
    names = sorted(n for n in named if not n.startswith(("android:attr/", "android:style/")))
    script = "\n".join(f"echo '## {n}'; cmd overlay lookup --verbose android {n} 2>&1" for n in names)
    # By stdin: too long for a command line.
    lookup = subprocess.run(adb + ["shell"], input=script + "\nexit\n", check=True,
                            capture_output=True, text=True, encoding="utf-8").stdout
    found = lookup.split("## ")[1:]
    if len(found) != len(names):
        sys.exit(f"cmd overlay lookup told of {len(found)} resources of {len(names)}")
    overlaid = [f.split()[0] for f in found if "Overlaid" in f]
    (out_dir / "overlaid.txt").write_text("".join(f"{n}\n" for n in overlaid), "utf-8", newline="\n")
    print(f"{len(overlaid)} of {len(names)} framework resources are overlaid")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--serial", help="adb device serial")
    parser.add_argument("--skip-run", action="store_true", help="only pull existing dump")
    parser.add_argument("--app", choices=sorted(APPS), default="app", help="which golden app")
    args = parser.parse_args()
    module, package, folders = APPS[args.app]

    adb = [find_adb()] + (["-s", args.serial] if args.serial else [])

    if not args.skip_run:
        config = wait_for_config(adb)
        if args.app == "localeconfig":  # the others set the navigation of every condition
            check_no_dpad(config)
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
            # The StyleDumpTests, FontScaleDumpTest, SpanDumpTest and TreeDumpTest call what is
            # hidden from apps.
            adb + ["shell", "am", "instrument", "-w", "--no-hidden-api-checks",
                   f"{package}.test/androidx.test.runner.AndroidJUnitRunner"],
            check=True, capture_output=True, text=True)
        print(result.stdout.strip())
        if "OK (" not in result.stdout:
            sys.exit("golden dump test failed")

    for folder, out_dir in folders.items():
        pull(adb, package, folder, out_dir)
    if args.app == "app":
        pull_overlaid(adb, folders["golden-styles"])
    elif args.app in ("trees", "libraries"):
        pull_overlaid(adb, *folders.values())


if __name__ == "__main__":
    main()
