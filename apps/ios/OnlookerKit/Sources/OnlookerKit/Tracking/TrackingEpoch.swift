import simd

/// Counts breaks in the phone's poses. Poses of different epochs are in
/// different coordinate systems and must not be mixed (PROTOCOL.md, `pose`);
/// the headset drops its pairing readings at every new epoch, so a break
/// must be real.
///
/// A break is:
/// - a fresh start of tracking (`restart`);
/// - a frame where ARKit corrected its map and the position jumped: a step
///   in speed no hand can make (spike 3);
/// - tracking coming back after a spell of not tracking normally. While
///   ARKit says it is limited, its positions are not judged at all: they
///   settle with steps that look like jumps (19 epochs in one launch,
///   2026-12-13), and the poses are marked as not tracking anyway.
///
/// **Proposed**, 2026-12-13: spike 5 judged every frame, limited or not.
public struct TrackingEpoch: Sendable {
    public enum Break: Equatable, Sendable {
        /// The position stepped by this many metres more than the frame before.
        case jump(Float)
        /// Tracking is normal again after a spell of limited or none.
        case resumed
    }

    public private(set) var epoch = 0
    /// Breaks since the last restart.
    public private(set) var breaks = 0
    private var lastPosition: SIMD3<Float>?
    private var lastStep = SIMD3<Float>(repeating: 0)
    private var wasLost = false
    private let threshold: Float

    public init(threshold: Float = Tuning.trackingJumpMetres) {
        self.threshold = threshold
    }

    /// Feeds one frame. Returns the break this frame makes, if it makes one.
    public mutating func add(_ position: SIMD3<Float>, trackingNormally: Bool) -> Break? {
        guard trackingNormally else {
            // Only a spell after normal tracking counts: before the first
            // normal frame there is nothing to break from.
            if lastPosition != nil { wasLost = true }
            lastPosition = nil
            lastStep = .zero
            return nil
        }
        defer { lastPosition = position }
        if wasLost {
            wasLost = false
            return newEpoch(.resumed)
        }
        guard let last = lastPosition else { return nil }
        let step = position - last
        let change = simd_length(step - lastStep)
        lastStep = step
        guard change > threshold else { return nil }
        return newEpoch(.jump(change))
    }

    /// Tracking starts afresh (a new pairing asked for a clean map).
    public mutating func restart() {
        epoch += 1
        breaks = 0
        lastPosition = nil
        lastStep = .zero
        wasLost = false
    }

    private mutating func newEpoch(_ reason: Break) -> Break {
        epoch += 1
        breaks += 1
        lastStep = .zero
        return reason
    }
}
