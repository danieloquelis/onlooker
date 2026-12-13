import SwiftUI

@main
struct OnlookerApp: App {
    @State private var model = AppModel()

    init() { SystemAppearance.apply() }

    var body: some Scene {
        WindowGroup {
            RootView(model: model)
                .preferredColorScheme(.dark)
                .tint(Palette.brand)
        }
    }
}
