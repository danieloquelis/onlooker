import SwiftUI

// The decided look (apps/ios/DESIGN.md, "Rules"). Every colour, size and
// type style the screens use comes from here.

enum Palette {
    static let background = Color(red: 0x0A / 255, green: 0x0A / 255, blue: 0x0F / 255)
    static let ink = Color.white
    static let ink2 = Color.white.opacity(0.68)
    static let ink3 = Color.white.opacity(0.45)
    /// The one brand colour.
    static let brand = Color(red: 0x8B / 255, green: 0x7C / 255, blue: 0xFF / 255)
    // Status only.
    static let live = Color(red: 0x5B / 255, green: 0xD6 / 255, blue: 0x9A / 255)
    static let recording = Color(red: 0xFF / 255, green: 0x45 / 255, blue: 0x3A / 255)
    static let warning = Color(red: 0xFF / 255, green: 0xB3 / 255, blue: 0x40 / 255)
}

/// Outfit: 700 for titles, 600 for labels and buttons, 400 for body. Sizes
/// scale with Dynamic Type from the text style given.
extension Font {
    static func outfit(_ size: CGFloat, _ weight: Font.Weight = .regular, relativeTo style: Font.TextStyle = .body) -> Font {
        .custom("Outfit", size: size, relativeTo: style).weight(weight)
    }

    static let displayTitle = outfit(38, .bold, relativeTo: .largeTitle)
    static let screenTitle = outfit(34, .bold, relativeTo: .largeTitle)
    static let sectionTitle = outfit(26, .semibold, relativeTo: .title)
    static let label = outfit(17, .semibold, relativeTo: .headline)
    static let bodyText = outfit(17, .regular, relativeTo: .body)
    static let detail = outfit(14, .regular, relativeTo: .subheadline)
    static let caption = outfit(13, .semibold, relativeTo: .caption)
    static let button = outfit(18, .semibold, relativeTo: .headline)
}

enum Metrics {
    static let screenPadding: CGFloat = 24
    static let cardRadius: CGFloat = 28
    static let buttonHeight: CGFloat = 58
    static let buttonRadius: CGFloat = 24
    static let chipHeight: CGFloat = 44

    /// The camera bar's row: the shutter, and the buttons either side of it.
    /// The pairing screen puts the library and settings at the same places.
    static let shutterSize: CGFloat = 78
    static let barButtonSize: CGFloat = 54
    static let barSideInset: CGFloat = 32
    static let barBottomInset: CGFloat = 28
}
