import Synchronization
import simd

/// How the camera was turned at each of its last frames, under their times.
/// The headset says which of the phone's poses it drew a picture from; the
/// phone looks up how it was turned then. Thread-safe.
public final class PoseStore: Sendable {
    private struct Entry { let time: Double; let rotation: simd_quatf }
    private let entries = Mutex<[Entry]>([])
    private let capacity: Int
    private let tolerance: Double

    public init(capacity: Int = Tuning.posesKept, tolerance: Double = Tuning.poseMatch) {
        self.capacity = capacity
        self.tolerance = tolerance
    }

    public func add(_ rotation: simd_quatf, at time: Double) {
        entries.withLock {
            $0.append(Entry(time: time, rotation: rotation))
            if $0.count > capacity { $0.removeFirst($0.count - capacity) }
        }
    }

    /// The rotation of the frame taken at `time`, if it is still kept.
    public func rotation(at time: Double) -> simd_quatf? {
        entries.withLock { list in
            list.last { abs($0.time - time) <= tolerance }?.rotation
        }
    }

    public func removeAll() { entries.withLock { $0.removeAll() } }
}
