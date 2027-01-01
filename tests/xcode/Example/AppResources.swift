import CHydroidRes
import Foundation

/// The resources that HydroidResPlugin put into the app, for its main thread. There is one of this
/// for as long as the app runs, so nothing destroys the two that it makes.
@MainActor
final class AppResources {
  static let shared = AppResources()

  private let folder = Bundle.main.url(forResource: "hydroid-res", withExtension: nil)!
  private let table = hydroid_res_table_create()!
  private let resources: OpaquePointer

  private init() {
    // The framework first, as the resources of the app name its.
    for name in ["framework.hrt", "app.hrt"] {
      let file = folder.appendingPathComponent(name).path
      guard hydroid_res_table_add_hrt(table, file) == 1 else {
        fatalError(String(cString: hydroid_res_table_error(table)))
      }
    }
    resources = hydroid_res_resources_create(table)!
  }

  func string(_ id: UInt32) -> String? {
    value(id).string.map { String(cString: $0) }
  }

  /// 0xAARRGGBB.
  func color(_ id: UInt32) -> UInt32 {
    value(id).data
  }

  /// An image, a font or a raw file, whose value is its path, as res/raw/note.txt.
  func file(_ id: UInt32) -> URL? {
    string(id).map { folder.appendingPathComponent("files/" + $0) }
  }

  private func value(_ id: UInt32) -> hydroid_res_value {
    var value = hydroid_res_value()
    hydroid_res_resources_resolved_value(resources, id, 0, &value, nil, nil)
    return value
  }
}
