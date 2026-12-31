#!/usr/bin/env python3
"""Fails unless a shared hydroid-res exports what its headers mark HYDROID_RES_API, and no more.

    python scripts/package/check_exports.py <library> <build> <include>

<library> is the .so or the DLL, <build> the build tree that made it, whose dumpbin reads a DLL, and
<include> the folder of the installed headers. Names are compared, and how many functions have each,
not what they take. scripts/package/package.py runs it on the shared packages.

It also fails if a header of the C++ API does not include AbiGuard.h, or if one of UNGUARDED does.
"""

import collections
import ctypes
import pathlib
import re
import subprocess
import sys

GUARD = "hydroid/res/AbiGuard.h"
# hydroid_res.h and those it includes, and ResId.h, which needs nothing of the library.
UNGUARDED = {"hydroid_res.h", "hydroid/res/Export.h", "hydroid/res/ResId.h",
             "hydroid/res/VersionNumber.h"}
COMMENT_OR_DIRECTIVE = re.compile(
    r"/\*.*?\*/|//[^\n]*|^[ \t]*#(?:[^\n]*\\\n)*[^\n]*", re.DOTALL | re.MULTILINE)
MARKED = re.compile(r"(\bfriend\s+)?\bHYDROID_RES_API\b([^;{]*)")
FUNCTION = re.compile(r"(operator\s*[^\s\w(]+|~?\w+)\s*\(")


def output(*command):
    return subprocess.run([str(part) for part in command], check=True, stdout=subprocess.PIPE,
                          text=True).stdout


def marked(include):
    """How many functions of each name the headers mark, with no namespace or class."""
    names = collections.Counter()
    for header in include.rglob("*.h"):
        text = COMMENT_OR_DIRECTIVE.sub(" ", header.read_text(encoding="utf-8"))
        for friend, declaration in MARKED.findall(text):
            # That is of a function which is declared, and marked, outside the class too.
            if not friend:
                names[FUNCTION.search(declaration)[1]] += 1
    return names


def exported(library, build):
    """The names of the functions that `library` exports, with their namespaces and classes."""
    if library.suffix != ".dll":
        symbols = [line.split()[-1]
                   for line in output("nm", "-D", "--defined-only", library).splitlines()]
        # A constructor and a destructor have two symbols each, which c++filt gives one name.
        functions = sorted(set(zip(output("c++filt", *symbols).splitlines(),
                                   output("c++filt", "-p", *symbols).splitlines())))
        return [re.sub(r"\[abi:\w+\]", "", name) for _, name in functions]
    cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    linker = re.search(r"^CMAKE_LINKER:\w+=(.*)$", cache, re.MULTILINE)[1]
    listing = output(pathlib.Path(linker).with_name("dumpbin.exe"), "/nologo", "/exports", library)
    symbols = re.findall(r"^ +\d+ +[0-9A-F]+ +[0-9A-F]{8} (\S+)", listing, re.MULTILINE)
    return [undecorated(symbol) for symbol in symbols]


def undecorated(symbol):
    if not symbol.startswith("?"):
        return symbol
    buffer = ctypes.create_string_buffer(4096)
    name_only = 0x1000
    if not ctypes.WinDLL("dbghelp").UnDecorateSymbolName(symbol.encode(), buffer, len(buffer),
                                                         name_only):
        sys.exit(f"What is {symbol}?")
    return buffer.value.decode()


def included(header, include):
    """The headers of hydroid-res that `header` includes, and those that they do."""
    found, left = set(), [header]
    while left:
        text = (include / left.pop()).read_text(encoding="utf-8")
        new = set(re.findall(r'^#include "(hydroid[^"]+)"', text, re.MULTILINE)) - found
        found |= new
        left += new
    return found


def problems(library, build, include):
    expected = marked(include)
    if library.suffix == ".dll":
        text = (include / "hydroid/res/VersionNumber.h").read_text(encoding="utf-8")
        major, minor = (re.search(rf"^#define HYDROID_RES_VERSION_{part} (\d+)$", text,
                                  re.MULTILINE)[1] for part in ["MAJOR", "MINOR"])
        # What AbiGuard.h has the linker look for. src/core/Version.cpp marks it.
        expected[f"hydroid_res_cpp_abi_{major}_{minor}"] += 1
    found = collections.Counter()
    for name in exported(library, build):
        if re.match(r"hydroid::res::|hydroid_res_\w+$", name):
            found[re.sub(r"^.*::", "", name)] += 1
        else:
            yield f"{library.name} exports {name}, which is not hydroid-res's own"
    for name in sorted(expected.keys() | found.keys()):
        if expected[name] != found[name]:
            yield f"{library.name} exports {found[name]} {name}, and {expected[name]} are marked"
    if not found:
        yield f"{library.name} exports nothing"

    for path in sorted(include.rglob("*.h")):
        header = path.relative_to(include).as_posix()
        guarded = GUARD in included(header, include)
        if header != GUARD and guarded == (header in UNGUARDED):
            yield f"{header} {'includes' if guarded else 'does not include'} {GUARD}"


def main():
    library, build, include = map(pathlib.Path, sys.argv[1:])
    found = list(problems(library, build, include))
    if found:
        sys.exit("\n".join(found))
    print(f"{library.name} exports the {sum(marked(include).values())} functions of its headers")


if __name__ == "__main__":
    sys.exit(main())
