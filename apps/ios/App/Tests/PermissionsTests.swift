import Foundation
import Testing
@testable import Onlooker

/// The system's side, made up: each answer is set by the test.
final class FakePermissionSystem: PermissionSystem {
    var cameraState = Permissions.State.notAsked
    var photosState = Permissions.State.notAsked
    /// What the next local network check finds; nil for no answer in time.
    var localNetwork: Bool? = true
    private(set) var checks: [Duration?] = []

    func camera() -> Permissions.State { cameraState }
    func requestCamera() async {}
    func photos() -> Permissions.State { photosState }
    func requestPhotos() async {}
    var microphoneState = Permissions.State.notAsked
    /// What the person answers when asked.
    var microphoneAnswer = Permissions.State.allowed
    func microphone() -> Permissions.State { microphoneState }
    func requestMicrophone() async { microphoneState = microphoneAnswer }
    func probeLocalNetwork(timeout: Duration?) async -> Bool? {
        checks.append(timeout)
        return localNetwork
    }
}

private func freshDefaults() -> UserDefaults { UserDefaults(suiteName: UUID().uuidString)! }

struct PermissionsTests {
    /// Refused, turned on in Settings, back in the app: unblocked.
    @Test func localNetworkTurnedOnInSettings() async {
        let system = FakePermissionSystem()
        system.cameraState = .allowed
        system.localNetwork = false
        let permissions = Permissions(system: system, defaults: freshDefaults())
        await permissions.requestLocalNetwork()
        #expect(permissions.localNetwork == .denied)
        #expect(!permissions.canFilm)

        system.localNetwork = true
        await permissions.refresh()
        #expect(permissions.localNetwork == .allowed)
        #expect(permissions.canFilm)
        // The request waits for the person; the check on return does not.
        #expect(system.checks == [nil, Permissions.recheckTimeout])
    }

    @Test func cameraTurnedOnInSettings() async {
        let system = FakePermissionSystem()
        system.cameraState = .denied
        let permissions = Permissions(system: system, defaults: freshDefaults())
        #expect(permissions.camera == .denied)
        system.cameraState = .allowed
        await permissions.refresh()
        #expect(permissions.camera == .allowed)
    }

    /// Checking would bring iOS's prompt up before the person asked for it.
    /// Asked once; an answer changed in Settings is seen on coming back.
    @Test func microphoneIsAskedOnceAndCheckedOnReturn() async {
        let system = FakePermissionSystem()
        system.microphoneAnswer = .denied
        let permissions = Permissions(system: system, defaults: freshDefaults())
        #expect(permissions.microphone == .notAsked)
        await permissions.requestMicrophone()
        #expect(permissions.microphone == .denied)
        system.microphoneAnswer = .allowed
        await permissions.requestMicrophone()   // answered already: not asked again
        #expect(permissions.microphone == .denied)
        system.microphoneState = .allowed
        await permissions.refresh()
        #expect(permissions.microphone == .allowed)
    }

    @Test func neverAskedIsNotChecked() async {
        let system = FakePermissionSystem()
        let permissions = Permissions(system: system, defaults: freshDefaults())
        await permissions.refresh()
        #expect(permissions.localNetwork == .notAsked)
        #expect(system.checks.isEmpty)
    }

    @Test func noAnswerKeepsTheLastOne() async {
        let system = FakePermissionSystem()
        system.localNetwork = false
        let permissions = Permissions(system: system, defaults: freshDefaults())
        await permissions.requestLocalNetwork()
        system.localNetwork = nil
        await permissions.refresh()
        #expect(permissions.localNetwork == .denied)
    }

    /// The answer outlives the app: iOS quits it when a permission changes.
    @Test func answerIsRememberedAcrossLaunches() async {
        let system = FakePermissionSystem()
        let defaults = freshDefaults()
        system.localNetwork = false
        await Permissions(system: system, defaults: defaults).requestLocalNetwork()
        #expect(Permissions(system: system, defaults: defaults).localNetwork == .denied)
        system.localNetwork = true
        await Permissions(system: system, defaults: defaults).requestLocalNetwork()
        #expect(Permissions(system: system, defaults: defaults).localNetwork == .allowed)
    }
}

struct AppModelTests {
    /// Changing a permission in Settings quits the app; it comes back to the
    /// permissions, not to the welcome.
    @Test func comesBackWhereItWas() {
        let defaults = freshDefaults()
        let system = FakePermissionSystem()
        let first = AppModel(defaults: defaults, permissionSystem: system, library: nil, demo: nil)
        #expect(first.stage == .welcome)
        first.finishWelcome()
        #expect(AppModel(defaults: defaults, permissionSystem: system, library: nil, demo: nil).stage == .permissions)
        first.finishPermissions()
        #expect(AppModel(defaults: defaults, permissionSystem: system, library: nil, demo: nil).stage == .camera)
    }
}
