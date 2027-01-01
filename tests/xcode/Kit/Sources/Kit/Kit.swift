import CHydroidRes
import Foundation

/// The string of the package, from the table in its own bundle.
public func greeting() -> String? {
  guard let folder = Bundle.module.url(forResource: "hydroid-res", withExtension: nil),
    let table = hydroid_res_table_create()
  else { return nil }
  defer { hydroid_res_table_destroy(table) }
  guard hydroid_res_table_add_hrt(table, folder.appendingPathComponent("app.hrt").path) == 1,
    let resources = hydroid_res_resources_create(table)
  else { return nil }
  defer { hydroid_res_resources_destroy(resources) }
  var value = hydroid_res_value()
  hydroid_res_resources_value(resources, R.string.hello, &value, nil)
  return value.string.map { String(cString: $0) }
}
