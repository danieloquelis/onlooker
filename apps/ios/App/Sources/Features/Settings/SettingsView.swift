import OnlookerCore
import OnlookerKit
import SwiftUI

/// The headset, recording quality and sound, what was allowed, and about.
struct SettingsView: View {
    let status: LiveStatus
    let permissions: Permissions
    let pairAgain: () -> Void

    @AppStorage(PreferenceKey.quality) private var quality = RecordingQuality.standard
    @AppStorage(PreferenceKey.sound) private var sound = SoundSources.both
    @Environment(\.dismiss) private var dismiss
    @Environment(\.openURL) private var openURL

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
                    if sound.phone, permissions.microphone == .denied {
                        Text("The microphone is off for Onlooker, so videos have no sound from this phone.")
                    } else {
                        Text("Sound comes from the headset's app, from this phone's microphone, or both.")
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
                } footer: {
                    Text("Photos is asked for the first time you save something there.")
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
