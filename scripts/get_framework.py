#!/usr/bin/env python3
"""Download the Android framework's res/ folder, and its NOTICE, into framework/.

ResourceTable::addFramework loads framework/res as the package android. It is
frameworks/base/core/res/res of AOSP as it is, every file of it, at the COMMIT of
scripts/gen_locale_data.py, the commit of android17-release that golden/aosp lists the folders of
and the matching code was ported from. Raise it with those, then run this again.

Usage: python scripts/get_framework.py
It replaces framework/res and framework/NOTICE, at the end: where anything fails before, they stay
as they were. The locale tables job of the full CI
(.github/workflows/ci.yml) runs it and fails when git then finds framework/ changed: no file of it
is to be edited here.
"""

import base64
import gzip
import io
import re
import shutil
import tarfile
import urllib.request
from pathlib import Path

from gen_locale_data import COMMIT, ROOT

OUT = ROOT / "framework"
BASE = f"https://android.googlesource.com/platform/frameworks/base/+{{}}/{COMMIT}/core/res/"
# A folder of res/ and a file in it, and nothing else, as a path out of res/, also one of Windows.
FILE = re.compile(r"[a-z][\w+-]*/\w[\w.+-]*", re.ASCII)


def download(url: str) -> bytes:
    with urllib.request.urlopen(url, timeout=300) as response:
        return response.read()


def unpack(archive: bytes, res: Path) -> int:
    """Writes the files of `archive`, the .tar.gz of res/, to `res`, and returns how many."""
    # All of it first, which fails where it is cut short or not what was packed.
    tar_bytes = gzip.decompress(archive)
    res.mkdir()
    files = 0
    with tarfile.open(fileobj=io.BytesIO(tar_bytes), mode="r:") as tar:
        for member in tar:
            if member.isdir():
                continue
            if not member.isfile() or not FILE.fullmatch(member.name):
                raise SystemExit(f"unexpected {member.name!r} in the archive of res/")
            file = res / member.name
            file.parent.mkdir(exist_ok=True)
            file.write_bytes(tar.extractfile(member).read())
            files += 1
        # tarfile takes a header it cannot read for the end, which is two blocks of zeros or more.
        end = tar_bytes[tar.offset:]
        if len(end) < 2 * tarfile.BLOCKSIZE or any(end):
            raise SystemExit(f"the archive of res/ is broken after {files} files")
    if files == 0:
        raise SystemExit("no files in the archive of res/")
    return files


def main() -> None:
    res = OUT / "res"
    old = OUT / "res.old"
    # In framework/, as a folder is renamed only within one disk, and not by tempfile, whose folders
    # only their owner can read on Windows, which what is moved out of them keeps. It is there as
    # long as a run is, so that a second at the same time stops, as one after a run that was killed
    # does: which of the two left it is not known, so it is not deleted here.
    new = OUT / "res.new"
    try:
        new.mkdir()
    except FileExistsError:
        raise SystemExit(f"{new} is of another run, or left from one that was stopped: delete it "
                         "if no other is going") from None
    try:
        if old.exists():
            raise SystemExit(f"{old} is left from a run that was stopped: delete it, or move it "
                             "back to res/ if that is gone")
        archive = download(BASE.format("archive") + "res.tar.gz")
        notice = base64.b64decode(download(BASE.format("") + "NOTICE?format=TEXT"))
        files = unpack(archive, new / "res")
        (new / "NOTICE").write_bytes(notice)
        try:
            if res.exists():
                res.rename(old)
            (new / "res").rename(res)
            (new / "NOTICE").replace(OUT / "NOTICE")
        except BaseException:
            if old.exists():
                if res.exists():
                    res.rename(new / "res")
                old.rename(res)
            raise
        if old.exists():
            shutil.rmtree(old)
    finally:
        shutil.rmtree(new, ignore_errors=True)
    print(f"wrote {files} files of {COMMIT} to {res.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
