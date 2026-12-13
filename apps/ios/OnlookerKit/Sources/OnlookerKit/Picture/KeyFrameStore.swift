import CoreVideo
import Synchronization

/// The last few key frames' camera images, under their times. The headset
/// renders its content for one of those times and sends it back; the
/// picture is that content over the image taken at the same moment.
/// Thread-safe.
public final class KeyFrameStore<Image: Sendable>: Sendable {
    private struct Entry { let time: Double; let image: Image }
    private let entries = Mutex<[Entry]>([])
    private let capacity: Int
    private let tolerance: Double

    public init(capacity: Int = Tuning.keyFramesKept, tolerance: Double = Tuning.keyFrameMatch) {
        self.capacity = capacity
        self.tolerance = tolerance
    }

    public func add(_ image: Image, at time: Double) {
        entries.withLock {
            $0.append(Entry(time: time, image: image))
            if $0.count > capacity { $0.removeFirst($0.count - capacity) }
        }
    }

    /// The image kept for `time`, if it is still kept.
    public func image(at time: Double) -> Image? {
        entries.withLock { list in
            list.last { abs($0.time - time) < tolerance }?.image
        }
    }

    public func removeAll() { entries.withLock { $0.removeAll() } }

    public var count: Int { entries.withLock { $0.count } }
}

/// A pixel buffer that is written once, before it is shared, and only read
/// after that: a kept camera image. That is what makes sharing it safe.
public struct FrozenPixelBuffer: @unchecked Sendable {
    public let buffer: CVPixelBuffer
    public init(_ buffer: CVPixelBuffer) { self.buffer = buffer }
}
