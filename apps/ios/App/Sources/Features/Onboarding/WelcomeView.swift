import SwiftUI

/// First launch: what the app does.
struct WelcomeView: View {
    let start: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            Spacer()
            Tile(glyph: .headset, size: 88)
                .padding(.bottom, 28)
            Text("Film what the headset shows")
                .font(.displayTitle)
                .kerning(-1)
                .padding(.bottom, 14)
            Text("Point your phone at someone wearing a headset. What they see shows up in your video.")
                .font(.bodyText)
                .foregroundStyle(Palette.ink2)
                .padding(.bottom, 24)
            Text("Free · Open source · No account")
                .font(.caption)
                .foregroundStyle(Palette.ink3)
            Spacer().frame(height: 40)
            Button("Start", action: start).buttonStyle(.primary)
        }
        .padding(Metrics.screenPadding)
        .background(BrandGlow())
    }
}

/// The soft violet light behind the first screens.
struct BrandGlow: View {
    var body: some View {
        Circle()
            .fill(Palette.brand.opacity(0.28))
            .frame(width: 340, height: 340)
            .blur(radius: 90)
            .offset(x: 80, y: -220)
            .ignoresSafeArea()
            .accessibilityHidden(true)
    }
}

#Preview {
    WelcomeView {}
        .foregroundStyle(Palette.ink)
        .background(Palette.background)
}
