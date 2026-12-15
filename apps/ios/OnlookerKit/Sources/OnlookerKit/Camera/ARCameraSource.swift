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

    private let framesASecond: Int?
    private let extras: CameraExtras
    /// The time of the last frame whose depth was put in numbers. Only on `queue`.
    private var lastSample = -Double.infinity

    /// `framesASecond`: nil for the camera's own choice (60 on the iPhone 15
    /// Pro). A number asks ARKit for a format at that rate, to try what the
    /// app does when the phone slows its camera (DEVELOPING.md); ignored if
    /// the camera has none. `extras`: the person mask and the scene's
    /// depth, for the depth experiment; what the phone cannot give is left
    /// out.
    public init(framesASecond: Int? = nil, extras: CameraExtras = []) {
        self.framesASecond = framesASecond
        self.extras = extras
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
        if let framesASecond {
            // The same picture size as the camera's own choice, at the rate asked for.
            let size = configuration.videoFormat.imageResolution
            let formats = ARWorldTrackingConfiguration.supportedVideoFormats
            if let format = formats.first(where: { $0.framesPerSecond == framesASecond && $0.imageResolution == size })
                ?? formats.first(where: { $0.framesPerSecond == framesASecond }) {
                configuration.videoFormat = format
            }
        }
        var semantics: ARConfiguration.FrameSemantics = []
        if extras.contains(.people) { semantics.insert(.personSegmentationWithDepth) }
        if extras.contains(.scene) { semantics.insert(.sceneDepth) }
        if ARWorldTrackingConfiguration.supportsFrameSemantics(semantics) { configuration.frameSemantics = semantics }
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
        var depth: DepthSample?
        if !extras.isEmpty, frame.timestamp - lastSample >= Tuning.depthSampleInterval {
            lastSample = frame.timestamp
            depth = DepthSample(mask: frame.segmentationBuffer, peopleDepth: frame.estimatedDepthData,
                                scene: frame.sceneDepth?.depthMap, confidence: frame.sceneDepth?.confidenceMap)
        }
        handler(CameraFrame(
            timestamp: frame.timestamp, image: frame.capturedImage, transform: frame.camera.transform,
            lens: Lens(focalLength: [k.columns.0.x, k.columns.1.y], principalPoint: [k.columns.2.x, k.columns.2.y],
                       imageSize: [Float(size.width), Float(size.height)]),
            tracking: tracking, depth: depth, people: extras.contains(.people) ? frame.segmentationBuffer : nil,
            sceneDepth: extras.contains(.scene) ? frame.sceneDepth?.depthMap : nil))
    }
}
#endif
