"""Tests scripts/package/check_release.py, which CI cannot run on a release: a person does, before
the tag."""

import json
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
        self.folder = pathlib.Path(folder.name)
        self.xcframework = self.folder / "CHydroidRes.xcframework.zip"
        self.bundle = self.folder / "hydroid-rc.artifactbundle.zip"
        self.pack("1.2.3")
        self.pack_bundle("1.2.3")
        # The one of the repository, so that a new form of it does not go unread.
        self.text = (ROOT / "Package.swift").read_text(encoding="utf-8")

    def pack(self, *versions):
        with zipfile.ZipFile(self.xcframework, "w") as out:
            for number, version in enumerate(versions):
                self.write(out, f"{number}/CHydroidRes.framework/Info.plist", version)

    def write(self, out, name, version):
        out.writestr(f"CHydroidRes.xcframework/{name}",
                     plistlib.dumps({"CFBundleShortVersionString": version}))

    def pack_bundle(self, version):
        with zipfile.ZipFile(self.bundle, "w") as out:
            out.writestr("hydroid-rc.artifactbundle/info.json",
                         json.dumps({"artifacts": {"hydroid-res-build": {"version": version}}}))

    def manifest(self, version):
        text = re.sub(r"/v[0-9.]+/", f"/v{version}/", self.text)
        return check_release.with_checksums(self.folder, text)

    def check(self, manifest, version="1.2.3"):
        return list(check_release.problems(self.folder, manifest, version))

    def check_one(self, manifest, *texts):
        found = self.check(manifest)
        self.assertEqual(len(found), 1, found)
        for text in texts:
            self.assertIn(text, found[0])

    def test_takes_the_files_that_the_manifest_names(self):
        manifest = self.manifest("1.2.3")
        self.assertEqual(self.check(manifest), [])
        for archive in [self.xcframework, self.bundle]:
            self.assertEqual(manifest.count(check_release.checksum(archive)), 1)

    def test_refuses_the_zeros_of_no_release(self):
        manifest = re.sub(r"[0-9a-f]{64}", "0" * 64, self.manifest("1.2.3"))
        found = self.check(manifest)
        self.assertEqual(len(found), 2)
        self.assertIn("checksum of CHydroidRes", found[0])
        self.assertIn("checksum of hydroid-rc", found[1])

    def test_refuses_a_file_of_another_run(self):
        manifest = self.manifest("1.2.3")
        self.pack("1.2.3", "1.2.3")
        self.check_one(manifest, "checksum", "CHydroidRes")

    def test_refuses_the_checksum_of_the_other_file(self):
        first, second = [check_release.checksum(file) for file in [self.xcframework, self.bundle]]
        manifest = self.manifest("1.2.3")
        manifest = re.sub(f"{first}|{second}", lambda found: {first: second, second: first}[found[0]],
                          manifest)
        self.assertEqual(len(self.check(manifest)), 2)

    def test_refuses_the_url_of_another_version(self):
        self.check_one(self.manifest("1.2.2"), "does not name")

    def test_refuses_a_manifest_that_names_another_file(self):
        manifest = self.manifest("1.2.3")
        for name in ["CHydroidRes.xcframework", "hydroid-rc.artifactbundle"]:
            self.check_one(manifest.replace(f"{name}.zip", f"{name}-old.zip"), "does not name")
        self.check_one(manifest + '\nurl: "https://example.com/a.zip"', "does not name")

    def test_refuses_a_file_of_another_version(self):
        for versions in [["1.2.2"], ["1.2.3", "1.2.2"], []]:
            self.pack(*versions)
            self.check_one(self.manifest("1.2.3"), "CHydroidRes", "is of version")
        self.pack("1.2.3")
        self.pack_bundle("1.2.2")
        self.check_one(self.manifest("1.2.3"), "hydroid-rc", "is of version")

    def test_reads_the_version_of_mac_catalyst(self):
        with zipfile.ZipFile(self.xcframework, "a") as out:
            self.write(out, "mac/CHydroidRes.framework/Versions/A/Resources/Info.plist", "1.2.2")
        self.check_one(self.manifest("1.2.3"), "is of version")

    def test_refuses_a_folder_without_one(self):
        manifest = self.manifest("1.2.3")
        self.bundle.rename(self.folder / "package-apple.zip")
        self.check_one(manifest, "there is no hydroid-rc.artifactbundle.zip")


if __name__ == "__main__":
    unittest.main()
