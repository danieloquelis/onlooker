import OnlookerCore

/// What the live session tells the interface, a few times a second.
public struct LiveStatus: Equatable, Sendable {
    public enum Link: Equatable, Sendable {
        /// No address on a local network: the phone is not on Wi-Fi.
        case noNetwork
        /// Showing the code; no headset has answered.
        case waiting
        /// A headset said hello; no pictures yet.
        case connected(headset: String)
        /// The headset's pictures are arriving.
        case receiving(headset: String)
    }

    public struct Recording: Equatable, Sendable {
        public var seconds: Double
        /// Pictures the recording had no room for.
        public var dropped: Int
        public init(seconds: Double, dropped: Int) { self.seconds = seconds; self.dropped = dropped }
    }

    public var link: Link = .waiting
    /// The text of the pairing code; nil without a network.
    public var pairingURL: String?
    /// Composited pictures drawn a second.
    public var picturesPerSecond: Double = 0
    /// From the camera image to the picture on screen, on average.
    public var delayMilliseconds: Double?
    public var tracking: TrackingState = .none
    /// The phone's tracking jumped while pictures were arriving: the content
    /// may be off until the code is shown to the headset again.
    public var lostPlace = false
    public var recording: Recording?
    /// Pairings made since the session started: goes up each time a headset
    /// reads the code.
    public var pairings = 0
    /// What the screen shows, one at a time (PROTOCOL.md, "What the phone
    /// shows"): the core works it out from facts, and nothing here or in
    /// the interface decides it again. `.code` until a headset has lined
    /// up with the phone's world: the code must stay in view until then
    /// (it needs a dozen readings or more, DESIGN.md "Alignment").
    public var stage: PhoneStage = .code
    /// Where the headset's pairing stands, as its pings say. Nil if it has
    /// not said.
    public var headsetPairing: HeadsetPairing?
    /// A headset whose package speaks an older protocol version is calling
    /// (PROTOCOL.md, "Version"): nothing works with it until it is updated.
    /// Said over whatever the stage shows.
    public var headsetNeedsUpdate = false

    public init() {}

    public var isPaired: Bool {
        switch link { case .connected, .receiving: true; default: false }
    }
}
