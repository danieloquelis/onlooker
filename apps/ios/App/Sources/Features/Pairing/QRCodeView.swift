import OnlookerKit
import SwiftUI

/// The pairing code, drawn at its real size: the headset measures the phone's
/// distance from how big the code looks, so the size must be what the code
/// says (PROTOCOL.md, "The pairing QR").
struct QRCodeView: View {
    let text: String
    /// The width of the code's modules, in points.
    let width: CGFloat

    var body: some View {
        if let matrix = QRMatrix(text) {
            Canvas { context, size in
                let cell = size.width / CGFloat(matrix.size)
                for row in 0..<matrix.size {
                    for column in 0..<matrix.size where matrix[row, column] {
                        // A hair wider, so neighbouring cells leave no seams.
                        context.fill(Path(CGRect(x: CGFloat(column) * cell, y: CGFloat(row) * cell,
                                                 width: cell + 0.5, height: cell + 0.5)),
                                     with: .color(.black))
                    }
                }
            }
            .frame(width: width, height: width)
            .accessibilityLabel("Pairing code")
        }
    }
}
