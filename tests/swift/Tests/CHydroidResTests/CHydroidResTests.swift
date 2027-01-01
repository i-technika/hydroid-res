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

  // The languages the app says it has, for the user to choose one, of the .hrt file.
  func testGivesTheLanguagesOfTheApp() throws {
    let file = try XCTUnwrap(Bundle.module.path(forResource: "app", ofType: "hrt"))
    let table = try XCTUnwrap(hydroid_res_table_create() as OpaquePointer?)
    defer { hydroid_res_table_destroy(table) }
    XCTAssertEqual(
      hydroid_res_table_add_hrt(table, file), 1, String(cString: hydroid_res_table_error(table)))
    let resources = try XCTUnwrap(hydroid_res_resources_create(table) as OpaquePointer?)
    defer { hydroid_res_resources_destroy(resources) }

    let app = try XCTUnwrap(hydroid_res_locale_config_create() as OpaquePointer?)
    defer { hydroid_res_locale_config_destroy(app) }
    let id = hydroid_res_table_find(table, "@xml/locales_config", "com.example")
    XCTAssertEqual(
      hydroid_res_locale_config_read_resource(app, resources, id), 1,
      String(cString: hydroid_res_locale_config_error(app)))
    let languages = (0..<hydroid_res_locale_config_count(app)).compactMap {
      hydroid_res_locale_config_locale(app, $0).map { String(cString: $0) }
    }
    XCTAssertEqual(languages, ["en-US", "ko"])
    let defaultLanguage = hydroid_res_locale_config_default_locale(app)
    XCTAssertEqual(defaultLanguage.map { String(cString: $0) }, "en-US")
    XCTAssertEqual(hydroid_res_resources_set_locale_config(resources, app), 1)
  }

  // The places of a tag are those of an NSString, which NSAttributedString takes.
  func testReadsTheTagsOfAString() throws {
    let file = try XCTUnwrap(Bundle.module.path(forResource: "app", ofType: "hrt"))
    let table = try XCTUnwrap(hydroid_res_table_create() as OpaquePointer?)
    defer { hydroid_res_table_destroy(table) }
    XCTAssertEqual(
      hydroid_res_table_add_hrt(table, file), 1, String(cString: hydroid_res_table_error(table)))
    let resources = try XCTUnwrap(hydroid_res_resources_create(table) as OpaquePointer?)
    defer { hydroid_res_resources_destroy(resources) }
    var value = hydroid_res_value()
    let id = hydroid_res_table_find(table, "@string/styled", "com.example")
    XCTAssertEqual(hydroid_res_resources_value(resources, id, &value, nil), 1)
    XCTAssertEqual(value.kind, HYDROID_RES_VALUE_STYLED_STRING)
    let string = NSString(
      string: String(cString: try XCTUnwrap(value.string as UnsafePointer<CChar>?)))

    XCTAssertEqual(hydroid_res_value_span_count(&value), 2)
    var tags: [String] = []
    var texts: [String] = []
    for index in 0..<hydroid_res_value_span_count(&value) {
      var span = hydroid_res_span()
      XCTAssertEqual(hydroid_res_value_span(&value, index, &span), 1)
      tags.append(String(cString: try XCTUnwrap(span.tag as UnsafePointer<CChar>?)))
      let range = NSRange(
        location: Int(span.utf16_start), length: Int(span.utf16_end - span.utf16_start))
      texts.append(string.substring(with: range))
    }
    XCTAssertEqual(tags, ["b", "a;href=https://example.com/"])
    XCTAssertEqual(texts, ["굵게 😀", "link"])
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
    for (type, shape, expected) in [
      // An Apple Watch, whose screen is a rectangle with round corners, and a phone.
      (watch, notRound, "watch"), (normal, notRound, "phone"),
      // A watch whose screen is a circle: both folders are for it, and round counts before watch.
      (watch, round, "round"),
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

  // A file in memory, whose bytes the library uses where they are for as long as it retains this.
  private final class Given {
    let bytes: NSData
    private let released: () -> Void

    init(_ bytes: NSData, released: @escaping () -> Void) {
      self.bytes = bytes
      self.released = released
    }
    deinit { released() }
  }

  private func add(_ table: OpaquePointer, _ given: Given) -> Int32 {
    return hydroid_res_table_add_hrt_data(
      table, given.bytes.bytes, given.bytes.length, 0,
      { context in Unmanaged<Given>.fromOpaque(context!).release() },
      Unmanaged.passRetained(given).toOpaque())
  }

  func testReadsBytesUntilItReleasesThem() throws {
    let file = try XCTUnwrap(Bundle.module.path(forResource: "app", ofType: "hrt"))
    let bytes = try NSData(contentsOfFile: file, options: [])
    let table = try XCTUnwrap(hydroid_res_table_create() as OpaquePointer?)
    var released = 0
    XCTAssertEqual(
      add(table, Given(bytes) { released += 1 }), 1,
      String(cString: hydroid_res_table_error(table)))
    XCTAssertEqual(released, 0)
    // The package is there already, so these are released at once.
    var releasedAgain = 0
    XCTAssertEqual(add(table, Given(bytes) { releasedAgain += 1 }), 0)
    XCTAssertEqual(releasedAgain, 1)

    let resources = try XCTUnwrap(hydroid_res_resources_create(table) as OpaquePointer?)
    let hello = hydroid_res_table_find(table, "@string/hello", "com.example")
    XCTAssertEqual(try text(resources, hello), "Hello")
    hydroid_res_resources_destroy(resources)
    XCTAssertEqual(released, 0)
    hydroid_res_table_destroy(table)
    XCTAssertEqual(released, 1)
  }

  private func text(_ resources: OpaquePointer, _ id: UInt32) throws -> String {
    var value = hydroid_res_value()
    XCTAssertEqual(hydroid_res_resources_value(resources, id, &value, nil), 1)
    XCTAssertEqual(value.kind, HYDROID_RES_VALUE_STRING)
    return String(cString: try XCTUnwrap(value.string as UnsafePointer<CChar>?))
  }
}
