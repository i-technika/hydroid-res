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
      url: "https://github.com/i-technika/hydroid-res/releases/download/v1.0.0/CHydroidRes.xcframework.zip",
      checksum: "9a58b476003dc40ee19dfe0b2b8b0b57499408eb604c3ffbb3ecd81222d12d6c")
  ])
