#if os(iOS)
import ARKit
import OnlookerCore
import os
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
    private let log = Logger(subsystem: "dev.onlooker.app", category: "camera")

    public static var isSupported: Bool { ARWorldTrackingConfiguration.isSupported }

    /// What of the extras this phone's camera can give. The scene's depth
    /// needs a depth sensor (LiDAR), which not every phone has.
    public static var supportedExtras: CameraExtras {
        var extras: CameraExtras = []
        if ARWorldTrackingConfiguration.supportsFrameSemantics(.personSegmentationWithDepth) { extras.insert(.people) }
        if ARWorldTrackingConfiguration.supportsFrameSemantics(.sceneDepth) { extras.insert(.scene) }
        return extras
    }

    private let framesASecond: Int?
    private let extras: CameraExtras
    /// The time of the last frame whose depth was put in numbers. Only on `queue`.
    private var lastSample = -Double.infinity
    /// ARKit says the map is good enough to find its place again from. Only on `queue`.
    private var mapped = false

    /// `framesASecond`: nil for the camera's own choice (60 on the iPhone 15
    /// Pro). A number asks ARKit for a format at that rate, to try what the
    /// app does when the phone slows its camera (DEVELOPING.md); ignored if
    /// the camera has none. `extras`: the person mask and the scene's
    /// depth, for people in front of content; what the phone cannot give is
    /// left out.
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

    public func start(from map: Data, _ handler: @escaping @Sendable (CameraFrame) -> Void) -> Bool {
        self.handler.withLock { $0 = FrameHandler(handler) }
        // A map that cannot be read starts a world of its own: the caller
        // is told, or it would take the new world for the kept one.
        let world = try? NSKeyedUnarchiver.unarchivedObject(ofClass: ARWorldMap.self, from: map)
        if world == nil { log.error("the kept map cannot be read (\(map.count) bytes); starting afresh") }
        run(reset: false, from: world)
        return world != nil
    }

    // ARKit can say `mapped` and still refuse a map ("insufficient
    // features"); then nil, and the last good map is kept.
    public func currentMap(_ done: @escaping @Sendable (Data?) -> Void) {
        queue.async { [self] in
            guard mapped else { return done(nil) }
            session.getCurrentWorldMap { map, _ in
                done(map.flatMap { try? NSKeyedArchiver.archivedData(withRootObject: $0, requiringSecureCoding: true) })
            }
        }
    }

    public func stop() {
        session.pause()
        handler.withLock { $0 = nil }
    }

    public func restartTracking() { run(reset: true) }

    private func run(reset: Bool, from map: ARWorldMap? = nil) {
        let configuration = ARWorldTrackingConfiguration()
        configuration.worldAlignment = .gravity
        configuration.initialWorldMap = map
        if let framesASecond {
            // The same picture size as the camera's own choice, at the rate asked for.
            let size = configuration.videoFormat.imageResolution
            let formats = ARWorldTrackingConfiguration.supportedVideoFormats
            if let format = formats.first(where: { $0.framesPerSecond == framesASecond && $0.imageResolution == size })
                ?? formats.first(where: { $0.framesPerSecond == framesASecond }) {
                configuration.videoFormat = format
            }
        }
        // Each one only if the phone has it: the person mask goes on without the scene's depth.
        let given = extras.intersection(Self.supportedExtras)
        var semantics: ARConfiguration.FrameSemantics = []
        if given.contains(.people) { semantics.insert(.personSegmentationWithDepth) }
        if given.contains(.scene) { semantics.insert(.sceneDepth) }
        configuration.frameSemantics = semantics
        session.run(configuration, options: reset ? [.resetTracking, .removeExistingAnchors] : [])
    }

    // iOS takes the camera from an app that is not in front. Asked to, ARKit
    // then looks for its place in the same map when the app is back, and
    // says `relocalizing` until it has found it. Not asked (the default),
    // it "spends a few seconds trying to relocalize before restarting your
    // session" (Apple, `sessionShouldAttemptRelocalization`): a new world
    // that nothing tells the app of, with the headset's alignment still
    // made for the old one. A search that does not end is ended by
    // `restartTracking`, on the person's word.
    public func sessionShouldAttemptRelocalization(_ session: ARSession) -> Bool { true }

    public func sessionWasInterrupted(_ session: ARSession) {
        log.info("the camera was taken away (the app is not in front)")
    }

    public func sessionInterruptionEnded(_ session: ARSession) {
        log.info("the camera is back; finding the place in the same map")
    }

    public func session(_ session: ARSession, didFailWithError error: Error) {
        log.error("the camera failed: \(error.localizedDescription, privacy: .public)")
    }

    public func session(_ session: ARSession, didUpdate frame: ARFrame) {
        guard let handler = handler.withLock({ $0 }) else { return }
        mapped = frame.worldMappingStatus == .mapped
        let k = frame.camera.intrinsics
        let size = frame.camera.imageResolution
        let tracking: TrackingState = switch frame.camera.trackingState {
        case .normal: .normal
        case .limited: .limited
        case .notAvailable: .none
        }
        var relocalizing = false
        if case .limited(.relocalizing) = frame.camera.trackingState { relocalizing = true }
        let time = PhoneClock.fromUptime(frame.timestamp)
        var depth: DepthSample?
        if !extras.isEmpty, time - lastSample >= Tuning.depthSampleInterval {
            lastSample = time
            depth = DepthSample(mask: frame.segmentationBuffer, peopleDepth: frame.estimatedDepthData,
                                scene: frame.sceneDepth?.depthMap, confidence: frame.sceneDepth?.confidenceMap)
        }
        handler(CameraFrame(
            timestamp: time, image: frame.capturedImage, transform: frame.camera.transform,
            lens: Lens(focalLength: [k.columns.0.x, k.columns.1.y], principalPoint: [k.columns.2.x, k.columns.2.y],
                       imageSize: [Float(size.width), Float(size.height)]),
            tracking: tracking, depth: depth, people: extras.contains(.people) ? frame.segmentationBuffer : nil,
            sceneDepth: extras.contains(.scene) ? frame.sceneDepth?.depthMap : nil,
            trackingDetail: "\(Self.describe(frame.camera.trackingState)), map \(Self.describe(frame.worldMappingStatus))",
            relocalizing: relocalizing))
    }

    private static func describe(_ state: ARCamera.TrackingState) -> String {
        switch state {
        case .notAvailable: "notAvailable"
        case .normal: "normal"
        case .limited(.initializing): "limited.initializing"
        case .limited(.relocalizing): "limited.relocalizing"
        case .limited(.excessiveMotion): "limited.excessiveMotion"
        case .limited(.insufficientFeatures): "limited.insufficientFeatures"
        case .limited: "limited.other"
        }
    }

    private static func describe(_ status: ARFrame.WorldMappingStatus) -> String {
        switch status {
        case .notAvailable: "notAvailable"
        case .limited: "limited"
        case .extending: "extending"
        case .mapped: "mapped"
        @unknown default: "other"
        }
    }
}
#endif
