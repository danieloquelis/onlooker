import CoreImage
import CoreVideo
import Foundation
import OnlookerCore
import os
import Synchronization
import simd

/// Where the pictures go to be seen: the camera screen.
public protocol PictureSink: AnyObject, Sendable {
    /// Called on the session's picture thread, about 30 times a second.
    func show(_ picture: CVPixelBuffer)
}

/// The phone's side of a take, from camera to screen, recording and photos.
///
/// - Camera frames (a work thread): the camera source's queue only hands
///   each frame over. Its pose goes to the headset at once, never waiting
///   for anything else: the headset's pairing needs them all (60 a second;
///   at 21 a second it never locks).
/// - Key frames (a render thread): 30 times a second (every second frame of
///   a camera at 60 a second) a frame's image is scaled and kept, with how
///   the camera was turned. If the thread is still busy, that
///   frame is not a key frame and the next one is tried: a pose is never
///   held back for an image.
/// - Video (a thread of its own): the headset's packets are decoded, every
///   one, in order.
/// - Sound: the headset app's comes on the video thread, the phone's
///   microphone on a thread of its own; both are handed to the picture
///   thread, which owns the recording (DESIGN.md, "Sound").
/// - Pictures (a render thread): each decoded frame stands for a moment
///   (DESIGN.md, "How one frame travels"). It is laid over the key frame
///   taken nearest that moment, turned by as much as the phone turned since
///   the pose it was drawn from, and the result is shown, recorded and, when
///   asked, saved as a photo. A picture mostly gets here before its camera
///   image does, and waits for it. Until pictures arrive, the plain camera
///   is shown.
/// - Coming back (PROTOCOL.md, "Keeping a pairing"): the key is kept, and
///   once a headset has lined up with the phone's world, the tracking map
///   and its id too. A session started from a kept map, or back from the
///   background, finds its place in the room again; the tracker's poses
///   say `limited` until it has, and the headset keeps its alignment for
///   that world and draws again.
/// - What the screen shows (PROTOCOL.md, "What the phone shows") is one
///   stage, worked out by the core from three facts kept here (`paired`,
///   `findingRoom`, pictures arriving) and the link's state. A new world
///   is made in one place, `newWorld`.
public final class LiveSession: @unchecked Sendable {
    public let statuses: AsyncStream<LiveStatus>

    private let profile: PhoneProfile
    private let camera: CameraSource
    private let microphone: MicrophoneSource?
    private let library: MediaLibrary
    private let sink: PictureSink
    /// People in the camera image are drawn in front of all content, by the
    /// camera's person mask (Settings, "People in front", Always).
    private let peopleInFront: Bool
    /// Depth decides what is in front (docs/PROTOCOL.md, "Distances"): the
    /// headset is asked for its content's distances, and a person shows in
    /// front of content only where the phone's depth says they are nearer.
    private let depthRule: Bool
    /// The rule's numbers: the core's, or with the margin chosen in Settings.
    private let rule: DepthRule
    private let link: PhoneLink
    private let key: String
    private let keeper: PairingKeeping?
    /// The map the session starts from: the one kept, for the world kept.
    private var keptMap: Data?
    private let renderer = PictureRenderer()
    private let keyFrames = KeyFrameStore<KeyImage>()
    private let poses = PoseStore()
    private let frameThread = WorkThread(name: "dev.onlooker.frames")
    private let keyFrameThread = WorkThread(name: "dev.onlooker.key-frames")
    private let pictureThread = WorkThread(name: "dev.onlooker.pictures")
    private let statusQueue = DispatchQueue(label: "dev.onlooker.status", qos: .utility)
    /// Everything written to the keeper goes through here, in order: a
    /// map's save and a new world's clearing of `w` cannot cross.
    private let keepQueue = DispatchQueue(label: "dev.onlooker.keep", qos: .utility)
    private let continuation: AsyncStream<LiveStatus>.Continuation
    private let running = Atomic<Bool>(false)
    private let log = Logger(subsystem: "dev.onlooker.app", category: "session")
    private let take: TakeLog?
    private var statusTimer: DispatchSourceTimer?

    /// A kept camera image, with the camera's rotation and lens when it was taken.
    private struct KeyImage: Sendable {
        let image: FrozenPixelBuffer
        let rotation: simd_quatf
        let lens: Lens
        /// The person mask of that image, when people are drawn in front.
        let people: FrozenPixelBuffer?
        /// The phone's depth map of that image, when depth decides.
        let depth: FrozenPixelBuffer?
    }

    /// A decoded picture on its way to the screen.
    private struct Arrival: @unchecked Sendable {
        let frame: DecodedFrame
        /// The time of the phone pose it was drawn from; the frame's own
        /// time if the headset did not say.
        let poseTime: Double
        let since: Double
    }

    /// What the take log says of a picture shown.
    private struct Shown {
        let moment, poseTime, turn, waited: Double
        let turned: Bool
        /// The picture has the people of its camera image in front.
        let people: Bool
        /// Depth decided where: the frame carried distances and the image had a depth map.
        let depth: Bool
    }

