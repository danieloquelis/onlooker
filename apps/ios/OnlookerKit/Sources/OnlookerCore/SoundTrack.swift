import COnlooker

/// Where a recording's sound goes, so its track has no holes (the core's
/// `onlooker_sound_track`; PROTOCOL.md, "Sound"). Packets' samples follow one
/// another; a packet whose time is off from the count by more than half its
/// own length is put where its time says.
public final class SoundTrack {
    /// What to write for one packet: `silence` samples of silence, then the
    /// packet without its first `skip` samples. `position` is where the
    /// first of those goes, in samples from the track's zero.
    public struct Place: Equatable, Sendable {
        public var position: Int64
        public var silence: Int
        public var skip: Int
    }

    private let handle: OpaquePointer

    /// `zero`: the phone-clock time of the track's first sample. `rate`:
    /// samples a second, of every packet that will be placed.
    public init(zero: Double, rate: Int) throws {
        var made: OpaquePointer?
        try onlooker_sound_track_create(zero, Int32(rate), &made).check()
        guard let made else { throw OnlookerError(ONLOOKER_ERROR_INTERNAL) }
        handle = made
    }

    deinit { onlooker_sound_track_destroy(handle) }

    /// One packet of `samples` samples for each channel, stamped `timestamp`.
    public func place(timestamp: Double, samples: Int) throws -> Place {
        var position: Int64 = 0
        var silence: Int32 = 0, skip: Int32 = 0
        try onlooker_sound_track_place(handle, timestamp, Int32(samples), &position, &silence, &skip).check()
        return Place(position: position, silence: Int(silence), skip: Int(skip))
    }
}
