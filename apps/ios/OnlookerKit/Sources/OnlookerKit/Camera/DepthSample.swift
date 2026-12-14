import CoreVideo

/// What else the camera can be asked for with each frame: who in the image
/// is a person, and how far away things are. Asked for only by the depth
/// experiment so far (docs/DESIGN.md, "Depth: the first experiment").
public struct CameraExtras: OptionSet, Sendable {
    public let rawValue: Int
    public init(rawValue: Int) { self.rawValue = rawValue }

    /// The person mask, with the depth the phone estimates for the people in it.
    public static let people = CameraExtras(rawValue: 1)
    /// The depth of the whole scene, from the phone's depth sensor.
    public static let scene = CameraExtras(rawValue: 2)

    /// "people", "scene" or "both", as a test run names them at launch.
    public init?(name: String) {
        switch name {
        case "people": self = .people
        case "scene": self = .scene
        case "both": self = [.people, .scene]
        default: return nil
        }
    }
}

/// Numbers about one frame's person mask and depth: what the experiment
/// logs. The buffers themselves are not kept.
public struct DepthSample: Sendable, Equatable {
    /// The person mask's size in pixels, and the share of it that is a person.
    public var maskWidth = 0, maskHeight = 0
    public var personShare: Double?
    /// The phone's estimate of how far the people are, in metres: the
    /// median over the mask.
    public var personDepth: Double?
    /// The scene depth's size in pixels.
    public var sceneWidth = 0, sceneHeight = 0
    /// The scene depth at the middle of the image, in metres.
    public var sceneCentre: Double?
    /// The shares of the scene depth the sensor is sure of, and half sure of.
    public var sceneSure: Double?, sceneHalfSure: Double?
    /// The scene depth where the mask says person, in metres (median): the
    /// same people by the other measure. Only when the two have one size.
    public var sceneAtPeople: Double?

    public init() {}

    /// Every `step`th pixel is read: enough for shares and medians, and cheap.
    public init(mask: CVPixelBuffer?, peopleDepth: CVPixelBuffer?, scene: CVPixelBuffer?, confidence: CVPixelBuffer?,
                step: Int = 2) {
        var person: [Bool] = []
        if let mask {
            maskWidth = CVPixelBufferGetWidth(mask)
            maskHeight = CVPixelBufferGetHeight(mask)
            person = Self.bytes(mask, step: step).map { $0 > 127 }
            if !person.isEmpty { personShare = Double(person.count(where: { $0 })) / Double(person.count) }
        }
        if let peopleDepth, CVPixelBufferGetWidth(peopleDepth) == maskWidth, CVPixelBufferGetHeight(peopleDepth) == maskHeight {
            let depths = Self.floats(peopleDepth, step: step)
            personDepth = Self.median(zip(depths, person).filter { $0.1 && $0.0.isFinite && $0.0 > 0 }.map(\.0))
        }
        if let scene {
            sceneWidth = CVPixelBufferGetWidth(scene)
            sceneHeight = CVPixelBufferGetHeight(scene)
            let depths = Self.floats(scene, step: step)
            let columns = (sceneWidth + step - 1) / step, rows = (sceneHeight + step - 1) / step
            if depths.count == columns * rows, !depths.isEmpty {
                let centre = depths[(rows / 2) * columns + columns / 2]
                if centre.isFinite, centre > 0 { sceneCentre = Double(centre) }
            }
            if sceneWidth == maskWidth, sceneHeight == maskHeight, depths.count == person.count {
                sceneAtPeople = Self.median(zip(depths, person).filter { $0.1 && $0.0.isFinite && $0.0 > 0 }.map(\.0))
            }
        }
        if let confidence {
            // ARConfidenceLevel: 0 low, 1 medium, 2 high.
            let levels = Self.bytes(confidence, step: step)
            if !levels.isEmpty {
                sceneSure = Double(levels.count(where: { $0 == 2 })) / Double(levels.count)
                sceneHalfSure = Double(levels.count(where: { $0 == 1 })) / Double(levels.count)
            }
        }
    }

    private static func median(_ values: [Float]) -> Double? {
        guard !values.isEmpty else { return nil }
        return Double(values.sorted()[values.count / 2])
    }

    /// Every `step`th pixel of every `step`th row of a one-byte buffer.
    static func bytes(_ buffer: CVPixelBuffer, step: Int) -> [UInt8] { read(buffer, step: step, as: UInt8.self) }

    /// The same of a buffer of 32-bit floats.
    static func floats(_ buffer: CVPixelBuffer, step: Int) -> [Float] { read(buffer, step: step, as: Float.self) }

    private static func read<T>(_ buffer: CVPixelBuffer, step: Int, as: T.Type) -> [T] {
        CVPixelBufferLockBaseAddress(buffer, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(buffer, .readOnly) }
        guard let base = CVPixelBufferGetBaseAddress(buffer), step > 0 else { return [] }
        let width = CVPixelBufferGetWidth(buffer), height = CVPixelBufferGetHeight(buffer)
        let stride = CVPixelBufferGetBytesPerRow(buffer)
        guard stride >= width * MemoryLayout<T>.stride else { return [] }
        var out: [T] = []
        out.reserveCapacity((width / step + 1) * (height / step + 1))
        for y in Swift.stride(from: 0, to: height, by: step) {
            let row = (base + y * stride).assumingMemoryBound(to: T.self)
            for x in Swift.stride(from: 0, to: width, by: step) { out.append(row[x]) }
        }
        return out
    }
}