    /// Everything the queues share.
    private struct Shared {
        var epoch = TrackingEpoch()
        /// The camera time of the last key frame.
        var lastKey = -Double.infinity
        /// The camera image time of the last `rule` line in the take log.
        var lastAgreement = -Double.infinity
        var lens: Lens?
        var tracking = TrackingState.none
        var lostPlace = false
        var pictureWidth = Tuning.defaultPictureWidth
        var lastPicture = -Double.infinity
        var waiting = 0
        var pictures = 0, skipped = 0, unmatched = 0
        var delaySum = 0.0, delayCount = 0
        var address: String?
        var pairings = 0
        var headsetPairing: HeadsetPairing?
        var pairingURL: String?
        var linkState: PhoneLinkState?
        /// The tracker's last words on its state, to log each change.
        var trackingDetail: String?
        /// The stage the last status said. Logged at each change.
        var shownStage: PhoneStage?
        /// Whether the last status said a headset needs an update. Logged at each change.
        var saidNeedsUpdate = false
        /// The person's choice: the headset is asked for its app's sound.
        var takesHeadsetSound = true
        /// The person's choice: pictures without the hands the headset draws.
        var withoutHands = false
        /// Counted since the last report (`Tuning.reportInterval`).
        var counts = Counts()
        /// The id of the tracking map in use (PROTOCOL.md, `w`). It changes
        /// in `newWorld` and nowhere else.
        var world = WorldID.make()
        /// The phone's record: a headset has said its alignment was made in
        /// this world (its `pw`), in this run or a kept one. Only then is
        /// there a pairing to come back to, and a map worth keeping.
        var paired = false
        /// The tracker is looking for its place in a map it had: started
        /// from the kept one, or back from the background. Its own word
        /// ends it (tracking normally); no clock does.
        var findingRoom = false
        /// `newWorld` asked the tracker to start afresh; frames from before
        /// may still say it is looking for the old place.
        var restarting = false
        var lastMapSave = -Double.infinity
    }

    /// What the log reports every few seconds: the numbers a take is judged by.
    private struct Counts {
        var frames = 0, framesBusy = 0, keyFrames = 0, keyFramesBusy = 0, breaks = 0, pictures = 0, unmatched = 0
        /// The least stack left, in bytes: on the camera source's queue, and
        /// on the frame thread.
        var cameraQueueRoom = Int.max, frameThreadRoom = Int.max
        var since = PhoneClock.now
        /// The processor time the app had used by then, in seconds.
        var processor = LiveSession.processorTime()
    }
    private let shared = Mutex(Shared())

    /// The processor time this app has used since it started, on all its
    /// threads and cores together, in seconds. Not in it: the graphics
    /// chip, and what the system does for the app in its own processes
    /// (the camera's).
    private static func processorTime() -> Double {
        var usage = rusage()
        guard getrusage(RUSAGE_SELF, &usage) == 0 else { return 0 }
        func seconds(_ t: timeval) -> Double { Double(t.tv_sec) + Double(t.tv_usec) / 1_000_000 }
        return seconds(usage.ru_utime) + seconds(usage.ru_stime)
    }

    /// Only on the picture thread.
    private var held: [Arrival] = []
    private var recorder: TakeRecorder?
    private var recordingStart: Double?
    /// How the headset's sound last came; nil when none has, or the video
    /// connection closed since.
    private var soundFormat: SoundFormat?
    /// The person's choice, and whether they allowed the microphone.
    private var sources = SoundSources.both
    private var microphoneAllowed = false
    /// The microphone was asked to listen; how its sound last came.
    private var listening = false
    private var microphoneFormat: SoundFormat?
    private var photoRequests: [CheckedContinuation<MediaItem?, Never>] = []

    /// Ports 0 are the protocol's; tests pass others. `take` nil: no take
    /// log. `microphone` nil: the phone has none to give.
    public init(profile: PhoneProfile, camera: CameraSource, microphone: MicrophoneSource? = nil,
                library: MediaLibrary, sink: PictureSink, take: TakeLog? = nil, peopleInFront: Bool = false,
                depth: Bool = false, depthMargin: Float? = nil, headsetHands: Bool = true,
                keeper: PairingKeeping? = nil, controlPort: Int = 0, videoPort: Int = 0) throws {
        self.profile = profile
        self.take = take
        self.camera = camera
        self.microphone = microphone
        self.library = library
        self.sink = sink
        self.peopleInFront = peopleInFront
        depthRule = depth
        rule = depthMargin.map(DepthRule.core.with(margin:)) ?? .core
        self.keeper = keeper
        let kept = keeper?.load()
        key = kept?.key ?? SessionKey.make()
        // A kept world is one a headset lined up with: `w` is written only
        // then, and only with its map.
        if let world = kept?.world, let map = keeper?.loadMap() {
            keptMap = map
            shared.withLock { s in
                s.world = world
                s.paired = true
            }
        } else if kept?.world != nil || (keeper != nil && kept == nil) {
            keeper?.save(KeptPairing(key: key))
        }
        link = try PhoneLink(controlPort: controlPort, videoPort: videoPort, now: PhoneClock.now)
        try link.setKey(key)
        (statuses, continuation) = AsyncStream.makeStream(bufferingPolicy: .bufferingNewest(1))
        shared.withLock { $0.withoutHands = !headsetHands }
        try sendDetails()
    }

    deinit { stop() }

    // MARK: running

