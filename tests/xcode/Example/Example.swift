import Kit
import SwiftUI

@main
struct Example: App {
  private let resources = AppResources()

  var body: some Scene {
    WindowGroup {
      Text(resources.string(R.string.hello) ?? "")
      Text(greetingOfKit() ?? "")
    }
  }
}

func greetingOfKit() -> String? { Kit.greeting() }
