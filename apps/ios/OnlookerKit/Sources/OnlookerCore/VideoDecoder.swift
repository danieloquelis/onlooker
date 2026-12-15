import COnlooker
import CoreVideo

/// A decoded frame: colour on top, alpha below, each the picture's size.
public struct DecodedFrame: @unchecked Sendable {
    /// The moment the picture's content stands for, phone clock, as its
    /// packet's header gave it.
    public let timestamp: Double
    /// 4:2:0 bi-planar, video range. Twice the picture's height.
    public let pixelBuffer: CVPixelBuffer
    /// The frame carries its content's distances, in the blue colour
    /// difference of the alpha half (docs/PROTOCOL.md, "Distances").
    public let distances: Bool
}

public struct DecoderStats: Equatable, Sendable {
    public var packets, decoded, failed, dropped, sessions: UInt64
}

/// The phone's hardware video decoder (VideoToolbox, in the core). Every
/// packet must go in, in order. One thread at a time.
public final class VideoDecoder {
    private let handle: OpaquePointer

    public init() throws {
        var made: OpaquePointer?
        try onlooker_decoder_create(&made).check("no decoder")
        guard let made else { throw OnlookerError(ONLOOKER_ERROR_INTERNAL) }
        handle = made
    }

    deinit { onlooker_decoder_destroy(handle) }

    /// Decodes one packet. True if it gave a frame.
    @discardableResult
    public func decode(_ header: VideoPacketHeader, payload: UnsafeBufferPointer<UInt8>) throws -> Bool {
        var h = onlooker_video_header()
        h.kind = header.kind.rawValue
        h.codec = header.codec.rawValue
        h.width = Int32(header.width)
        h.height = Int32(header.height)
        h.payload_size = UInt32(payload.count)
        h.timestamp = header.timestamp
        h.pose_time = header.poseTime
        h.distances = header.distances ? 1 : 0
        guard let base = payload.baseAddress else { return false }
        return try onlooker_decoder_decode(handle, &h, base).check()
    }

    /// The oldest decoded frame not yet taken.
    public func nextFrame() throws -> DecodedFrame? {
        var f = onlooker_video_frame()
        guard try onlooker_decoder_next_frame(handle, &f).check(), let native = f.native else { return nil }
        // The frame's one reference becomes the CVPixelBuffer's.
        let buffer = Unmanaged<CVPixelBuffer>.fromOpaque(native).takeRetainedValue()
        return DecodedFrame(timestamp: f.timestamp, pixelBuffer: buffer, distances: f.distances != 0)
    }

    public func stats() throws -> DecoderStats {
        var s = onlooker_decoder_stats()
        try onlooker_decoder_get_stats(handle, &s).check()
        return DecoderStats(packets: s.packets, decoded: s.decoded, failed: s.failed, dropped: s.dropped, sessions: s.sessions)
    }
}
