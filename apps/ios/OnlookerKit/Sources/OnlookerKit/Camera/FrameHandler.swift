import Synchronization

/// The frame handler, held where ARKit's queue can read it on every frame.
///
/// A function must not be kept in a `Mutex` directly. Reading it with
/// `withLock { $0 }` writes it back wrapped in one more thunk, so each call
/// goes one level deeper: about 80 bytes of stack per frame on the Mac
/// (3000 calls, -Onone and -O alike, Swift 6, 2026-12-13). At 60 frames a
/// second that filled a dispatch queue's 544 KB stack in about 25 s on the
/// iPhone 15 Pro, five crashes the same day. In a class it is read as a
/// reference and never rewrapped.
public final class FrameHandler: Sendable {
    private let call: @Sendable (CameraFrame) -> Void

    public init(_ call: @escaping @Sendable (CameraFrame) -> Void) { self.call = call }

    public func callAsFunction(_ frame: CameraFrame) { call(frame) }
}
