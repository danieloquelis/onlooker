import Foundation

/// One block from the phone's microphone.
public struct MicrophoneBlock: Sendable {
    /// 16 bits a sample, the channels taking turns.
    public let samples: Data
    public let format: SoundFormat
    /// Phone clock, seconds: when the first sample was heard.
    public let time: Double

    public init(samples: Data, format: SoundFormat, time: Double) {
        self.samples = samples
        self.format = format
        self.time = time
    }
}

/// The phone's microphone: the real one on the phone, something made up in
/// tests. Only used once the person has allowed the microphone.
public protocol MicrophoneSource: AnyObject, Sendable {
    /// Starts listening, if it is not already. `handler` is called for every
    /// block, on a thread of the source's own.
    func start(_ handler: @escaping @Sendable (MicrophoneBlock) -> Void)
    func stop()
    /// What the system says lies between a sound reaching the microphone
    /// and its samples' time, in seconds. Not taken off the blocks' times;
    /// the take log has it (DESIGN.md, "Sound").
    var inputLatency: Double { get }
}

/// The block handler, held as a class for the reason `FrameHandler` gives.
final class MicrophoneHandler: Sendable {
    private let call: @Sendable (MicrophoneBlock) -> Void

    init(_ call: @escaping @Sendable (MicrophoneBlock) -> Void) { self.call = call }

    func callAsFunction(_ block: MicrophoneBlock) { call(block) }
}
