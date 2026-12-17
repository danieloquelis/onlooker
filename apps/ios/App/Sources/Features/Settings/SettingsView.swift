import OnlookerCore
import OnlookerKit
import SwiftUI

/// The headset, recording quality and sound, the picture, what was allowed, and about.
struct SettingsView: View {
    let status: LiveStatus
    let permissions: Permissions
    let pairAgain: () -> Void

    @AppStorage(PreferenceKey.quality) private var quality = RecordingQuality.standard
    @AppStorage(PreferenceKey.sound) private var sound = SoundSources.both
    @AppStorage(PreferenceKey.headsetHands) private var hands = HeadsetHands.hidden
    @AppStorage(PreferenceKey.realInFront) private var realInFront = RealInFront.never
    @AppStorage(PreferenceKey.depthMargin) private var depthMargin = DepthMargin.core
    /// What "People in front" and its margin were when this screen was
    /// first shown, which is what the camera started with: they are read
    /// when it starts (AppModel) and only this screen changes them.
    private static let inFrontAtStart = (UserDefaults.standard.string(forKey: PreferenceKey.realInFront)
        .flatMap(RealInFront.init) ?? .never).available(with: cameraExtras)
    /// What this phone's camera can give: "By depth" needs a depth sensor.
    private static let cameraExtras = ARCameraSource.supportedExtras
    private static let marginAtStart = DepthMargin(rawValue: UserDefaults.standard.integer(forKey: PreferenceKey.depthMargin)) ?? .core
    @Environment(\.dismiss) private var dismiss
    @Environment(\.openURL) private var openURL

    /// The choice as this phone makes it (AppModel reads it the same way).
    private var inFrontOnThisPhone: Binding<RealInFront> {
        Binding(get: { realInFront.available(with: Self.cameraExtras) }, set: { realInFront = $0 })
    }

    var body: some View {
        NavigationStack {
            List {
                Section("Headset") {
                    Row(glyph: .headset, title: "Headset") {
                        Text(headsetState).foregroundStyle(Palette.ink2)
                    }
                    Button("Pair again", action: pairAgain)
                }
                Section {
                    Picker(selection: $quality) {
                        ForEach(RecordingQuality.allCases) { Text($0.title).tag($0) }
                    } label: {
                        Row(glyph: .video, title: "Quality") { EmptyView() }
                    }
                    Picker(selection: $sound) {
                        ForEach(SoundSources.allCases, id: \.self) { Text($0.title).tag($0) }
                    } label: {
                        Row(glyph: .sound, title: "Sound") { EmptyView() }
                    }
                } header: {
                    Text("Recording")
                } footer: {
                    // Only what is wrong; the rows say the rest.
                    if sound.phone, permissions.microphone == .denied {
                        Text("The microphone is off for Onlooker, so videos have no sound from this phone.")
                    }
                }
                Section {
                    Picker(selection: $hands) {
                        ForEach(HeadsetHands.allCases) { Text($0.title).tag($0) }
                    } label: {
                        Row(glyph: .sliders, title: "Headset's hands") { EmptyView() }
                    }
                    Picker(selection: inFrontOnThisPhone) {
                        ForEach(RealInFront.available(with: Self.cameraExtras)) { Text($0.title).tag($0) }
                    } label: {
                        Row(glyph: .sliders, title: "People in front") { EmptyView() }
                    }
                    if inFrontOnThisPhone.wrappedValue == .depth {
                        Picker(selection: $depthMargin) {
                            ForEach(DepthMargin.allCases) { Text($0.title).tag($0) }
                        } label: {
                            Row(glyph: .sliders, title: "Nearer by more than") { EmptyView() }
                        }
                    }
                } header: {
                    Text("Picture")
                } footer: {
                    // "People in front" is read when the camera starts
                    // (AppModel): said only once it has been changed.
                    if inFrontOnThisPhone.wrappedValue != Self.inFrontAtStart || depthMargin != Self.marginAtStart {
                        Text("People in front changes when Onlooker is next opened.")
                    }
                }
                Section {
                    Row(glyph: .camera, title: "Camera") { stateText(permissions.camera) }
                    Row(glyph: .network, title: "Local network") { stateText(permissions.localNetwork) }
                    Row(glyph: .microphone, title: "Microphone") { stateText(permissions.microphone) }
                    Row(glyph: .photos, title: "Photos") { stateText(permissions.photos) }
                    Button("Change in Settings") {
                        if let url = URL(string: UIApplication.openSettingsURLString) { openURL(url) }
                    }
                } header: {
                    Text("Allowed")
                }
                Section {
                    LabeledContent("Version", value: Device.appVersion)
                    LabeledContent("Core", value: Core.version)
                    LabeledContent("Phone", value: Device.profile?.name ?? Device.modelIdentifier)
                } header: {
                    Text("About")
                } footer: {
                    Text("Onlooker is open source, under the MIT licence. The Outfit typeface is under the SIL Open Font License.")
                }
            }
            .font(.outfit(17, relativeTo: .body))
            .scrollContentBackground(.hidden)
            .background(Palette.background)
            .navigationTitle("Settings")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) { DoneButton { dismiss() } }
            }
        }
    }

    private var headsetState: LocalizedStringKey {
        switch status.link {
        case .noNetwork: "No Wi-Fi"
        case .waiting: "Not paired"
        case .connected: "Paired, waiting for pictures"
        case .receiving: "Paired"
        }
    }

    private func stateText(_ state: Permissions.State) -> some View {
        switch state {
        case .allowed: Text("Allowed").foregroundStyle(Palette.live)
        case .denied: Text("Off").foregroundStyle(Palette.warning)
        case .notAsked: Text("Not asked").foregroundStyle(Palette.ink2)
        }
    }
}

private struct Row<Trailing: View>: View {
    let glyph: Glyph
    let title: LocalizedStringKey
    @ViewBuilder let trailing: Trailing

    var body: some View {
        HStack(spacing: 12) {
            Tile(glyph: glyph, tone: .glass, size: 32)
            Text(title)
            Spacer()
            trailing
        }
    }
}

#Preview {
    SettingsView(status: .preview(), permissions: Permissions(defaults: UserDefaults(suiteName: "preview")!)) {}
}