    public func start() {
        guard !running.exchange(true, ordering: .relaxed) else { return }
        log.info("core \(Core.version, privacy: .public), \(self.profile.name, privacy: .public)")
        take?.write("start", ["core": Core.version, "model": profile.identifier, "peopleInFront": peopleInFront,
                              "depth": depthRule, "margin": Double(rule.margin), "ramp": Double(rule.ramp),
                              "hands": !shared.withLock { $0.withoutHands }])
        let handler: @Sendable (CameraFrame) -> Void = { [weak self] frame in self?.handOver(frame) }
        if let map = keptMap {
            keptMap = nil
            // Before the first frame can come.
            shared.withLock { $0.findingRoom = true }
            if camera.start(from: map, handler) {
                log.info("starting from the kept map (\(map.count / 1024) KB)")
                take?.write("restoring", ["bytes": map.count])
            } else {
                // The camera started in a world of its own.
                log.error("the kept map could not be used; a fresh one")
                take?.write("keptMapUnusable", ["bytes": map.count])
                newWorld(restartTracking: false)
            }
        } else {
            camera.start(handler)
        }
        pictureThread.run { [self] in listen() }
        let thread = Thread { [weak self] in self?.videoLoop() }
        thread.name = "dev.onlooker.video"
        thread.qualityOfService = .userInteractive
        thread.start()
        let timer = DispatchSource.makeTimerSource(queue: statusQueue)
        timer.schedule(deadline: .now(), repeating: Tuning.statusInterval)
        timer.setEventHandler { [weak self] in self?.reportStatus() }
        timer.resume()
        statusTimer = timer
    }

    public func stop() {
        guard running.exchange(false, ordering: .relaxed) else { return }
        // The headset shows the link lost at once, and keeps the pairing.
        _ = try? link.sendBye(forget: false)
        camera.stop()
        microphone?.stop()
        frameThread.stop()
        keyFrameThread.stop()
        pictureThread.stop()
        statusTimer?.cancel()
        statusTimer = nil
    }

    /// The person chose to keep filming after the phone lost its place.
    public func dismissLostPlace() { shared.withLock { $0.lostPlace = false } }

    /// The app is in front again after being in the background, where iOS
    /// takes its sockets: the link makes them again.
    public func returnedFromBackground() {
        take?.write("returned")
        do { try link.reopen() } catch {
            log.error("link not reopened: \(String(describing: error), privacy: .public)")
        }
    }

    /// The person chose to pair again while the tracker is still looking
    /// for its place: that map is given up for a fresh one, since the
    /// headset can pair only with poses tracked normally. This is the only
    /// thing that ends a search the tracker never finishes (ARKit does not
    /// say it has failed). Once the place is found, pairing again keeps
    /// the map, as at any other time.
    public func pairAgain() {
        guard shared.withLock({ $0.findingRoom }) else { return }
        log.info("pairing again before the place was found; a fresh map")
        take?.write("keptMapDropped")
        newWorld(restartTracking: true)
    }

    /// The tracker's map is a new one: a new world id, and no headset is
    /// lined up with it. The one place a world is made after the session
    /// starts: a headset pairing afresh, the person giving up a search, and
    /// a kept map that could not be used. The headset hears the new id in
    /// the phone's details and drops an alignment made in another world.
    private func newWorld(restartTracking: Bool) {
        if restartTracking { camera.restartTracking() }
        keyFrames.removeAll()
        poses.removeAll()
        pictureThread.run { [self] in held.removeAll() }
        let world = shared.withLock { s -> String in
            s.world = WorldID.make()
            s.paired = false
            s.findingRoom = false
            s.restarting = restartTracking
            s.epoch.restart()
            s.lostPlace = false
            // Pictures from before are of the old world.
            s.lastPicture = -.infinity
            s.lastMapSave = -.infinity
            return s.world
        }
        // The old map is no more: `w` goes at once, so that it is never
        // read with another world's id.
        keepQueue.async { [keeper, key] in keeper?.save(KeptPairing(key: key)) }
        take?.write("world", ["id": world])
        try? sendDetails()
    }

    // MARK: the headset's hands

    /// Whether the pictures have the hands the headset draws for its
    /// wearer: the person's choice. The headset is told at once, without a
    /// new pairing (docs/PROTOCOL.md, `noh`); the wearer sees their hands
    /// either way.
    public func setHeadsetHands(shown: Bool) {
        pictureThread.run { [self] in
            guard shared.withLock({ s in
                guard s.withoutHands == shown else { return false }
                s.withoutHands = !shown
                return true
            }) else { return }
            take?.write("hands", ["shown": shown])
            try? sendDetails()
        }
    }

    // MARK: sound

    /// Where recordings take their sound from: the person's choice, and
    /// whether they allowed the microphone. Takes effect at once for the
    /// headset and the microphone, and from the next recording for a file.
    public func setSound(_ sources: SoundSources, microphoneAllowed: Bool) {
        pictureThread.run { [self] in
            guard sources != self.sources || microphoneAllowed != self.microphoneAllowed else { return }
            self.sources = sources
            self.microphoneAllowed = microphoneAllowed
            take?.write("sound", ["sources": sources.rawValue, "microphoneAllowed": microphoneAllowed])
            // The headset stops sending what will not be used (PROTOCOL.md, `info`).
            shared.withLock { $0.takesHeadsetSound = sources.headset }
            if !sources.headset { soundFormat = nil }
            try? sendDetails()
            listen()
        }
    }

    /// On the picture thread: the microphone listens while the session runs,
    /// the person chose it and allowed it. It listens before a recording
    /// starts, so the recording has it from its first picture.
    private func listen() {
        guard let microphone else { return }
        let wanted = sources.phone && microphoneAllowed && running.load(ordering: .relaxed)
        if wanted {
            if !listening { take?.write("microphone", ["on": true]) }
            listening = true
            // Asked again each time: the microphone starts again if
            // something stopped it meanwhile, and does nothing otherwise.
            microphone.start { [weak self] block in self?.heard(block) }
        } else if listening {
            listening = false
            microphoneFormat = nil
            microphone.stop()
            take?.write("microphone", ["on": false])
        }
    }

