"""Tests scripts/xcode/hydroid-res-build with a hydroid-rc that only writes down what it is given:
above all that it removes nothing that it did not make. tests/xcode is built with the true one."""

import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
FAKE = """#!/bin/sh
if [ "$1" = shrink ]; then
  printf '%s\\n' "$@" > "$(dirname "$0")/shrunk"
  [ -f "$(dirname "$0")/bad" ] && exit 1
  echo small > "$4"
  exit
fi
printf '%s\\n' "$@" > "$(dirname "$0")/given"
[ -f "$2/bad.xml" ] && exit 1
echo table > "$4"
mkdir -p "$6/res"
cp -R "$2/." "$6/res"
"""


class HydroidResBuild(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        # With what a shell would read otherwise in it.
        self.root = pathlib.Path(folder.name).resolve() / "a $b 'c"
        self.tools = self.root / "bin"
        self.tools.mkdir(parents=True)
        self.tool = self.tools / "hydroid-res-build"
        shutil.copy(ROOT / "scripts" / "xcode" / "hydroid-res-build", self.tool)
        (self.tools / "hydroid-rc").write_text(FAKE, encoding="utf-8")
        for path in [self.tool, self.tools / "hydroid-rc"]:
            path.chmod(0o755)
        for name in ["framework.hrt", "NOTICE"]:
            (self.tools / name).write_text(name, encoding="utf-8")
        self.res = self.root / "res"
        self.res.mkdir()
        (self.res / "a.png").write_text("a", encoding="utf-8")
        self.out = self.root / "out" / "hydroid-res"

    def run_tool(self, *arguments):
        return subprocess.run([str(part) for part in [self.tool, *arguments]], cwd=self.root,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    def build(self, *options):
        made = self.run_tool(self.out, *options, self.res, "--min-sdk", "24", "com.example")
        self.assertEqual(made.returncode, 0, made.stdout)
        return self.made()

    def made(self, folder=None):
        folder = folder or self.out
        return sorted(path.relative_to(folder).as_posix() for path in folder.rglob("*")
                      if path.is_symlink() or path.is_file())

    def given(self):
        return (self.tools / "given").read_text(encoding="utf-8").splitlines()

    def refuses(self, *arguments):
        """Runs it, which is to fail before hydroid-rc runs and leave every file as it is."""
        before = self.made(self.root)
        made = self.run_tool(*arguments)
        self.assertEqual(made.returncode, 1, made.stdout)
        self.assertTrue(made.stdout.startswith("error: hydroid-res-build: "), made.stdout)
        self.assertEqual(self.made(self.root), before)

    def test_makes_the_folder(self):
        self.assertEqual(self.build(), ["app.hrt", "files/res/a.png"])
        self.assertEqual(self.given(), [
            "compile", str(self.res), "-o", f"{self.out}/app.hrt", "--files", f"{self.out}/files",
            "--min-sdk", "24", "com.example"
        ])

    def test_gives_the_framework(self):
        self.assertEqual(self.build("--with-framework"),
                         ["NOTICE", "app.hrt", "files/res/a.png", "framework.hrt"])
        self.assertEqual(self.given()[6:], [
            "--framework", f"{self.out}/framework.hrt", "--min-sdk", "24", "com.example"
        ])
        self.assertEqual((self.out / "framework.hrt").read_text(encoding="utf-8"), "framework.hrt")
        self.assertFalse((self.tools / "shrunk").exists())

    def test_gives_what_is_public_in_the_framework(self):
        self.assertEqual(self.build("--with-public-framework"),
                         ["NOTICE", "app.hrt", "files/res/a.png", "framework.hrt"])
        self.assertEqual((self.tools / "shrunk").read_text(encoding="utf-8").splitlines(), [
            "shrink", str(self.tools / "framework.hrt"), "-o", f"{self.out}/framework.hrt"
        ])
        self.assertEqual(self.given()[6:], [
            "--framework", f"{self.out}/framework.hrt", "--min-sdk", "24", "com.example"
        ])
        self.assertEqual((self.out / "framework.hrt").read_text(encoding="utf-8"), "small\n")
        (self.tools / "bad").touch()
        made = self.run_tool(self.out, "--with-public-framework", self.res, "com.example")
        self.assertEqual(made.returncode, 1)
        self.assertNotIn("app.hrt", self.made())

    def test_leaves_nothing_of_the_build_before(self):
        self.build("--with-framework")
        (self.out / "hydroid-rc-12.tmp").touch()
        (self.out / ".DS_Store").touch()
        (self.res / "a.png").rename(self.res / "b.png")
        self.assertEqual(self.build(), [".DS_Store", "app.hrt", "files/res/b.png"])

    def test_fails_as_hydroid_rc_does_and_leaves_no_table(self):
        self.build()
        (self.res / "bad.xml").touch()
        made = self.run_tool(self.out, self.res, "com.example")
        self.assertEqual(made.returncode, 1)
        self.assertEqual(self.made(), [])

    def test_removes_nothing_from_a_folder_with_another_file(self):
        for name in ["mine.txt", ".hidden", "..odd", "app.hrt.bak", "a b"]:
            self.build()
            other = self.out / name
            other.touch()
            self.refuses(self.out, self.res, "com.example")
            other.unlink()
        (self.out / "link").symlink_to("nothing")
        self.refuses(self.out, self.res, "com.example")

    def test_refuses_any_path_but_its_own(self):
        self.build()
        for out in ["", "/", "/hydroid-res", "//hydroid-res", "hydroid-res", "out/hydroid-res",
                    self.out.parent, f"{self.out}/", f"{self.out}-2", f"{self.out}/files"]:
            self.refuses(out, self.res, "com.example")

    def test_refuses_what_is_no_folder(self):
        elsewhere = self.root / "elsewhere"
        elsewhere.mkdir()
        (elsewhere / "app.hrt").touch()
        self.out.parent.mkdir()
        self.out.symlink_to(elsewhere)
        self.refuses(self.out, self.res, "com.example")
        self.out.unlink()
        self.out.touch()
        self.refuses(self.out, self.res, "com.example")

    def test_removes_no_folder_that_it_is_to_read(self):
        self.build()
        inside = self.out / "files" / "res"
        link = self.root / "link"
        link.symlink_to(inside)
        linked = self.root / "linked"
        linked.symlink_to(self.out.parent)
        for res in [inside, inside.parent, self.out, link, linked / "hydroid-res" / "files",
                    self.out / ".." / "hydroid-res" / "files", "out/hydroid-res/files"]:
            self.refuses(self.out, res, "com.example")
        self.refuses(linked / "hydroid-res", inside, "com.example")
        for option in ["--library", "-I"]:
            self.refuses(self.out, self.res, option, inside, "com.example")

    def test_a_link_in_the_folder_goes_and_not_what_it_leads_to(self):
        self.build()
        shutil.rmtree(self.out / "files")
        (self.out / "files").symlink_to(self.res)
        self.assertEqual(self.build(), ["app.hrt", "files/res/a.png"])
        self.assertEqual(os.listdir(self.res), ["a.png"])

    def test_refuses_too_few_arguments(self):
        self.refuses(self.out, self.res)
        self.refuses()


if __name__ == "__main__":
    unittest.main()
