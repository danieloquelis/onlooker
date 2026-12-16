#if os(iOS)
import AVFoundation
import os

/// The phone's own microphone, for voices and the room (DESIGN.md, "Sound").
/// It listens through the system's sound engine, apart from ARKit, so
/// switching it on and off never touches the camera or its tracking.
///
/// A block's time is the engine's own for its first sample, in the clock the
/// camera's frames are stamped with (the phone's uptime).
public final class PhoneMicrophone: MicrophoneSource, @unchecked Sendable {
    private let engine = AVAudioEngine()
    private let queue = DispatchQueue(label: "dev.onlooker.microphone", qos: .userInitiated)
    private let log = Logger(subsystem: "dev.onlooker.app", category: "microphone")
    /// Only on `queue`.
    private var handler: MicrophoneHandler?
    private var observers: [NSObjectProtocol] = []

    public init() {}

    public var inputLatency: Double { AVAudioSession.sharedInstance().inputLatency }

    public func start(_ handler: @escaping @Sendable (MicrophoneBlock) -> Void) {
        queue.async { [self] in
            self.handler = MicrophoneHandler(handler)
            if observers.isEmpty { observe() }
            if !engine.isRunning { run() }
        }
    }

    public func stop() {
        queue.async { [self] in
            guard handler != nil else { return }
            handler = nil
            observers.forEach(NotificationCenter.default.removeObserver)
            observers = []
            engine.inputNode.removeTap(onBus: 0)
            engine.stop()
            SoundSession.forPlayback()
        }
    }

    /// On `queue`.
    private func run() {
        guard let handler else { return }
        let session = AVAudioSession.sharedInstance()
        do {
            // Playing too, through the speaker: the library's videos are
            // still heard while the microphone listens.
            try session.setCategory(.playAndRecord, mode: .videoRecording, options: [.defaultToSpeaker])
            try session.setActive(true)
            // The phone films with its back camera: of its own microphones,
            // the one that faces the same way. A microphone the person
            // plugged in is left as it is.
            if let input = session.currentRoute.inputs.first, input.portType == .builtInMic,
               let back = input.dataSources?.first(where: { $0.orientation == .back }) {
                try? input.setPreferredDataSource(back)
            }
            let input = engine.inputNode
            let format = input.outputFormat(forBus: 0)
            guard format.sampleRate >= 1, format.channelCount >= 1 else {
                log.error("the microphone gives no sound format")
                return
            }
            let rate = Int(format.sampleRate.rounded()), channels = min(Int(format.channelCount), 2)
            input.removeTap(onBus: 0)
            // The engine picks the block's length; the number asked for is a wish.
            input.installTap(onBus: 0, bufferSize: AVAudioFrameCount(rate / 50), format: format) { buffer, when in
                Self.hand(buffer, at: when, rate: rate, channels: channels, to: handler)
            }
            engine.prepare()
            try engine.start()
            let source = session.currentRoute.inputs.first
            log.info("""
                listening: \(rate, privacy: .public) samples a second, \(channels, privacy: .public) channel(s), \
                \(source?.portType.rawValue ?? "no input", privacy: .public) \
                \(source?.selectedDataSource?.dataSourceName ?? "", privacy: .public), \
                input latency \(session.inputLatency * 1000, format: .fixed(precision: 1), privacy: .public) ms
                """)
        } catch {
            log.error("the microphone did not start: \(error.localizedDescription, privacy: .public)")
        }
    }

    /// The engine stops when the phone's sound route changes (headphones in
    /// or out) and when something else takes the sound (a call). Start
    /// again, with whatever format the microphone has then.
    private func observe() {
        let center = NotificationCenter.default
        observers.append(center.addObserver(forName: .AVAudioEngineConfigurationChange, object: engine, queue: nil) {
            [weak self] _ in self?.restart()
        })
        observers.append(center.addObserver(forName: AVAudioSession.interruptionNotification, object: nil, queue: nil) {
            [weak self] note in
            let ended = (note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt)
                .flatMap(AVAudioSession.InterruptionType.init) == .ended
            if ended { self?.restart() }
        })
    }

    private func restart() {
        queue.async { [self] in
            guard handler != nil, !engine.isRunning else { return }
            run()
        }
    }

    /// On the engine's thread: the block as 16 bits, with its time.
    private static func hand(_ buffer: AVAudioPCMBuffer, at when: AVAudioTime, rate: Int, channels: Int,
                             to handler: MicrophoneHandler) {
        let frames = Int(buffer.frameLength)
        guard frames > 0, let floats = buffer.floatChannelData else { return }
        var samples = Data(count: frames * channels * 2)
        samples.withUnsafeMutableBytes { raw in
            let out = raw.bindMemory(to: Int16.self)
            for c in 0..<channels {
                let channel = floats[c]
                for i in 0..<frames {
                    let v = channel[i]
                    out[i * channels + c] = v != v ? 0 : Int16(max(-32767, min(32767, (v * 32767).rounded())))
                }
            }
        }
        // Without a host time, the block ended about now.
        let time = when.isHostTimeValid ? PhoneClock.fromUptime(AVAudioTime.seconds(forHostTime: when.hostTime))
                                        : PhoneClock.now - Double(frames) / Double(rate)
        handler(MicrophoneBlock(samples: samples, format: SoundFormat(rate: rate, channels: channels), time: time))
    }
}
#endif
