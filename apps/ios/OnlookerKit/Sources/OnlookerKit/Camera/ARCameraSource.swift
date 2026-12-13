#if os(iOS)
import ARKit
import OnlookerCore
import Synchronization

/// The back wide camera, tracked by ARKit with gravity alignment
/// (DESIGN.md, "iPhone app"). The front camera is never used.
///
/// Frames are handed over on ARKit's delegate queue. The handler must stay
/// cheap: LiveSession passes each frame on to a `WorkThread`. The handler
/// is held as a `FrameHandler`, never as a bare function in the `Mutex`.
public final class ARCameraSource: NSObject, CameraSource, ARSessionDelegate, @unchecked Sendable {
    private let session = ARSession()
    private let queue = DispatchQueue(label: "dev.onlooker.camera", qos: .userInteractive,
                                      autoreleaseFrequency: .workItem)
    private let handler = Mutex<FrameHandler?>(nil)

    public static var isSupported: Bool { ARWorldTrackingConfiguration.isSupported }

    override public init() {
        super.init()
        session.delegate = self
        session.delegateQueue = queue
    }

    public func start(_ handler: @escaping @Sendable (CameraFrame) -> Void) {
        self.handler.withLock { $0 = FrameHandler(handler) }
        run(reset: false)
    }

    public func stop() {
        session.pause()
        handler.withLock { $0 = nil }
    }

    public func restartTracking() { run(reset: true) }

    private func run(reset: Bool) {
        let configuration = ARWorldTrackingConfiguration()
        configuration.worldAlignment = .gravity
        session.run(configuration, options: reset ? [.resetTracking, .removeExistingAnchors] : [])
    }

    public func session(_ session: ARSession, didUpdate frame: ARFrame) {
        guard let handler = handler.withLock({ $0 }) else { return }
        let k = frame.camera.intrinsics
        let size = frame.camera.imageResolution
        let tracking: TrackingState = switch frame.camera.trackingState {
        case .normal: .normal
        case .limited: .limited
        case .notAvailable: .none
        }
        handler(CameraFrame(
            timestamp: frame.timestamp, image: frame.capturedImage, transform: frame.camera.transform,
            lens: Lens(focalLength: [k.columns.0.x, k.columns.1.y], principalPoint: [k.columns.2.x, k.columns.2.y],
                       imageSize: [Float(size.width), Float(size.height)]),
            tracking: tracking))
    }
}
#endif
