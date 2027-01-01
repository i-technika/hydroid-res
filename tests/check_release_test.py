"""Tests scripts/package/check_release.py, which CI cannot run on a release: a person does, before
the tag."""

import hashlib
import pathlib
import plistlib
import re
import sys
import tempfile
import unittest
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts" / "package"))
sys.dont_write_bytecode = True
import check_release  # noqa: E402


class CheckRelease(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.archive = pathlib.Path(folder.name) / "CHydroidRes.xcframework.zip"
        self.pack("1.2.3")
        # The one of the repository, so that a new form of it does not go unread.
        self.text = (ROOT / "Package.swift").read_text(encoding="utf-8")

    def pack(self, *versions):
        with zipfile.ZipFile(self.archive, "w") as out:
            for number, version in enumerate(versions):
                self.write(out, f"{number}/CHydroidRes.framework/Info.plist", version)

    def write(self, out, name, version):
        out.writestr(f"CHydroidRes.xcframework/{name}",
                     plistlib.dumps({"CFBundleShortVersionString": version}))

    def manifest(self, version, checksum=None):
        checksum = checksum or hashlib.sha256(self.archive.read_bytes()).hexdigest()
        text = re.sub(r"/v[0-9.]+/", f"/v{version}/", self.text)
        return re.sub(r'checksum: "[0-9a-f]{64}"', f'checksum: "{checksum}"', text)

    def check(self, manifest, version="1.2.3"):
        return list(check_release.problems(self.archive, manifest, version))

    def test_takes_the_file_that_the_manifest_names(self):
        self.assertEqual(self.check(self.manifest("1.2.3")), [])

    def test_refuses_the_zeros_of_no_release(self):
        found = self.check(self.manifest("1.2.3", "0" * 64))
        self.assertEqual(len(found), 1)
        self.assertIn("checksum", found[0])

    def test_refuses_a_file_of_another_run(self):
        manifest = self.manifest("1.2.3")
        self.pack("1.2.3", "1.2.3")
        self.assertEqual(len(self.check(manifest)), 1)

    def test_refuses_the_url_of_another_version(self):
        found = self.check(self.manifest("1.2.2"))
        self.assertEqual(len(found), 1)
        self.assertIn("does not name", found[0])

    def test_refuses_a_file_of_another_version(self):
        for versions in [["1.2.2"], ["1.2.3", "1.2.2"], []]:
            self.pack(*versions)
            found = self.check(self.manifest("1.2.3"))
            self.assertEqual(len(found), 1, versions)
            self.assertIn("is of version", found[0])

    def test_reads_the_version_of_mac_catalyst(self):
        with zipfile.ZipFile(self.archive, "a") as out:
            self.write(out, "mac/CHydroidRes.framework/Versions/A/Resources/Info.plist", "1.2.2")
        found = self.check(self.manifest("1.2.3"))
        self.assertEqual(len(found), 1)
        self.assertIn("is of version", found[0])

    def test_refuses_another_name(self):
        self.archive = self.archive.rename(self.archive.with_name("package-apple.zip"))
        self.assertEqual(len(self.check(self.manifest("1.2.3"))), 1)


if __name__ == "__main__":
    unittest.main()
