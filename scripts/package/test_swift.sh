#!/usr/bin/env bash
# Runs tests/swift in an iPhone simulator, with the CHydroidRes.xcframework.zip that xcframework.py
# made and tests/consumer/res compiled by a hydroid-rc of the same version.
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

device=$(xcrun simctl list devices available -j | python3 -c '
import json, sys
runtimes = json.load(sys.stdin)["devices"]
phones = [d["udid"] for name in sorted(runtimes) if "iOS" in name for d in runtimes[name]
          if d["name"].startswith("iPhone")]
print(phones[-1])')

cd "$work"
xcodebuild test -scheme HydroidResSwiftTests -destination "id=$device" \
  -derivedDataPath "$work/derived" -resultBundlePath "$work/result.xcresult" | tee test.log
# A scheme with no test in it passes as well.
grep -E 'Executed [1-9][0-9]* tests?, with 0 failures' test.log
