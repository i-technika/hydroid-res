// swift-tools-version:5.6
// hydroid-res for iOS, watchOS and Mac Catalyst, of two files of the release of the same version:
// CHydroidRes, the C API (include/hydroid_res.h), and HydroidResPlugin, which compiles the res/
// folder of a target as Xcode builds it. README.md, "Making a release", says how the checksums get here.
import PackageDescription

let package = Package(
  name: "hydroid-res",
  // As SLICES of scripts/package/xcframework.py has them. watchOS is a string as .v9 needs newer tools
  // than those above.
  platforms: [.iOS(.v13), .macCatalyst("13.1"), .watchOS("9.0")],
  products: [
    .library(name: "CHydroidRes", targets: ["CHydroidRes"]),
    .plugin(name: "HydroidResPlugin", targets: ["HydroidResPlugin"]),
  ],
  targets: [
    .binaryTarget(
      name: "CHydroidRes",
      url: "https://github.com/i-technika/hydroid-res/releases/download/v1.3.0/CHydroidRes.xcframework.zip",
      checksum: "af7e47233826c51d4f82989cc39e8b9443af97dbad8083c491cc797c90ab6cf6"),
    .plugin(name: "HydroidResPlugin", capability: .buildTool(), dependencies: ["hydroid-rc"]),
    .binaryTarget(
      name: "hydroid-rc",
      url: "https://github.com/i-technika/hydroid-res/releases/download/v1.3.0/hydroid-rc.artifactbundle.zip",
      checksum: "eff4a9757e8c19679f84e2064a25e495c7a0a2f3454a04e7df7a76cf5794a14c"),
  ])