    /// On the microphone's thread.
    private func heard(_ block: MicrophoneBlock) {
        pictureThread.run { [self] in
            guard listening else { return }
            if microphoneFormat != block.format {
                microphoneFormat = block.format
                take?.write("microphoneFormat", [
                    "rate": block.format.rate, "channels": block.format.channels, "first": block.time,
                    "samples": block.samples.count / block.format.bytesPerSample,
                    // Read now, with the microphone running: before, the system says 0.
                    "latency": microphone?.inputLatency ?? 0,
                ])
            }
            recorder?.appendSound(block.samples, format: block.format, at: block.time, from: .phone)
        }
    }

    // MARK: recording and photos

    public func startRecording(settings: TakeRecorder.Settings = .init()) {
        pictureThread.run { [self] in
            guard recorder == nil else { return }
            listen()
            let url = library.newVideoURL()
            var origins: [SoundOrigin] = []
            if sources.headset { origins.append(.headset) }
            if listening { origins.append(.phone) }
            // The file's sound is as the headset's comes, if that is known:
            // the app's sound is then written as it was made.
            let format = (sources.headset ? soundFormat : nil) ?? (listening ? microphoneFormat : nil)
            recorder = TakeRecorder(url: url, settings: settings, sound: format, origins: origins)
            recordingStart = PhoneClock.now
            take?.write("record", [
                "file": url.lastPathComponent, "soundRate": format?.rate ?? 0, "soundChannels": format?.channels ?? 0,
                "sources": sources.rawValue, "microphone": listening,
            ])
        }
    }

    /// Ends the recording; the video, if any picture went into it.
    public func stopRecording() async -> MediaItem? {
        let done: TakeRecorder? = await withCheckedContinuation { result in
            pictureThread.run { [self] in
                result.resume(returning: recorder)
                let headset = recorder?.counts(from: .headset) ?? .init()
                let phone = recorder?.counts(from: .phone) ?? .init()
                // Written before the file is closed: `soundSamples` is short
                // of the file's by what the mix still holds (half a second
                // at most).
                take?.write("recordEnd", [
                    "dropped": recorder?.dropped ?? 0, "soundSamples": recorder?.soundSamples ?? 0,
                    "soundRate": recorder?.sound?.rate ?? 0, "soundDropped": recorder?.soundDropped ?? 0,
                    "soundBreaks": headset.breaks, "soundSilence": headset.silence, "soundSkipped": headset.skipped,
                    "soundLate": headset.late,
                    "microphoneBreaks": phone.breaks, "microphoneSilence": phone.silence,
                    "microphoneSkipped": phone.skipped, "microphoneLate": phone.late,
                ])
                recorder = nil
                recordingStart = nil
            }
        }
        guard let done else { return nil }
        do {
            guard let url = try await done.finish() else { return nil }
            return library.items().first { $0.url == url }
        } catch {
            log.error("recording failed: \(error.localizedDescription, privacy: .public)")
            return nil
        }
    }

    /// The next picture, saved as a photo. Nil if none comes within a second.
    public func takePhoto() async -> MediaItem? {
        await withCheckedContinuation { result in
            pictureThread.run { [self] in photoRequests.append(result) }
            DispatchQueue.global().asyncAfter(deadline: .now() + 1) { [self] in
                pictureThread.run { [self] in
                    let late = photoRequests
                    photoRequests.removeAll()
                    late.forEach { $0.resume(returning: nil) }
                }
            }
        }
    }

    // MARK: camera

    /// On the camera source's queue: hands the frame to the frame thread.
    /// At most two wait, so ARKit's images are not held.
    private func handOver(_ frame: CameraFrame) {
        let room = StackRoom.left()
        let taken = frameThread.tryRun(limit: 2) { [self] in cameraFrame(frame) }
        shared.withLock { s in
            s.counts.cameraQueueRoom = min(s.counts.cameraQueueRoom, room)
            if !taken { s.counts.framesBusy += 1 }
        }
    }

