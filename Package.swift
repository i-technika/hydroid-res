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
      checksum: "c54e00f7be5a77fe70b75762f2dea207180a31915e41fc2a27bf9c9b73396d73"),
    .plugin(name: "HydroidResPlugin", capability: .buildTool(), dependencies: ["hydroid-rc"]),
    .binaryTarget(
      name: "hydroid-rc",
      url: "https://github.com/i-technika/hydroid-res/releases/download/v1.3.0/hydroid-rc.artifactbundle.zip",
      checksum: "2f676142f383c03850e59cc9c90dbfeec4e24adfe622f6d22156081112565d51"),
  ])
