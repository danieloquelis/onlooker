import AVFoundation
import CoreVideo

/// Writes the pictures shown on screen to a video file. The file is written
/// in fragments, so it plays even if the app is killed mid-take (spike 5).
/// Used from one queue at a time.
public final class TakeRecorder {
    public enum Codec: Sendable { case hevc, h264 }

    public struct Settings: Equatable, Sendable {
        public var codec: Codec
        /// Bits a second; nil leaves it to the encoder.
        public var bitrate: Int?

        public init(codec: Codec = .hevc, bitrate: Int? = nil) {
            self.codec = codec
            self.bitrate = bitrate
        }
    }

    public let url: URL
    /// Pictures written, and pictures the writer had no room for.
    public private(set) var appended = 0
    public private(set) var dropped = 0

    private let settings: Settings
    private var writer: AVAssetWriter?
    private var input: AVAssetWriterInput?
    private var adaptor: AVAssetWriterInputPixelBufferAdaptor?
    private var start: Double?
    private var last = -1.0

    public init(url: URL, settings: Settings = Settings()) {
        self.url = url
        self.settings = settings
    }

    /// Adds one picture at its time (phone clock). The first picture sets the
    /// file's size and its zero. False if it was dropped.
    @discardableResult
    public func append(_ buffer: CVPixelBuffer, at time: Double) throws -> Bool {
        if writer == nil { try open(width: CVPixelBufferGetWidth(buffer), height: CVPixelBufferGetHeight(buffer), at: time) }
        guard let input, let adaptor, let start else { return false }
        let at = time - start
        guard at > last, input.isReadyForMoreMediaData,
              adaptor.append(buffer, withPresentationTime: CMTime(seconds: at, preferredTimescale: 600))
        else { dropped += 1; return false }
        last = at
        appended += 1
        return true
    }

    /// Closes the file. Nil if no picture was ever written.
    public func finish() async throws -> URL? {
        guard let writer, let input else { return nil }
        input.markAsFinished()
        await writer.finishWriting()
        if writer.status == .failed { throw writer.error ?? CocoaError(.fileWriteUnknown) }
        return appended > 0 ? url : nil
    }

    private func open(width: Int, height: Int, at time: Double) throws {
        let writer = try AVAssetWriter(outputURL: url, fileType: .mov)
        writer.movieFragmentInterval = CMTime(seconds: Tuning.recordingFragment, preferredTimescale: 600)
        var output: [String: Any] = [
            AVVideoCodecKey: settings.codec == .hevc ? AVVideoCodecType.hevc : AVVideoCodecType.h264,
            AVVideoWidthKey: width,
            AVVideoHeightKey: height,
        ]
        if let bitrate = settings.bitrate {
            output[AVVideoCompressionPropertiesKey] = [AVVideoAverageBitRateKey: bitrate]
        }
        let input = AVAssetWriterInput(mediaType: .video, outputSettings: output)
        input.expectsMediaDataInRealTime = true
        let adaptor = AVAssetWriterInputPixelBufferAdaptor(assetWriterInput: input, sourcePixelBufferAttributes: [
            kCVPixelBufferPixelFormatTypeKey as String: kCVPixelFormatType_32BGRA,
            kCVPixelBufferWidthKey as String: width,
            kCVPixelBufferHeightKey as String: height,
        ])
        guard writer.canAdd(input) else { throw CocoaError(.fileWriteUnknown) }
        writer.add(input)
        guard writer.startWriting() else { throw writer.error ?? CocoaError(.fileWriteUnknown) }
        writer.startSession(atSourceTime: .zero)
        self.writer = writer
        self.input = input
        self.adaptor = adaptor
        start = time
    }
}
