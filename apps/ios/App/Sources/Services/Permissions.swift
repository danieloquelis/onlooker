import AVFoundation
import Network
import Photos
import SwiftUI

/// The four things iOS asks the person for. The camera and the local
/// network are needed to film at all; the microphone only for recordings
/// with the phone's own sound; Photos only when something is saved there
/// (apps/ios/DESIGN.md, "Screens").
@Observable
final class Permissions {
    enum State: Equatable, Sendable { case notAsked, allowed, denied }

    private(set) var camera: State
    private(set) var localNetwork: State
    private(set) var photos: State
    private(set) var microphone: State

    private let system: PermissionSystem
    private let defaults: UserDefaults
    private static let localNetworkKey = "localNetworkAllowed"
    /// How long a check on coming back may take before the last answer is
    /// kept. Answered permissions come back well within it.
    static let recheckTimeout: Duration = .seconds(3)

    init(system: PermissionSystem = LivePermissionSystem(), defaults: UserDefaults = .standard) {
        self.system = system
        self.defaults = defaults
        camera = system.camera()
        photos = system.photos()
        microphone = system.microphone()
        // iOS has no way to ask whether local network access was given; the
        // answer is remembered from the last time it was found out, and
        // checked again each time the app comes back (`refresh`).
        localNetwork = switch defaults.object(forKey: Self.localNetworkKey) as? Bool {
        case true?: .allowed
        case false?: .denied
        case nil: .notAsked
        }
    }

    var canFilm: Bool { camera == .allowed && localNetwork == .allowed }

    func requestCamera() async {
        if camera == .notAsked { await system.requestCamera() }
        camera = system.camera()
    }

    /// Brings up iOS's prompt, if it has not been answered, and finds out the
    /// answer. No time limit: the person may take a while over the prompt.
    func requestLocalNetwork() async {
        if let allowed = await system.probeLocalNetwork(timeout: nil) { setLocalNetwork(allowed) }
    }

    func requestPhotos() async {
        await system.requestPhotos()
        photos = system.photos()
    }

    func requestMicrophone() async {
        if microphone == .notAsked { await system.requestMicrophone() }
        microphone = system.microphone()
    }

    /// On coming back to the app, from Settings or anywhere: everything the
    /// person may have changed meanwhile, the local network included.
    func refresh() async {
        camera = system.camera()
        photos = system.photos()
        microphone = system.microphone()
        // Not asked yet means no prompt has been seen: checking would bring
        // it up unasked.
        guard localNetwork != .notAsked else { return }
        if let allowed = await system.probeLocalNetwork(timeout: Self.recheckTimeout) { setLocalNetwork(allowed) }
    }

    private func setLocalNetwork(_ allowed: Bool) {
        localNetwork = allowed ? .allowed : .denied
        defaults.set(allowed, forKey: Self.localNetworkKey)
    }
}

/// What Permissions asks of the system; tests give their own.
protocol PermissionSystem: Sendable {
    func camera() -> Permissions.State
    func requestCamera() async
    func photos() -> Permissions.State
    func requestPhotos() async
    func microphone() -> Permissions.State
    func requestMicrophone() async
    /// True if the app may use the local network, false if not, nil if no
    /// answer came within `timeout`.
    func probeLocalNetwork(timeout: Duration?) async -> Bool?
}

struct LivePermissionSystem: PermissionSystem {
    func camera() -> Permissions.State {
        switch AVCaptureDevice.authorizationStatus(for: .video) {
        case .authorized: .allowed
        case .notDetermined: .notAsked
        default: .denied
        }
    }

    func requestCamera() async { _ = await AVCaptureDevice.requestAccess(for: .video) }

    func photos() -> Permissions.State {
        switch PHPhotoLibrary.authorizationStatus(for: .addOnly) {
        case .authorized, .limited: .allowed
        case .notDetermined: .notAsked
        default: .denied
        }
    }

    func requestPhotos() async { _ = await PHPhotoLibrary.requestAuthorization(for: .addOnly) }

    func microphone() -> Permissions.State {
        switch AVAudioApplication.shared.recordPermission {
        case .granted: .allowed
        case .undetermined: .notAsked
        default: .denied
        }
    }

    func requestMicrophone() async { _ = await AVAudioApplication.requestRecordPermission() }

    func probeLocalNetwork(timeout: Duration?) async -> Bool? { await LocalNetworkProbe().run(timeout: timeout) }
}

/// Finds out whether the app may use the local network, by advertising a
/// Bonjour service and looking for it: found means allowed; the system's
/// "policy denied" means not. The first run brings up iOS's prompt.
nonisolated private final class LocalNetworkProbe: @unchecked Sendable {
    private let queue = DispatchQueue(label: "dev.onlooker.local-network-probe")
    private var listener: NWListener?
    private var browser: NWBrowser?
    private var continuation: CheckedContinuation<Bool?, Never>?

    func run(timeout: Duration?) async -> Bool? {
        await withCheckedContinuation { continuation in
            queue.async { self.start(continuation, timeout: timeout) }
        }
    }

    private func start(_ continuation: CheckedContinuation<Bool?, Never>, timeout: Duration?) {
        self.continuation = continuation
        if let timeout {
            let seconds = Double(timeout.components.seconds) + Double(timeout.components.attoseconds) / 1e18
            queue.asyncAfter(deadline: .now() + seconds) { [weak self] in self?.finish(nil) }
        }
        let service = "_onlooker._udp"
        guard let listener = try? NWListener(using: .udp) else { finish(false); return }
        listener.service = NWListener.Service(name: "onlooker-probe", type: service)
        listener.newConnectionHandler = { $0.cancel() }
        listener.start(queue: queue)
        self.listener = listener

        let browser = NWBrowser(for: .bonjour(type: service, domain: nil), using: .udp)
        browser.stateUpdateHandler = { [weak self] state in
            if case let .waiting(error) = state, case let .dns(code) = error, code == kDNSServiceErr_PolicyDenied {
                self?.finish(false)
            }
        }
        browser.browseResultsChangedHandler = { [weak self] results, _ in
            if !results.isEmpty { self?.finish(true) }
        }
        browser.start(queue: queue)
        self.browser = browser
    }

    /// On the probe's queue only; the first answer counts.
    private func finish(_ allowed: Bool?) {
        guard continuation != nil else { return }
        listener?.cancel()
        browser?.cancel()
        listener = nil
        browser = nil
        continuation?.resume(returning: allowed)
        continuation = nil
    }
}
