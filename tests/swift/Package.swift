// swift-tools-version:5.5
// Tests that Swift can use CHydroidRes.xcframework. scripts/package/test_swift.sh puts the
// XCFramework and app.hrt here in a copy of this folder; they are not in the repository.
import PackageDescription

let package = Package(
  name: "HydroidResSwiftTests",
  platforms: [.iOS(.v13), .macCatalyst("13.1"), .watchOS("9.0")],
  products: [.library(name: "HydroidResSwiftTests", targets: ["CHydroidRes"])],
  targets: [
    .binaryTarget(name: "CHydroidRes", path: "CHydroidRes.xcframework"),
    .testTarget(
      name: "CHydroidResTests", dependencies: ["CHydroidRes"], resources: [.copy("app.hrt")]),
  ])
