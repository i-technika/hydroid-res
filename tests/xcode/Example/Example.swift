import Kit
import SwiftUI

@main
struct Example: App {
  var body: some Scene {
    WindowGroup {
      Text(AppResources.shared.string(R.string.hello) ?? "")
      Text(greetingOfKit() ?? "")
    }
  }
}

func greetingOfKit() -> String? { Kit.greeting() }
