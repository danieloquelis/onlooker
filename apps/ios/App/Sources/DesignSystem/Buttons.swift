import SwiftUI

/// White: the one main action on a screen.
struct PrimaryButtonStyle: ButtonStyle {
    @Environment(\.isEnabled) private var isEnabled

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.button)
            .frame(maxWidth: .infinity, minHeight: Metrics.buttonHeight)
            .foregroundStyle(isEnabled ? Palette.background : Palette.ink.opacity(0.55))
            .background(isEnabled ? Color.white : Color.white.opacity(0.14),
                        in: RoundedRectangle(cornerRadius: Metrics.buttonRadius, style: .continuous))
            .opacity(configuration.isPressed ? 0.8 : 1)
            .animation(.easeOut(duration: 0.15), value: configuration.isPressed)
    }
}

/// Glass: everything else.
struct SecondaryButtonStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.button)
            .frame(maxWidth: .infinity, minHeight: Metrics.buttonHeight - 2)
            .foregroundStyle(Palette.ink)
            .contentShape(RoundedRectangle(cornerRadius: Metrics.buttonRadius - 2, style: .continuous))
            .glass(in: RoundedRectangle(cornerRadius: Metrics.buttonRadius - 2, style: .continuous))
            .opacity(configuration.isPressed ? 0.8 : 1)
    }
}

/// A small white capsule, as the permission rows' Allow.
struct CapsuleButtonStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.outfit(14, .semibold))
            .padding(.horizontal, 16)
            .frame(minHeight: 34)
            .foregroundStyle(Palette.background)
            .background(.white, in: Capsule())
            .opacity(configuration.isPressed ? 0.8 : 1)
    }
}

extension ButtonStyle where Self == PrimaryButtonStyle { static var primary: PrimaryButtonStyle { .init() } }
extension ButtonStyle where Self == SecondaryButtonStyle { static var secondary: SecondaryButtonStyle { .init() } }
extension ButtonStyle where Self == CapsuleButtonStyle { static var capsule: CapsuleButtonStyle { .init() } }

/// Done, for a sheet's toolbar, in the app's type.
struct DoneButton: View {
    let action: () -> Void
    var body: some View {
        Button(action: action) { Text("Done").font(.label) }
    }
}

/// A glass capsule with a word, for a screen's one way out over the picture.
struct GlassTextButton: View {
    let title: LocalizedStringKey
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            Text(title)
                .font(.label)
                .foregroundStyle(Palette.ink)
                .padding(.horizontal, 18)
                .frame(height: 44)
                .contentShape(Capsule())
        }
        .buttonStyle(.plain)
        .glass(in: Capsule())
    }
}

/// A round glass button with a glyph, as Settings on the camera bar.
struct GlassCircleButton: View {
    let glyph: Glyph
    let label: LocalizedStringKey
    var size: CGFloat = 44
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            glyph.view(size: size * 0.42)
                .foregroundStyle(Palette.ink)
                .frame(width: size, height: size)
                .contentShape(Circle())
        }
        .buttonStyle(.plain)
        .glass(in: Circle())
        .accessibilityLabel(label)
    }
}

/// A status dot; status colours glow a little.
struct StatusDot: View {
    let colour: Color
    var size: CGFloat = 8

    var body: some View {
        Circle().fill(colour).frame(width: size, height: size).shadow(color: colour, radius: 4)
    }
}
