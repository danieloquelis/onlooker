import COnlooker

/// The rule of depth, as the core has it (docs/PROTOCOL.md, "Distances"):
/// its numbers, for a shader that does the same sum on every pixel, and
/// the core's own answer for one place, to test that shader against.
public struct DepthRule: Equatable, Sendable {
    /// Metres the levels are laid over.
    public let range: Float
    /// The level at 0 m, and the one at `range`, farther, or nothing there.
    public let zeroLevel, farLevel: Float
    /// A level this close to `farLevel` is read as far.
    public let farSlack: Float
    /// A real thing hides content only if nearer by more than this, metres.
    public let margin: Float
    /// From hidden to shown over this much more, metres.
    public let ramp: Float

    public static let core: DepthRule = {
        var r = onlooker_depth_rule()
        onlooker_depth_rule_get(&r)
        return DepthRule(range: r.range, zeroLevel: r.zero_level, farLevel: r.far_level, farSlack: r.far_slack,
                         margin: r.margin, ramp: r.ramp)
    }()

    /// The same rule with another margin, for a take that tries one
    /// (docs/DESIGN.md, "Depth"): the core's is chosen, not measured. The
    /// ramp is the core's, or the margin where that is shorter.
    public func with(margin: Float) -> DepthRule {
        DepthRule(range: range, zeroLevel: zeroLevel, farLevel: farLevel, farSlack: farSlack,
                  margin: margin, ramp: min(ramp, margin))
    }

    /// The level that carries a distance, and back.
    public static func level(metres: Float) -> Float { onlooker_depth_level(metres) }
    public static func metres(level: Float) -> Float { onlooker_depth_metres(level) }

    /// How much of the real thing shows in front of content, 0 to 1: `real`
    /// is the phone's own depth for the place in metres, `level` the
    /// content's distance as the frame carries it.
    public static func realInFront(real: Float, level: Float) -> Float { onlooker_real_in_front(real, level) }
}
