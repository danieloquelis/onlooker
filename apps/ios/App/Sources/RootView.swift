import SwiftUI

/// Picks the screen from where the person is: first launch, permissions,
/// or the camera, which is home from then on.
struct RootView: View {
    @Bindable var model: AppModel
    @Environment(\.scenePhase) private var scenePhase

    var body: some View {
        ZStack {
            Palette.background.ignoresSafeArea()
            content
        }
        .foregroundStyle(Palette.ink)
        .animation(.smooth, value: model.stage)
        // At launch and on every return to the app (from Settings, say):
        // what the person allowed may have changed meanwhile.
        .task(id: scenePhase) {
            if scenePhase == .active { await model.permissions.refresh() }
        }
        .onChange(of: scenePhase) { _, phase in model.scene(phase) }
    }

    @ViewBuilder private var content: some View {
        switch model.stage {
        case .welcome:
            WelcomeView { model.finishWelcome() }
        case .permissions:
            PermissionsView(permissions: model.permissions) { model.finishPermissions() }
        case .camera:
            if model.demo == .refused || (model.demo == nil && model.permissions.camera == .denied) {
                CameraRefusedView()
            } else if model.demo == nil && model.permissions.camera == .notAsked {
                PermissionsView(permissions: model.permissions) { model.finishPermissions() }
            } else if let profile = model.profile {
                if let camera = model.camera {
                    CameraScreen(model: camera, display: model.display, profile: profile, permissions: model.permissions,
                                 opens: model.demo == .library ? .library : model.demo == .settings ? .settings : nil)
                } else if let error = model.startError {
                    MessageView(glyph: .alert, title: "Can't start", message: LocalizedStringKey(error))
                } else {
                    Color.black.ignoresSafeArea().task { model.startCamera() }
                }
            } else {
                MessageView(glyph: .phone, title: "This phone isn't supported yet",
                            message: "Onlooker needs this phone's screen size and camera position to line the headset's content up, and it doesn't know them yet.")
            }
        }
    }
}

/// A full screen with one message, for states with nothing to do.
struct MessageView: View {
    let glyph: Glyph
    var tone: Tile.Tone = .brand
    let title: LocalizedStringKey
    let message: LocalizedStringKey

    var body: some View {
        VStack(spacing: 16) {
            Tile(glyph: glyph, tone: tone, size: 96)
            Text(title).font(.sectionTitle).multilineTextAlignment(.center)
            Text(message).font(.bodyText).foregroundStyle(Palette.ink2).multilineTextAlignment(.center)
        }
        .padding(Metrics.screenPadding)
    }
}
