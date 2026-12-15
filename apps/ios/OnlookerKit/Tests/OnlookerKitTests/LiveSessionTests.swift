import AVFoundation
import CoreVideo
import Foundation
import OnlookerCore
import Synchronization
import Testing
@testable import OnlookerKit

/// A camera that makes up grey frames, 60 a second unless told, standing in one
/// place and turning about the vertical at `turning` radians a second.
private final class FakeCamera: CameraSource, @unchecked Sendable {
    let times = Mutex<[Double]>([])
    let restarts = Atomic<Int>(0)
    private let running = Atomic<Bool>(false)
    private let image: CVPixelBuffer
    private let turning: Float
    private let rate: Double

    /// `rate`: frames a second.
    init(turning: Float = 0, rate: Double = 60) {
        self.turning = turning
        self.rate = rate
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
                Thread.sleep(forTimeInterval: 1.0 / rate)
            }
        }
    }

    func stop() { running.store(false, ordering: .relaxed) }
    func restartTracking() { restarts.add(1, ordering: .relaxed) }

    /// The times of the key frames made so far: by the session's rule, a
    /// frame at least `Tuning.keyFrameDue` after the last key frame.
    var keyTimes: [Double] {
        times.withLock { list in
            var keys: [Double] = []
            for time in list where time - (keys.last ?? -.infinity) >= Tuning.keyFrameDue { keys.append(time) }
            return keys
        }
    }
}

/// A microphone that makes up a quiet tone: one channel, 48,000 samples a
/// second, a block every tenth of a second, as the phone's gives them.
private final class FakeMicrophone: MicrophoneSource, @unchecked Sendable {
    let starts = Atomic<Int>(0), stops = Atomic<Int>(0)
    private let running = Atomic<Bool>(false)
    let inputLatency = 0.005

    func start(_ handler: @escaping @Sendable (MicrophoneBlock) -> Void) {
        // Asked again while it listens: nothing new starts.
        guard !running.exchange(true, ordering: .relaxed) else { return }
        starts.add(1, ordering: .relaxed)
        Thread.detachNewThread { [self] in
            let format = SoundFormat(rate: 48000, channels: 1)
            var sent = 0
            let began = PhoneClock.now
            while running.load(ordering: .relaxed) {
                var samples = Data(capacity: 9600)
                for i in 0..<4800 {
                    let v = Int16(4000 * sin(2 * Double.pi * 440 * Double(sent * 4800 + i) / 48000))
                    withUnsafeBytes(of: v.littleEndian) { samples.append(contentsOf: $0) }
                }
                // Handed over once its last sample has been heard.
                let time = began + Double(sent) * 0.1
                Thread.sleep(forTimeInterval: max(time + 0.1 - PhoneClock.now, 0))
                handler(MicrophoneBlock(samples: samples, format: format, time: time))
                sent += 1
            }
        }
    }

    func stop() {
        if running.exchange(false, ordering: .relaxed) { stops.add(1, ordering: .relaxed) }
    }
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
    // Held to what the field can carry: on a busy Mac the test's times can
    // come out of order, and a conversion that does not fit stops the run.
    let age = UInt16(min(max(((moment - poseTime) * 10_000).rounded(), 0), 65_535))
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

