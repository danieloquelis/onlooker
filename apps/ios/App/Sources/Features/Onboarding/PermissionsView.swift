import SwiftUI

/// The camera and the local network, each asked for with its reason, and the
/// microphone, which filming does not need. Photos is asked for later, the
/// first time something is saved there.
struct PermissionsView: View {
    let permissions: Permissions
    let done: () -> Void
    @Environment(\.openURL) private var openURL

    var body: some View {
        VStack(alignment: .leading, spacing: 20) {
            VStack(alignment: .leading, spacing: 8) {
                Text("Permissions").font(.screenTitle).kerning(-0.8)
                Text("iOS will ask you to confirm each one.").font(.bodyText).foregroundStyle(Palette.ink2)
            }
            .padding(.top, 40)

            PermissionCard(glyph: .camera, title: "Camera",
                           reason: "Films with the back camera and keeps track of where the phone is.",
                           state: permissions.camera) {
                Task { await permissions.requestCamera() }
            }
            PermissionCard(glyph: .network, title: "Local network",
                           reason: "Finds the headset on your Wi-Fi and receives what it shows.",
                           state: permissions.localNetwork) {
                Task { await permissions.requestLocalNetwork() }
            }
            PermissionCard(glyph: .microphone, title: "Microphone",
                           reason: "Adds voices and the room to your videos. You can leave it off.",
                           state: permissions.microphone) {
                Task { await permissions.requestMicrophone() }
            }

            HStack(spacing: 10) {
                Glyph.shield.view(size: 18).foregroundStyle(Palette.ink2)
                Text("Videos stay on your phone. No account. Nothing is uploaded.")
                    .font(.detail).foregroundStyle(Palette.ink2)
            }
            .padding(.horizontal, 6)

            Spacer()
            if permissions.camera == .denied || permissions.localNetwork == .denied {
                Button("Open Settings") { openSettings() }.buttonStyle(.secondary)
            }
            Button("Continue", action: done)
                .buttonStyle(.primary)
                .disabled(!permissions.canFilm)
        }
        .padding(Metrics.screenPadding)
        .background(BrandGlow())
    }

    private func openSettings() {
        if let url = URL(string: UIApplication.openSettingsURLString) { openURL(url) }
    }
}

private struct PermissionCard: View {
    let glyph: Glyph
    let title: LocalizedStringKey
    let reason: LocalizedStringKey
    let state: Permissions.State
    let allow: () -> Void

    var body: some View {
        HStack(spacing: 14) {
            Tile(glyph: glyph, size: 48)
            VStack(alignment: .leading, spacing: 2) {
                Text(title).font(.label)
                Text(reason).font(.detail).foregroundStyle(Palette.ink2)
            }
            Spacer(minLength: 8)
            switch state {
            case .notAsked:
                Button("Allow", action: allow).buttonStyle(.capsule)
            case .allowed:
                Text("Allowed")
                    .font(.outfit(14, .semibold))
                    .foregroundStyle(Palette.live)
                    .padding(.horizontal, 12)
                    .frame(minHeight: 34)
                    .background(Palette.live.opacity(0.16), in: Capsule())
            case .denied:
                Text("Off")
                    .font(.outfit(14, .semibold))
                    .foregroundStyle(Palette.warning)
                    .padding(.horizontal, 12)
                    .frame(minHeight: 34)
                    .background(Palette.warning.opacity(0.16), in: Capsule())
            }
        }
        .padding(.vertical, 14)
        .padding(.leading, 12)
        .padding(.trailing, 14)
        .glassCard()
        .accessibilityElement(children: .combine)
    }
}

#Preview {
    PermissionsView(permissions: Permissions(defaults: UserDefaults(suiteName: "preview")!)) {}
        .foregroundStyle(Palette.ink)
        .background(Palette.background)
}
