import AVFoundation

/// Sound at one rate made into the same sound at another, block after
/// block, by the system's converter. The channels stay as they are.
final class SoundResampler {
    private let converter: AVAudioConverter
    private let from: AVAudioFormat
    private let to: AVAudioFormat
    private let bytesPerSample: Int

    /// Nil if the system has no converter for the two.
    init?(format: SoundFormat, rate: Int) {
        let channels = AVAudioChannelCount(format.channels)
        guard let from = AVAudioFormat(commonFormat: .pcmFormatInt16, sampleRate: Double(format.rate),
                                       channels: channels, interleaved: true),
              let to = AVAudioFormat(commonFormat: .pcmFormatInt16, sampleRate: Double(rate), channels: channels,
                                     interleaved: true),
              let converter = AVAudioConverter(from: from, to: to)
        else { return nil }
        self.converter = converter
        self.from = from
        self.to = to
        bytesPerSample = format.bytesPerSample
    }

    /// The next samples in, the next samples out. The converter keeps a few
    /// to itself between calls, so the counts match over time, not each time.
    func convert(_ samples: Data) -> Data {
        let frames = samples.count / bytesPerSample
        guard frames > 0,
              let input = AVAudioPCMBuffer(pcmFormat: from, frameCapacity: AVAudioFrameCount(frames)),
              let room = input.int16ChannelData
        else { return Data() }
        input.frameLength = AVAudioFrameCount(frames)
        samples.copyBytes(to: UnsafeMutableRawBufferPointer(start: room[0], count: frames * bytesPerSample))
        let capacity = AVAudioFrameCount((Double(frames) * to.sampleRate / from.sampleRate).rounded(.up)) + 64
        guard let output = AVAudioPCMBuffer(pcmFormat: to, frameCapacity: capacity) else { return Data() }
        let source = Once(input)
        var error: NSError?
        let status = converter.convert(to: output, error: &error) { _, state in
            guard let buffer = source.take() else {
                state.pointee = .noDataNow
                return nil
            }
            state.pointee = .haveData
            return buffer
        }
        guard status != .error, let made = output.int16ChannelData else { return Data() }
        return Data(bytes: made[0], count: Int(output.frameLength) * bytesPerSample)
    }

    /// Hands its buffer over one time.
    private final class Once: @unchecked Sendable {
        private var buffer: AVAudioPCMBuffer?
        init(_ buffer: AVAudioPCMBuffer) { self.buffer = buffer }
        func take() -> AVAudioPCMBuffer? {
            defer { buffer = nil }
            return buffer
        }
    }
}
