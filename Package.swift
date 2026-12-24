// swift-tools-version:5.5
// CHydroidRes, the C API of hydroid-res (include/hydroid_res.h) for iOS, as the XCFramework of the
// release of the same version. README.md, "Making a release", says how the checksum gets here.
import PackageDescription

let package = Package(
  name: "hydroid-res",
  platforms: [.iOS(.v13)],
  products: [.library(name: "CHydroidRes", targets: ["CHydroidRes"])],
  targets: [
    .binaryTarget(
      name: "CHydroidRes",
      url: "https://github.com/i-technika/hydroid-res/releases/download/v1.1.0/CHydroidRes.xcframework.zip",
      checksum: "0000000000000000000000000000000000000000000000000000000000000000")
  ])
