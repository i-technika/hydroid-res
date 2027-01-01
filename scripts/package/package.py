#!/usr/bin/env python3
"""Makes the binary packages of hydroid-res for the platform this runs on, and tries them.

    python scripts/package/package.py <platform> [--out dist] [--shared] [--framework]

<platform> only names the archive: linux-x64, linux-arm64, windows-x64 or macos-universal. The
package is what `cmake --install` writes: the static library, its headers, a CMake package,
hydroid-rc and the licenses. On Windows it has the library of Debug and of Release, as a program
links only that of its own C runtime. tests/consumer is then built and run with the archive
unpacked elsewhere, so a package that lacks something fails here.

With --shared, also <platform>-shared, for Linux and Windows: the same with the shared library in
place of the static one, and on Windows the .pdb files of its DLLs. It is to export what the headers
mark and no more. On Windows, tests/csharp is run with it too, and then the programs with the DLL of
a later minor release, which those of the C API run with and those of the C++ API do not.

With --framework, also the resources of the Android framework, compiled by that hydroid-rc, and
tests/consumer once more with that archive unpacked too, for a theme that has one of them as parent.
"""

import argparse
import ctypes
import os
import pathlib
import platform
import re
import shutil
import subprocess
import sys
import tarfile

import check_exports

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


def make(prefix, build, shared):
    windows = platform.system() == "Windows"
    options = [
        # Not HYDROID_RES_WARNINGS_AS_ERRORS: the GCC 11 of the oldest Ubuntu warns of what is not so
        # (-Wmaybe-uninitialized in Value::boolean), and the compilers of ci.yml look for warnings.
        "-DHYDROID_RES_BUILD_TESTS=OFF", f"-DBUILD_SHARED_LIBS={'ON' if shared else 'OFF'}",
        "-DCMAKE_INSTALL_LIBDIR=lib"
    ]
    if windows and shared:
        # With its debug information in a .pdb, that of Release too, which is optimized as it is
        # without one, and which the DLL names with no folder of this machine.
        options += [
            "-DCMAKE_POLICY_DEFAULT_CMP0141=NEW",
            "-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=ProgramDatabase",
            "-DCMAKE_SHARED_LINKER_FLAGS_DEBUG=/DEBUG /INCREMENTAL:NO /PDBALTPATH:hydroid-resd.pdb",
            "-DCMAKE_SHARED_LINKER_FLAGS_RELEASE=/DEBUG /INCREMENTAL:NO /OPT:REF /OPT:ICF "
            "/PDBALTPATH:hydroid-res.pdb"
        ]
    elif windows:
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
    if shared:
        libraries = list(prefix.glob("bin/*.dll" if windows else "lib/*.so"))
        if len(libraries) != (2 if windows else 1):
            sys.exit(f"The shared libraries in {prefix} are {libraries}")
        for library in libraries:
            if windows:
                # Where a debugger looks: "RSDS", 20 bytes that say which build it is, and the name.
                named = re.search(rb"RSDS.{20}([^\0]+)\0", library.read_bytes(), re.DOTALL)
                pdb = library.with_suffix(".pdb")
                if not pdb.exists() or not named or named[1] != pdb.name.encode():
                    sys.exit(f"{library} is to have {pdb.name}, and names {named and named[1]}")
            problems = list(check_exports.problems(library, build, prefix / "include"))
            if problems:
                sys.exit("\n".join(problems))
        return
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


def newer_dll(folder):
    """The folder of the DLL of Release that this source makes as the next minor version, and that
    version."""
    major, minor, _ = version().split(".")
    newer = f"{major}.{int(minor) + 1}.0"
    source = folder / "newer"
    for name in ["cmake", "include", "src"]:
        shutil.copytree(ROOT / name, source / name)
    text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    text = text.replace(f"\n  VERSION {version()}\n", f"\n  VERSION {newer}\n")
    (source / "CMakeLists.txt").write_text(text, encoding="utf-8")
    build = source / "build"
    run("cmake", "-S", source, "-B", build, *system_options(), "-DBUILD_SHARED_LIBS=ON",
        "-DHYDROID_RES_BUILD_TESTS=OFF", "-DHYDROID_RES_BUILD_TOOLS=OFF",
        "-DHYDROID_RES_INSTALL=OFF")
    run("cmake", "--build", build, "--config", "Release", "--parallel")
    return build / "bin" / "Release", newer


