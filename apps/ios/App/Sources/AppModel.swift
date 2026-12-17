import OnlookerCore
import OnlookerKit
import os
import SwiftUI

/// The app's state and services, made once at launch and handed down. The
/// screens get what they need from here and nothing else, so each can be
/// previewed with stand-ins.
@Observable
final class AppModel {
    enum Stage: Equatable { case welcome, permissions, camera }

    var stage: Stage
    let permissions: Permissions
    let library: MediaLibrary?
    let profile: PhoneProfile?
    /// Debug builds: the screen being shown with made-up state, if any.
    let demo: Demo?
    let display = PictureDisplay()
    private(set) var camera: CameraModel?
    @ObservationIgnored private var wasInBackground = false
    private(set) var startError: String?

    private let defaults: UserDefaults
    private let log = Logger(subsystem: "dev.onlooker.app", category: "app")

    init(defaults: UserDefaults = .standard, permissionSystem: PermissionSystem = LivePermissionSystem(),
         library: MediaLibrary? = try? MediaLibrary(), demo: Demo? = Demo.current) {
        self.defaults = defaults
        permissions = Permissions(system: permissionSystem, defaults: defaults)
        self.library = library
        self.demo = demo
        SoundSession.forPlayback()
        if let demo {
            profile = demo == .unsupported ? nil : PhoneProfile.known.first
            stage = demo.stage
        } else {
            profile = Device.profile
            // Remembered step by step: iOS quits the app when a permission
            // is changed in Settings, and the person comes back to where
            // they were.
            stage = if defaults.bool(forKey: PreferenceKey.onboarded) { .camera }
                else if defaults.bool(forKey: PreferenceKey.welcomed) { .permissions }
                else { .welcome }
        }
    }

    func finishWelcome() {
        defaults.set(true, forKey: PreferenceKey.welcomed)
        stage = .permissions
    }

    func finishPermissions() {
        defaults.set(true, forKey: PreferenceKey.onboarded)
        stage = .camera
    }

    /// The scene changed phase. Back in front after the background, the
    /// session mends what iOS took meanwhile (its sockets).
    func scene(_ phase: ScenePhase) {
        switch phase {
        case .background: wasInBackground = true
        case .active:
            if wasInBackground { camera?.returnedFromBackground() }
            wasInBackground = false
        default: break
        }
    }

    /// Starts the camera and the link, once the camera may be used.
    func startCamera() {
        if let demo, camera == nil, let library {
            DemoFeed.start(display)
            camera = CameraModel(session: PreviewCameraSession(demo.status), library: library,
                                 mode: demo == .photo ? .photo : .video, isRecording: demo == .recording)
            return
        }
        guard camera == nil, permissions.camera == .allowed else { return }
        #if targetEnvironment(simulator)
        startError = String(localized: "The simulator has no camera to track.")
        #else
        guard let library else { startError = String(localized: "The app could not make its media folder."); return }
        guard let profile else { return }   // the pair screen says why
        do {
            // A test run may ask for a slower camera: `-cameraFramesASecond 30` at launch.
            let rate = defaults.object(forKey: "cameraFramesASecond") as? Int
                ?? (defaults.string(forKey: "cameraFramesASecond")).flatMap(Int.init)
            // And for the person mask and depth: `-cameraExtras people`, `scene` or `both`.
            var extras = defaults.string(forKey: "cameraExtras").flatMap(CameraExtras.init(name:)) ?? []
            // People in front of content: the choice in Settings, read
            // when the camera starts. `-realInFront depth` at launch sets
            // it for that run only.
            let inFront = (defaults.string(forKey: PreferenceKey.realInFront).flatMap(RealInFront.init) ?? .never)
                .available(with: ARCameraSource.supportedExtras)
            let peopleInFront = inFront == .people, depth = inFront == .depth
            let margin = DepthMargin(rawValue: defaults.integer(forKey: PreferenceKey.depthMargin)) ?? .core
            // The headset's drawn hands: the choice in Settings, which the
            // camera screen also passes on whenever it changes.
            let hands = defaults.string(forKey: PreferenceKey.headsetHands).flatMap(HeadsetHands.init) ?? .hidden
            if peopleInFront { extras.insert(.people) }
            if depth { extras.formUnion([.people, .scene]) }
            // The key and the tracking map, kept so that the headset can come back without a scan.
            // `-standInKey YES` at launch: the stand-ins' key, kept for that run only (DEVELOPING.md).
            let keeper: PairingKeeping? = defaults.bool(forKey: "standInKey")
                ? PairingInMemory(KeptPairing(key: Core.standInKey))
                : try? PairingStore(folder: URL.applicationSupportDirectory.appending(path: "Pairing"))
            let session = try LiveSession(profile: profile, camera: ARCameraSource(framesASecond: rate, extras: extras),
                                          microphone: PhoneMicrophone(),
                                          library: library, sink: display,
                                          // `-takeLog YES` at launch: a log of the run in Documents/Logs (DEVELOPING.md).
                                          take: defaults.bool(forKey: "takeLog") ? TakeLog() : nil,
                                          peopleInFront: peopleInFront, depth: depth,
                                          depthMargin: margin.metres, headsetHands: hands == .shown,
                                          keeper: keeper)
            camera = CameraModel(session: session, library: library)
            session.start()
        } catch {
            log.error("could not start: \(String(describing: error), privacy: .public)")
            startError = String(localized: "Could not listen for the headset. Another app may be using its ports.")
        }
        #endif
    }
}
