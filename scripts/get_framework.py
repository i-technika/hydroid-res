#!/usr/bin/env python3
"""Download the Android framework's res/ folder, and its NOTICE, into framework/.

ResourceTable::addFramework loads framework/res as the package android. It is
frameworks/base/core/res/res of AOSP as it is, every file of it, at the COMMIT of
scripts/gen_locale_data.py, the commit of android17-release that golden/aosp lists the folders of
and the matching code was ported from. Raise it with those, then run this again.

Usage: python scripts/get_framework.py
It replaces framework/res and framework/NOTICE. The locale tables job of the full CI
(.github/workflows/ci.yml) runs it and fails when git then finds framework/ changed: no file of it
is to be edited here.
"""

import base64
import io
import shutil
import tarfile
import urllib.request
from pathlib import Path

from gen_locale_data import COMMIT, ROOT

OUT = ROOT / "framework"
BASE = f"https://android.googlesource.com/platform/frameworks/base/+{{}}/{COMMIT}/core/res/"


def download(url: str) -> bytes:
    with urllib.request.urlopen(url, timeout=300) as response:
        return response.read()


def main() -> None:
    archive = download(BASE.format("archive") + "res.tar.gz")
    notice = base64.b64decode(download(BASE.format("") + "NOTICE?format=TEXT"))

    res = OUT / "res"
    if res.exists():
        shutil.rmtree(res)
    res.mkdir(parents=True)
    files = 0
    with tarfile.open(fileobj=io.BytesIO(archive), mode="r:gz") as tar:
        for member in tar:
            if member.isdir():
                continue
            # A folder of res/ and a file in it, and nothing else, as a link or a path out of res/.
            folder, _, name = member.name.partition("/")
            if not member.isfile() or not name or "/" in name or folder in ("", ".", ".."):
                raise SystemExit(f"unexpected {member.name} in the archive of res/")
            (res / folder).mkdir(exist_ok=True)
            (res / folder / name).write_bytes(tar.extractfile(member).read())
            files += 1
    (OUT / "NOTICE").write_bytes(notice)
    print(f"wrote {files} files of {COMMIT} to {res.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
