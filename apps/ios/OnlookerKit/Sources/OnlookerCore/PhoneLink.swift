import COnlooker
import simd

/// What the phone tells a headset that says hello (PROTOCOL.md, `info`).
public struct PhoneDetails: Equatable, Sendable {
    /// The phone's model identifier, e.g. "iPhone16,1".
    public var model: String
    /// The code's width as drawn on the screen.
    public var qrMillimetres: Float
    /// From the camera's lens to the code's centre, in the camera's frame.
    public var leverMillimetres: SIMD3<Float>
    /// The camera's lens, once the first frame has come.
    public var lens: Lens?
    /// Asks the headset for its app's sound (`takeSoundPacket`).
    public var takesSound: Bool
    /// Asks the headset to put its content's distances in the frames
    /// (docs/PROTOCOL.md, "Distances").
    public var takesDepth: Bool
    /// Asks the headset for pictures without the hands it draws for its
    /// wearer (docs/PROTOCOL.md, `noh`).
    public var withoutHands: Bool
    /// The id of the phone's tracking map, 16 characters (PROTOCOL.md, `w`):
    /// a headset keeps its alignment only for the map it was made in.
    public var world: String

    public init(model: String, qrMillimetres: Float, leverMillimetres: SIMD3<Float>, lens: Lens? = nil,
                takesSound: Bool = false, takesDepth: Bool = false, withoutHands: Bool = false, world: String = "") {
        self.model = model
        self.qrMillimetres = qrMillimetres
        self.leverMillimetres = leverMillimetres
        self.lens = lens
        self.takesSound = takesSound
        self.takesDepth = takesDepth
        self.withoutHands = withoutHands
        self.world = world
    }
}

/// A camera's lens in pixels of its own image.
public struct Lens: Equatable, Sendable {
    public var focalLength: SIMD2<Float>
    public var principalPoint: SIMD2<Float>
    public var imageSize: SIMD2<Float>

    public init(focalLength: SIMD2<Float>, principalPoint: SIMD2<Float>, imageSize: SIMD2<Float>) {
        self.focalLength = focalLength
        self.principalPoint = principalPoint
        self.imageSize = imageSize
    }
}

/// How well the phone knows where it is (PROTOCOL.md, `pose`).
public enum TrackingState: Int32, Sendable {
    case none = 0, limited = 1, normal = 2
}

/// Something that happened on the link.
public enum LinkEvent: Equatable, Sendable {
    /// A headset said hello. `reset`: it is pairing afresh and wants a clean map.
    case hello(address: String, reset: Bool, time: Double)
    case videoOpened(address: String, time: Double)
    case videoClosed(address: String, time: Double)
    /// No ping from the headset for a while (PROTOCOL.md, "Losing the link").
    case lost(address: String, time: Double)
    /// The headset closed. `forget`: it dropped the pairing too.
    case bye(address: String, forget: Bool, time: Double)
}

/// Where the headset's pairing stands, from its pings (PROTOCOL.md, `ping`).
public struct HeadsetPairing: Equatable, Sendable {
    public enum Stage: Int32, Sendable {
        /// No readings of the code yet.
        case waiting = 0
        /// Fitting readings; also while pairing again, with the old alignment in use.
        case liningUp = 1
        case locked = 2
    }

    public var stage: Stage
    /// How many times the alignment has locked since the headset's link started.
    public var locks: Int
    /// The id of the phone's world the headset's alignment was made in
    /// (PROTOCOL.md, `pw`). Nil: it has no alignment.
    public var world: String?

    public init(stage: Stage, locks: Int, world: String? = nil) {
        self.stage = stage
        self.locks = locks
        self.world = world
    }
}

/// What the phone shows, one at a time (PROTOCOL.md, "What the phone
/// shows"). Worked out by the core from facts; no time is among them.
public enum PhoneStage: Int32, Sendable {
    /// No headset has lined up with the phone's world: the code.
    case code = 0
    /// The tracker is looking for its place in a map it had.
    case findingRoom = 1
    /// No headset heard, or it went quiet, said bye, or is not drawing.
    case headsetAway = 2
    /// The headset says it has no alignment for the phone's world.
    case notLinedUp = 3
    /// All is in place and no picture has come yet.
    case connecting = 4
    /// The headset's pictures are arriving.
    case receiving = 5
}

