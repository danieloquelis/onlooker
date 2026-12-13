import CoreVideo
import Synchronization

/// The last few key frames' camera images, under their times. The headset
/// draws each picture for a moment and sends that moment with it; the
/// picture belongs over the image taken nearest to it (DESIGN.md, "How one
/// frame travels"). Thread-safe.
public final class KeyFrameStore<Image: Sendable>: Sendable {
    /// What the store has for a picture's moment.
    public enum Match: Sendable {
        /// The image taken nearest the moment, and when.
        case found(Image, time: Double)
        /// The moment is later than the newest image kept: its image is
        /// still on its way from the camera.
        case wait
        /// No image for that moment: too old to be kept still, or the key
        /// frame nearest to it was never kept.
        case none
    }

    private struct Entry { let time: Double; let image: Image }
    private let entries = Mutex<[Entry]>([])
    private let capacity: Int
    private let spacing: Double

    /// `spacing`: the time from one key frame to the next when no two are
    /// kept yet to read it from.
    public init(capacity: Int = Tuning.keyFramesKept, spacing: Double = Tuning.keyFrameSpacing) {
        self.capacity = capacity
        self.spacing = spacing
    }

    public func add(_ image: Image, at time: Double) {
        entries.withLock {
            $0.append(Entry(time: time, image: image))
            if $0.count > capacity { $0.removeFirst($0.count - capacity) }
        }
    }

    /// The image for a picture that stands for `time`: the one taken
    /// nearest, if it is within half the time between two key frames. That
    /// time is read from the images kept (the usual step between them), so
    /// a key frame that was skipped leaves a gap no picture is matched into.
    public func match(_ time: Double) -> Match {
        entries.withLock { list in
            guard let newest = list.last else { return .wait }
            let reach = Self.usualStep(list.map(\.time), or: spacing) / 2
            guard let nearest = list.min(by: { abs($0.time - time) < abs($1.time - time) }) else { return .wait }
            if abs(nearest.time - time) <= reach { return .found(nearest.image, time: nearest.time) }
            return time > newest.time ? .wait : .none
        }
    }

    public func removeAll() { entries.withLock { $0.removeAll() } }

    public var count: Int { entries.withLock { $0.count } }

    /// The middle one of the steps between neighbours.
    private static func usualStep(_ times: [Double], or fallback: Double) -> Double {
        guard times.count >= 3 else { return fallback }
        let steps = zip(times, times.dropFirst()).map { $1 - $0 }.sorted()
        let step = steps[steps.count / 2]
        return step > 0 ? step : fallback
    }
}

/// A pixel buffer that is written once, before it is shared, and only read
/// after that: a kept camera image. That is what makes sharing it safe.
public struct FrozenPixelBuffer: @unchecked Sendable {
    public let buffer: CVPixelBuffer
    public init(_ buffer: CVPixelBuffer) { self.buffer = buffer }
}
