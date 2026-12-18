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
    private(set) var pairedAgain = 0
    func pairAgain() { pairedAgain += 1 }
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

    /// A hello is not enough: the code stays until the headset has lined up.
    @Test func codeStaysUntilTheHeadsetIsLinedUp() throws {
        let model = try model()
        var status = LiveStatus.preview(.connected(headset: "Headset"))
        status.pairings = 1
        model.update(status)
        #expect(model.showsPairing)
        status.link = .receiving(headset: "Headset")
        status.stage = .receiving
        model.update(status)
        #expect(!model.showsPairing)
        // Pictures stopping later does not bring the code back mid-take.
        status.link = .connected(headset: "Headset")
        status.stage = .connecting
        model.update(status)
        #expect(!model.showsPairing && model.showsMark && !model.offersFreshStart)
    }

    /// Each stage has its own view, and never two at once (PROTOCOL.md,
    /// "What the phone shows").
    @Test func eachStageHasItsOwnView() throws {
        let model = try model()
        func shown(_ stage: PhoneStage) -> [Bool] {
            model.update(.preview(.connected(headset: "Headset"), stage: stage))
            return [model.showsPairing, model.showsMark, model.notice == .headsetAway, model.notice == .notLinedUp]
        }
        #expect(shown(.code) == [true, false, false, false])
        #expect(shown(.findingRoom) == [false, true, false, false] && model.offersFreshStart)
        #expect(shown(.connecting) == [false, true, false, false] && !model.offersFreshStart)
        #expect(shown(.headsetAway) == [false, false, true, false])
        #expect(shown(.notLinedUp) == [false, false, false, true])
        #expect(shown(.receiving) == [false, false, false, false])
        // Asked for, the code covers them all.
        model.update(.preview(.connected(headset: "Headset"), stage: .headsetAway))
        model.pairAgain()
        #expect(model.showsPairing && model.notice == nil && !model.showsMark)
    }

    /// A headset whose package is too old comes before every other notice,
    /// and shows over the code too.
    @Test func aHeadsetThatNeedsAnUpdateComesFirst() throws {
        let model = try model()
        for stage in [PhoneStage.code, .findingRoom, .connecting, .headsetAway, .notLinedUp, .receiving] {
            model.update(.preview(.connected(headset: "Headset"), lostPlace: true, stage: stage, headsetNeedsUpdate: true))
            #expect(model.notice == .headsetNeedsUpdate, "\(stage)")
        }
        #expect(!model.showsPairing)
        model.pairAgain()
        #expect(model.showsPairing && model.notice == .headsetNeedsUpdate)
        // It goes when that headset does, and what was under it is back.
        model.donePairingAgain()
        model.update(.preview(.connected(headset: "Headset"), stage: .headsetAway))
        #expect(model.notice == .headsetAway)
    }

    /// "Pair again" while finding the room gives the kept map up (the
    /// session's part), and the code that follows closes by itself once a
    /// headset has lined up with the new world.
    @Test func pairingAgainWhileFindingTheRoomStartsAfresh() throws {
        let session = SilentSession()
        let model = try model(session)
        model.update(.preview(.connected(headset: "Headset"), stage: .findingRoom))
        #expect(model.offersFreshStart)
        model.pairAgain()
        #expect(session.pairedAgain == 1 && model.showsPairing)
        model.update(.preview(.connected(headset: "Headset"), stage: .code))
        #expect(model.showsPairing)
        model.update(.preview(.connected(headset: "Headset"), stage: .connecting))
        #expect(!model.showsPairing && model.showsMark)
    }

    /// Pairing again closes once the new pairing's pictures come, not at its hello.
    @Test func pairingAgainClosesWhenLinedUpAgain() throws {
        let model = try model()
        var status = LiveStatus.preview()
        model.update(status)
        model.pairAgain()
        #expect(model.showsPairing)
        status.pairings += 1
        status.stage = .code
        status.link = .connected(headset: "Headset")
        model.update(status)
        #expect(model.showsPairing)
        status.stage = .receiving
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
        #expect(model.notice == .lostPlace)
        model.pairAgain()
        #expect(model.notice != .lostPlace)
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