/// The phone's side of the link, at a moment.
public struct PhoneLinkState: Equatable, Sendable {
    public var headset: String?
    public var videoOpen: Bool
    /// Nil until the headset's pings say; a headset that never does leaves it nil.
    public var headsetPairing: HeadsetPairing?
    /// Whether the headset's app is drawing its frames (PROTOCOL.md, `dr`):
    /// false while it is paused or off the wearer's head. Nil until its
    /// pings say.
    public var headsetDrawing: Bool?
    public var hellos, pings, posesSent, badMessages: UInt64
    public var videoConnections, videoPackets, videoBytes, videoDropped, badPackets: UInt64
    /// Sound packets read, and those of them not taken in time.
    public var soundPackets, soundDropped: UInt64
    /// Listening sockets that died and were made again: iOS takes them from
    /// an app that was in the background.
    public var socketsReopened: UInt64
    /// The headset has not pinged for a while.
    public var lost: Bool
    /// How many runs of the headset's app have spoken to this link.
    public var headsetSessions: Int
    /// Datagrams that did not open with the key; datagrams of an older
    /// protocol version (an app too old); video connections from someone
    /// else.
    public var unopened, oldVersion, videoRefused: UInt64
    /// A headset of an older protocol version is calling: it can do nothing
    /// with this phone until its app is updated.
    public var oldHeadset: Bool
}

/// One packet of the headset app's sound, as the core read it. Its samples
/// are 16 bits each, little-endian, the channels taking turns.
public struct SoundPacketHeader: Equatable, Sendable {
    /// 1 or 2.
    public var channels: Int
    /// Samples a second, each channel.
    public var rate: Int
    public var payloadSize: Int
    /// The moment the first sample is played, phone clock.
    public var timestamp: Double

    /// Samples for each channel.
    public var samples: Int { payloadSize / (2 * channels) }

    init(_ h: onlooker_sound_header) {
        channels = Int(h.channels)
        rate = Int(h.rate)
        payloadSize = Int(h.payload_size)
        timestamp = h.timestamp
    }
}

/// One packet from the video channel, as the core read it.
public struct VideoPacketHeader: Equatable, Sendable {
    public enum Kind: Int32, Sendable { case settings = 0, keyFrame = 1, frame = 2 }
    public enum Codec: Int32, Sendable { case h264 = 0, hevc = 1 }

    public var kind: Kind
    public var codec: Codec
    /// The picture's size; the encoded frame is twice as tall (colour above alpha).
    public var width: Int
    public var height: Int
    public var payloadSize: Int
    /// The moment the picture's content stands for, phone clock: the camera
    /// image taken nearest to it is the one the picture belongs over.
    public var timestamp: Double
    /// The time of the phone pose the picture was drawn from, phone clock.
    /// Equal to `timestamp` from a headset that does not say.
    public var poseTime: Double
    /// The frame carries its content's distances.
    public var distances: Bool

    init(_ h: onlooker_video_header) {
        kind = Kind(rawValue: h.kind) ?? .frame
        codec = Codec(rawValue: h.codec) ?? .hevc
        width = Int(h.width)
        height = Int(h.height)
        payloadSize = Int(h.payload_size)
        timestamp = h.timestamp
        poseTime = h.pose_time
        distances = h.distances != 0
    }
}

/// The phone's side of PROTOCOL.md: listens for a headset on the control port
/// (UDP) and the video port (TCP), answers hellos and pings on a thread of its
/// own, and sends the camera's poses.
///
/// Thread-safe: the core allows a link to be used from any thread at any
/// time. Video packets must be taken from one thread only.
public final class PhoneLink: @unchecked Sendable {
    private let handle: OpaquePointer

