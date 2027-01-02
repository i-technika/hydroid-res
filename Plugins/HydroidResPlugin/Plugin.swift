import Foundation
import PackagePlugin

/// Compiles the res/ folder of a target as it is built, by scripts/xcode/hydroid-res-build, into
/// the folder hydroid-res among its resources, and into the constants of R.swift.
@main
struct HydroidResPlugin: BuildToolPlugin {
  /// For a target of a package, whose settings are in the folder of the target.
  func createBuildCommands(context: PluginContext, target: Target) throws -> [Command] {
    let settings = try Settings(of: target.name, in: url(target.directory))
    let tool = try context.tool(named: "hydroid-res-build").path
    return [command(settings, for: target.name, by: tool, in: context.pluginWorkDirectory)]
  }

  private func command(_ settings: Settings, for target: String, by tool: Path, in work: Path)
    -> Command
  {
    let folder = work.appending(Settings.name)
    let constants = work.appending("R.swift")
    // What it runs is beside it. They change with the version of the package, if not in their path.
    let tools = tool.removingLastComponent()
    let parts = ["hydroid-res-build", "hydroid-rc", "framework.hrt"].map { tools.appending($0) }
    // Not one expression, which Swift takes too long to find the types of.
    var arguments: [String] = [folder.string]
    switch settings.framework {
    case .none: break
    case .all: arguments.append("--with-framework")
    case .public: arguments.append("--with-public-framework")
    }
    arguments += [settings.res.path, "--r-swift", constants.string]
    arguments += settings.arguments
    arguments.append(settings.package)
    return .buildCommand(
      displayName: "Compile the resources of \(target)",
      executable: tool,
      arguments: arguments,
      inputFiles: [Path(settings.file.path)] + parts + settings.sources.flatMap(files),
      outputFiles: [folder, constants])
  }

  /// `source` and all in it, folders too, which change as a file comes or goes.
  private func files(in source: URL) -> [Path] {
    let all = FileManager.default.enumerator(
      at: source.resolvingSymlinksInPath(), includingPropertiesForKeys: nil,
      options: .skipsHiddenFiles)
    let paths = (all?.allObjects as? [URL] ?? []).map(\.path).sorted()
    return ([source.path] + paths).map { Path($0) }
  }

  private func url(_ path: Path) -> URL { URL(fileURLWithPath: path.string, isDirectory: true) }
}

#if canImport(XcodeProjectPlugin)
  import XcodeProjectPlugin

  extension HydroidResPlugin: XcodeBuildToolPlugin {
    /// For a target of an Xcode project, whose settings are beside the project.
    func createBuildCommands(context: XcodePluginContext, target: XcodeTarget) throws -> [Command] {
      let settings = try Settings(of: target.displayName, in: url(context.xcodeProject.directory))
      let tool = try context.tool(named: "hydroid-res-build").path
      let work = context.pluginWorkDirectory
      // Xcode makes a shell script of the command, and the shell reads these where they are.
      let given = [work.string, tool.string, settings.res.path, settings.package]
      for text in given + settings.arguments where text.contains(where: { "$`\"\\".contains($0) }) {
        throw Settings.Problem(
          "\(settings.file.path): Xcode cannot give hydroid-rc $, `, \" or \\, as in \(text)")
      }
      return [command(settings, for: target.displayName, by: tool, in: work)]
    }
  }
#endif
