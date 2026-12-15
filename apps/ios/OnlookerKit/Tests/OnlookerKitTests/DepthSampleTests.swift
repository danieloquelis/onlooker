import CoreVideo
import Testing
@testable import OnlookerKit

/// The numbers the take log keeps of depth, from buffers made up here.
struct DepthSampleTests {
    private func buffer(_ format: OSType, width: Int, height: Int) throws -> CVPixelBuffer {
        var made: CVPixelBuffer?
        CVPixelBufferCreate(nil, width, height, format, nil, &made)
        return try #require(made)
    }

    private func fill<T>(_ buffer: CVPixelBuffer, _ value: (Int, Int) -> T) {
        CVPixelBufferLockBaseAddress(buffer, [])
        defer { CVPixelBufferUnlockBaseAddress(buffer, []) }
        let base = CVPixelBufferGetBaseAddress(buffer)!, stride = CVPixelBufferGetBytesPerRow(buffer)
        for y in 0..<CVPixelBufferGetHeight(buffer) {
            let row = (base + y * stride).assumingMemoryBound(to: T.self)
            for x in 0..<CVPixelBufferGetWidth(buffer) { row[x] = value(x, y) }
        }
    }

    /// A person in the left quarter at 2 m by the phone's estimate and
    /// 2.1 m by the sensor, a wall at 4 m behind, the sensor sure of the
    /// top half.
    @Test func sharesAndMedians() throws {
        let width = 256, height = 192
        let mask = try buffer(kCVPixelFormatType_OneComponent8, width: width, height: height)
        let people = try buffer(kCVPixelFormatType_DepthFloat32, width: width, height: height)
        let scene = try buffer(kCVPixelFormatType_DepthFloat32, width: width, height: height)
        let confidence = try buffer(kCVPixelFormatType_OneComponent8, width: width, height: height)
        fill(mask) { x, _ in UInt8(x < width / 4 ? 255 : 0) }
        fill(people) { x, _ in Float(x < width / 4 ? 2.0 : 0) }
        fill(scene) { x, _ in Float(x < width / 4 ? 2.1 : 4.0) }
        fill(confidence) { _, y in UInt8(y < height / 2 ? 2 : 1) }

        let sample = DepthSample(mask: mask, peopleDepth: people, scene: scene, confidence: confidence)
        #expect(sample.maskWidth == width && sample.maskHeight == height)
        #expect(sample.sceneWidth == width && sample.sceneHeight == height)
        #expect(abs(try #require(sample.personShare) - 0.25) < 0.01)
        #expect(abs(try #require(sample.personDepth) - 2.0) < 1e-5)
        #expect(abs(try #require(sample.sceneAtPeople) - 2.1) < 1e-5)
        #expect(abs(try #require(sample.sceneCentre) - 4.0) < 1e-5)
        #expect(abs(try #require(sample.sceneSure) - 0.5) < 0.01)
        #expect(abs(try #require(sample.sceneHalfSure) - 0.5) < 0.01)
    }

    /// Nobody in the image, and a camera that gives no depth: no medians,
    /// and nothing made up.
    @Test func nothingWhereThereIsNothing() throws {
        let mask = try buffer(kCVPixelFormatType_OneComponent8, width: 64, height: 48)
        fill(mask) { _, _ in UInt8(0) }
        let sample = DepthSample(mask: mask, peopleDepth: nil, scene: nil, confidence: nil)
        #expect(sample.personShare == 0)
        #expect(sample.personDepth == nil && sample.sceneCentre == nil && sample.sceneAtPeople == nil)
        #expect(sample.sceneSure == nil && sample.sceneWidth == 0)
        #expect(DepthSample(mask: nil, peopleDepth: nil, scene: nil, confidence: nil) == DepthSample())
    }

    @Test func extrasByName() {
        #expect(CameraExtras(name: "people") == .people)
        #expect(CameraExtras(name: "scene") == .scene)
        #expect(CameraExtras(name: "both") == [.people, .scene])
        #expect(CameraExtras(name: "everything") == nil)
    }
}
