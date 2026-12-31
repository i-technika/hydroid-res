import CHydroidRes
import XCTest

// The C API as Swift sees it, through the module map of the XCFramework.
final class CHydroidResTests: XCTestCase {
  func testTheLibraryIsOfTheVersionOfItsHeader() {
    XCTAssertEqual(String(cString: hydroid_res_version()), HYDROID_RES_VERSION)
  }

  func testReadsAStringInTwoLanguages() throws {
    let file = try XCTUnwrap(Bundle.module.path(forResource: "app", ofType: "hrt"))
    let table = try XCTUnwrap(hydroid_res_table_create() as OpaquePointer?)
    defer { hydroid_res_table_destroy(table) }
    XCTAssertEqual(
      hydroid_res_table_add_hrt(table, file), 1, String(cString: hydroid_res_table_error(table)))
    let hello = hydroid_res_table_find(table, "@string/hello", "com.example")
    XCTAssertNotEqual(hello, 0)

    let resources = try XCTUnwrap(hydroid_res_resources_create(table) as OpaquePointer?)
    defer { hydroid_res_resources_destroy(resources) }
    XCTAssertEqual(try text(resources, hello), "Hello")

    var device = hydroid_res_config()
    let set = "ko-KR".withCString { tag -> Int32 in
      let locales: [UnsafePointer<CChar>] = [tag]
      return hydroid_res_resources_set_configuration(resources, &device, locales, locales.count)
    }
    XCTAssertEqual(set, 1)
    XCTAssertEqual(try text(resources, hello), "안녕하세요")
  }

  func testPicksTheValuesOfAWatch() throws {
    let file = try XCTUnwrap(Bundle.module.path(forResource: "app", ofType: "hrt"))
    let table = try XCTUnwrap(hydroid_res_table_create() as OpaquePointer?)
    defer { hydroid_res_table_destroy(table) }
    XCTAssertEqual(
      hydroid_res_table_add_hrt(table, file), 1, String(cString: hydroid_res_table_error(table)))
    let name = hydroid_res_table_find(table, "@string/device", "com.example")
    let resources = try XCTUnwrap(hydroid_res_resources_create(table) as OpaquePointer?)
    defer { hydroid_res_resources_destroy(resources) }

    // The numbers of ACONFIGURATION_UI_MODE_TYPE_ and ACONFIGURATION_SCREENROUND_.
    let (normal, watch): (UInt8, UInt8) = (1, 6)
    let (notRound, round): (UInt8, UInt8) = (1, 2)
    // Both folders are for a round watch, and round counts before watch.
    for (type, shape, expected) in [
      (normal, notRound, "phone"), (watch, notRound, "watch"), (watch, round, "round"),
    ] {
      var device = hydroid_res_config()
      device.ui_mode_type = type
      device.screen_round = shape
      XCTAssertEqual(hydroid_res_resources_set_configuration(resources, &device, nil, 0), 1)
      XCTAssertEqual(try text(resources, name), expected)
    }
  }

  func testTellsWhyAFileDoesNotLoad() throws {
    let table = try XCTUnwrap(hydroid_res_table_create() as OpaquePointer?)
    defer { hydroid_res_table_destroy(table) }
    XCTAssertEqual(hydroid_res_table_add_hrt(table, "/no/such/file.hrt"), 0)
    XCTAssertFalse(String(cString: hydroid_res_table_error(table)).isEmpty)
  }

  private func text(_ resources: OpaquePointer, _ id: UInt32) throws -> String {
    var value = hydroid_res_value()
    XCTAssertEqual(hydroid_res_resources_value(resources, id, &value, nil), 1)
    XCTAssertEqual(value.kind, HYDROID_RES_VALUE_STRING)
    return String(cString: try XCTUnwrap(value.string as UnsafePointer<CChar>?))
  }
}
