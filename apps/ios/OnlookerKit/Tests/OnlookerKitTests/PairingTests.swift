import simd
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
    private func found(_ match: KeyFrameStore<Int>.Match) -> Int? {
        if case let .found(image, _) = match { return image }
        return nil
    }

    @Test func theImageNearestAPicturesMoment() {
        let store = KeyFrameStore<Int>(capacity: 4)
        // Nothing kept yet: the image is still to come.
        if case .wait = store.match(1.0) {} else { Issue.record("an empty store should say wait") }
        for (i, t) in [1.0, 1.0333, 1.0667, 1.1, 1.1333].enumerated() { store.add(i, at: t) }
        #expect(store.count == 4)
        #expect(found(store.match(1.0339)) == 1)
        // A picture's moment is up to half a headset frame from its key image.
        #expect(found(store.match(1.0667 + 0.0069)) == 2)
        #expect(found(store.match(1.1 - 0.0069)) == 3)
        if case let .found(_, time) = store.match(1.129) { #expect(time == 1.1333) } else { Issue.record("no match") }
        // Its image has not come yet: wait for it.
        if case .wait = store.match(1.1667) {} else { Issue.record("a later moment should wait") }
        // Pushed out long ago: no image.
        if case .none = store.match(0.9) {} else { Issue.record("an old moment should have no image") }
    }

    @Test func aSkippedKeyFrameLeavesAGap() {
        let store = KeyFrameStore<Int>(capacity: 8)
        // The key frame at 1.1 was never kept (its thread was busy).
        for (i, t) in [1.0, 1.0333, 1.0667, 1.1333, 1.1667].enumerated() { store.add(i, at: t) }
        if case .none = store.match(1.1) {} else { Issue.record("a picture for the skipped key frame has no image") }
        #expect(found(store.match(1.1333)) == 3)
    }
}

@Suite struct PoseStoreTests {
    @Test func theRotationOfAFramesTime() {
        let store = PoseStore(capacity: 3, tolerance: 0.001)
        let turns = (0..<4).map { simd_quatf(angle: Float($0) * 0.1, axis: [0, 1, 0]) }
        for (i, turn) in turns.enumerated() { store.add(turn, at: 2.0 + Double(i) / 60) }
        #expect(store.rotation(at: 2.0) == nil)                      // pushed out
        #expect(store.rotation(at: 2.0 + 2.0 / 60 + 0.0004) == turns[2])
        #expect(store.rotation(at: 2.0 + 2.5 / 60) == nil)           // no frame then
    }
}
