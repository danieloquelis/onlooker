import AVFoundation
import CoreVideo
import OnlookerCore

/// Writes the pictures shown on screen to a video file, with its sound: the
/// headset app's (PROTOCOL.md, "Sound"), the phone's microphone, or both
/// added together on one track (DESIGN.md, "Sound"). The file is written in
/// fragments, so it plays even if the app is killed mid-take (spike 5).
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

    /// What happened to one source's sound, in its own samples.
    public struct SoundCounts: Equatable, Sendable {
        /// Samples of silence put where sound was missing, samples left out
        /// because they overlapped or came before the file's start, and how
        /// many times either happened once the source had sound in the file.
        public var silence = 0
        public var skipped = 0
        public var breaks = 0
        /// Samples (at the file's rate) that came after their stretch of
        /// the track was written without them.
        public var late = 0
    }

    public let url: URL
    /// Pictures written, and pictures the writer had no room for.
    public private(set) var appended = 0
    public private(set) var dropped = 0
    /// Samples of sound written for each channel; and packets left out:
    /// the writer had no room, or a source changed its format mid-file.
    public private(set) var soundSamples = 0
    public private(set) var soundDropped = 0
    /// The file's sound format, once known.
    public private(set) var sound: SoundFormat?

    public func counts(from origin: SoundOrigin) -> SoundCounts { streams[origin]?.counts ?? SoundCounts() }

    private let settings: Settings
    private var writer: AVAssetWriter?
    private var input: AVAssetWriterInput?
    private var adaptor: AVAssetWriterInputPixelBufferAdaptor?
    private var start: Double?
    private var last = -1.0

    /// One source on its way into the file: placed by its packets' times at
    /// its own rate, made into the file's rate if that differs, then added
    /// to the other source's.
    private struct Stream {
        let format: SoundFormat
        let track: SoundTrack
        let resampler: SoundResampler?
        /// Its number in the mix.
        let index: Int
        var any = false
        var counts = SoundCounts()
    }

    private let origins: [SoundOrigin]
    private var soundInput: AVAssetWriterInput?
    private var soundDescription: CMAudioFormatDescription?
    private var mix: SoundMix?
    private var streams: [SoundOrigin: Stream] = [:]
    /// Sound that came before the first picture, which sets the file's zero.
    private var waiting: [(samples: Data, format: SoundFormat, time: Double, origin: SoundOrigin)] = []

    /// `origins`: the sources this recording takes sound from; sound from
    /// any other is ignored. `sound`: the file's sound format, if a source's
    /// is known already; otherwise that of the first packet to come before
    /// the first picture. None by then: the file has no sound.
    public init(url: URL, settings: Settings = Settings(), sound: SoundFormat? = nil,
                origins: [SoundOrigin] = [.headset]) {
        self.url = url
        self.settings = settings
        self.sound = origins.isEmpty ? nil : sound
        self.origins = origins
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

    /// Adds one packet of sound from one source: `samples` as they came,
    /// 16 bits each, the first of them heard at `time` (phone clock). Sound
    /// from before the first picture is left out; a lost packet leaves
    /// silence. The sources need not come at the file's rate or with its
    /// channels.
    public func appendSound(_ samples: Data, format: SoundFormat, at time: Double, from origin: SoundOrigin = .headset) {
        guard origins.contains(origin) else { return }
        guard format.rate > 0, (1...2).contains(format.channels), samples.count % format.bytesPerSample == 0 else {
            soundDropped += 1
            return
        }
        guard writer != nil else {
            // Not open yet: the first picture has not come. Keep what could
            // still belong after it.
            if sound == nil { sound = format }
            waiting.append((samples, format, time, origin))
            waiting.removeAll { time - $0.time > Tuning.soundKeptBeforeRecording }
            return
        }
        guard soundInput != nil else { soundDropped += 1; return }
        write(samples, format: format, at: time, from: origin)
    }

    /// Closes the file. Nil if no picture was ever written.
    public func finish() async throws -> URL? {
        guard let writer, let input else { return nil }
        drain(all: true)
        input.markAsFinished()
        soundInput?.markAsFinished()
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
        if let sound { openSound(sound, in: writer, zero: time) }
        guard writer.startWriting() else { throw writer.error ?? CocoaError(.fileWriteUnknown) }
        writer.startSession(atSourceTime: .zero)
        self.writer = writer
        self.input = input
        self.adaptor = adaptor
        start = time
        let before = waiting
        waiting = []
        if soundInput != nil { before.forEach { write($0.samples, format: $0.format, at: $0.time, from: $0.origin) } }
    }

    /// The sound's track: AAC, at the file's rate and with its channels.
    /// A file without sound is better than no file, so nothing here throws.
    private func openSound(_ format: SoundFormat, in writer: AVAssetWriter, zero: Double) {
        var description = AudioStreamBasicDescription(
            mSampleRate: Double(format.rate), mFormatID: kAudioFormatLinearPCM,
            mFormatFlags: kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked,
            mBytesPerPacket: UInt32(format.bytesPerSample), mFramesPerPacket: 1,
            mBytesPerFrame: UInt32(format.bytesPerSample), mChannelsPerFrame: UInt32(format.channels),
            mBitsPerChannel: 16, mReserved: 0)
        var made: CMAudioFormatDescription?
        guard CMAudioFormatDescriptionCreate(
            allocator: kCFAllocatorDefault, asbd: &description, layoutSize: 0, layout: nil, magicCookieSize: 0,
            magicCookie: nil, extensions: nil, formatDescriptionOut: &made) == noErr, let made,
            let mix = try? SoundMix(rate: format.rate, channels: format.channels, sources: origins.count)
        else { return }
        let output: [String: Any] = [
            AVFormatIDKey: kAudioFormatMPEG4AAC,
            AVSampleRateKey: format.rate,
            AVNumberOfChannelsKey: format.channels,
        ]
        guard writer.canApply(outputSettings: output, forMediaType: .audio) else { return }
        let input = AVAssetWriterInput(mediaType: .audio, outputSettings: output, sourceFormatHint: made)
        input.expectsMediaDataInRealTime = true
        guard writer.canAdd(input) else { return }
        writer.add(input)
        soundInput = input
        soundDescription = made
        self.mix = mix
    }

    /// The source's stream, made at its first packet after the file opened.
    private func stream(for origin: SoundOrigin, format: SoundFormat) -> Stream? {
        if let stream = streams[origin] { return stream.format == format ? stream : nil }
        guard let sound, let start, let index = origins.firstIndex(of: origin),
              let track = try? SoundTrack(zero: start, rate: format.rate)
        else { return nil }
        var resampler: SoundResampler?
        if format.rate != sound.rate {
            resampler = SoundResampler(format: format, rate: sound.rate)
            if resampler == nil { return nil }
        }
        let stream = Stream(format: format, track: track, resampler: resampler, index: index)
        streams[origin] = stream
        return stream
    }

    private func write(_ samples: Data, format: SoundFormat, at time: Double, from origin: SoundOrigin) {
        guard var stream = stream(for: origin, format: format),
              let place = try? stream.track.place(timestamp: time, samples: samples.count / format.bytesPerSample)
        else { soundDropped += 1; return }
        if place.silence > 0 || place.skip > 0 {
            if stream.any { stream.counts.breaks += 1 }
            stream.counts.silence += place.silence
            stream.counts.skipped += place.skip
        }
        // Silence in pieces of a second at most, so a long gap needs no long buffer.
        var silence = place.silence
        while silence > 0 {
            let piece = min(silence, format.rate)
            stream.counts.late += add(Data(count: piece * format.bytesPerSample), to: stream)
            silence -= piece
        }
        let kept = samples.dropFirst(place.skip * format.bytesPerSample)
        if !kept.isEmpty {
            stream.counts.late += add(Data(kept), to: stream)
            stream.any = true
        }
        streams[origin] = stream
        drain(all: false)
    }

    /// The source's next samples, into the mix at the file's rate. How many
    /// of them were too late for it.
    private func add(_ samples: Data, to stream: Stream) -> Int {
        let ready = stream.resampler?.convert(samples) ?? samples
        guard !ready.isEmpty, let mix else { return 0 }
        return (try? mix.add(source: stream.index, samples: ready, channels: stream.format.channels)) ?? 0
    }

    /// Writes what the mix has finished: all of it when the file closes.
    private func drain(all: Bool) {
        guard let mix, let sound else { return }
        // A second at most at a time.
        while let piece = try? mix.take(all: all, capacity: sound.rate) { put(piece.samples, at: piece.position) }
    }

    /// Hands samples to the writer at their place on the track, counted in
    /// samples from the file's zero.
    private func put(_ samples: Data, at position: Int64) {
        guard let sound, let soundInput, let soundDescription else { return }
        let count = samples.count / sound.bytesPerSample
        var block: CMBlockBuffer?
        guard CMBlockBufferCreateWithMemoryBlock(
            allocator: kCFAllocatorDefault, memoryBlock: nil, blockLength: samples.count,
            blockAllocator: kCFAllocatorDefault, customBlockSource: nil, offsetToData: 0, dataLength: samples.count,
            flags: kCMBlockBufferAssureMemoryNowFlag, blockBufferOut: &block) == kCMBlockBufferNoErr, let block,
            samples.withUnsafeBytes({ bytes in
                CMBlockBufferReplaceDataBytes(with: bytes.baseAddress!, blockBuffer: block, offsetIntoDestination: 0,
                                              dataLength: samples.count)
            }) == kCMBlockBufferNoErr
        else { soundDropped += 1; return }
        var buffer: CMSampleBuffer?
        guard CMAudioSampleBufferCreateReadyWithPacketDescriptions(
            allocator: kCFAllocatorDefault, dataBuffer: block, formatDescription: soundDescription,
            sampleCount: count, presentationTimeStamp: CMTime(value: position, timescale: CMTimeScale(sound.rate)),
            packetDescriptions: nil, sampleBufferOut: &buffer) == noErr, let buffer,
            soundInput.isReadyForMoreMediaData, soundInput.append(buffer)
        else { soundDropped += 1; return }
        soundSamples += count
    }
}
