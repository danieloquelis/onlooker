import AVFoundation
import CoreVideo
import Foundation
import OnlookerCore
import Synchronization
import Testing
@testable import OnlookerKit

/// A camera that makes up grey frames at 60 a second, standing in one
/// place and turning about the vertical at `turning` radians a second.
private final class FakeCamera: CameraSource, @unchecked Sendable {
    let times = Mutex<[Double]>([])
    let restarts = Atomic<Int>(0)
    private let running = Atomic<Bool>(false)
    private let image: CVPixelBuffer
    private let turning: Float

    init(turning: Float = 0) {
        self.turning = turning
        var made: CVPixelBuffer?
        CVPixelBufferCreate(nil, 1920, 1440, kCVPixelFormatType_420YpCbCr8BiPlanarFullRange,
                            [kCVPixelBufferIOSurfacePropertiesKey: [:]] as CFDictionary, &made)
        image = made!
    }

    func start(_ handler: @escaping @Sendable (CameraFrame) -> Void) {
        running.store(true, ordering: .relaxed)
        let image = FrozenPixelBuffer(self.image)
        Thread.detachNewThread { [self] in
            while running.load(ordering: .relaxed) {
                let now = PhoneClock.now
                let first = times.withLock { list -> Double in list.append(now); return list[0] }
                let turn = simd_quatf(angle: turning * Float(now - first), axis: [0, 1, 0])
                handler(CameraFrame(
                    timestamp: now, image: image.buffer, transform: simd_float4x4(turn),
                    lens: Lens(focalLength: [1500, 1500], principalPoint: [960, 720], imageSize: [1920, 1440]),
                    tracking: .normal))
                Thread.sleep(forTimeInterval: 1.0 / 60)
            }
        }
    }

    func stop() { running.store(false, ordering: .relaxed) }
    func restartTracking() { restarts.add(1, ordering: .relaxed) }

    /// The times of the key frames made so far (every second frame).
    var keyTimes: [Double] { times.withLock { list in list.enumerated().filter { ($0.offset + 1) % 2 == 0 }.map(\.element) } }
}

private final class CountingSink: PictureSink, @unchecked Sendable {
    let shown = Atomic<Int>(0)
    func show(_ picture: CVPixelBuffer) { shown.add(1, ordering: .relaxed) }
}

