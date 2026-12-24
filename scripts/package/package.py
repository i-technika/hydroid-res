#!/usr/bin/env python3
"""Makes the binary package of hydroid-res for the platform this runs on, and tries it.

    python scripts/package/package.py <platform> [--out dist]

<platform> only names the archive: linux-x64, linux-arm64, windows-x64 or macos-universal. The
package is what `cmake --install` writes: the static library, its headers, a CMake package,
hydroid-rc and the licenses. On Windows it has the library of Debug and of Release, as a program
links only that of its own C runtime. tests/consumer is then built and run with the archive
unpacked elsewhere, so a package that lacks something fails here.

With --framework, also the resources of the Android framework, compiled by that hydroid-rc, and
tests/consumer once more with that archive unpacked too, for a theme that has one of them as parent.
"""

import argparse
import pathlib
import platform
import re
import shutil
import subprocess
import sys
import tarfile

ROOT = pathlib.Path(__file__).resolve().parents[2]


def run(*command):
    print("+", *command, flush=True)
    subprocess.run([str(part) for part in command], check=True)


def version():
    text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    return re.search(r"^  VERSION (\S+)$", text, re.MULTILINE)[1]


def fresh(folder):
    shutil.rmtree(folder, ignore_errors=True)
    return folder


def archive(folder, kind):
    """`folder` as an archive beside it, with the folder itself as the only thing at its root."""
    owner = {}
    if kind == "gztar":
        # tar run by root gives each file the owner it has in the archive, so not the user of this
        # machine, whose number is somebody else's there (#443).
        group = "wheel" if platform.system() == "Darwin" else "root"
        owner = {"owner": "root", "group": group}
    path = shutil.make_archive(
        str(folder), kind, root_dir=folder.parent, base_dir=folder.name, **owner)
    if kind == "gztar":
        with tarfile.open(path) as made:
            for entry in made:
                if (entry.uid, entry.gid) != (0, 0):
                    sys.exit(f"{path}: {entry.name} is of {entry.uid}/{entry.gid}, not of root")
    return pathlib.Path(path)


def system_options():
    """The options that both the library and what links it here are configured with."""
    if platform.system() == "Windows":
        return ["-A", "x64"]
    if platform.system() == "Darwin":
        return ["-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=11.0"]
    return []


def make(prefix, build):
    windows = platform.system() == "Windows"
    options = [
        # Not HYDROID_RES_WARNINGS_AS_ERRORS: the GCC 11 of the oldest Ubuntu warns of what is not so
        # (-Wmaybe-uninitialized in Value::boolean), and the compilers of ci.yml look for warnings.
        "-DHYDROID_RES_BUILD_TESTS=OFF", "-DBUILD_SHARED_LIBS=OFF", "-DCMAKE_INSTALL_LIBDIR=lib"
    ]
    if windows:
        # With its debug information in the library, not in a .pdb.
        options += [
            "-DCMAKE_POLICY_DEFAULT_CMP0141=NEW",
            "-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=$<$<CONFIG:Debug>:Embedded>"
        ]
    else:
        options += ["-DCMAKE_BUILD_TYPE=Release"]
    run("cmake", "-S", ROOT, "-B", build, *system_options(), *options)
    for config in ["Debug", "Release"] if windows else ["Release"]:
        run("cmake", "--build", build, "--config", config, "--parallel")
        run("cmake", "--install", build, "--config", config, "--prefix", prefix, "--component",
            "hydroid-res")
    run("cmake", "--install", build, "--config", "Release", "--prefix", prefix, "--component",
        "hydroid-rc")
    for library in (prefix / "lib").glob("*hydroid-res*.*"):
        run("cmake", f"-DLIBRARY={library}", f"-DBUILD={build}", "-P",
            ROOT / "tests" / "CheckSymbols.cmake")


def unpack(package, folder):
    """The one folder in the archive `package`, unpacked into `folder`, which has nothing else."""
    shutil.unpack_archive(package, folder)
    root, = folder.iterdir()
    return root


def build_consumer(root, build, config, *options):
    """Builds tests/consumer with the package in `root`, and runs its tests."""
    windows = platform.system() == "Windows"
    run("cmake", "-S", ROOT / "tests" / "consumer", "-B", build, *system_options(),
        f"-DCMAKE_CONFIGURATION_TYPES={config}" if windows else f"-DCMAKE_BUILD_TYPE={config}",
        f"-Dhydroid-res_ROOT={root}", f"-DHYDROID_RES_VERSION={version()}", *options)
    run("cmake", "--build", build, "--config", config, "--parallel")
    run("ctest", "--test-dir", build, "-C", config, "--output-on-failure", "--no-tests=error",
        "--timeout", "60")


def try_out(package, folder):
    """Builds and runs tests/consumer with the archive `package`, unpacked into `folder`."""
    root = unpack(package, folder)
    configs = ["Debug", "Release"]
    if platform.system() == "Windows":
        # Which are not in the package: one of CMake's own, and one of a project's.
        configs += ["RelWithDebInfo", "Profile"]
    for config in configs:
        build_consumer(root, folder / f"build-{config}", config, "-DCONSUMER_MODULE=ON")
    return root


def framework(rc, out):
    """framework.hrt, the files it names and AOSP's notice, which what ships them ships too."""
    folder = fresh(out / f"hydroid-res-{version()}-framework")
    folder.mkdir()
    run(rc, "compile", ROOT / "framework" / "res", "-o", folder / "framework.hrt", "--files",
        folder / "files", "android")
    shutil.copy(ROOT / "framework" / "NOTICE", folder)
    package = archive(folder, "zip")
    shutil.rmtree(folder)
    return package


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("platform")
    parser.add_argument("--out", type=pathlib.Path, default=ROOT / "build" / "dist")
    parser.add_argument("--framework", action="store_true")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)

    prefix = fresh(out / f"hydroid-res-{version()}-{args.platform}")
    make(prefix, ROOT / "build" / "package")
    package = archive(prefix, "zip" if platform.system() == "Windows" else "gztar")
    shutil.rmtree(prefix)

    trial = fresh(ROOT / "build" / "package-trial")
    root = try_out(package, trial)
    if args.framework:
        name = "hydroid-rc.exe" if platform.system() == "Windows" else "hydroid-rc"
        package = framework(root / "bin" / name, out)
        # In the build folder of the Release trial, so that only what is for the framework is built.
        files = unpack(package, fresh(ROOT / "build" / "framework-trial"))
        build_consumer(root, trial / "build-Release", "Release", f"-DCONSUMER_FRAMEWORK={files}")
    print(*sorted(path.name for path in out.iterdir()), sep="\n")


if __name__ == "__main__":
    sys.exit(main())
