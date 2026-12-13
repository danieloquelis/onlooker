import SwiftUI

/// The one icon (apps/ios/DESIGN.md): a squircle tile with a top highlight
/// and a soft shadow, and a white glyph on it. The tone says what it is.
struct Tile: View {
    enum Tone {
        /// What a screen is about: the headset, camera, network.
        case brand
        /// List rows and extras.
        case glass
        /// "The phone lost its place", only.
        case warn
    }

    let glyph: Glyph
    var tone: Tone = .brand
    var size: CGFloat = 48

    var body: some View {
        ZStack {
            Superellipse().fill(fill)
            // The top highlight.
            Superellipse()
                .fill(LinearGradient(colors: [.white.opacity(0.26), .white.opacity(0)], startPoint: .top, endPoint: .center))
            Superellipse().strokeBorder(.white.opacity(0.22), lineWidth: 1)
            glyph.view(size: size * 0.5)
                .foregroundStyle(.white)
                .shadow(color: .black.opacity(0.35), radius: 1, y: 1)
        }
        .frame(width: size, height: size)
        .shadow(color: shadow, radius: size * 0.12, y: size * 0.08)
        .accessibilityHidden(true)
    }

    private var fill: AnyShapeStyle {
        switch tone {
        case .brand:
            AnyShapeStyle(LinearGradient(colors: [Color(red: 0.71, green: 0.66, blue: 1), Color(red: 0.49, green: 0.42, blue: 1),
                                                  Color(red: 0.31, green: 0.23, blue: 0.84)],
                                         startPoint: .topLeading, endPoint: .bottomTrailing))
        case .glass:
            AnyShapeStyle(.ultraThinMaterial)
        case .warn:
            AnyShapeStyle(LinearGradient(colors: [Color(red: 1, green: 0.82, blue: 0.48), Color(red: 1, green: 0.65, blue: 0.15),
                                                  Color(red: 0.88, green: 0.47, blue: 0)],
                                         startPoint: .topLeading, endPoint: .bottomTrailing))
        }
    }

    private var shadow: Color {
        switch tone {
        case .brand: Color(red: 0.24, green: 0.16, blue: 0.67).opacity(0.45)
        case .glass: .black.opacity(0.3)
        case .warn: Color(red: 0.67, green: 0.35, blue: 0).opacity(0.4)
        }
    }
}

#Preview {
    HStack(spacing: 20) {
        Tile(glyph: .headset)
        Tile(glyph: .photos, tone: .glass)
        Tile(glyph: .alert, tone: .warn)
    }
    .padding(40)
    .background(Palette.background)
}
