import SwiftUI

/// The camera was refused: nothing can be filmed until it is turned on.
struct CameraRefusedView: View {
    @Environment(\.openURL) private var openURL

    var body: some View {
        VStack(spacing: 16) {
            Spacer()
            ZStack(alignment: .topTrailing) {
                Tile(glyph: .camera, size: 96)
                Glyph.close.view(size: 14)
                    .foregroundStyle(.white)
                    .frame(width: 34, height: 34)
                    .background(Palette.recording, in: Circle())
                    .overlay(Circle().stroke(Palette.background, lineWidth: 3))
                    .offset(x: 8, y: -8)
            }
            Text("No camera access").font(.sectionTitle).padding(.top, 8)
            Text("Onlooker can't film without it. Turn it on in Settings.")
                .font(.bodyText).foregroundStyle(Palette.ink2).multilineTextAlignment(.center)
            Spacer()
            VStack(alignment: .leading, spacing: 10) {
                Step(number: 1, text: "Open Settings")
                Step(number: 2, text: "Turn on Camera")
            }
            .padding(16)
            .frame(maxWidth: .infinity, alignment: .leading)
            .glassCard(radius: 24)
            Button("Open Settings") {
                if let url = URL(string: UIApplication.openSettingsURLString) { openURL(url) }
            }
            .buttonStyle(.primary)
        }
        .padding(Metrics.screenPadding)
        .background(BrandGlow())
    }

    private struct Step: View {
        let number: Int
        let text: LocalizedStringKey
        var body: some View {
            HStack(spacing: 10) {
                Text(number, format: .number)
                    .font(.outfit(13, .bold))
                    .frame(width: 24, height: 24)
                    .background(.white.opacity(0.14), in: Circle())
                Text(text).font(.outfit(15))
            }
        }
    }
}

#Preview { CameraRefusedView().foregroundStyle(Palette.ink).background(Palette.background) }
