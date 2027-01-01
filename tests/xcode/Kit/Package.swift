// swift-tools-version:5.7
// A package whose target has a res/ folder of its own. From 5.7 on, what the plugin makes is among
// the resources of the target.
import PackageDescription

let package = Package(
  name: "Kit",
  platforms: [.iOS(.v13), .macCatalyst("13.1"), .watchOS("9.0")],
  products: [.library(name: "Kit", targets: ["Kit"])],
  dependencies: [.package(path: "../../hydroid-res")],
  targets: [
    .target(
      name: "Kit",
      dependencies: [.product(name: "CHydroidRes", package: "hydroid-res")],
      exclude: ["hydroid-res.json", "res"],
      plugins: [.plugin(name: "HydroidResPlugin", package: "hydroid-res")])
  ])