    /// `now`: the phone's clock, the one camera frames are stamped with.
    /// `cipher`: what encrypts the link.
    public init(controlPort: Int = 0, videoPort: Int = 0, cipher: LinkCipher = .system, now: Double) throws {
        var made: OpaquePointer?
        let (status, message) = CText.withMessage { buffer, capacity in
            cipher.withCipher { cipher in
                onlooker_phone_link_create(Int32(controlPort), Int32(videoPort), now, cipher, &made, buffer, capacity)
            }
        }
        try status.check(message)
        guard let made else { throw OnlookerError(ONLOOKER_ERROR_INTERNAL) }
        handle = made
    }

    deinit { onlooker_phone_link_destroy(handle) }

    /// The pairing code's key. Nothing is taken until it is set; a new one
    /// forgets the headset.
    public func setKey(_ key: String) throws {
        _ = try key.withCString { try onlooker_phone_link_set_key(handle, $0).check() }
    }

    /// Tells the headset the phone is closing. `forget`: the pairing is
    /// dropped and the headset waits for a new scan. False if no headset.
    @discardableResult
    public func sendBye(forget: Bool) throws -> Bool {
        try onlooker_phone_link_send_bye(handle, forget ? 1 : 0).check()
    }

    /// Makes the link's listening sockets again. iOS takes them from an app
    /// that is not in front, and the one for video then only stops taking
    /// connections: call this when the app is in front again.
    public func reopen() throws { try onlooker_phone_link_reopen(handle).check() }

    /// Hellos are answered only once these are set. Set them again when the lens is known.
    public func setDetails(_ details: PhoneDetails) throws {
        var d = onlooker_phone_details()
        CText.write(details.model, into: &d.model)
        d.qr_mm = details.qrMillimetres
        d.lever_mm = (details.leverMillimetres.x, details.leverMillimetres.y, details.leverMillimetres.z)
        if let lens = details.lens {
            d.has_intr = 1
            d.intr = (lens.focalLength.x, lens.focalLength.y, lens.principalPoint.x, lens.principalPoint.y,
                      lens.imageSize.x, lens.imageSize.y)
        }
        d.takes_sound = details.takesSound ? 1 : 0
        d.takes_depth = details.takesDepth ? 1 : 0
        d.no_hands = details.withoutHands ? 1 : 0
        CText.write(details.world, into: &d.world)
        try onlooker_phone_link_set_details(handle, &d).check()
    }

    /// One camera frame's pose, in the phone's tracking space. False if no
    /// headset has said hello yet.
    @discardableResult
    public func sendPose(time: Double, position: SIMD3<Float>, rotation: simd_quatf, tracking: TrackingState,
                         epoch: Int, isKey: Bool) throws -> Bool {
        let p = [position.x, position.y, position.z]
        let q = [rotation.imag.x, rotation.imag.y, rotation.imag.z, rotation.real]
        return try onlooker_phone_link_send_pose(handle, time, p, q, tracking.rawValue, Int32(epoch), isKey ? 1 : 0).check()
    }

    /// The oldest event not yet taken. Also sets the link's clock to `now`.
    public func nextEvent(now: Double) throws -> LinkEvent? {
        var e = onlooker_link_event()
        guard try onlooker_phone_link_next_event(handle, now, &e).check() else { return nil }
        let address = CText.read(e.address)
        switch e.kind {
        case Int32(ONLOOKER_LINK_HELLO.rawValue): return .hello(address: address, reset: e.reset != 0, time: e.time)
        case Int32(ONLOOKER_LINK_VIDEO_OPENED.rawValue): return .videoOpened(address: address, time: e.time)
        case Int32(ONLOOKER_LINK_LOST.rawValue): return .lost(address: address, time: e.time)
        case Int32(ONLOOKER_LINK_BYE.rawValue): return .bye(address: address, forget: e.forget != 0, time: e.time)
        default: return .videoClosed(address: address, time: e.time)
        }
    }

    /// Hands the oldest video packet to `body`. The payload is valid only
    /// inside `body`. False if there was none. One thread only.
    @discardableResult
    public func takeVideoPacket(_ body: (VideoPacketHeader, UnsafeBufferPointer<UInt8>) throws -> Void) throws -> Bool {
        var header = onlooker_video_header()
        var payload: UnsafePointer<UInt8>?
        guard try onlooker_phone_link_next_video(handle, &header, &payload).check(), let payload else { return false }
        try body(VideoPacketHeader(header), UnsafeBufferPointer(start: payload, count: Int(header.payload_size)))
        return true
    }