    /// On the frame thread: cheap work only.
    private func cameraFrame(_ frame: CameraFrame) {
        let now = PhoneClock.now
        let room = StackRoom.left()
        handleEvents(now: now)

        var keyDue = false, showCamera = false, newLens = false, found = false, looking = false, nothingToFind = false
        var detailChanged: String?
        var epoch = 0, width = Tuning.defaultPictureWidth
        let tracking = frame.tracking
        var broke: TrackingEpoch.Break?
        shared.withLock { s in
            // Finding the room: the tracker's own word starts and ends it.
            // While it looks, its poses say `limited` by themselves, so the
            // headset draws nothing. No clock: it goes on looking for as
            // long as it takes, and the person can pair again meanwhile.
            if !frame.relocalizing { s.restarting = false }
            if s.findingRoom {
                if frame.tracking == .normal {
                    s.findingRoom = false
                    found = true
                }
            } else if frame.relocalizing, !s.restarting {
                if s.paired {
                    s.findingRoom = true
                    looking = true
                } else {
                    // No headset is lined up with this map: there is no
                    // place worth finding, and a fresh map is as good.
                    nothingToFind = true
                }
            }
            if s.lens != frame.lens { s.lens = frame.lens; newLens = true }
            s.tracking = frame.tracking
            if let detail = frame.trackingDetail, detail != s.trackingDetail {
                s.trackingDetail = detail
                detailChanged = detail
            }
            s.counts.frameThreadRoom = min(s.counts.frameThreadRoom, room)
            broke = s.epoch.add(frame.position, trackingNormally: frame.tracking == .normal)
            if broke != nil {
                s.counts.breaks += 1
                // Mid-take, the pairing no longer fits what comes after a break.
                if now - s.lastPicture < Tuning.pairingGap { s.lostPlace = true }
            }
            epoch = s.epoch.epoch
            s.counts.frames += 1
            keyDue = frame.timestamp - s.lastKey >= Tuning.keyFrameDue
            showCamera = now - s.lastPicture > Tuning.pictureTimeout
            width = s.pictureWidth
        }
        if let detailChanged {
            take?.write("tracking", at: now, ["state": detailChanged])
        }
        if found {
            log.info("the place is found again")
            take?.write("restored", at: now)
        }
        if looking {
            log.info("looking for the place again (the camera was away)")
            take?.write("lookingAgain", at: now)
        }
        if nothingToFind {
            log.info("the camera was away and no headset is lined up; a fresh map")
            newWorld(restartTracking: true)
        }
        if newLens { try? sendDetails() }
        if let d = frame.depth {
            take?.write("depth", at: now, [
                "maskWidth": d.maskWidth, "maskHeight": d.maskHeight, "personShare": d.personShare ?? -1,
                "personDepth": d.personDepth ?? -1, "sceneWidth": d.sceneWidth, "sceneHeight": d.sceneHeight,
                "sceneCentre": d.sceneCentre ?? -1, "sceneSure": d.sceneSure ?? -1,
                "sceneHalfSure": d.sceneHalfSure ?? -1, "sceneAtPeople": d.sceneAtPeople ?? -1,
            ])
        }
        poses.add(frame.rotation, at: frame.timestamp)
        switch broke {
        case let .jump(size)?: log.notice("tracking jumped \(Int(size * 1000)) mm, epoch \(epoch)")
        case .resumed?: log.notice("tracking back after a spell, epoch \(epoch)")
        case nil: break
        }

        // A key frame only if its thread can take it now: one waiting at most,
        // so ARKit's camera images are not held (it stalls if they are).
        var isKey = false
        if keyDue {
            let image = FrozenPixelBuffer(frame.image), time = frame.timestamp
            let rotation = frame.rotation, lens = frame.lens
            let keyWidth = width, plainCamera = showCamera
            let people = peopleInFront || depthRule ? frame.people.map(FrozenPixelBuffer.init) : nil
            let depth = depthRule ? frame.sceneDepth.map(FrozenPixelBuffer.init) : nil
            isKey = keyFrameThread.tryRun(limit: 1) { [self] in
                keepKeyFrame(image, people: people, depth: depth, at: time, rotation: rotation, lens: lens,
                             width: keyWidth, showCamera: plainCamera)
            }
            let accepted = isKey
            shared.withLock { s in
                if accepted { s.lastKey = time; s.counts.keyFrames += 1 } else { s.counts.keyFramesBusy += 1 }
            }
        }
        do {
            try link.sendPose(time: frame.timestamp, position: frame.position, rotation: frame.rotation,
                              tracking: tracking, epoch: epoch, isKey: isKey)
        } catch {
            log.error("pose not sent: \(String(describing: error), privacy: .public)")
        }
    }

    /// On the key frame thread.
    private func keepKeyFrame(_ image: FrozenPixelBuffer, people: FrozenPixelBuffer?, depth: FrozenPixelBuffer?,
                              at time: Double, rotation: simd_quatf, lens: Lens,
                              width: Int, showCamera: Bool) {
        guard let buffer = renderer.keyFrame(from: image.buffer, width: width) else { return }
        let kept = FrozenPixelBuffer(buffer)
        // The mask and the depth map are the camera's own buffers too: copies are kept.
        let mask = people.flatMap { renderer.copy(mask: $0.buffer) }.map(FrozenPixelBuffer.init)
        let map = depth.flatMap { renderer.copy(mask: $0.buffer) }.map(FrozenPixelBuffer.init)
        keyFrames.add(KeyImage(image: kept, rotation: rotation, lens: lens, people: mask, depth: map), at: time)
        pictureThread.run { [self] in
            // Pictures that were waiting for this image.
            if !held.isEmpty {
                let waiting = held
                held.removeAll()
                waiting.forEach(place)
            }
            // Until the headset's pictures come, the plain camera is the picture.
            if showCamera, let picture = renderer.render(Compositor.upright(CIImage(cvPixelBuffer: kept.buffer))) {
                present(picture, time: time, shown: nil)
            }
        }
    }

    private func handleEvents(now: Double) {
        while let event = try? link.nextEvent(now: now) {
            switch event {
            case let .hello(address, reset, _):
                log.info("hello from the headset\(reset ? ", a new pairing" : "", privacy: .public)")
                take?.write("hello", at: now, ["reset": reset])
                if reset {
                    // A new pairing starts from a clean map, with nothing kept from before.
                    shared.withLock { $0.pairings += 1 }
                    newWorld(restartTracking: true)
                }
                _ = address
            case let .lost(_, time):
                log.info("headset lost")
                take?.write("lost", at: time)
            case let .bye(_, forget, time):
                log.info("headset closed\(forget ? ", pairing dropped" : "", privacy: .public)")
                take?.write("bye", at: time, ["forget": forget])
                if forget {
                    // The headset dropped its pairing: there is none here
                    // either, and the code shows. The world stays.
                    shared.withLock { $0.paired = false }
                    keepQueue.async { [keeper, key] in keeper?.save(KeptPairing(key: key)) }
                }
            case .videoOpened:
                log.info("video opened")
                take?.write("videoOpen", at: now)
            case .videoClosed:
                log.info("video closed")
                take?.write("videoClose", at: now)
                pictureThread.run { [self] in soundFormat = nil }
            }
        }
    }

