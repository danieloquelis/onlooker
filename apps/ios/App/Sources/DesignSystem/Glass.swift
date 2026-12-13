import SwiftUI

// Everything that floats over the picture is glass (apps/ios/DESIGN.md):
// the system's own material on iOS 26, so it follows the system's look and
// accessibility settings (Reduce Transparency, Increase Contrast).

extension View {
    /// A glass surface in `shape`.
    func glass<S: Shape>(in shape: S) -> some View {
        glassEffect(.regular, in: shape)
    }

    /// A glass card: continuous (squircle-like) corners.
    func glassCard(radius: CGFloat = Metrics.cardRadius) -> some View {
        glass(in: RoundedRectangle(cornerRadius: radius, style: .continuous))
    }

    /// A glass capsule, for chips and pills over the picture.
    func glassChip() -> some View {
        glass(in: Capsule())
    }
}
