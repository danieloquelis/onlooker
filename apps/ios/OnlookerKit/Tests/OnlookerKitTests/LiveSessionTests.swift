import AVFoundation
import CoreVideo
import Foundation
import OnlookerCore
import Synchronization
import Testing
@testable import OnlookerKit

/// A camera that makes up grey frames, 60 a second unless told, standing in one
/// place and turning about the vertical at `turning` radians a second.
///
/// It can do what ARKit does with a map:
/// look for its place and find it, look and never find it, be taken away
/// and come back looking, and fail to read a kept map.
private final class FakeCamera: CameraSource, @unchecked Sendable {
    let times = Mutex<[Double]>([])
    let restarts = Atomic<Int>(0)
    private let running = Atomic<Bool>(false)
    private let image: CVPixelBuffer
    private let turning: Float
    private let rate: Double

    private let findsAfter: Double?
    private let mapUsable: Bool
    /// Looking for its place, and when it will find it (nil: never by itself).
    private let looking = Mutex<(on: Bool, until: Double?)>((false, nil))

    /// `rate`: frames a second. `findsAfter`: started from a kept map, the
    /// seconds before it finds its place; nil, it goes on looking, as ARKit
    /// does when it cannot. `mapUsable` false: a kept map that cannot be read.
    init(turning: Float = 0, rate: Double = 60, findsAfter: Double? = 0, mapUsable: Bool = true) {
        self.turning = turning
        self.rate = rate
        self.findsAfter = findsAfter
        self.mapUsable = mapUsable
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
                let relocalizing = looking.withLock { l -> Bool in
                    if l.on, let until = l.until, now >= until { l = (false, nil) }
                    return l.on
                }
                handler(CameraFrame(
                    timestamp: now, image: image.buffer, transform: simd_float4x4(turn),
                    lens: Lens(focalLength: [1500, 1500], principalPoint: [960, 720], imageSize: [1920, 1440]),
                    tracking: relocalizing ? .limited : .normal, relocalizing: relocalizing))
                Thread.sleep(forTimeInterval: 1.0 / rate)
            }
        }
    }

    func start(from map: Data, _ handler: @escaping @Sendable (CameraFrame) -> Void) -> Bool {
        if mapUsable { looking.withLock { $0 = (true, findsAfter.map { PhoneClock.now + $0 }) } }
        start(handler)
        return mapUsable
    }

    /// A map whenever asked, as ARKit gives once its map is good.
    func currentMap(_ done: @escaping @Sendable (Data?) -> Void) { done(Data([7, 7, 7])) }

    func stop() { running.store(false, ordering: .relaxed) }

    /// A fresh map tracks normally at once, and ends any search.
    func restartTracking() {
        restarts.add(1, ordering: .relaxed)
        looking.withLock { $0 = (false, nil) }
    }

    /// The camera was taken away and is back (the app was in the
    /// background): it looks for its place until `find`.
    func interrupt() { looking.withLock { $0 = (true, nil) } }
    func find() { looking.withLock { $0 = (false, nil) } }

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

