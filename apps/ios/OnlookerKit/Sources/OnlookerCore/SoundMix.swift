import COnlooker
import Foundation

/// Several sources of sound added together on one track (the core's
/// `onlooker_sound_mix`; DESIGN.md, "Sound"). Each source is a stream
/// without holes from the track's zero, at the track's rate. A sample is
/// finished once every source has got past it, or once the source furthest
/// on is half a second ahead of it.
public final class SoundMix {
    /// Of the track: 1 or 2.
    public let channels: Int
    private let handle: OpaquePointer

    /// `rate`: samples a second, of the track and of every source.
    public init(rate: Int, channels: Int, sources: Int) throws {
        var made: OpaquePointer?
        try onlooker_sound_mix_create(Int32(rate), Int32(channels), Int32(sources), &made).check()
        guard let made else { throw OnlookerError(ONLOOKER_ERROR_INTERNAL) }
        handle = made
        self.channels = channels
    }

    deinit { onlooker_sound_mix_destroy(handle) }

    /// The next samples of source number `source` (from 0): 16 bits each,
    /// `channels` of them taking turns. How many were left out because
    /// their stretch was finished already.
    @discardableResult
    public func add(source: Int, samples: Data, channels: Int) throws -> Int {
        let frames = samples.count / (2 * max(channels, 1))
        guard frames > 0 else { return 0 }
        var late: Int32 = 0
        // Copied, so the core gets 16-bit values where it expects them.
        let values = samples.withUnsafeBytes { raw in
            [Int16](unsafeUninitializedCapacity: frames * channels) { buffer, count in
                UnsafeMutableRawBufferPointer(buffer).copyMemory(from: UnsafeRawBufferPointer(rebasing: raw[..<(frames * channels * 2)]))
                count = frames * channels
            }
        }
        try onlooker_sound_mix_add(handle, Int32(source), values, Int32(frames), Int32(channels), &late).check()
        return Int(late)
    }

    /// Up to `capacity` finished samples for each channel, and where the
    /// first goes, counted in samples from the track's zero. `all`: every
    /// sample any source has brought is finished. Nil if none is.
    public func take(all: Bool, capacity: Int) throws -> (position: Int64, samples: Data)? {
        var values = [Int16](repeating: 0, count: capacity * channels)
        var position: Int64 = 0
        var frames: Int32 = 0
        guard try onlooker_sound_mix_take(handle, all ? 1 : 0, &values, Int32(capacity), &position, &frames).check()
        else { return nil }
        let samples = values.withUnsafeBytes { Data($0.prefix(Int(frames) * channels * 2)) }
        return (position, samples)
    }
}
