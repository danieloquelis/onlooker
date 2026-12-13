import AVFoundation
import SwiftUI

/// The live picture: the session's display layer, filling the screen.
struct PictureView: UIViewRepresentable {
    let display: PictureDisplay

    func makeUIView(context: Context) -> LayerView {
        let view = LayerView()
        view.hosted = display.layer
        view.backgroundColor = .black
        view.isAccessibilityElement = true
        view.accessibilityLabel = String(localized: "Camera picture")
        return view
    }

    func updateUIView(_ view: LayerView, context: Context) {}

    final class LayerView: UIView {
        var hosted: CALayer? {
            didSet {
                oldValue?.removeFromSuperlayer()
                if let hosted { layer.addSublayer(hosted) }
            }
        }

        override func layoutSubviews() {
            super.layoutSubviews()
            CATransaction.begin()
            CATransaction.setDisableActions(true)
            hosted?.frame = bounds
            CATransaction.commit()
        }
    }
}
