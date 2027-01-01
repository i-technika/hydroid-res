#!/usr/bin/env bash
# Builds tests/xcode/Kit, a Swift package with a res/ folder, with the hydroid-res that is released
# as <version>. Xcode downloads it by its tag, and the files by the URLs and checksums of its
# Package.swift, as it does for an app.
#
#   scripts/package/test_release.sh <version> [<repository>]
set -euo pipefail
version=$1
repository=${2:-https://github.com/i-technika/hydroid-res}
root=$(cd "$(dirname "$0")/../.." && pwd)
# Not build/release, which the preset `release` builds in.
work=$root/build/release-check

rm -rf "$work"
mkdir -p "$work"
cp -R "$root/tests/xcode/Kit" "$work"
python3 - "$work/Kit/Package.swift" "$repository" "$version" <<'PYTHON'
import sys
file, repository, version = sys.argv[1:]
text = open(file, encoding="utf-8").read()
here = 'path: "../../hydroid-res"'
assert text.count(here) == 1, "Kit does not name hydroid-res by a path"
text = text.replace(here, f'url: "{repository}", exact: "{version}"')
open(file, "w", encoding="utf-8").write(text)
PYTHON

cd "$work/Kit"
# With a folder of its own for what is downloaded, so that nothing is from a build before.
xcodebuild build -scheme Kit -destination 'generic/platform=iOS Simulator' \
  -derivedDataPath "$work/derived" -packageCachePath "$work/cache" -skipPackagePluginValidation
made=$work/derived/Build/Products/Debug-iphonesimulator/Kit_Kit.bundle/hydroid-res/app.hrt
[ -s "$made" ] || {
  echo "The plugin did not make $made" >&2
  exit 1
}
echo "Kit builds with hydroid-res $version"