    /// The phone's details as they are now; the link tells the headset if
    /// they changed.
    private func sendDetails() throws {
        let (lens, sound, withoutHands, world) = shared.withLock {
            ($0.lens, $0.takesHeadsetSound, $0.withoutHands, $0.world)
        }
        try link.setDetails(PhoneDetails(model: profile.identifier, qrMillimetres: Tuning.qrMillimetres,
                                         leverMillimetres: profile.leverMillimetres, lens: lens, takesSound: sound,
                                         takesDepth: depthRule, withoutHands: withoutHands, world: world))
    }

    // MARK: video

    private func videoLoop() {
        let decoder: VideoDecoder
        do { decoder = try VideoDecoder() } catch {
            log.fault("no decoder: \(String(describing: error), privacy: .public)")
            return
        }
        // The decoder carries one time through; the pose's waits here for
        // the frame to come out.
        var poseTimes: [(moment: Double, pose: Double)] = []
        while running.load(ordering: .relaxed) {
            var any = false
            do {
                while try link.takeVideoPacket({ header, payload in
                    shared.withLock { $0.pictureWidth = header.width }
                    if header.kind != .settings {
                        poseTimes.append((header.timestamp, header.poseTime))
                        if poseTimes.count > Tuning.picturesHeld { poseTimes.removeFirst() }
                    }
                    try decoder.decode(header, payload: payload)
                    while let frame = try decoder.nextFrame() {
                        let pose = poseTimes.first { $0.moment == frame.timestamp }?.pose ?? frame.timestamp
                        poseTimes.removeAll { $0.moment <= frame.timestamp }
                        arrived(frame, poseTime: pose)
                    }
                }) { any = true }
                // The headset app's sound, for the recording only: it is not
                // played here (PROTOCOL.md, "Sound").
                while try link.takeSoundPacket({ header, samples in
                    let format = SoundFormat(rate: header.rate, channels: header.channels)
                    let copy = Data(buffer: samples)
                    let time = header.timestamp
                    pictureThread.run { [self] in
                        // Still coming for a moment after the person turned it off.
                        guard sources.headset else { return }
                        soundFormat = format
                        recorder?.appendSound(copy, format: format, at: time, from: .headset)
                    }
                }) { any = true }
            } catch {
                log.error("video: \(String(describing: error), privacy: .public)")
            }
            // The core's API is polled; a packet waits at most 2 ms.
            if !any { Thread.sleep(forTimeInterval: 0.002) }
        }
    }

    /// A decoded frame. Drawing may be skipped when it falls behind; decoding may not.
    private func arrived(_ frame: DecodedFrame, poseTime: Double) {
        let busy = shared.withLock { s -> Bool in
            if s.waiting >= Tuning.framesWaiting { s.skipped += 1; return true }
            s.waiting += 1
            return false
        }
        guard !busy else { return }
        let arrival = Arrival(frame: frame, poseTime: poseTime, since: PhoneClock.now)
        pictureThread.run { [self] in
            defer { shared.withLock { $0.waiting -= 1 } }
            place(arrival)
        }
    }

    // MARK: pictures (picture thread only)

    /// Draws a picture over its camera image, holds it until that image
    /// comes, or gives it up.
    private func place(_ arrival: Arrival) {
        switch keyFrames.match(arrival.frame.timestamp) {
        case let .found(key, time):
            draw(arrival, over: key, takenAt: time)
        case .wait:
            held.append(arrival)
            if held.count > Tuning.picturesHeld { giveUp(held.removeFirst(), why: "its camera image never came") }
        case .none:
            giveUp(arrival, why: "no camera image kept for its moment")
        }
    }

    private func giveUp(_ arrival: Arrival, why: String) {
        shared.withLock { $0.unmatched += 1; $0.counts.unmatched += 1 }
        take?.write("unmatched", ["for": arrival.frame.timestamp, "why": why])
    }

