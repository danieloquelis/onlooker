import CoreVideo
import OnlookerCore

/// What the rule of depth had to work with in one picture, for the take
/// log (docs/DESIGN.md, "Depth"): at the places the camera's mask calls a
/// person, how far the phone measures them and how far the frame says its
/// content is. The rule's margin is to be set from these.
///
/// Counted on the phone's depth map, one value for each of its pixels. The
/// content's distance is read at the same place of the picture as it
/// came, not moved by the picture's correction: right while the phone
/// turns little, and a measurement only.
public struct DepthAgreement: Equatable, Sendable {
    /// Places of the depth map the mask calls a person.
    public let people: Int
    /// Of those, where the phone has a depth.
    public let measured: Int
    /// Of those, where the frame gives its content a distance.
    public let withContent: Int
    /// There: the phone's depth and the content's distance, medians, metres.
    public let real, content: Float
    /// There: how much farther the content is than the person, metres, at
    /// 5, 25, 50, 75 and 95 in 100. Below zero, the content is nearer.
    public let behind: [Float]
    /// Places where the rule shows the person in front of content (more
    /// than half shown). What the picture should have: `Compositor.Seen`
    /// counts the same in what Core Image made.
    public let front: Int
    /// The same wherever the phone has a depth, person or not: the rule
    /// alone, without the mask.
    public let frontAnywhere: Int
    /// Over the whole map, not only at people: the phone's depth, metres,
    /// and the content's level, means. For the same comparison.
    public let meanReal, meanLevel: Float

    /// Nil when a buffer is not what it should be. With no place to count,
    /// the medians are 0 and `behind` is empty.
    public static func measure(video: CVPixelBuffer, people: CVPixelBuffer, depth: CVPixelBuffer,
                               rule: DepthRule = .core) -> DepthAgreement? {
        guard CVPixelBufferGetPixelFormatType(depth) == kCVPixelFormatType_DepthFloat32,
              CVPixelBufferGetPixelFormatType(people) == kCVPixelFormatType_OneComponent8,
              CVPixelBufferGetPlaneCount(video) == 2 else { return nil }
        for buffer in [video, people, depth] { CVPixelBufferLockBaseAddress(buffer, .readOnly) }
        defer { for buffer in [video, people, depth] { CVPixelBufferUnlockBaseAddress(buffer, .readOnly) } }
        guard let levels = CVPixelBufferGetBaseAddressOfPlane(video, 1)?.assumingMemoryBound(to: UInt8.self),
              let mask = CVPixelBufferGetBaseAddress(people)?.assumingMemoryBound(to: UInt8.self),
              let metres = CVPixelBufferGetBaseAddress(depth) else { return nil }
        let levelStride = CVPixelBufferGetBytesPerRowOfPlane(video, 1)
        // The alpha half's rows are the lower half of the plane; the
        // distance is the first of each pair.
        let pairs = CVPixelBufferGetWidthOfPlane(video, 1), rows = CVPixelBufferGetHeightOfPlane(video, 1) / 2
        let maskStride = CVPixelBufferGetBytesPerRow(people)
        let maskWidth = CVPixelBufferGetWidth(people), maskHeight = CVPixelBufferGetHeight(people)
        let depthStride = CVPixelBufferGetBytesPerRow(depth)
        let width = CVPixelBufferGetWidth(depth), height = CVPixelBufferGetHeight(depth)
        guard pairs > 0, rows > 0, width > 0, height > 0, maskWidth > 0, maskHeight > 0 else { return nil }

        var count = 0, measured = 0
        var realSum: Float = 0, levelSum: Float = 0
        var anywhere = 0
        var reals: [Float] = [], contents: [Float] = [], behind: [Float] = []
        for y in 0..<height {
            let row = (metres + y * depthStride).assumingMemoryBound(to: Float32.self)
            let maskRow = y * maskHeight / height * maskStride
            let levelRow = (rows + y * rows / height) * levelStride
            for x in 0..<width {
                let real = row[x]
                let level = Float(levels[levelRow + 2 * (x * pairs / width)])
                realSum += real
                levelSum += level
                if real > 0, level < rule.farLevel - rule.farSlack,
                   DepthRule.metres(level: level) - real - rule.margin > rule.ramp / 2 { anywhere += 1 }
                guard mask[maskRow + x * maskWidth / width] > 127 else { continue }
                count += 1
                guard real > 0 else { continue }
                measured += 1
                guard level < rule.farLevel - rule.farSlack else { continue }
                let content = DepthRule.metres(level: level)
                reals.append(real)
                contents.append(content)
                behind.append(content - real)
            }
        }
        func at(_ values: [Float], _ share: Float) -> Float {
            values.isEmpty ? 0 : values[min(values.count - 1, Int(Float(values.count) * share))]
        }
        reals.sort(); contents.sort(); behind.sort()
        let places = Float(width * height)
        return DepthAgreement(people: count, measured: measured, withContent: behind.count,
                              real: at(reals, 0.5), content: at(contents, 0.5),
                              behind: behind.isEmpty ? [] : [0.05, 0.25, 0.5, 0.75, 0.95].map { at(behind, $0) },
                              front: behind.count { $0 - rule.margin > rule.ramp / 2 },
                              frontAnywhere: anywhere,
                              meanReal: realSum / places, meanLevel: levelSum / places)
    }
}
