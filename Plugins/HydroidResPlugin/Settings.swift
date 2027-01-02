import Foundation

/// What a hydroid-res.json says: README.md, "In Xcode", tells an app's developer of it.
///
/// This is all there is of its name, its keys and where it is looked for. It knows nothing of
/// PackagePlugin, so that tests/xcode/SettingsTest can test it.
struct Settings {
  static let name = "hydroid-res"
  static let keys = ["package", "res", "framework", "arguments"]

  /// The options of hydroid-rc compile that are for the plugin to give, and what there is instead.
  static let ofPlugin = [
    "-o": "the .hrt file is hydroid-res/app.hrt in the app",
    "--files": "the files are in hydroid-res/files in the app",
    "--framework": "\"framework\" gives the framework of this package",
    "--r-swift": "the constants are compiled into the target",
    "--r-cpp": "the plugin makes those of Swift alone",
    "--r-csharp": "the plugin makes those of Swift alone",
  ]
  /// Those that a path follows.
  static let withPath = ["-I", "--library"]

  /// What an app has of the framework.
  enum Framework {
    case none
    case all
    /// What is public, and what that leads to.
    case `public`
  }

  let file: URL
  let package: String
  let res: URL
  let framework: Framework
  /// Of hydroid-rc compile, with the paths in them absolute.
  let arguments: [String]
  /// The folders and files that the .hrt file is made from.
  let sources: [URL]

  /// Those of `target`, in `folder`: hydroid-res-<target>.json, or else hydroid-res.json.
  init(of target: String, in folder: URL) throws {
    let names = ["\(Self.name)-\(target).json", "\(Self.name).json"]
    let files = names.map { folder.appendingPathComponent($0) }
    guard let file = files.first(where: { FileManager.default.fileExists(atPath: $0.path) }) else {
      throw Problem("there is no \(names[1]) in \(folder.path), nor \(names[0])")
    }
    do {
      try self.init(file, in: folder)
    } catch let problem as Problem {
      throw Problem("\(file.path): \(problem)")
    } catch let error as DecodingError {
      throw Problem("\(file.path): \(Self.text(of: error))")
    } catch {
      throw Problem("\(file.path): \(error.localizedDescription)")
    }
  }

  private init(_ file: URL, in folder: URL) throws {
    let content = try JSONDecoder().decode(Content.self, from: Data(contentsOf: file))
    guard !content.package.isEmpty, !content.package.hasPrefix("-") else {
      throw Problem("\"package\" is \"\(content.package)\", which is no name of a package")
    }

    func source(_ path: String, _ key: String) throws -> URL {
      let url = URL(fileURLWithPath: path, relativeTo: folder).standardizedFileURL
      guard !path.isEmpty, FileManager.default.fileExists(atPath: url.path) else {
        throw Problem("\(key) is \"\(path)\", and there is no \(url.path)")
      }
      return url
    }
    let res = try source(content.res, "\"res\"")
    var arguments: [String] = []
    var sources = [res]
    var rest = content.arguments[...]
    while let argument = rest.popFirst() {
      if let instead = Self.ofPlugin[argument] {
        throw Problem("\"arguments\" has \(argument), which the plugin gives: \(instead)")
      }
      arguments.append(argument)
      if Self.withPath.contains(argument) {
        guard let path = rest.popFirst() else {
          throw Problem("\"arguments\" has no path after \(argument)")
        }
        let given = try source(path, "\(argument) of \"arguments\"")
        arguments.append(given.path)
        sources.append(given)
      }
    }

    self.file = file
    self.package = content.package
    self.res = res
    self.framework = content.framework
    self.arguments = arguments
    self.sources = sources
  }

  /// What is wrong, in one line, as an error of the build.
  struct Problem: LocalizedError, CustomStringConvertible {
    let description: String
    var errorDescription: String? { description }
    init(_ description: String) { self.description = description }
  }

  private static func text(of error: DecodingError) -> String {
    switch error {
    case .dataCorrupted(let context):
      let why = (context.underlyingError as NSError?)?.userInfo[NSDebugDescriptionErrorKey]
      return "it is not JSON: \(why ?? context.debugDescription)"
    case .typeMismatch(_, let context), .valueNotFound(_, let context),
      .keyNotFound(_, let context):
      let key = context.codingPath.first.map { "\"\($0.stringValue)\": " } ?? ""
      return key + context.debugDescription
    @unknown default:
      return error.localizedDescription
    }
  }
}

private struct Content: Decodable {
  let package: String
  let res: String
  let framework: Settings.Framework
  let arguments: [String]

  struct Key: CodingKey {
    let stringValue: String
    var intValue: Int? { nil }
    init(stringValue: String) { self.stringValue = stringValue }
    init?(intValue: Int) { nil }
  }

  init(from decoder: Decoder) throws {
    let values = try decoder.container(keyedBy: Key.self)
    let names = values.allKeys.map(\.stringValue)
    let known = Settings.keys.joined(separator: ", ")
    if let unknown = names.filter({ !Settings.keys.contains($0) }).min() {
      throw Settings.Problem("there is no setting \"\(unknown)\", only \(known)")
    }
    guard names.contains("package") else {
      throw Settings.Problem("it has no \"package\", the name of the package, as com.example.app")
    }
    func value<T: Decodable>(_ key: String, or other: T) throws -> T {
      let key = Key(stringValue: key)
      return values.contains(key) ? try values.decode(T.self, forKey: key) : other
    }
    package = try value("package", or: "")
    res = try value("res", or: "res")
    if let name = try? values.decode(String.self, forKey: Key(stringValue: "framework")) {
      guard name == "public" else {
        throw Settings.Problem("\"framework\" is \"\(name)\", and not true, false or \"public\"")
      }
      framework = .public
    } else {
      framework = try value("framework", or: false) ? .all : .none
    }
    arguments = try value("arguments", or: [])
  }
}
