// Tests Settings.swift of HydroidResPlugin, which scripts/package/test_xcode.sh compiles it with: a
// package can have no test of a plugin. It is given an empty folder, whose path has a space in it.
import Foundation

let folder = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
var failures = 0

func check(_ right: Bool, _ what: String) {
  if !right {
    print("failed: \(what)")
    failures += 1
  }
}

func write(_ text: String, to name: String = "hydroid-res.json") throws {
  try text.write(to: folder.appendingPathComponent(name), atomically: true, encoding: .utf8)
}

/// That `text` is refused with a message that names the file and has `part` in it.
func refuses(_ text: String, _ part: String) throws {
  try write(text)
  do {
    _ = try Settings(of: "App", in: folder)
    check(false, "\(text) is taken")
  } catch {
    let message = "\(error)"
    print(message)
    check(message.hasPrefix(folder.path + "/hydroid-res.json: "), "no file in: \(message)")
    check(message.contains(part), "no \(part) in: \(message)")
    check(message == error.localizedDescription, "another text: \(error.localizedDescription)")
  }
}

do {
  _ = try Settings(of: "App", in: folder)
  check(false, "a folder without settings is taken")
} catch {
  check("\(error)".contains("there is no hydroid-res.json in \(folder.path)"), "\(error)")
}

for name in ["res", "other res", "library"] {
  try FileManager.default.createDirectory(
    at: folder.appendingPathComponent(name), withIntermediateDirectories: false)
}

try write(#"{"package": "com.example"}"#)
var settings = try Settings(of: "App", in: folder)
check(settings.package == "com.example", "the package")
check(settings.res.path == folder.path + "/res", "the res/ that there is without one named")
check(settings.framework == .none, "no framework, unless asked for")
check(settings.arguments.isEmpty && settings.sources == [settings.res], "nothing else")

try write(
  """
  {"package": "com.example.app", "res": "other res", "framework": true,
   "arguments": ["-I", "res", "--min-sdk", "24", "--library", "./other res/../library"]}
  """, to: "hydroid-res-App.json")
settings = try Settings(of: "App", in: folder)
check(settings.package == "com.example.app", "those of the target before those of all")
check(settings.framework == .all, "the framework")
check(settings.res.path == folder.path + "/other res", "res")
check(
  settings.arguments == [
    "-I", folder.path + "/res", "--min-sdk", "24", "--library", folder.path + "/library",
  ], "the paths from the folder of the file: \(settings.arguments)")
check(
  settings.sources.map(\.lastPathComponent) == ["other res", "res", "library"], "all sources")
check(try Settings(of: "Other", in: folder).package == "com.example", "another target")
try FileManager.default.removeItem(at: folder.appendingPathComponent("hydroid-res-App.json"))

try write(#"{"package": "com.example", "framework": "public"}"#)
check(try Settings(of: "App", in: folder).framework == .public, "what is public in the framework")
try write(#"{"package": "com.example", "framework": false}"#)
check(try Settings(of: "App", in: folder).framework == .none, "no framework, where that is said")

try refuses("{\"package\": \"com.example\",", "it is not JSON")
try refuses("", "it is not JSON")
try refuses("[]", "found an array")
try refuses("{}", "it has no \"package\"")
try refuses(#"{"package": ""}"#, "no name of a package")
try refuses(#"{"package": "--files"}"#, "no name of a package")
try refuses(#"{"package": 1}"#, "\"package\": ")
try refuses(#"{"package": null}"#, "\"package\": ")
try refuses(#"{"package": "a.b", "framework": "yes"}"#, "\"framework\" is \"yes\"")
try refuses(#"{"package": "a.b", "framework": "Public"}"#, "\"framework\" is \"Public\"")
try refuses(#"{"package": "a.b", "framework": 1}"#, "\"framework\": ")
try refuses(#"{"package": "a.b", "arguments": "--min-sdk 24"}"#, "\"arguments\": ")
try refuses(#"{"package": "a.b", "frameworks": true}"#, "there is no setting \"frameworks\"")
try refuses(#"{"package": "a.b", "res": "none"}"#, "there is no \(folder.path)/none")
try refuses(#"{"package": "a.b", "res": ""}"#, "\"res\" is \"\"")
try refuses(#"{"package": "a.b", "arguments": ["-I", "none"]}"#, "there is no \(folder.path)/none")
try refuses(#"{"package": "a.b", "arguments": ["-I"]}"#, "no path after -I")
for option in ["-o", "--files", "--framework", "--r-swift", "--r-cpp", "--r-csharp"] {
  try refuses(#"{"package": "a.b", "arguments": ["\#(option)", "x"]}"#, "has \(option), which")
}

print(failures == 0 ? "The settings are read as they are to be" : "\(failures) failures")
exit(failures == 0 ? 0 : 1)