/// The recorded headset stream, as packets.
private func recordedPackets() throws -> [[UInt8]] {
    let stream = try [UInt8](Data(contentsOf: repository.appendingPathComponent(
        "core/tests/data/headset-stream.olv")))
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

/// The next status that fits, taking statuses as they come (two a second)
/// for `seconds` at most; nil if none did. `pump` runs before each.
private func status(_ statuses: inout AsyncStream<LiveStatus>.Iterator, within seconds: Double,
                    pump: () throws -> Void = {}, where fits: (LiveStatus) -> Bool) async throws -> LiveStatus? {
    let began = PhoneClock.now
    while PhoneClock.now - began < seconds {
        try pump()
        if let status = await statuses.next(), fits(status) { return status }
    }
    return nil
}

/// What a headset of protocol version 1 sends: its marker, then bytes this
/// version cannot open.
private func sendVersion1Datagram(to port: Int) {
    let fd = socket(AF_INET, SOCK_DGRAM, 0)
    defer { close(fd) }
    var to = sockaddr_in()
    to.sin_family = sa_family_t(AF_INET)
    to.sin_port = in_port_t(port).bigEndian
    to.sin_addr.s_addr = inet_addr("127.0.0.1")
    let bytes = Array("OLC1".utf8) + [UInt8](repeating: 0, count: 76)
    _ = withUnsafePointer(to: &to) {
        $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
            sendto(fd, bytes, bytes.count, 0, $0, socklen_t(MemoryLayout<sockaddr_in>.size))
        }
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
                                      sink: sink, take: log, keeper: PairingInMemory(KeptPairing(key: "k")),
                                      controlPort: 48_810, videoPort: 48_811)
        session.start()
        defer { session.stop() }

        // Before any headset: the plain camera is shown.
        try await Task.sleep(for: .milliseconds(300))
        #expect(sink.shown.load(ordering: .relaxed) > 5)

        let code = PairingCode(host: "127.0.0.1", port: 48_810, key: "k", sizeMillimetres: 50)
        let headset = try HeadsetLink(pairing: code, videoPort: 48_811, cipher: .builtin, now: PhoneClock.now)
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
        // Pictures alone are not a pairing: the headset has not said it is
        // lined up with this world, so the code stays.
        var statuses = session.statuses.makeAsyncIterator()
        #expect(await statuses.next()?.stage == .code)

        // The headset's pairing, from its pings, reaches the status, and
        // its word that the lock is for this world ends the code.
        let world = try headset.state().world
        try headset.setPairing(HeadsetPairing(stage: .locked, locks: 1, world: world))
        let paired = try await status(&statuses, within: 3, pump: { try headset.drainMessages(now: PhoneClock.now) }) {
            $0.stage != .code
        }
        #expect(paired?.headsetPairing == HeadsetPairing(stage: .locked, locks: 1, world: world))
        #expect(paired?.stage == .connecting || paired?.stage == .receiving)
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
                                      keeper: PairingInMemory(KeptPairing(key: "k")), controlPort: 48_830, videoPort: 48_831)
        session.start()
        defer { session.stop() }
        let code = PairingCode(host: "127.0.0.1", port: 48_830, key: "k", sizeMillimetres: 50)
        let headset = try HeadsetLink(pairing: code, videoPort: 48_831, cipher: .builtin, now: PhoneClock.now)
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
                                      keeper: PairingInMemory(KeptPairing(key: "k")), controlPort: port, videoPort: port + 1)
        session.start()
        defer { session.stop() }
        let code = PairingCode(host: "127.0.0.1", port: port, key: "k", sizeMillimetres: 50)
        let headset = try HeadsetLink(pairing: code, videoPort: port + 1, cipher: .builtin, now: PhoneClock.now)
        var poses = 0, keys = 0
        let began = PhoneClock.now
        while PhoneClock.now - began < 2 {
            let got = try headset.drainPoses(now: PhoneClock.now)
            poses += got.poses
            keys += got.keys
            try await Task.sleep(for: .milliseconds(10))
        }
        // The made-up camera sleeps between frames, so it is a little slow.
        #expect(Double(poses) > rate * 1.5, "\(poses) poses, \(keys) key poses in 2 s")
        if rate == 30 {
            #expect(keys == poses)
        } else {
            #expect(abs(Double(keys) - Double(poses) / 2) <= Double(poses) * 0.1)
        }
    }

    // Coming back (PROTOCOL.md, "Keeping a pairing" and "What the phone
    // shows"). Each of these once failed, on the devices or by reading the
    // code.

    /// A session with what a kept pairing leaves behind, and a headset that
    /// comes back to it.
    private func keptSession(camera: FakeCamera, keeper: PairingInMemory, port: Int) throws -> LiveSession {
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        let profile = try #require(PhoneProfile.profile(for: "iPhone16,1"))
        return try LiveSession(profile: profile, camera: camera, library: try MediaLibrary(folder: folder),
                               sink: CountingSink(), keeper: keeper, controlPort: port, videoPort: port + 1)
    }

    private func kept(world: String) -> PairingInMemory {
        PairingInMemory(KeptPairing(key: "k", world: world), map: Data([1, 2, 3]))
    }

    private func comingBack(to port: Int) throws -> HeadsetLink {
        try HeadsetLink(pairing: PairingCode(host: "127.0.0.1", port: port, key: "k", sizeMillimetres: 50),
                        videoPort: port + 1, resumed: true, cipher: .builtin, now: PhoneClock.now)
    }

    /// The app starts again with a kept pairing: the same key, the kept
    /// world in its details, never the code; finding the room first, with
    /// poses that say `limited` until the tracker has found its place.
    @Test func aKeptPairingComesBackWithoutTheCode() async throws {
        let profile = try #require(PhoneProfile.profile(for: "iPhone16,1"))
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: folder) }
        // The first run makes a key and keeps it, and nothing else.
        let first = PairingInMemory()
        do {
            _ = try LiveSession(profile: profile, camera: FakeCamera(), library: try MediaLibrary(folder: folder),
                                sink: CountingSink(), keeper: first, controlPort: 48_852, videoPort: 48_853)
        }
        #expect(first.load()?.key.isEmpty == false && first.load()?.world == nil)

        let keeper = kept(world: "00000000000000aa")
        let session = try keptSession(camera: FakeCamera(findsAfter: 1.5), keeper: keeper, port: 48_850)
        var statuses = session.statuses.makeAsyncIterator()
        session.start()
        defer { session.stop() }
        #expect(await statuses.next()?.stage == .findingRoom)
        let seen = Mutex<[PhoneStage]>([])
        let watch = Task { [statuses] in
            var statuses = statuses
            while let status = await statuses.next() { seen.withLock { $0.append(status.stage) } }
        }
        defer { watch.cancel() }

        // A headset with the kept key hears the kept world, and says its
        // alignment is for it.
        let headset = try comingBack(to: 48_850)
        try headset.setDrawing(true)
        try headset.setPairing(HeadsetPairing(stage: .locked, locks: 1, world: "00000000000000aa"))
        var normal = 0, limited = 0
        let began = PhoneClock.now
        while PhoneClock.now - began < 3 {
            let got = try headset.drainPoses(now: PhoneClock.now)
            normal += got.normal
            limited += got.poses - got.normal
            try await Task.sleep(for: .milliseconds(20))
        }
        #expect(try headset.state().world == "00000000000000aa")
        // Looking for 1.5 s, then found: limited until then, then normal.
        #expect(limited > 50 && normal > 50)
        let stages = seen.withLock { $0 }
        // The mark while it looks; then the headset is waited for, with no
        // pictures yet in this test. Never the code.
        #expect(!stages.contains(.code), "\(stages)")
        #expect(stages.first == .findingRoom && stages.last == .connecting, "\(stages)")
    }

    /// A map alone is not a pairing. A phone that was never paired kept its
    /// map and came back to a loading mark and no code.
    @Test func aMapIsKeptOnlyOnceAHeadsetIsLinedUp() async throws {
        let keeper = PairingInMemory(KeptPairing(key: "k"))
        let session = try keptSession(camera: FakeCamera(), keeper: keeper, port: 48_860)
        var statuses = session.statuses.makeAsyncIterator()
        session.start()
        defer { session.stop() }
        // Tracking normally, with a map to give, and nobody paired: nothing kept.
        try await Task.sleep(for: .milliseconds(1500))
        #expect(keeper.load()?.world == nil && keeper.loadMap() == nil)
        #expect(await statuses.next()?.stage == .code)

        // A headset that is there and silent about its pairing changes nothing.
        let headset = try comingBack(to: 48_860)
        let still = try await status(&statuses, within: 1.5, pump: { try headset.drainMessages(now: PhoneClock.now) }) {
            $0.stage != .code
        }
        #expect(still == nil)
        #expect(keeper.load()?.world == nil)

        // Lined up with this world: the pairing is on record, and its map kept.
        let world = try headset.state().world
        try headset.setDrawing(true)
        try headset.setPairing(HeadsetPairing(stage: .locked, locks: 1, world: world))
        let paired = try await status(&statuses, within: 3, pump: { try headset.drainMessages(now: PhoneClock.now) }) {
            $0.stage == .connecting
        }
        #expect(paired != nil)
        try await Task.sleep(for: .milliseconds(1200))
        #expect(keeper.load()?.world == world && keeper.loadMap() == Data([7, 7, 7]))
    }

    /// The headset's word decides, and silence is not "locked": nobody
    /// there, not drawing, without alignment, lined up, gone quiet. Each
    /// its own stage, and none of them the code.
    @Test func whatTheHeadsetSaysDecidesTheStage() async throws {
        let session = try keptSession(camera: FakeCamera(), keeper: kept(world: "00000000000000bb"), port: 48_854)
        var statuses = session.statuses.makeAsyncIterator()
        session.start()
        defer { session.stop() }
        var headset: HeadsetLink?
        func next(_ wanted: PhoneStage, within seconds: Double = 3) async throws -> LiveStatus? {
            try await status(&statuses, within: seconds, pump: { _ = try headset?.drainPoses(now: PhoneClock.now) }) {
                $0.stage == wanted
            }
        }
        // The room is found at once, and no headset has spoken: away, not a
        // loading mark for good.
        #expect(try await next(.headsetAway) != nil)

        // It is there, and its app does not draw: off the wearer's head, its
        // link still pinging "locked".
        headset = try comingBack(to: 48_854)
        try headset?.setDrawing(false)
        try headset?.setPairing(HeadsetPairing(stage: .locked, locks: 1, world: "00000000000000bb"))
        #expect(try await next(.connecting, within: 1.5) == nil)
        #expect(try await next(.headsetAway) != nil)

        // Worn again, lined up with this world: only the pictures are missing.
        try headset?.setDrawing(true)
        #expect(try await next(.connecting) != nil)

        // No alignment, or one made in another world: pairing again is offered.
        try headset?.setPairing(HeadsetPairing(stage: .waiting, locks: 1))
        #expect(try await next(.notLinedUp) != nil)
        try headset?.setPairing(HeadsetPairing(stage: .locked, locks: 2, world: "00000000000000cc"))
        #expect(try await next(.connecting, within: 1.5) == nil)
        try headset?.setPairing(HeadsetPairing(stage: .locked, locks: 3, world: "00000000000000bb"))
        #expect(try await next(.connecting) != nil)

        // Its app is gone without a word: away again, once the link calls it lost.
        headset = nil
        #expect(try await next(.headsetAway, within: 6) != nil)
    }

    /// A tracker that never finds its place is waited for, with no limit;
    /// pairing again is what ends it: the kept map is given up for a fresh
    /// one, the code shows, and the headset hears the new world.
    @Test func pairingAgainEndsASearchThatNeverDoes() async throws {
        let keeper = kept(world: "00000000000000cc")
        let camera = FakeCamera(findsAfter: nil)
        let session = try keptSession(camera: camera, keeper: keeper, port: 48_856)
        var statuses = session.statuses.makeAsyncIterator()
        session.start()
        defer { session.stop() }
        let headset = try comingBack(to: 48_856)
        try headset.setDrawing(true)
        try headset.setPairing(HeadsetPairing(stage: .locked, locks: 1, world: "00000000000000cc"))
        var normal = 0
        let began = PhoneClock.now
        while PhoneClock.now - began < 2 {
            normal += try headset.drainPoses(now: PhoneClock.now).normal
            #expect(await statuses.next()?.stage == .findingRoom)
        }
        #expect(normal == 0)   // still looking: nothing for the headset to draw from
        #expect(try headset.state().world == "00000000000000cc")

        session.pairAgain()
        let code = try await status(&statuses, within: 2, pump: { normal += try headset.drainPoses(now: PhoneClock.now).normal }) {
            $0.stage == .code
        }
        #expect(code != nil)
        let after = PhoneClock.now
        while PhoneClock.now - after < 1 {
            normal += try headset.drainPoses(now: PhoneClock.now).normal
            try await Task.sleep(for: .milliseconds(20))
        }
        #expect(camera.restarts.load(ordering: .relaxed) == 1)
        #expect(keeper.load()?.world == nil && keeper.load()?.key == "k")
        #expect(try headset.state().world != "00000000000000cc")
        #expect(normal > 30)
        // Asked again with nothing to find, it does nothing.
        session.pairAgain()
        try await Task.sleep(for: .milliseconds(200))
        #expect(camera.restarts.load(ordering: .relaxed) == 1)
    }

    /// The app in the background loses its camera. Back in front, the
    /// tracker looks for its place in the same map: the same stage as
    /// after a restart, the same world, and no new map behind the app's back.
    @Test func backFromTheBackgroundIsTheSameSearch() async throws {
        let keeper = kept(world: "00000000000000dd")
        let camera = FakeCamera()
        let session = try keptSession(camera: camera, keeper: keeper, port: 48_862)
        var statuses = session.statuses.makeAsyncIterator()
        session.start()
        defer { session.stop() }
        let headset = try comingBack(to: 48_862)
        try headset.setDrawing(true)
        try headset.setPairing(HeadsetPairing(stage: .locked, locks: 1, world: "00000000000000dd"))
        let pump = { _ = try headset.drainPoses(now: PhoneClock.now) }
        #expect(try await status(&statuses, within: 3, pump: pump) { $0.stage == .connecting } != nil)

        camera.interrupt()
        #expect(try await status(&statuses, within: 2, pump: pump) { $0.stage == .findingRoom } != nil)
        _ = try headset.drainPoses(now: PhoneClock.now)
        try await Task.sleep(for: .milliseconds(300))
        let looking = try headset.drainPoses(now: PhoneClock.now)
        #expect(looking.poses > 5 && looking.normal == 0)

        camera.find()
        #expect(try await status(&statuses, within: 2, pump: pump) { $0.stage == .connecting } != nil)
        #expect(try headset.state().world == "00000000000000dd")
        #expect(camera.restarts.load(ordering: .relaxed) == 0)
    }

    /// The same, with no headset lined up: there is no place worth finding,
    /// so the tracker starts a fresh map at once and the code stays.
    @Test func backFromTheBackgroundUnpairedStartsAFreshMap() async throws {
        let camera = FakeCamera()
        let session = try keptSession(camera: camera, keeper: PairingInMemory(KeptPairing(key: "k")), port: 48_864)
        var statuses = session.statuses.makeAsyncIterator()
        session.start()
        defer { session.stop() }
        let headset = try comingBack(to: 48_864)
        var world = ""
        for _ in 0..<100 where world.isEmpty {
            try headset.drainMessages(now: PhoneClock.now)
            world = try headset.state().world
            try await Task.sleep(for: .milliseconds(10))
        }
        #expect(!world.isEmpty)
        camera.interrupt()
        let seen = try await status(&statuses, within: 2, pump: { try headset.drainMessages(now: PhoneClock.now) }) {
            $0.stage != .code
        }
        #expect(seen == nil)   // never the loading mark: nothing to come back to
        #expect(camera.restarts.load(ordering: .relaxed) == 1)
        #expect(try headset.state().world != world)
    }

    /// A kept map that cannot be read starts a world of its own. The app
    /// took it for the kept one and said the place was found.
    @Test func aKeptMapThatCannotBeReadIsANewWorld() async throws {
        let keeper = kept(world: "00000000000000ee")
        let session = try keptSession(camera: FakeCamera(mapUsable: false), keeper: keeper, port: 48_866)
        var statuses = session.statuses.makeAsyncIterator()
        session.start()
        defer { session.stop() }
        let headset = try comingBack(to: 48_866)
        try headset.setDrawing(true)
        // The headset still has its alignment for the old world, and says so.
        try headset.setPairing(HeadsetPairing(stage: .locked, locks: 1, world: "00000000000000ee"))
        let other = try await status(&statuses, within: 2, pump: { try headset.drainMessages(now: PhoneClock.now) }) {
            $0.stage != .code
        }
        #expect(other == nil)
        #expect(try headset.state().world != "00000000000000ee" && !(try headset.state().world.isEmpty))
        #expect(keeper.load()?.world == nil)
    }

    /// The headset drops its pairing and says so (`bye` with `forget`):
    /// the phone has none either, and shows the code.
    @Test func aHeadsetThatForgetsBringsTheCodeBack() async throws {
        let keeper = kept(world: "00000000000000ff")
        let session = try keptSession(camera: FakeCamera(), keeper: keeper, port: 48_868)
        var statuses = session.statuses.makeAsyncIterator()
        session.start()
        defer { session.stop() }
        let headset = try comingBack(to: 48_868)
        try headset.setDrawing(true)
        try headset.setPairing(HeadsetPairing(stage: .locked, locks: 1, world: "00000000000000ff"))
        let pump = { _ = try headset.drainPoses(now: PhoneClock.now) }
        #expect(try await status(&statuses, within: 3, pump: pump) { $0.stage == .connecting } != nil)
        try headset.sendBye(forget: true)
        #expect(try await status(&statuses, within: 3) { $0.stage == .code } != nil)
        try await Task.sleep(for: .milliseconds(200))
        #expect(keeper.load()?.world == nil && keeper.load()?.key == "k")
    }

    /// A headset whose package speaks an older version: the status says so
    /// for as long as it calls, whatever the stage, and no longer.
    @Test func aHeadsetOfAnOlderVersionIsSaid() async throws {
        let session = try keptSession(camera: FakeCamera(), keeper: PairingInMemory(), port: 48_870)
        var statuses = session.statuses.makeAsyncIterator()
        session.start()
        defer { session.stop() }
        #expect(try await status(&statuses, within: 2) { $0.stage == .code && !$0.headsetNeedsUpdate } != nil)
        let calling = { sendVersion1Datagram(to: 48_870) }
        let said = try await status(&statuses, within: 3, pump: calling) { $0.headsetNeedsUpdate }
        #expect(said?.stage == .code)
        // Quiet for the link's lost time, it is gone.
        #expect(try await status(&statuses, within: 6) { !$0.headsetNeedsUpdate } != nil)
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

