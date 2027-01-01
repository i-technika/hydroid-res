import UIKit
import XCTest

@testable import Example

/// Runs in the app, in a simulator, and reads what HydroidResPlugin put into it as it was built.
@MainActor
final class ExampleTests: XCTestCase {
  private let resources = AppResources.shared

  func testReadsAStringOfTheApp() {
    XCTAssertEqual(resources.string(R.string.hello), "Hello")
  }

  func testReadsAStringOfALibrary() {
    XCTAssertEqual(resources.string(R.string.library), "A string of a library")
  }

  // Which are references to those of the framework, so framework.hrt is in the app, and is the one
  // that app.hrt was compiled with.
  func testReadsTheValuesOfTheFramework() {
    XCTAssertEqual(resources.string(R.string.ok), "OK")
    XCTAssertEqual(resources.color(R.color.background), 0xffff_ffff)
  }

  func testFindsTheFiles() throws {
    let icon = try XCTUnwrap(resources.file(R.drawable.icon))
    XCTAssertTrue(icon.path.hasSuffix("/hydroid-res/files/res/drawable-xhdpi-v4/icon.png"), icon.path)
    XCTAssertNotNil(UIImage(contentsOfFile: icon.path))
    let note = try XCTUnwrap(resources.file(R.raw.note))
    XCTAssertEqual(try String(contentsOf: note, encoding: .utf8), "A raw file, as it is.\n")
  }

  func testReadsAStringOfAPackage() {
    XCTAssertEqual(greetingOfKit(), "Hello from a package")
  }
}
