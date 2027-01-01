#!/usr/bin/env bash
# Runs tests/swift in the simulators of an iPhone and an Apple Watch and in Mac Catalyst, with the
# CHydroidRes.xcframework.zip that xcframework.py made and tests/consumer/res compiled by a
# hydroid-rc of the same version.
#
#   scripts/package/test_swift.sh <CHydroidRes.xcframework.zip> <hydroid-rc>
set -euo pipefail
zip=$1
rc=$2
root=$(cd "$(dirname "$0")/../.." && pwd)
work=$root/build/swift

rm -rf "$work"
mkdir -p "$work"
cp -R "$root/tests/swift/." "$work"
unzip -q "$zip" -d "$work"
"$rc" compile "$root/tests/consumer/res" -o "$work/Tests/CHydroidResTests/app.hrt" com.example

# The newest simulator whose runtime and name have these in them.
simulator() {
  xcrun simctl list devices available -j | python3 -c '
import json, sys
runtimes = json.load(sys.stdin)["devices"]
found = [d["udid"] for name in sorted(runtimes) if sys.argv[1] in name for d in runtimes[name]
         if d["name"].startswith(sys.argv[2])]
print(found[-1])' "$1" "$2"
}

cd "$work"
run_tests() {
  local name=$1 destination=$2
  echo "== $name: $destination"
  xcodebuild test -scheme HydroidResSwiftTests -destination "$destination" \
    -derivedDataPath "$work/derived" -resultBundlePath "$work/$name.xcresult" | tee "$name.log"
  # A scheme with no test in it passes as well.
  grep -E 'Executed [1-9][0-9]* tests?, with 0 failures' "$name.log"
}
phone=$(simulator .iOS- iPhone)
watch=$(simulator .watchOS- 'Apple Watch')
run_tests ios "id=$phone"
run_tests watchos "id=$watch"
run_tests maccatalyst "platform=macOS,arch=$(uname -m),variant=Mac Catalyst"
