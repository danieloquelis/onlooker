import OnlookerCore
import OnlookerKit
import os
import SwiftUI

/// What the camera screen needs from the live session. LiveSession is the
/// real one; previews use a stand-in.
protocol CameraControlling: AnyObject, Sendable {
    var statuses: AsyncStream<LiveStatus> { get }
    func startRecording(settings: TakeRecorder.Settings)
    func stopRecording() async -> MediaItem?
    func takePhoto() async -> MediaItem?
    func dismissLostPlace()
    func setSound(_ sources: SoundSources, microphoneAllowed: Bool)
    func setHeadsetHands(shown: Bool)
    func returnedFromBackground()
    func pairAgain()
}

extension LiveSession: CameraControlling {}

/// The camera screen's state: the session's status, the mode, the shutter.
@Observable
final class CameraModel {
    enum Mode: Hashable { case photo, video }

    var mode: Mode = .video
    private(set) var status = LiveStatus()
    private(set) var lastItem: MediaItem?
    private(set) var isRecording = false
    /// Briefly true when a photo is taken: the screen flashes.
    private(set) var flash = false
    /// Showing the code again, on the person's request.
    var isPairingAgain = false
    /// Tracking has not been normal for `cameraHintDelay`: the camera is
    /// covered, in the dark, or facing something blank.
    private(set) var cameraCantSee = false

    /// Chosen, not measured: long enough not to flash while ARKit starts.
    static let cameraHintDelay: Duration = .seconds(2)
    /// How long "Lined up" stays before the code closes by itself. Chosen,
    /// not measured: long enough to be read.
    static let linedUpHold: Duration = .seconds(1)
    /// Pairing again has locked on the headset; the code closes after
    /// `linedUpHold`.
    var linedUp: Bool { linedUpSince != nil }
    private var linedUpSince: ContinuousClock.Instant?
    /// The headset's lock count when the person asked to pair again; nil if
    /// the headset does not say (then only Done closes the code).
    private var locksWhenAsked: Int?
    private var trackingTroubleSince: ContinuousClock.Instant?

    let library: MediaLibrary
    private let session: CameraControlling
    private let log = Logger(subsystem: "dev.onlooker.app", category: "camera")

    init(session: CameraControlling, library: MediaLibrary, mode: Mode = .video, isRecording: Bool = false) {
        self.session = session
        self.library = library
        self.mode = mode
        self.isRecording = isRecording
        lastItem = library.items().first
        Task { [weak self, statuses = session.statuses] in
            for await status in statuses {
                guard let self else { return }
                self.update(status)
            }
        }
    }

    // What the screen shows follows the session's stage (PROTOCOL.md, "What
    // the phone shows"), which the core works out. Nothing here decides a
    // stage again; these only say which view stands for it.

    /// The code is shown until a headset has lined up with the phone's
    /// world: saying hello is not enough, it goes on reading the code to
    /// line up. Once lined up, pictures that stop do not bring the code
    /// back; only asking to pair again does.
    var showsPairing: Bool { status.stage == .code || isPairingAgain }

    /// What a banner says. Banners, never sheets, so one cannot stack on
    /// the library or settings.
    enum Notice: Equatable {
        /// A headset whose package is too old for this app is calling.
        case headsetNeedsUpdate
        /// The phone's tracking jumped: what is drawn may be off.
        case lostPlace
        /// The headset has no alignment for this world. The code only when
        /// the person asks for it.
        case notLinedUp
        /// No headset is heard, or it is not drawing (off the wearer's
        /// head, its app closed). Not a loading mark: nothing here is
        /// working towards it.
        case headsetAway
    }

    /// The one notice in view, if any: the first that fits. A headset that
    /// needs an update comes before the rest and shows over the code too,
    /// since nothing else can work with that headset. The others give way
    /// to the code.
    var notice: Notice? {
        if status.headsetNeedsUpdate { return .headsetNeedsUpdate }
        if showsPairing { return nil }
        if status.lostPlace { return .lostPlace }
        if status.stage == .notLinedUp { return .notLinedUp }
        if status.stage == .headsetAway { return .headsetAway }
        return nil
    }

    /// The loading mark: the phone is finding the room, or all is in place
    /// and the first picture is on its way.
    var showsMark: Bool { (status.stage == .findingRoom || status.stage == .connecting) && !showsPairing }

    /// With the mark while finding the room: the way out of a search the
    /// tracker never ends by itself. It gives the kept map up.
    var offersFreshStart: Bool { status.stage == .findingRoom && !showsPairing }

