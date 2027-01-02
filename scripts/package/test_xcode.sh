#!/usr/bin/env bash
# Builds tests/xcode, an app that has nothing of hydroid-res but the Swift package, with the files
# of <folder> in place of those of the release that Package.swift names, and tests it in a simulator.
# HydroidResPlugin compiles the res/ folders of the app, of the watch app in it and of a package.
#
#   scripts/package/test_xcode.sh <folder>
#
# <folder> has what xcframework.py and artifactbundle.py made. The Xcode is that of DEVELOPER_DIR,
# and then the newest there is, which only builds, in the strictest Swift an app may have.
set -euo pipefail
files=$(cd "$1" && pwd)
root=$(cd "$(dirname "$0")/../.." && pwd)
work=$root/build/xcode
# The package and the app beside it, as Xcode gives the plugin to no project that is in the folder of
# the package, and says nothing of it.
package=$work/hydroid-res
project=$work/app

rm -rf "$work"
mkdir -p "$package" "$work/a folder"
cp -R "$root/Plugins" "$package"
cp -R "$root/tests/xcode" "$project"
cp "$files/CHydroidRes.xcframework.zip" "$files/hydroid-rc.artifactbundle.zip" "$package"
python3 - "$root/Package.swift" "$package/Package.swift" <<'PYTHON'
import re, sys
text = open(sys.argv[1], encoding="utf-8").read()
text, count = re.subn(r'url: "[^"]*/([^"/]+)",\s*checksum: "[^"]*"', r'path: "\1"', text)
assert count == 2, "Package.swift does not name two files"
open(sys.argv[2], "w", encoding="utf-8").write(text)
PYTHON

fail() {
  echo "$*" >&2
  exit 1
}

echo "== The settings of the plugin"
xcrun swiftc "$root/Plugins/HydroidResPlugin/Settings.swift" \
  "$root/tests/xcode/SettingsTest/main.swift" -o "$work/settings"
"$work/settings" "$work/a folder"

# xcode <name> <action> <option>...: its output is in <name>.log.
xcode() {
  local name=$1
  shift
  echo "== $name"
  xcodebuild "$@" -project "$project/Example.xcodeproj" -scheme Example \
    -derivedDataPath "$work/derived-$name" >"$work/$name.log" 2>&1
}
# Xcode builds for a simulator in general with every architecture, or as it is told.
any=(build -destination 'generic/platform=iOS Simulator' "ARCHS=$(uname -m)")

. "$root/scripts/package/simulator.sh"
app=Build/Products/Debug-iphonesimulator/Example.app
xcode test test -destination "id=$(simulator .iOS- iPhone)" || {
  tail -60 "$work/test.log"
  fail "The app does not build, or its tests fail"
}
# A scheme with no test in it passes as well.
grep -E 'Executed [1-9][0-9]* tests?, with 0 failures' "$work/test.log"

# The files in hydroid-res/ of a part of the app.
made() {
  (cd "$1/hydroid-res" && find . -type f | LC_ALL=C sort | tr '\n' ' ')
}
expect() {
  [ "$2" = "$3" ] || fail "$1 has $2, not $3"
}
unzip -q "$files/hydroid-rc.artifactbundle.zip" -d "$work"
# That <folder> has what is public in the framework, which its resources name, and not all of it.
check_framework() {
  local size
  "$work/hydroid-rc.artifactbundle/bin/hydroid-rc" pick "$1/app.hrt" "" \
    --framework "$1/framework.hrt" --resolve | grep -E 'string/ok .* "OK"$' ||
    fail "The watch app does not have the OK of the framework"
  size=$(wc -c <"$1/framework.hrt")
  [ "$size" -lt 2500000 ] || fail "The framework of the watch app has $size bytes"
}
check() {
  expect "The app" "$(made "$1")" \
    "./NOTICE ./app.hrt ./files/res/drawable-xhdpi-v4/icon.png ./files/res/raw/note.txt ./framework.hrt "
  expect "The watch app" "$(made "$1/Watch/ExampleWatch.app")" "./NOTICE ./app.hrt ./framework.hrt "
  check_framework "$1/Watch/ExampleWatch.app/hydroid-res"
  expect "The package" "$(made "$1/Kit_Kit.bundle")" "./app.hrt "
}
check "$work/derived-test/$app"

# In the folder of the build before, as in Xcode: what changes in res/ changes in the app.
again() {
  xcode test "${any[@]}"
}
# Once as it is, as the first build of another destination makes everything.
again || {
  tail -60 "$work/test.log"
  fail "The app does not build again"
}
rm -r "$project/res/raw"
mkdir "$project/res/values-land"
echo '<resources><string name="hello">Wide</string></resources>' >"$project/res/values-land/values.xml"
sed -i '' 's/A string of a library/A new string/' "$project/library/res/values/values.xml"
# Xcode runs the commands of its own targets in every build, and those of a package only as what they
# are made from changes.
sed -i '' 's/Hello from a package/Hello again/' "$project/Kit/Sources/Kit/res/values/values.xml"
again || {
  tail -60 "$work/test.log"
  fail "The app does not build with other resources"
}
expect "The app" "$(made "$work/derived-test/$app")" \
  "./NOTICE ./app.hrt ./files/res/drawable-xhdpi-v4/icon.png ./framework.hrt "
has() {
  grep -q "$2" "$work/derived-test/$app/$1hydroid-res/app.hrt" || fail "The app does not have: $2"
}
has "" Wide
has "" "A new string"
has Kit_Kit.bundle/ "Hello again"

# What is wrong stops the build, and the message says where.
wrong() {
  if again; then fail "The app builds with $1"; fi
  grep -F "$2" "$work/test.log" | sort -u || {
    tail -60 "$work/test.log"
    fail "Nothing says that the app has $1"
  }
}
echo '<resources><string name="bad">@string/nothing</string></resources>' >"$project/res/values/bad.xml"
wrong "a reference to nothing" "res/values/bad.xml:1: resource string/nothing not found"
rm "$project/res/values/bad.xml"
echo '{"package": "com.example.app", "frame": true}' >"$project/hydroid-res.json"
wrong "an unknown setting" 'hydroid-res.json: there is no setting "frame"'
cp "$root/tests/xcode/hydroid-res.json" "$project"

newest=$(find /Applications -maxdepth 1 -name 'Xcode_[0-9]*.app' | grep -vi beta | sort -V | tail -1)
export DEVELOPER_DIR=$newest
xcodebuild -version
cp -R "$root/tests/xcode/res/raw" "$project/res"
# The isolation is that of a new app since Xcode 26.
xcode newest "${any[@]}" SWIFT_VERSION=6.0 SWIFT_DEFAULT_ACTOR_ISOLATION=MainActor || {
  tail -60 "$work/newest.log"
  fail "The app does not build with the newest Xcode"
}
check "$work/derived-newest/$app"
