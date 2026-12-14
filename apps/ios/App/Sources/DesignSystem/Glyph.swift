import SwiftUI

/// The app's one family of line glyphs, generated from the mockups' paths
/// (scripts/make_glyphs.py). Template images: they take the foreground colour.
enum Glyph: String, CaseIterable {
    case headset, camera, network, shield, photos, screen, video, phone, qr, sliders, microphone, sound
    case close, back, down, right, check, alert

    var image: Image { Image("Glyphs/\(rawValue)") }
}

extension Glyph {
    /// The glyph at `size` points.
    func view(size: CGFloat = 20) -> some View {
        image.resizable().scaledToFit().frame(width: size, height: size).accessibilityHidden(true)
    }
}
