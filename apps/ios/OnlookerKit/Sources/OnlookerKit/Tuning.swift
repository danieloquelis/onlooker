import Foundation

/// Every number the app's logic uses, with where it came from. Thresholds
/// measured in the spikes are here and nowhere else.
public enum Tuning {
    /// The pairing code's printed width (PROTOCOL.md: 50 mm, spikes 2 to 5).
    public static let qrMillimetres: Float = 50

    /// Every second camera frame is a key frame: its image is kept, and the
    /// headset may render the content for it (spike 5).
    public static let keyFrameEvery = 2
    /// How many key frames are kept: 24, 1.6 s at 15 a second (spike 5).
    /// The longest a picture has taken to arrive is 263 ms (DESIGN.md, "Link").
    public static let keyFramesKept = 24
    /// The time from one key frame to the next, until two are kept to read
    /// it from: every second frame of a camera at 60 a second.
    public static let keyFrameSpacing: Double = 1.0 / 30
    /// At most this many pictures wait for their camera image; with more,
    /// the oldest is dropped. A picture gets here some 40 ms before its
    /// image does (worked out from step 6's first take: the camera hands a
    /// frame over 41 ms after taking it), so one or two wait at a time.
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

    /// The picture's width when the headset has not said yet (spike 5's 1440).
    public static let defaultPictureWidth = 1440

    /// A step in the phone's speed bigger than this from one frame to the
    /// next is ARKit correcting its map, not a hand moving: 20 mm a frame,
    /// 1.2 m/s at 60 frames a second (spike 5).
    public static let trackingJumpMetres: Float = 0.02

    /// The headset's pictures count as arriving if one came this recently.
    /// After a longer pause the plain camera is shown again.
    public static let pictureTimeout: Double = 0.5
    /// A pause this long ends a take's link: the next pictures are a new pairing.
    public static let pairingGap: Double = 2.0

    /// At most this many decoded frames wait to be drawn; more are skipped.
    /// Decoding is never skipped: each frame builds on the one before (spike 5).
    public static let framesWaiting = 2

    /// How often the session reports its state to the interface.
    public static let statusInterval: Double = 0.5
    /// How often the session logs its rates. Chosen, not measured: often
    /// enough to follow a take, rarely enough to read.
    public static let reportInterval: Double = 5

    /// Recordings are written in fragments of this length, so a file plays
    /// even if the app is killed (spike 5).
    public static let recordingFragment: Double = 1.0
}

/// The phone's clock: the one ARKit stamps camera frames with, which the
/// link puts in pongs and poses (PROTOCOL.md, "Clocks").
public enum PhoneClock {
    public static var now: Double { ProcessInfo.processInfo.systemUptime }
}