    /// The person's choice of sound: the headset is told whether its sound
    /// is wanted, the microphone listens only when chosen and allowed, and
    /// a recording with the phone's sound alone has it in the file.
    @Test func theSoundChoiceReachesTheHeadsetAndTheMicrophone() async throws {
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: folder) }
        let microphone = FakeMicrophone()
        let profile = try #require(PhoneProfile.profile(for: "iPhone16,1"))
        let log = try #require(TakeLog(folder: folder.appending(path: "Logs")))
        let session = try LiveSession(profile: profile, camera: FakeCamera(), microphone: microphone,
                                      library: try MediaLibrary(folder: folder), sink: CountingSink(), take: log,
                                      controlPort: 48_830, videoPort: 48_831)
        session.start()
        defer { session.stop() }
        let code = PairingCode(host: "127.0.0.1", port: 48_830, key: "k", sizeMillimetres: 50)
        let headset = try HeadsetLink(pairing: code, videoPort: 48_831, now: PhoneClock.now)
        /// Waits up to three seconds for the headset's side to say so.
        func headsetSays(_ wanted: @escaping (HeadsetLink.State) -> Bool) async throws -> Bool {
            for _ in 0..<300 {
                try headset.drainMessages(now: PhoneClock.now)
                if try wanted(headset.state()) { return true }
                try await Task.sleep(for: .milliseconds(10))
            }
            return false
        }
        // Both, by default; the microphone not allowed yet.
        #expect(try await headsetSays { $0.hasDetails && $0.videoOpen && $0.takesSound })
        #expect(microphone.starts.load(ordering: .relaxed) == 0)

        session.setSound(.both, microphoneAllowed: true)
        try await Task.sleep(for: .milliseconds(200))
        #expect(microphone.starts.load(ordering: .relaxed) == 1)

        // The headset's drawn hands: in the picture unless the person says
        // not, and the headset hears of a change without a new pairing.
        #expect(try headset.state().withoutHands == false)
        session.setHeadsetHands(shown: false)
        #expect(try await headsetSays { $0.withoutHands && $0.takesSound })
        session.setHeadsetHands(shown: true)
        #expect(try await headsetSays { !$0.withoutHands })

        // The phone alone: the headset hears of it without a new pairing.
        session.setSound(.phone, microphoneAllowed: true)
        #expect(try await headsetSays { !$0.takesSound })
        try await Task.sleep(for: .milliseconds(300))   // a block from the microphone, so its format is known
        session.startRecording()
        try await Task.sleep(for: .seconds(1))
        let video = try #require(await session.stopRecording())
        let asset = AVURLAsset(url: video.url)
        let sound = try #require(try await asset.loadTracks(withMediaType: .audio).first)
        let description = try #require(try await sound.load(.formatDescriptions).first)
        let basic = try #require(CMAudioFormatDescriptionGetStreamBasicDescription(description)?.pointee)
        #expect(basic.mSampleRate == 48000 && basic.mChannelsPerFrame == 1)
        #expect(try await sound.load(.timeRange).duration.seconds > 0.7)
        let record = try #require(try lines("record", in: log).first)
        #expect(record["sources"] as? String == "phone" && record["microphone"] as? Bool == true)
        #expect(record["soundRate"] as? Int == 48000)
        #expect(microphone.starts.load(ordering: .relaxed) == 1)

        // The headset alone: the microphone stops listening.
        session.setSound(.headset, microphoneAllowed: true)
        #expect(try await headsetSays { $0.takesSound })
        #expect(microphone.stops.load(ordering: .relaxed) == 1)
        // Chosen but not allowed: it stays off.
        session.setSound(.both, microphoneAllowed: false)
        try await Task.sleep(for: .milliseconds(200))
        #expect(microphone.starts.load(ordering: .relaxed) == 1)
    }

    /// A camera slowed to 30 frames a second still gives a key frame every
    /// thirtieth of a second: every frame. At 60, every second one.
    @Test(arguments: [30.0, 60.0]) func keyFramesAreAThirtiethApart(rate: Double) async throws {
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: folder) }
        let profile = try #require(PhoneProfile.profile(for: "iPhone16,1"))
        let port = rate == 30 ? 48_840 : 48_842
        let session = try LiveSession(profile: profile, camera: FakeCamera(rate: rate),
                                      library: try MediaLibrary(folder: folder), sink: CountingSink(),
                                      controlPort: port, videoPort: port + 1)
        session.start()
        defer { session.stop() }
        let code = PairingCode(host: "127.0.0.1", port: port, key: "k", sizeMillimetres: 50)
        let headset = try HeadsetLink(pairing: code, videoPort: port + 1, now: PhoneClock.now)
        var poses = 0, keys = 0
        let began = PhoneClock.now
        while PhoneClock.now - began < 2 {
            let got = try headset.drainPoses(now: PhoneClock.now)
            poses += got.poses
            keys += got.keys
            try await Task.sleep(for: .milliseconds(10))
        }
        // The made-up camera sleeps between frames, so it is a little slow.
        #expect(Double(poses) > rate * 1.5)
        if rate == 30 {
            #expect(keys == poses)
        } else {
            #expect(abs(Double(keys) - Double(poses) / 2) <= Double(poses) * 0.1)
        }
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

