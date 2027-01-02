import CHydroidRes
import SwiftUI

@main
struct ExampleWatch: App {
  private static func hello() -> String {
    let folder = Bundle.main.url(forResource: "hydroid-res", withExtension: nil)!
    let table = hydroid_res_table_create()!
    defer { hydroid_res_table_destroy(table) }
    for name in ["framework.hrt", "app.hrt"] {
      guard hydroid_res_table_add_hrt(table, folder.appendingPathComponent(name).path) == 1 else {
        fatalError(String(cString: hydroid_res_table_error(table)))
      }
    }
    let resources = hydroid_res_resources_create(table)!
    defer { hydroid_res_resources_destroy(resources) }
    var device = hydroid_res_config()
    device.ui_mode_type = 6  // watch
    hydroid_res_resources_set_configuration(resources, &device, nil, 0)
    var value = hydroid_res_value()
    hydroid_res_resources_value(resources, watch.R.string.hello, &value, nil)
    return value.string.map { String(cString: $0) } ?? ""
  }

  var body: some Scene {
    WindowGroup { Text(Self.hello()) }
  }
}
