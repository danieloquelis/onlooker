import SwiftUI

/// The icon tile's shape: |x|^n + |y|^n = 1 with n = 5, the iOS icon curve
/// (apps/ios/DESIGN.md). Drawn as a path: CSS-style corner shapes are not
/// what iOS uses either.
nonisolated struct Superellipse: InsettableShape {
    var exponent: Double = 5
    var steps = 96

    func path(in rect: CGRect) -> Path {
        let rx = rect.width / 2, ry = rect.height / 2
        let power = 2 / exponent
        var path = Path()
        for i in 0..<steps {
            let a = Double(i) / Double(steps) * 2 * .pi
            let c = cos(a), s = sin(a)
            let point = CGPoint(x: rect.midX + rx * copysign(pow(abs(c), power), c),
                                y: rect.midY + ry * copysign(pow(abs(s), power), s))
            if i == 0 { path.move(to: point) } else { path.addLine(to: point) }
        }
        path.closeSubpath()
        return path
    }

    func inset(by amount: CGFloat) -> some InsettableShape { InsetSuperellipse(amount: amount) }
}

nonisolated struct InsetSuperellipse: InsettableShape {
    var amount: CGFloat
    func path(in rect: CGRect) -> Path { Superellipse().path(in: rect.insetBy(dx: amount, dy: amount)) }
    func inset(by more: CGFloat) -> InsetSuperellipse { InsetSuperellipse(amount: amount + more) }
}