    private func draw(_ arrival: Arrival, over key: KeyImage, takenAt time: Double) {
        let frame = arrival.frame
        // How far the phone turned between the pose the picture was drawn
        // from and this image; undone if it is worth undoing.
        var correction: simd_float3x3?
        var turn = 0.0
        if arrival.poseTime != frame.timestamp, let drawn = poses.rotation(at: arrival.poseTime) {
            let between = key.rotation.inverse * drawn
            turn = Double(2 * atan2(simd_length(between.imag), abs(between.real))) * 180 / .pi
            if turn >= Tuning.turnWorthUndoing {
                let scale = Float(CVPixelBufferGetWidth(frame.pixelBuffer)) / key.lens.imageSize.x
                correction = PictureCorrection.matrix(lens: key.lens, scale: scale, drawn: drawn, image: key.rotation)
            }
        }
        // Depth decides only with both halves: the content's distances in
        // the frame and the phone's depth map of the image. Without them
        // the picture is as it was before depth.
        let byDepth = depthRule && frame.distances && key.depth != nil && key.people != nil
        let people = peopleInFront || byDepth ? key.people?.buffer : nil
        let composed = Compositor.compose(video: frame.pixelBuffer, over: CIImage(cvPixelBuffer: key.image.buffer),
                                          correction: correction, people: people,
                                          depth: byDepth ? key.depth?.buffer : nil, rule: rule)
        // Once a second, what the rule had to work with (the margin is to
        // be set from it).
        if byDepth, let mask = key.people?.buffer, let map = key.depth?.buffer,
           shared.withLock({ s in
               guard time - s.lastAgreement >= 1 else { return false }
               s.lastAgreement = time
               return true
           }), let a = DepthAgreement.measure(video: frame.pixelBuffer, people: mask, depth: map, rule: rule) {
            // With no place to count, the five are left at 0.
            let b = a.behind.count == 5 ? a.behind.map(Double.init) : [0, 0, 0, 0, 0]
            // The same as Core Image has it in the picture: `shown` beside
            // `front`, and its two inputs beside the means. -1: not read.
            var seen: Compositor.Seen?, noRule = ""
            do {
                seen = try Compositor.seen(video: frame.pixelBuffer, people: mask, depth: map,
                                           in: CIImage(cvPixelBuffer: key.image.buffer).extent,
                                           correction: correction, rule: rule, context: renderer.context)
            } catch {
                noRule = (error as? Compositor.NoRule)?.why ?? String(describing: error)
            }
            take?.write("rule", at: PhoneClock.now, [
                "people": a.people, "measured": a.measured, "withContent": a.withContent,
                "real": Double(a.real), "content": Double(a.content),
                "behind5": b[0], "behind25": b[1], "behind50": b[2], "behind75": b[3], "behind95": b[4],
                "front": a.front, "shown": seen?.shown ?? -1,
                "frontAnywhere": a.frontAnywhere, "shownAnywhere": seen?.shownAnywhere ?? -1,
                "meanReal": Double(a.meanReal), "seenReal": Double(seen?.real ?? -1),
                "meanLevel": Double(a.meanLevel), "seenLevel": Double(seen?.level ?? -1),
                "noRule": noRule,
            ])
        }
        guard let picture = renderer.render(Compositor.upright(composed)) else { return }
        present(picture, time: time, shown: Shown(
            moment: frame.timestamp, poseTime: arrival.poseTime, turn: turn, waited: PhoneClock.now - arrival.since,
            turned: correction != nil, people: people != nil, depth: byDepth))
    }

    /// `time`: when the camera image in the picture was taken. `shown`: nil
    /// for the plain camera.
    private func present(_ picture: CVPixelBuffer, time: Double, shown: Shown?) {
        let now = PhoneClock.now
        if let shown {
            take?.write("picture", at: now, [
                "for": shown.moment, "image": time, "from": shown.poseTime, "turn": shown.turn, "turned": shown.turned,
                "waited": shown.waited, "recording": recorder != nil, "people": shown.people, "depth": shown.depth,
            ])
            shared.withLock { s in
                s.lastPicture = now
                s.pictures += 1
                s.counts.pictures += 1
                s.delaySum += now - time
                s.delayCount += 1
            }
        } else if shared.withLock({ now - $0.lastPicture <= Tuning.pictureTimeout }) {
            return  // the headset's pictures came meanwhile
        }
        sink.show(picture)
        if let recorder {
            do { try recorder.append(picture, at: time) } catch {
                log.error("recording: \(error.localizedDescription, privacy: .public)")
            }
        }
        if !photoRequests.isEmpty {
            let requests = photoRequests
            photoRequests.removeAll()
            let item = renderer.heif(of: picture).flatMap { try? library.savePhoto($0) }
            take?.write("photo", at: now, ["for": time, "file": item?.url.lastPathComponent ?? "none"])
            requests.forEach { $0.resume(returning: item) }
        }
    }

    // MARK: status

    /// The map as it is now, kept with its world's id if that is still the
    /// one in use and a headset is still lined up with it. The last good
    /// map stays if ARKit gives none. The map first, then its id: an id is
    /// never on file without its map.
    private func saveMap(world: String) {
        guard let keeper else { return }
        camera.currentMap { [weak self] map in
            guard let self, let map else { return }
            keepQueue.async { [self] in
                guard shared.withLock({ $0.world == world && $0.paired }) else { return }
                keeper.saveMap(map)
                keeper.save(KeptPairing(key: key, world: world))
            }
        }
    }

    /// One log line with the rates a take is judged by.
    private func report(_ c: Counts, until now: Double) {
        let span = max(now - c.since, 0.001)
        let frames = Double(c.frames) / span, keys = Double(c.keyFrames) / span
        let pictures = Double(c.pictures) / span
        log.info("""
            a second: camera frames and poses \(frames, format: .fixed(precision: 1), privacy: .public), \
            key frames \(keys, format: .fixed(precision: 1), privacy: .public) \
            (\(c.keyFramesBusy, privacy: .public) skipped, thread busy), \
            pictures \(pictures, format: .fixed(precision: 1), privacy: .public) \
            (\(c.unmatched, privacy: .public) without a key frame); tracking breaks \(c.breaks, privacy: .public); \
            frames skipped \(c.framesBusy, privacy: .public); stack left: camera queue \
            \(c.cameraQueueRoom / 1024, privacy: .public) KB, frame thread \(c.frameThreadRoom / 1024, privacy: .public) KB
            """)
    }

