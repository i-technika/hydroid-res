# For the scripts beside it, which read this with `.`: simulator <system> <name> prints the id of
# the newest simulator whose runtime and name have these in them, as `simulator .iOS- iPhone`.
simulator() {
  xcrun simctl list devices available -j | python3 -c '
import json, sys
runtimes = json.load(sys.stdin)["devices"]
found = [d["udid"] for name in sorted(runtimes) if sys.argv[1] in name for d in runtimes[name]
         if d["name"].startswith(sys.argv[2])]
print(found[-1])' "$1" "$2"
}