private let repository = URL(fileURLWithPath: #filePath)
    .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
    .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()

/// Spike 5's recorded headset stream, as packets.
private func recordedPackets() throws -> [[UInt8]] {
    let stream = try [UInt8](Data(contentsOf: repository.appendingPathComponent(
        "spikes/05-hardware-encode/Captures/headset-stream.olv")))
    var packets: [[UInt8]] = []
    var offset = 0
    while offset + 24 <= stream.count {
        let size = (0..<4).reduce(0) { $0 | Int(stream[offset + 12 + $1]) << (8 * $1) }
        packets.append(Array(stream[offset..<offset + 24 + size]))
        offset += 24 + size
    }
    return packets
}

/// Stamps a packet as the headset does: the moment the picture stands for,
/// and how long before it the pose it was drawn from was taken, in tenths
/// of a millisecond (PROTOCOL.md, "Packet").
private func stamp(_ packet: inout [UInt8], moment: Double, poseTime: Double) {
    withUnsafeBytes(of: moment) { packet.replaceSubrange(16..<24, with: $0) }
    let age = UInt16(((moment - poseTime) * 10_000).rounded())
    packet[6] = UInt8(age & 255)
    packet[7] = UInt8(age >> 8)
}

/// The lines of one kind in a take log.
private func lines(_ kind: String, in log: TakeLog) throws -> [[String: Any]] {
    try String(contentsOf: log.url, encoding: .utf8).split(separator: "\n").compactMap { line in
        let value = try JSONSerialization.jsonObject(with: Data(line.utf8)) as? [String: Any]
        return value?["t"] as? String == kind ? value : nil
    }
}

@Suite(.serialized) struct LiveSessionTests {
    @Test func picturesArriveAndRecord() async throws {
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: folder) }
        // The phone turns 0.2 radians a second, as a slow pan by hand.
        let camera = FakeCamera(turning: 0.2), sink = CountingSink()
        let profile = try #require(PhoneProfile.profile(for: "iPhone16,1"))
        let log = try #require(TakeLog(folder: folder.appending(path: "Logs")))
        let session = try LiveSession(profile: profile, camera: camera, library: try MediaLibrary(folder: folder),
                                      sink: sink, take: log, controlPort: 48_810, videoPort: 48_811)
        session.start()
        defer { session.stop() }

        // Before any headset: the plain camera is shown.
        try await Task.sleep(for: .milliseconds(300))
        #expect(sink.shown.load(ordering: .relaxed) > 5)

        let code = PairingCode(host: "127.0.0.1", port: 48_810, key: "k", sizeMillimetres: 50)
        let headset = try HeadsetLink(pairing: code, videoPort: 48_811, now: PhoneClock.now)
        var opened = false
        for _ in 0..<200 where !opened {
            try headset.drainMessages(now: PhoneClock.now)
            opened = try headset.state().videoOpen && headset.state().hasDetails
            try await Task.sleep(for: .milliseconds(10))
        }
        #expect(opened)
        #expect(camera.restarts.load(ordering: .relaxed) == 1)   // the hello asked for a clean map

        session.startRecording()
        // Each packet re-stamped as the headset would: for a moment near a
        // key frame, drawn from an earlier pose. Every second one is for the
        // key frame the camera has not handed over yet, 4 ms before it is
        // due; a real picture gets to the phone before its camera image.
        let before = sink.shown.load(ordering: .relaxed)
        for (index, original) in try recordedPackets().enumerated() {
            var packet = original
            let key = try #require(camera.keyTimes.last)
            let step = camera.keyTimes.count > 1 ? key - camera.keyTimes[camera.keyTimes.count - 2] : 1.0 / 30
            stamp(&packet, moment: index % 2 == 0 ? key + 0.004 : key + step - 0.004, poseTime: key)
            try headset.sendVideo(packet)
            try headset.drainMessages(now: PhoneClock.now)
            try await Task.sleep(for: .milliseconds(33))
        }
        try await Task.sleep(for: .milliseconds(200))
        let composited = sink.shown.load(ordering: .relaxed) - before
        var aligned = false
        for await status in session.statuses {
            if status.aligned { aligned = true; break }
        }
        #expect(aligned)

        // The headset's pairing, from its pings, reaches the status.
        try headset.setPairing(HeadsetPairing(stage: .locked, locks: 1))
        var pairing: HeadsetPairing?
        for await status in session.statuses {
            try headset.drainMessages(now: PhoneClock.now)
            if let p = status.headsetPairing { pairing = p; break }
        }
        #expect(pairing == HeadsetPairing(stage: .locked, locks: 1))
        let video = await session.stopRecording()

        // 90 frames sent over 3 s; the plain camera stops once they arrive.
        #expect(composited >= 80)
        // What the take log says of them: each over the camera image nearest
        // its moment; those for the key frame still to come waited for it,
        // and were turned by what the phone turned in between (0.2 radians
        // a second over one key frame's time: about 0.4 degrees).
        let pictures = try lines("picture", in: log)
        #expect(pictures.count >= 80)
        var waited = 0, turned = 0
        for picture in pictures {
            let moment = try #require(picture["for"] as? Double), image = try #require(picture["image"] as? Double)
            #expect(abs(moment - image) < 0.012)
            let turn = try #require(picture["turn"] as? Double)
            if picture["turned"] as? Bool == true {
                turned += 1
                #expect(turn > 0.2 && turn < 0.8)
            } else {
                #expect(turn < 0.005)
            }
            if image > moment { waited += 1 }
        }
        #expect(waited >= 30 && turned >= 30)
        #expect(try lines("unmatched", in: log).count <= 5)
        #expect(try headset.state().poses > 100)
        let item = try #require(video)
        let duration = try await AVURLAsset(url: item.url).load(.duration).seconds
        #expect(duration > 2.5)
    }

    @Test func photoOfThePicture() async throws {
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: folder) }
        let profile = try #require(PhoneProfile.profile(for: "iPhone16,1"))
        let library = try MediaLibrary(folder: folder)
        let session = try LiveSession(profile: profile, camera: FakeCamera(), library: library, sink: CountingSink(),
                                      controlPort: 48_820, videoPort: 48_821)
        session.start()
        defer { session.stop() }
        let photo = await session.takePhoto()
        #expect(photo?.kind == .photo)
        #expect(library.items().count == 1)
    }
}

/// Calling the frame handler the way the camera source does must not go
/// deeper with every frame (FrameHandler; it did with a bare function).
@Suite struct FrameHandlerTests {
    @Test func callsDoNotGoDeeper() {
        let rooms = Mutex<[Int]>([])
        let held = Mutex<FrameHandler?>(FrameHandler { _ in
            let room = StackRoom.left()
            rooms.withLock { $0.append(room) }
        })
        var made: CVPixelBuffer?
        CVPixelBufferCreate(nil, 4, 4, kCVPixelFormatType_32BGRA, nil, &made)
        guard let image = made else { Issue.record("no buffer"); return }
        let frame = CameraFrame(timestamp: 0, image: image, transform: matrix_identity_float4x4,
                                lens: Lens(focalLength: [1, 1], principalPoint: [2, 2], imageSize: [4, 4]),
                                tracking: .normal)
        for _ in 0..<3000 {
            held.withLock { $0 }?(frame)
        }
        let all = rooms.withLock { $0 }
        // A bare function lost about 80 bytes a call: 240 KB over 3000.
        #expect(all.first! - all.last! < 1024)
    }
}

