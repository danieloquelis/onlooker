import COnlooker

/// The headset's side of the link. The app never runs it; the package's
/// tests and the app's previews use it to stand in for a headset.
public final class HeadsetLink: @unchecked Sendable {
    public struct State: Equatable, Sendable {
        public var hasDetails: Bool
        public var videoOpen: Bool
        public var poses: UInt64
        public var videoSent: UInt64
        /// The phone asked for the app's sound.
        public var takesSound: Bool
        public var soundSent: UInt64
        /// The phone asked for pictures without the drawn hands.
        public var withoutHands: Bool
        /// The id of the phone's tracking map, from its details.
        public var world: String
    }

    private let handle: OpaquePointer

    /// `resumed`: a headset coming back to a kept pairing, whose first
    /// hello asks for no clean map (`onlooker_headset_link_create_resumed`).
    /// `cipher`: what encrypts the link.
    public init(pairing: PairingCode, videoPort: Int = 0, resumed: Bool = false, cipher: LinkCipher = .system,
                now: Double) throws {
        var info = onlooker_pair_info()
        CText.write(pairing.host, into: &info.host)
        CText.write(pairing.key, into: &info.key)
        info.port = Int32(pairing.port)
        info.size_mm = pairing.sizeMillimetres
        var made: OpaquePointer?
        let (status, message) = CText.withMessage { buffer, capacity in
            cipher.withCipher { cipher in
                resumed ? onlooker_headset_link_create_resumed(&info, Int32(videoPort), now, cipher, &made, buffer, capacity)
                        : onlooker_headset_link_create(&info, Int32(videoPort), now, cipher, &made, buffer, capacity)
            }
        }
        try status.check(message)
        guard let made else { throw OnlookerError(ONLOOKER_ERROR_INTERNAL) }
        handle = made
    }

    deinit { onlooker_headset_link_destroy(handle) }

    /// Takes the phone's messages waiting (and sets the link's clock); gives how many.
    @discardableResult
    public func drainMessages(now: Double) throws -> Int {
        var count = 0
        var message = onlooker_message()
        var arrival = 0.0
        while try onlooker_headset_link_next_message(handle, now, &message, &arrival).check() { count += 1 }
        return count
    }

    /// Takes the phone's messages waiting, as `drainMessages` does, and
    /// counts the poses among them, how many of those are key poses, and
    /// how many say the phone tracks normally.
    @discardableResult
    public func drainPoses(now: Double) throws -> (poses: Int, keys: Int, normal: Int) {
        var poses = 0, keys = 0, normal = 0
        var message = onlooker_message()
        var arrival = 0.0
        while try onlooker_headset_link_next_message(handle, now, &message, &arrival).check() {
            guard message.type == ONLOOKER_MESSAGE_POSE.rawValue else { continue }
            poses += 1
            if message.key != 0 { keys += 1 }
            if message.state == TrackingState.normal.rawValue { normal += 1 }
        }
        return (poses, keys, normal)
    }

    /// One whole packet, its 24-byte header included. False if it was left out.
    @discardableResult
    public func sendVideo(_ packet: [UInt8]) throws -> Bool {
        try packet.withUnsafeBufferPointer { try onlooker_headset_link_send_video(handle, $0.baseAddress, $0.count).check() }
    }

    /// One block of an app's sound, as its sound engine hands it over at
    /// `now`: the channels taking turns, from -1 to 1, the first sample at
    /// `sampleTime` on the engine's own clock. False if it was left out
    /// (the core's `onlooker_headset_link_send_sound`).
    @discardableResult
    public func sendSound(_ samples: [Float], channels: Int, rate: Int, sampleTime: Double, now: Double) throws -> Bool {
        try samples.withUnsafeBufferPointer {
            try onlooker_headset_link_send_sound(handle, now, sampleTime, Int32(rate), Int32(channels), $0.baseAddress,
                                                 $0.count / channels).check()
        }
    }

    /// Where the pairing stands and which of the phone's worlds its
    /// alignment is for, carried by the pings.
    public func setPairing(_ pairing: HeadsetPairing) throws {
        _ = try (pairing.world ?? "").withCString {
            try onlooker_headset_link_set_pairing(handle, pairing.stage.rawValue, Int32(pairing.locks), $0).check()
        }
    }

    /// Whether the headset's app is drawing its frames, carried by the pings.
    public func setDrawing(_ drawing: Bool) throws {
        _ = try onlooker_headset_link_set_drawing(handle, drawing ? 1 : 0).check()
    }

    /// Tells the phone the headset's app is closing. `forget`: it drops
    /// the pairing, and the phone shows its code again.
    public func sendBye(forget: Bool) throws {
        _ = try onlooker_headset_link_send_bye(handle, forget ? 1 : 0).check()
    }

    public func state() throws -> State {
        var s = onlooker_headset_link_state()
        try onlooker_headset_link_get_state(handle, &s).check()
        return State(hasDetails: s.has_details != 0, videoOpen: s.video_open != 0, poses: s.poses, videoSent: s.video_sent,
                     takesSound: s.takes_sound != 0, soundSent: s.sound_sent, withoutHands: s.no_hands != 0,
                     world: CText.read(s.world))
    }
}
