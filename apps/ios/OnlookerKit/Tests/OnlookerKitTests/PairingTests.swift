import CoreImage
import OnlookerCore
import Testing
@testable import OnlookerKit

@Suite struct PairingTests {
    /// The matrix drawn as an image reads back as the same text.
    @Test func qrReadsBack() throws {
        let text = try PairingCode(host: "192.168.1.20", key: SessionKey.make(), sizeMillimetres: 50).url()
        let matrix = try #require(QRMatrix(text))
        let scale = 8, quiet = 4
        let side = (matrix.size + 2 * quiet) * scale
        var pixels = [UInt8](repeating: 255, count: side * side)
        for r in 0..<matrix.size { for c in 0..<matrix.size where matrix[r, c] {
            for y in 0..<scale { for x in 0..<scale {
                pixels[((r + quiet) * scale + y) * side + (c + quiet) * scale + x] = 0
            } }
        } }
        let image = CIImage(bitmapData: Data(pixels), bytesPerRow: side, size: CGSize(width: side, height: side),
                            format: .L8, colorSpace: CGColorSpaceCreateDeviceGray())
        let detector = try #require(CIDetector(ofType: CIDetectorTypeQRCode, context: nil, options: nil))
        let found = detector.features(in: image).compactMap { ($0 as? CIQRCodeFeature)?.messageString }
        #expect(found == [text])
    }

    @Test func privateAddresses() {
        #expect(LocalNetwork.isPrivate("192.168.0.10"))
        #expect(LocalNetwork.isPrivate("10.0.0.2"))
        #expect(LocalNetwork.isPrivate("172.20.1.1"))
        #expect(!LocalNetwork.isPrivate("172.32.1.1"))
        #expect(!LocalNetwork.isPrivate("100.64.0.1"))
        #expect(!LocalNetwork.isPrivate("not an address"))
    }

    @Test func keysDiffer() {
        let a = SessionKey.make(), b = SessionKey.make()
        #expect(a.count == 16 && a != b)
    }
}

@Suite struct TrackingEpochTests {
    @Test func steadyMotionIsNoBreak() {
        var epoch = TrackingEpoch()
        for i in 0..<60 { #expect(epoch.add([Float(i) * 0.01, 1, 0], trackingNormally: true) == nil) }
        #expect(epoch.epoch == 0)
    }

    @Test func suddenStepIsAJump() throws {
        var epoch = TrackingEpoch()
        for i in 0..<10 { _ = epoch.add([Float(i) * 0.01, 1, 0], trackingNormally: true) }
        let step = epoch.add([0.09 + 0.05, 1, 0], trackingNormally: true)
        guard case let .jump(size) = try #require(step) else { Issue.record("not a jump"); return }
        #expect(abs(size - 0.04) < 0.001)
        #expect(epoch.epoch == 1 && epoch.breaks == 1)
    }

    @Test func restartStartsANewEpoch() {
        var epoch = TrackingEpoch()
        _ = epoch.add([0, 0, 0], trackingNormally: true)
        epoch.restart()
        // The first position after a restart has nothing to compare with.
        #expect(epoch.add([5, 5, 5], trackingNormally: true) == nil)
        #expect(epoch.epoch == 1 && epoch.breaks == 0)
    }

    /// ARKit settling while limited: positions all over the place, one break
    /// when it comes back, not one per step.
    @Test func limitedSpellIsOneBreak() {
        var epoch = TrackingEpoch()
        for i in 0..<10 { _ = epoch.add([Float(i) * 0.01, 1, 0], trackingNormally: true) }
        for i in 0..<20 { #expect(epoch.add([Float(i % 3) * 0.3, 1, 0], trackingNormally: false) == nil) }
        #expect(epoch.add([1, 1, 0], trackingNormally: true) == .resumed)
        #expect(epoch.add([1.01, 1, 0], trackingNormally: true) == nil)
        #expect(epoch.epoch == 1)
    }

    /// Limited from the start (ARKit initialising) is not a break: there was
    /// nothing to break from. The same after a restart.
    @Test func limitedAtTheStartIsNoBreak() {
        var epoch = TrackingEpoch()
        for _ in 0..<20 { _ = epoch.add([0.5, 0, 0], trackingNormally: false) }
        #expect(epoch.add([0, 0, 0], trackingNormally: true) == nil)
        epoch.restart()
        for _ in 0..<20 { _ = epoch.add([0.5, 0, 0], trackingNormally: false) }
        #expect(epoch.add([0, 0, 0], trackingNormally: true) == nil)
        #expect(epoch.epoch == 1)
    }
}

@Suite struct KeyFrameStoreTests {
    @Test func matchesWithinTolerance() {
        let store = KeyFrameStore<Int>(capacity: 3, tolerance: 0.002)
        for (i, t) in [1.0, 1.033, 1.066, 1.1].enumerated() { store.add(i, at: t) }
        #expect(store.count == 3)
        #expect(store.image(at: 1.0) == nil)         // pushed out
        #expect(store.image(at: 1.0331) == 1)
        #expect(store.image(at: 1.1) == 3)
        #expect(store.image(at: 1.05) == nil)        // no key frame then
    }
}