    /// Hands the oldest sound packet to `body`. The samples are valid only
    /// inside `body`. False if there was none. One thread only; it need not
    /// be the one that takes the video.
    @discardableResult
    public func takeSoundPacket(_ body: (SoundPacketHeader, UnsafeBufferPointer<UInt8>) throws -> Void) throws -> Bool {
        var header = onlooker_sound_header()
        var payload: UnsafePointer<UInt8>?
        guard try onlooker_phone_link_next_sound(handle, &header, &payload).check(), let payload else { return false }
        try body(SoundPacketHeader(header), UnsafeBufferPointer(start: payload, count: Int(header.payload_size)))
        return true
    }

    public func state() throws -> PhoneLinkState {
        var s = onlooker_phone_link_state()
        try onlooker_phone_link_get_state(handle, &s).check()
        return PhoneLinkState(
            headset: s.headset_known != 0 ? CText.read(s.headset) : nil, videoOpen: s.video_open != 0,
            headsetPairing: s.pairing_known != 0
                ? HeadsetPairing.Stage(rawValue: s.pairing).map {
                    let world = CText.read(s.pairing_world)
                    return HeadsetPairing(stage: $0, locks: Int(s.pairings), world: world.isEmpty ? nil : world)
                }
                : nil,
            headsetDrawing: s.drawing < 0 ? nil : s.drawing != 0,
            hellos: s.hellos, pings: s.pings, posesSent: s.poses_sent, badMessages: s.bad_messages,
            videoConnections: s.video_connections, videoPackets: s.video_packets, videoBytes: s.video_bytes,
            videoDropped: s.video_dropped, badPackets: s.bad_packets,
            soundPackets: s.sound_packets, soundDropped: s.sound_dropped,
            socketsReopened: s.sockets_reopened, lost: s.lost != 0, headsetSessions: Int(s.headset_sessions),
            unopened: s.unopened, oldVersion: s.old_version, videoRefused: s.video_refused,
            oldHeadset: s.old_headset != 0)
    }
}

public extension PhoneStage {
    /// The stage for these facts and the link's state: the core's rule
    /// (`onlooker_phone_stage_of`). `paired`: the phone's own record that a
    /// headset has lined up with `world`. `findingRoom`: the tracker is
    /// looking for its place in a map it had. `link` nil: no link to ask.
    static func of(paired: Bool, findingRoom: Bool, pictures: Bool, link: PhoneLinkState?, world: String) -> PhoneStage {
        var facts = onlooker_phone_facts(paired: paired ? 1 : 0, finding_room: findingRoom ? 1 : 0,
                                         pictures: pictures ? 1 : 0)
        var state = link?.forTheCore ?? onlooker_phone_link_state()
        if link == nil { state.drawing = -1 }
        let stage = world.withCString { onlooker_phone_stage_of(&facts, &state, $0) }
        return PhoneStage(rawValue: Int32(stage.rawValue)) ?? .code
    }
}

public extension PhoneLinkState {
    /// A headset is there and says its alignment was made in `world`
    /// (`onlooker_phone_lined_up`): the moment the phone records that it is
    /// paired for that world.
    func linedUp(with world: String) -> Bool {
        var state = forTheCore
        return world.withCString { onlooker_phone_lined_up(&state, $0) } != 0
    }

    /// The part of the state the core's stage rule reads, as the core has it.
    fileprivate var forTheCore: onlooker_phone_link_state {
        var s = onlooker_phone_link_state()
        s.headset_known = headset != nil ? 1 : 0
        s.lost = lost ? 1 : 0
        s.pairing_known = headsetPairing != nil ? 1 : 0
        s.pairing = headsetPairing?.stage.rawValue ?? 0
        s.pairings = Int32(headsetPairing?.locks ?? 0)
        CText.write(headsetPairing?.world ?? "", into: &s.pairing_world)
        s.drawing = headsetDrawing.map { $0 ? 1 : 0 } ?? -1
        return s
    }
}
