import UIKit

/// Outfit for the parts SwiftUI draws with UIKit: navigation titles, bar
/// buttons, segmented controls. Called once at launch.
enum SystemAppearance {
    static func apply() {
        let title = outfit(17, .semibold, style: .headline)
        let large = outfit(34, .bold, style: .largeTitle)
        let navigation = UINavigationBar.appearance()
        navigation.titleTextAttributes = [.font: title]
        navigation.largeTitleTextAttributes = [.font: large]
        for state in [UIControl.State.normal, .highlighted, .disabled] {
            UIBarButtonItem.appearance().setTitleTextAttributes([.font: title], for: state)
        }
        UISegmentedControl.appearance().setTitleTextAttributes([.font: outfit(14, .medium, style: .subheadline)], for: .normal)
        UISegmentedControl.appearance().setTitleTextAttributes([.font: outfit(14, .semibold, style: .subheadline)], for: .selected)
    }

    /// Outfit is one variable font: the weight is picked through the descriptor.
    static func outfit(_ size: CGFloat, _ weight: UIFont.Weight, style: UIFont.TextStyle) -> UIFont {
        let descriptor = UIFontDescriptor(fontAttributes: [
            .family: "Outfit",
            .traits: [UIFontDescriptor.TraitKey.weight: weight],
        ])
        return UIFontMetrics(forTextStyle: style).scaledFont(for: UIFont(descriptor: descriptor, size: size))
    }
}
