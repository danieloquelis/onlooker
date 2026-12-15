import Foundation
import OnlookerCore
import OnlookerKit
import Testing
@testable import Onlooker

/// A session that never reports: the test hands the model each status.
private final class SilentSession: CameraControlling, @unchecked Sendable {
    let statuses = AsyncStream<LiveStatus> { _ in }
    func startRecording(settings: TakeRecorder.Settings) {}
    func stopRecording() async -> MediaItem? { nil }
    func takePhoto() async -> MediaItem? { nil }
    private(set) var dismissed = 0
    func dismissLostPlace() { dismissed += 1 }
    private(set) var sound: [(SoundSources, Bool)] = []
    func setSound(_ sources: SoundSources, microphoneAllowed: Bool) { sound.append((sources, microphoneAllowed)) }
    func setHeadsetHands(shown: Bool) {}
    func returnedFromBackground() {}
}

struct CameraModelTests {
    private func model() throws -> CameraModel {
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        return CameraModel(session: SilentSession(), library: try MediaLibrary(folder: folder))
    }

    private func model(_ session: SilentSession) throws -> CameraModel {
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        return CameraModel(session: session, library: try MediaLibrary(folder: folder))
    }

    /// Not while ARKit starts; once tracking has been off for the delay;
    /// gone as soon as it is back.
    @Test func cameraHintWaitsForTheDelay() throws {
        let model = try model()
        let start = ContinuousClock.now
        let limited = LiveStatus.preview(.waiting, tracking: .limited)
        model.update(limited, at: start)
        #expect(!model.cameraCantSee)
        model.update(limited, at: start + .milliseconds(1500))
        #expect(!model.cameraCantSee)
        model.update(limited, at: start + CameraModel.cameraHintDelay)
        #expect(model.cameraCantSee)
        model.update(.preview(.waiting), at: start + .seconds(3))
        #expect(!model.cameraCantSee)
        // The delay starts again from the next time it is off.
        model.update(limited, at: start + .seconds(4))
        #expect(!model.cameraCantSee)
    }

    /// A hello is not enough: the code stays until the pictures come.
    @Test func codeStaysUntilPicturesArrive() throws {
        let model = try model()
        var status = LiveStatus.preview(.connected(headset: "Headset"))
        status.pairings = 1
        model.update(status)
        #expect(model.showsPairing)
        status.link = .receiving(headset: "Headset")
        status.aligned = true
        model.update(status)
        #expect(!model.showsPairing)
        // Pictures stopping later does not bring the code back mid-take.
        status.link = .connected(headset: "Headset")
        model.update(status)
        #expect(!model.showsPairing)
    }

    /// Pairing again closes once the new pairing's pictures come, not at its hello.
    @Test func pairingAgainClosesWhenLinedUpAgain() throws {
        let model = try model()
        var status = LiveStatus.preview()
        model.update(status)
        model.pairAgain()
        #expect(model.showsPairing)
        status.pairings += 1
        status.aligned = false
        status.link = .connected(headset: "Headset")
        model.update(status)
        #expect(model.showsPairing)
        status.aligned = true
        status.link = .receiving(headset: "Headset")
        model.update(status)
        #expect(!model.showsPairing)
    }

    /// The headset's own re-pairing sends the phone nothing, so Done is the
    /// way out, and it is there as soon as the code is shown again.
    @Test func doneClosesPairingAgain() throws {
        let model = try model()
        model.update(.preview())
        model.pairAgain()
        #expect(model.showsPairing)
        model.donePairingAgain()
        #expect(!model.showsPairing)
    }

    /// The notice is never shown over the code, and pairing again clears it.
    @Test func lostPlaceStaysOffThePairingScreen() throws {
        let session = SilentSession()
        let model = try model(session)
        model.update(.preview(lostPlace: true))
        #expect(model.showsLostPlace)
        model.pairAgain()
        #expect(!model.showsLostPlace)
        #expect(session.dismissed == 1)
    }

    /// Pairing again closes by itself once the headset says it has locked
    /// again: "Lined up" first, then the code goes after the hold.
    @Test func pairingAgainClosesWhenTheHeadsetLocks() throws {
        let model = try model()
        let start = ContinuousClock.now
        var status = LiveStatus.preview()
        status.headsetPairing = HeadsetPairing(stage: .locked, locks: 1)
        model.update(status, at: start)
        model.pairAgain()
        // Still the first lock: the headset has not seen the code enough yet.
        model.update(status, at: start + .seconds(1))
        #expect(model.showsPairing && !model.linedUp)
        status.headsetPairing = HeadsetPairing(stage: .liningUp, locks: 1)
        model.update(status, at: start + .seconds(2))
        #expect(model.showsPairing && !model.linedUp)
        status.headsetPairing = HeadsetPairing(stage: .locked, locks: 2)
        model.update(status, at: start + .seconds(5))
        #expect(model.showsPairing && model.linedUp)
        model.update(status, at: start + .seconds(5) + CameraModel.linedUpHold)
        #expect(!model.showsPairing && !model.linedUp)
    }

    /// A headset that does not say leaves the code to Done.
    @Test func withoutTheHeadsetsWordOnlyDoneCloses() throws {
        let model = try model()
        model.update(.preview())
        model.pairAgain()
        var status = LiveStatus.preview()
        status.headsetPairing = HeadsetPairing(stage: .locked, locks: 3)
        model.update(status, at: .now + .seconds(10))
        #expect(model.showsPairing && !model.linedUp)
    }
}