def expect(expected, dlls, *command):
    """Runs `command` with the DLLs of the folder `dlls`, and fails unless its exit code is
    `expected`."""
    print("+", f"[{dlls}]", *command, flush=True)
    env = dict(os.environ, PATH=os.pathsep.join([str(dlls), os.environ["PATH"]]))
    code = subprocess.run([str(part) for part in command], env=env, timeout=60).returncode
    if code != expected:
        sys.exit(f"{command[0]} ended with {code:#x}, not {expected:#x}")


def try_versions(root, folder):
    """Runs programs made with the shared package in `root` with the DLL of a later minor release: a
    program of the C API runs with it, C# too, and Windows does not start one of the C++ API."""
    newer, newer_version = newer_dll(folder)
    # One made anew as well, with the optimization of the whole program, which could leave out what
    # nothing calls.
    optimized = folder / "build-optimized"
    build_consumer(root, optimized, "Release", "-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON")
    hrt = optimized / "app.hrt"
    # Windows shows a window for a program that it cannot start, and waits, unless it is told not to
    # by the program that starts it: SEM_FAILCRITICALERRORS.
    ctypes.windll.kernel32.SetErrorMode(1)
    entry_point_not_found = 0xC0000139
    for build in [optimized, folder / "build-Release"]:
        programs = build / "Release"
        expect(0, newer, programs / "consumer-c.exe", hrt, newer_version)
        expect(0, root / "bin", programs / "consumer-cpp.exe", hrt)
        expect(entry_point_not_found, newer, programs / "consumer-cpp.exe", hrt)

    # The .NET of the SDK itself, as the reference assemblies of any other come from NuGet.
    sdk = subprocess.run(["dotnet", "--version"], check=True, stdout=subprocess.PIPE, text=True,
                         cwd=folder).stdout.split(".")[0]
    # Elsewhere, as it writes to the folder of the project.
    project = shutil.copytree(ROOT / "tests" / "csharp", folder / "csharp")
    built = folder / "csharp-built"
    run("dotnet", "build", project, "-c", "Release", "-o", built,
        f"-p:DotNet={sdk}", f"-p:HydroidRes={root}")
    expect(0, folder, "dotnet", built / "consumer.dll", hrt, version())
    shutil.copy(newer / "hydroid-res.dll", built)
    expect(0, folder, "dotnet", built / "consumer.dll", hrt, newer_version)


def make_and_try(name, out, shared):
    """Makes the package `name` in `out`, and gives its folder, unpacked elsewhere, where it was
    tried."""
    prefix = fresh(out / name)
    kind = "-shared" if shared else ""
    make(prefix, ROOT / "build" / f"package{kind}", shared)
    package = archive(prefix, "zip" if platform.system() == "Windows" else "gztar")
    shutil.rmtree(prefix)
    return try_out(package, fresh(ROOT / "build" / f"package-trial{kind}"))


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
    parser.add_argument("--shared", action="store_true")
    parser.add_argument("--framework", action="store_true")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)

    name = f"hydroid-res-{version()}-{args.platform}"
    if args.shared:
        root = make_and_try(f"{name}-shared", out, True)
        if platform.system() == "Windows":
            try_versions(root, root.parent)
    root = make_and_try(name, out, False)
    if args.framework:
        rc = "hydroid-rc.exe" if platform.system() == "Windows" else "hydroid-rc"
        package = framework(root / "bin" / rc, out)
        # In the build folder of the Release trial, so that only what is for the framework is built.
        files = unpack(package, fresh(ROOT / "build" / "framework-trial"))
        build_consumer(root, root.parent / "build-Release", "Release",
                       f"-DCONSUMER_FRAMEWORK={files}")
    print(*sorted(path.name for path in out.iterdir()), sep="\n")


if __name__ == "__main__":
    sys.exit(main())
