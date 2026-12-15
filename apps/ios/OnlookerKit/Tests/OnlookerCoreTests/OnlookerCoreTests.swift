import CoreVideo
import Foundation
import Testing
@testable import OnlookerCore

private func now() -> Double { ProcessInfo.processInfo.systemUptime }

/// The repository's root, from this file's place in it.
private let repository = URL(fileURLWithPath: #filePath)
    .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
    .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()

@Suite struct PairingCodeTests {
    @Test func roundTrip() throws {
        let code = PairingCode(host: "192.168.1.20", key: "abc123", sizeMillimetres: 50)
        let url = try code.url()
        #expect(url.hasPrefix("onlooker://pair?"))
        #expect(try PairingCode(url: url) == code)
    }

    @Test func refusesOtherText() {
        #expect(throws: OnlookerError.self) { try PairingCode(url: "https://example.com") }
    }
}

/// A phone link and a headset link talking over the loopback address, on
/// ports of their own so a running app or stand-in does not get in the way.
@Suite(.serialized) struct LinkTests {
    static let control = 48_800, video = 48_801

    func pair() throws -> (PhoneLink, HeadsetLink) {
        let phone = try PhoneLink(controlPort: Self.control, videoPort: Self.video, now: now())
        try phone.setKey("k")
        try phone.setDetails(PhoneDetails(
            model: "Test1,1", qrMillimetres: 50, leverMillimetres: [47, -21, 8],
            lens: Lens(focalLength: [1500, 1500], principalPoint: [960, 720], imageSize: [1920, 1440])))
        let code = PairingCode(host: "127.0.0.1", port: Self.control, key: "k", sizeMillimetres: 50)
        let headset = try HeadsetLink(pairing: code, videoPort: Self.video, now: now())
        return (phone, headset)
    }

    /// Polls both sides until `done` or two seconds pass.
    func wait(_ phone: PhoneLink, _ headset: HeadsetLink, until done: () throws -> Bool) throws -> [LinkEvent] {
        var events: [LinkEvent] = []
        let end = now() + 2
        while now() < end {
            try headset.drainMessages(now: now())
            while let event = try phone.nextEvent(now: now()) { events.append(event) }
            if try done() { break }
            Thread.sleep(forTimeInterval: 0.01)
        }
        return events
    }

    @Test func helloDetailsAndPoses() throws {
        let (phone, headset) = try pair()
        let events = try wait(phone, headset) { try headset.state().hasDetails && phone.state().headset != nil }
        #expect(events.contains { if case .hello(_, true, _) = $0 { true } else { false } })
        #expect(try headset.state().hasDetails)

        for i in 0..<5 {
            try phone.sendPose(time: now(), position: [0, 1, Float(i)], rotation: .init(ix: 0, iy: 0, iz: 0, r: 1),
                               tracking: .normal, epoch: 1, isKey: i % 2 == 0)
        }
        _ = try wait(phone, headset) { try headset.state().poses >= 5 }
        #expect(try headset.state().poses == 5)
    }

    /// Spike 5's recorded headset stream, sent over the link and decoded:
    /// every one of its 90 frames comes out (PLAN.md, step 2's check).
    /// A phone that asks for sound gets the headset's blocks, each with its
    /// time on the phone's clock, and they follow one another on a track.
    @Test func soundArrivesWithItsTimes() throws {
        let phone = try PhoneLink(controlPort: Self.control, videoPort: Self.video, now: now())
        try phone.setKey("k")
        try phone.setDetails(PhoneDetails(
            model: "Test1,1", qrMillimetres: 50, leverMillimetres: [47, -21, 8],
            lens: Lens(focalLength: [1500, 1500], principalPoint: [960, 720], imageSize: [1920, 1440]),
            takesSound: true))
        let code = PairingCode(host: "127.0.0.1", port: Self.control, key: "k", sizeMillimetres: 50)
        let headset = try HeadsetLink(pairing: code, videoPort: Self.video, now: now())
        _ = try wait(phone, headset) { try headset.state().takesSound && headset.state().videoOpen }
        #expect(try headset.state().takesSound)

        // Blocks as the Quest 3 gives them, 3 s of them handed over at once
        // with the times they would have had: the link goes by those.
        let rate = 24000, frames = 512, began = now()
        var sent = 0
        for block in 0..<(3 * rate / frames) {
            let sampleTime = Double(block * frames) / Double(rate)
            let samples = [Float](repeating: Float(block % 100) / 100, count: frames * 2)
            if try headset.sendSound(samples, channels: 2, rate: rate, sampleTime: sampleTime, now: began + sampleTime) {
                sent += 1
            }
            if sent == 30 { break }
        }
        #expect(sent == 30)

        var packets: [(header: SoundPacketHeader, first: Int16)] = []
        _ = try wait(phone, headset) {
            while try phone.takeSoundPacket({ header, samples in
                packets.append((header, Int16(littleEndian: UnsafeRawPointer(samples.baseAddress!).loadUnaligned(as: Int16.self))))
            }) {}
            return packets.count >= 30
        }
        #expect(packets.count == 30)
        #expect(try phone.state().soundPackets == 30)
        let first = try #require(packets.first).header
        #expect(first.rate == rate && first.channels == 2 && first.samples == frames)
        // The first block sent is the first after the link has learned the
        // engine's clock, 2 s in.
        let firstBlock = Int((Float(packets[0].first) / 32767 * 100).rounded())
        #expect(firstBlock >= 2 * rate / frames - 1)
        let track = try SoundTrack(zero: first.timestamp, rate: rate)
        for (index, packet) in packets.enumerated() {
            let place = try track.place(timestamp: packet.header.timestamp, samples: packet.header.samples)
            #expect(place == SoundTrack.Place(position: Int64(index * frames), silence: 0, skip: 0))
        }
    }

    @Test func videoDecodes() throws {
        let file = repository.appendingPathComponent("spikes/05-hardware-encode/Captures/headset-stream.olv")
        let stream = try [UInt8](Data(contentsOf: file))
        let (phone, headset) = try pair()
        _ = try wait(phone, headset) { try headset.state().videoOpen }
        #expect(try headset.state().videoOpen)

        let decoder = try VideoDecoder()
        var frames: [DecodedFrame] = []
        var offset = 0
        var sent = 0
        func take() throws {
            while try phone.takeVideoPacket({ header, payload in
                try decoder.decode(header, payload: payload)
                while let frame = try decoder.nextFrame() { frames.append(frame) }
            }) {}
        }
        while offset + 24 <= stream.count {
            let size = stream[offset + 12..<offset + 16].enumerated().reduce(0) { $0 | Int($1.element) << (8 * $1.offset) }
            let packet = Array(stream[offset..<offset + 24 + size])
            if try headset.sendVideo(packet) { sent += 1 }
            offset += 24 + size
            try take()
            Thread.sleep(forTimeInterval: 0.002)
        }
        let end = now() + 2
        while frames.count < 90 && now() < end { try take(); Thread.sleep(forTimeInterval: 0.01) }

        #expect(frames.count == 90)
        let first = try #require(frames.first)
        #expect(CVPixelBufferGetHeight(first.pixelBuffer) == 2 * 1080)
        #expect(try decoder.stats().failed == 0)
    }
}