    func pairAgain() {
        locksWhenAsked = status.headsetPairing?.locks
        linedUpSince = nil
        isPairingAgain = true
        session.dismissLostPlace()
        session.pairAgain()
    }

    /// The person closes the code after showing it again. The code also
    /// closes by itself once the headset says it has locked again
    /// (PROTOCOL.md, `ping`); Done is for a headset that does not say.
    func donePairingAgain() {
        isPairingAgain = false
        linedUpSince = nil
    }

    func keepFilming() { session.dismissLostPlace() }

    /// The person's choice of sound, and whether the microphone may be used.
    func setSound(_ sources: SoundSources, microphoneAllowed: Bool) {
        session.setSound(sources, microphoneAllowed: microphoneAllowed)
    }

    /// The person's choice of whether the headset's drawn hands are in the picture.
    func setHeadsetHands(shown: Bool) { session.setHeadsetHands(shown: shown) }

    /// The app is in front again after the background.
    func returnedFromBackground() { session.returnedFromBackground() }

    func shutter(quality: RecordingQuality) {
        switch mode {
        case .photo:
            Task {
                flash = true
                try? await Task.sleep(for: .milliseconds(120))
                flash = false
            }
            Task {
                if let photo = await session.takePhoto() { lastItem = photo }
            }
        case .video:
            if isRecording {
                isRecording = false
                Task {
                    if let video = await session.stopRecording() { lastItem = video }
                }
            } else {
                isRecording = true
                session.startRecording(settings: quality.settings)
            }
        }
    }

    func refreshLastItem() { lastItem = library.items().first }

    func update(_ new: LiveStatus, at now: ContinuousClock.Instant = .now) {
        // A pairing from the start (the code was the stage, and a headset
        // has lined up since) closes the code that was asked for.
        if isPairingAgain, status.stage == .code, new.stage != .code { donePairingAgain() }
        if isPairingAgain, let asked = locksWhenAsked, let pairing = new.headsetPairing,
           pairing.stage == .locked, pairing.locks > asked {
            let since = linedUpSince ?? now
            linedUpSince = since
            // Closing the code also stops the headset from seeing it and
            // starting yet another pairing.
            if now - since >= Self.linedUpHold { donePairingAgain() }
        }
        if new.tracking == .normal {
            trackingTroubleSince = nil
            cameraCantSee = false
        } else {
            let since = trackingTroubleSince ?? now
            trackingTroubleSince = since
            cameraCantSee = now - since >= Self.cameraHintDelay
        }
        status = new
    }
}

/// A session that makes up its status, for previews.
final class PreviewCameraSession: CameraControlling, @unchecked Sendable {
    let statuses: AsyncStream<LiveStatus>

    /// Repeats `status` twice a second, as the live session does.
    init(_ status: LiveStatus) {
        statuses = AsyncStream { continuation in
            let task = Task {
                while !Task.isCancelled {
                    continuation.yield(status)
                    try? await Task.sleep(for: .milliseconds(500))
                }
            }
            continuation.onTermination = { _ in task.cancel() }
        }
    }

    func startRecording(settings: TakeRecorder.Settings) {}
    func stopRecording() async -> MediaItem? { nil }
    func takePhoto() async -> MediaItem? { nil }
    func dismissLostPlace() {}
    func setSound(_ sources: SoundSources, microphoneAllowed: Bool) {}
    func setHeadsetHands(shown: Bool) {}
    func returnedFromBackground() {}
    func pairAgain() {}
}

extension LiveStatus {
    /// `stage` nil: the pictures if they are arriving, else the code.
    static func preview(_ link: Link = .receiving(headset: "Headset"), recording: Recording? = nil,
                        lostPlace: Bool = false, tracking: TrackingState = .normal,
                        stage: PhoneStage? = nil, headsetNeedsUpdate: Bool = false) -> LiveStatus {
        var status = LiveStatus()
        status.link = link
        status.pairingURL = "onlooker://pair?h=192.0.2.1&p=47800&k=preview&s=50"
        status.picturesPerSecond = 30
        status.delayMilliseconds = 61
        status.tracking = tracking
        status.recording = recording
        status.stage = stage ?? (link.isReceiving ? .receiving : .code)
        status.lostPlace = lostPlace
        status.headsetNeedsUpdate = headsetNeedsUpdate
        return status
    }
}

extension LiveStatus.Link {
    var isReceiving: Bool { if case .receiving = self { true } else { false } }
}
