import CoreVideo
import Foundation
import OnlookerCore
import simd

/// One frame from the phone's back camera, with where the phone was.
public struct CameraFrame: @unchecked Sendable {
    /// Phone clock, seconds.
    public let timestamp: Double
    /// The camera's image, in the sensor's landscape orientation. It may be
    /// held a moment past the handler, never long: ARKit's camera stalls when
    /// its images are held.
    public let image: CVPixelBuffer
    /// Camera to world, in the phone's tracking space: right-handed, y up,
    /// the camera looking along -z (the core's convention).
    public let transform: simd_float4x4
    public let lens: Lens
    public let tracking: TrackingState
    /// Now and then, when the camera was asked for people or depth: what
    /// this frame's said, in numbers, for the take log.
    public let depth: DepthSample?
    /// The person mask for this image, when the camera was asked for
    /// people: one byte a pixel, 255 where a person is, in the image's
    /// orientation and much coarser. The camera's own, like `image`: copy
    /// it to keep it.
    public let people: CVPixelBuffer?
    /// The depth sensor's map for this image, when the camera was asked
    /// for the scene's depth: metres from the lens along the way it looks,
    /// 32-bit floats, in the image's orientation and much coarser. The
    /// camera's own: copy it to keep it.
    public let sceneDepth: CVPixelBuffer?
    /// The tracker's own words for its state and its map, for the take log
    /// (as `limited.relocalizing, map extending`). Nil where there are none.
    public let trackingDetail: String?
    /// The tracker is looking for its place in a map it had: one it was
    /// started from, or its own after the camera was taken away (the app
    /// in the background). ARKit's `relocalizing`, which it leaves only by
    /// tracking normally again; it never says it has failed.
    public let relocalizing: Bool

    public init(timestamp: Double, image: CVPixelBuffer, transform: simd_float4x4, lens: Lens, tracking: TrackingState,
                depth: DepthSample? = nil, people: CVPixelBuffer? = nil, sceneDepth: CVPixelBuffer? = nil,
                trackingDetail: String? = nil, relocalizing: Bool = false) {
        self.timestamp = timestamp
        self.image = image
        self.transform = transform
        self.lens = lens
        self.tracking = tracking
        self.depth = depth
        self.people = people
        self.sceneDepth = sceneDepth
        self.trackingDetail = trackingDetail
        self.relocalizing = relocalizing
    }

    public var position: SIMD3<Float> { SIMD3(transform.columns.3.x, transform.columns.3.y, transform.columns.3.z) }
    public var rotation: simd_quatf { simd_quatf(transform) }
}

/// Where camera frames come from: ARKit on the phone, something made up in
/// tests and previews.
public protocol CameraSource: AnyObject, Sendable {
    /// Starts the camera. `handler` is called for every frame, on a queue
    /// of the source's own.
    func start(_ handler: @escaping @Sendable (CameraFrame) -> Void)
    func stop()
    /// Starts tracking afresh, from a clean map, so ARKit has no older map
    /// to snap back to after a pairing. It also ends a search
    /// for the old place that is still going on.
    func restartTracking()
    /// Starts the camera from a map `currentMap` gave, so that tracking
    /// finds its old place in the room (measured on an iPhone 15 Pro: in
    /// 2 s, within 1 cm once settled). The frames say `limited` until it has. False if the map
    /// could not be used: the camera then started as `start` does, in a
    /// world of its own, and the caller must not take it for the old one.
    func start(from map: Data, _ handler: @escaping @Sendable (CameraFrame) -> Void) -> Bool
    /// The map as it is now, for `start(from:)`; nil if the source keeps
    /// none or the map is not good enough yet. Answers on a queue of its own.
    func currentMap(_ done: @escaping @Sendable (Data?) -> Void)
}

/// A source that keeps no maps starts as it always does, and says so.
public extension CameraSource {
    func start(from map: Data, _ handler: @escaping @Sendable (CameraFrame) -> Void) -> Bool {
        start(handler)
        return false
    }
    func currentMap(_ done: @escaping @Sendable (Data?) -> Void) { done(nil) }
}
