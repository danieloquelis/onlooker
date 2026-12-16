import Foundation

/// Every number the app's logic uses, with what it rests on. Measured
/// thresholds are here and nowhere else.
public enum Tuning {
    /// The pairing code's printed width (PROTOCOL.md: 50 mm).
    public static let qrMillimetres: Float = 50

    /// A camera frame is a key frame (its image is kept, and the headset may
    /// render the content for it) when at least this long has
    /// passed since the last one, in seconds. Three quarters of a thirtieth
    /// of a second: between one and two frames of a camera at 60 a second,
    /// so every second frame is one; and at 30 a second, every frame. The
    /// iPhone 15 Pro's camera went from 60 to 30 a second 11.5 minutes into
    /// a session once (hot, most likely), and counting frames then gave 15
    /// pictures a second.
    public static let keyFrameDue: Double = 0.75 / 30

    /// How often a frame's person mask and depth are put in numbers for the
    /// log, in seconds. Chosen: often enough to see
    /// them move, seldom enough to cost nothing.
    public static let depthSampleInterval: Double = 1.0
    /// How many key frames are kept: 24, 1.6 s at 15 a second.
    /// The longest a picture has taken to arrive is 263 ms (DESIGN.md, "Link").
    public static let keyFramesKept = 24
    /// The time from one key frame to the next, until two are kept to read
    /// it from: every second frame of a camera at 60 a second.
    public static let keyFrameSpacing: Double = 1.0 / 30
    /// At most this many pictures wait for their camera image; with more,
    /// the oldest is dropped. A picture gets here some 40 ms before its
    /// image does (the camera hands a frame over 41 ms after taking it,
    /// measured on an iPhone 15 Pro), so one or two wait at a time.
    public static let picturesHeld = 4
    /// The camera's rotation is kept for this many frames: 2 s at 60 a
    /// second. A picture says which pose it was drawn from; that pose was
    /// some 90 ms before the picture's moment, 195 ms at most on the desk.
    public static let posesKept = 120
    /// A turn of the phone smaller than this, between the pose a picture was
    /// drawn from and its camera image, is left alone: 0.005 degrees is a
    /// tenth of a pixel in a picture 1440 wide, and a tripod stays under it.
    public static let turnWorthUndoing: Double = 0.005
    /// A picture's pose is the kept one whose time is within this. The
    /// header carries the time to a tenth of a millisecond (PROTOCOL.md,
    /// "Packet"); frames are 16.7 ms apart.
    public static let poseMatch: Double = 0.001

    /// The picture's width when the headset has not said yet: the package's.
    public static let defaultPictureWidth = 1440

    /// A step in the phone's speed bigger than this from one frame to the
    /// next is ARKit correcting its map, not a hand moving: 20 mm a frame,
    /// 1.2 m/s at 60 frames a second.
    public static let trackingJumpMetres: Float = 0.02

    /// The headset's pictures count as arriving if one came this recently.
    /// After a longer pause the plain camera is shown again.
    public static let pictureTimeout: Double = 0.5
    /// A pause this long ends a take's link: the next pictures are a new pairing.
    public static let pairingGap: Double = 2.0

    /// At most this many decoded frames wait to be drawn; more are skipped.
    /// Decoding is never skipped: each frame builds on the one before.
    public static let framesWaiting = 2

    /// Coming back to a kept pairing. The map is kept this often, in
    /// seconds: saving took 50 ms at most and the frame rate held, measured
    /// on an iPhone 15 Pro.
    public static let mapSaveInterval: Double = 5

    /// How often the session reports its state to the interface.
    public static let statusInterval: Double = 0.5
    /// How often the session logs its rates. Chosen, not measured: often
    /// enough to follow a take, rarely enough to read.
    public static let reportInterval: Double = 5

    /// Recordings are written in fragments of this length, so a file plays
    /// even if the app is killed.
    public static let recordingFragment: Double = 1.0

    /// Sound that comes after a recording is asked for and before its first
    /// picture is kept this long, in seconds: the first picture sets the
    /// file's zero, and sound from after it belongs in the file. Chosen, not
    /// measured: a picture is shown some 50 ms after its camera image, so a
    /// second is plenty.
    public static let soundKeptBeforeRecording: Double = 1.0
}

/// The phone's clock: the times the link puts in pongs and poses
/// (PROTOCOL.md, "Clocks"). It is set from the date once, when first read,
/// and counts on from there by the system's uptime. So it runs steadily,
/// it does not go back when the app starts again (a headset left running
/// holds times from the run before), and the uptime itself never leaves
/// the phone. Camera frames and the microphone are stamped with the
/// uptime: `fromUptime` brings their times here.
public enum PhoneClock {
    private static let start = (uptime: ProcessInfo.processInfo.systemUptime,
                                date: Date().timeIntervalSinceReferenceDate)
    public static var now: Double { fromUptime(ProcessInfo.processInfo.systemUptime) }
    public static func fromUptime(_ uptime: Double) -> Double { start.date + (uptime - start.uptime) }
}
