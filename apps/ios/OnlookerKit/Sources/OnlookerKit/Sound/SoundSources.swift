/// Where a recording's sound comes from: the person's choice in Settings.
public enum SoundSources: String, CaseIterable, Sendable {
    /// The headset app's sound and the phone's microphone, added together.
    case both
    /// The headset app's sound only.
    case headset
    /// The phone's microphone only: voices and the room.
    case phone

    public var headset: Bool { self != .phone }
    public var phone: Bool { self != .headset }
}

/// One of the two sources, in a recording.
public enum SoundOrigin: Int, CaseIterable, Sendable {
    case headset, phone
}

/// How sound comes: 16 bits a sample, the channels taking turns.
public struct SoundFormat: Equatable, Sendable {
    /// Samples a second, each channel.
    public var rate: Int
    /// 1 or 2.
    public var channels: Int

    public init(rate: Int, channels: Int) {
        self.rate = rate
        self.channels = channels
    }

    var bytesPerSample: Int { 2 * channels }
}