    private func reportStatus() {
        let now = PhoneClock.now
        var status = LiveStatus()
        let address = LocalNetwork.address()
        let linkState = try? link.state()
        shared.withLock { s in
            if address != s.address {
                s.address = address
                log.info("local address \(address ?? "none", privacy: .private)")
            }
            status.picturesPerSecond = Double(s.pictures) / Tuning.statusInterval
            status.delayMilliseconds = s.delayCount > 0 ? 1000 * s.delaySum / Double(s.delayCount) : nil
            status.tracking = s.tracking
            status.lostPlace = s.lostPlace
            status.pairings = s.pairings
            // The phone's record of the pairing: set when the headset says
            // its alignment was made in this world, and not by anything
            // less (a kept map, pictures, a headset that says nothing).
            if !s.paired, let linkState, linkState.linedUp(with: s.world) {
                s.paired = true
                s.lastMapSave = -.infinity   // its map is worth keeping from now
                log.info("a headset is lined up with this world")
                take?.write("paired", at: now, ["world": s.world])
            }
            // The stage is the core's to say (PROTOCOL.md, "What the phone
            // shows"): one rule, from these facts and the link's state.
            status.stage = PhoneStage.of(paired: s.paired, findingRoom: s.findingRoom,
                                         pictures: now - s.lastPicture < Tuning.pictureTimeout,
                                         link: linkState, world: s.world)
            if status.stage != s.shownStage {
                s.shownStage = status.stage
                take?.write("screen", at: now, ["shows": String(describing: status.stage)])
            }
            if s.paired, !s.findingRoom, s.tracking == .normal, now - s.lastMapSave >= Tuning.mapSaveInterval {
                s.lastMapSave = now
                saveMap(world: s.world)
            }
            status.headsetPairing = linkState?.headsetPairing
            status.headsetNeedsUpdate = linkState?.oldHeadset ?? false
            if status.headsetNeedsUpdate != s.saidNeedsUpdate {
                s.saidNeedsUpdate = status.headsetNeedsUpdate
                log.info("a headset of an older protocol version \(status.headsetNeedsUpdate ? "is calling" : "has gone quiet", privacy: .public)")
                take?.write("oldHeadset", at: now, ["calling": status.headsetNeedsUpdate])
            }
            if status.headsetPairing != s.headsetPairing {
                s.headsetPairing = status.headsetPairing
                if let p = status.headsetPairing {
                    log.info("headset pairing: \(String(describing: p.stage), privacy: .public), \(p.locks) locks")
                }
            }
            let receiving = now - s.lastPicture < Tuning.pictureTimeout
            if address == nil {
                status.link = .noNetwork
            } else if let headset = linkState?.headset {
                status.link = receiving ? .receiving(headset: headset) : .connected(headset: headset)
            }
            s.pictures = 0
            s.delaySum = 0
            s.delayCount = 0
            if let linkState, linkState != s.linkState {
                s.linkState = linkState
                take?.write("link", at: now, [
                    "headset": linkState.headset != nil, "video": linkState.videoOpen,
                    "pairing": linkState.headsetPairing.map { String(describing: $0.stage) } ?? "unknown",
                    "locks": linkState.headsetPairing?.locks ?? 0,
                    // Which of the phone's worlds its alignment is for, and
                    // whether its app is drawing; "none" and "unknown" as said.
                    "pairingWorld": linkState.headsetPairing?.world ?? "none",
                    "drawing": linkState.headsetDrawing.map { $0 ? "yes" : "no" } ?? "unknown",
                    "hellos": linkState.hellos, "pings": linkState.pings, "poses": linkState.posesSent,
                    "packets": linkState.videoPackets, "dropped": linkState.videoDropped,
                    "sound": linkState.soundPackets, "soundDropped": linkState.soundDropped,
                    "reopened": linkState.socketsReopened,
                    // A headset gone quiet, the headset sessions seen, and
                    // what was refused (no key, an older version, video
                    // from an address that said no good hello).
                    "lost": linkState.lost, "sessions": linkState.headsetSessions,
                    "unopened": linkState.unopened, "oldVersion": linkState.oldVersion,
                    "videoRefused": linkState.videoRefused,
                ])
            }
            if now - s.counts.since >= Tuning.reportInterval {
                let c = s.counts
                take?.write("counts", at: now, [
                    "since": c.since, "frames": c.frames, "framesBusy": c.framesBusy, "keyFrames": c.keyFrames,
                    "keyFramesBusy": c.keyFramesBusy, "pictures": c.pictures, "unmatched": c.unmatched, "breaks": c.breaks,
                    // Processor seconds the app used in that time: what it
                    // costs the phone, as far as the app can tell itself.
                    "processor": LiveSession.processorTime() - c.processor,
                    // Why a camera slows down: the phone is hot (0 nominal
                    // to 3 critical), or saving its battery.
                    "thermal": ProcessInfo.processInfo.thermalState.rawValue,
                    "lowPower": ProcessInfo.processInfo.isLowPowerModeEnabled,
                ])
                report(s.counts, until: now)
                s.counts = Counts()
            }
        }
        if let address {
            status.pairingURL = try? PairingCode(host: address, key: key, sizeMillimetres: Tuning.qrMillimetres).url()
        }
        let url = status.pairingURL.map { String(describing: $0) }
        if shared.withLock({ s in defer { s.pairingURL = url }; return s.pairingURL != url }) {
            take?.write("code", at: now, ["shown": url != nil])
        }
        let report = status
        pictureThread.run { [self] in
            var report = report
            if let recorder, let recordingStart {
                report.recording = .init(seconds: now - recordingStart, dropped: recorder.dropped)
            }
            continuation.yield(report)
        }
    }
}
