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
///   21 a second stalled it, 2026-12-13).
/// - Key frames (a render thread): every second frame's image is scaled and
///   kept, with how the camera was turned. If the thread is still busy, that
///   frame is not a key frame and the next one is tried: a pose is never
///   held back for an image.
/// - Video (a thread of its own): the headset's packets are decoded, every
///   one, in order.
/// - Pictures (a render thread): each decoded frame stands for a moment
///   (DESIGN.md, "How one frame travels"). It is laid over the key frame
///   taken nearest that moment, turned by as much as the phone turned since
///   the pose it was drawn from, and the result is shown, recorded and, when
///   asked, saved as a photo. A picture mostly gets here before its camera
///   image does, and waits for it. Until pictures arrive, the plain camera
///   is shown.
public final class LiveSession: @unchecked Sendable {
    public let statuses: AsyncStream<LiveStatus>

    private let profile: PhoneProfile
    private let camera: CameraSource
    private let library: MediaLibrary
    private let sink: PictureSink
    private let link: PhoneLink
    private let key = SessionKey.make()
    private let renderer = PictureRenderer()
    private let keyFrames = KeyFrameStore<KeyImage>()
    private let poses = PoseStore()
    private let frameThread = WorkThread(name: "dev.onlooker.frames")
    private let keyFrameThread = WorkThread(name: "dev.onlooker.key-frames")
    private let pictureThread = WorkThread(name: "dev.onlooker.pictures")
    private let statusQueue = DispatchQueue(label: "dev.onlooker.status", qos: .utility)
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
    }

    /// Everything the queues share.
    private struct Shared {
        var epoch = TrackingEpoch()
        var framesSinceKey = 0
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
        var aligned = false
        var headsetPairing: HeadsetPairing?
        var pairingURL: String?
        var linkState: PhoneLinkState?
        /// Counted since the last report (`Tuning.reportInterval`).
        var counts = Counts()
    }

    /// What the log reports every few seconds: the numbers a take is judged by.
    private struct Counts {
        var frames = 0, framesBusy = 0, keyFrames = 0, keyFramesBusy = 0, breaks = 0, pictures = 0, unmatched = 0
        /// The least stack left, in bytes: on the camera source's queue, and
        /// on the frame thread.
        var cameraQueueRoom = Int.max, frameThreadRoom = Int.max
        var since = PhoneClock.now
    }
    private let shared = Mutex(Shared())

    /// Only on the picture thread.
    private var held: [Arrival] = []
    private var recorder: TakeRecorder?
    private var recordingStart: Double?
    private var photoRequests: [CheckedContinuation<MediaItem?, Never>] = []

    /// Ports 0 are the protocol's; tests pass others. `take` nil: no take log.
    public init(profile: PhoneProfile, camera: CameraSource, library: MediaLibrary, sink: PictureSink,
                take: TakeLog? = nil, controlPort: Int = 0, videoPort: Int = 0) throws {
        self.profile = profile
        self.take = take
        self.camera = camera
        self.library = library
        self.sink = sink
        link = try PhoneLink(controlPort: controlPort, videoPort: videoPort, now: PhoneClock.now)
        (statuses, continuation) = AsyncStream.makeStream(bufferingPolicy: .bufferingNewest(1))
        try sendDetails(lens: nil)
    }

    deinit { stop() }

    // MARK: running

    public func start() {
        guard !running.exchange(true, ordering: .relaxed) else { return }
        log.info("core \(Core.version, privacy: .public), \(self.profile.name, privacy: .public)")
        take?.write("start", ["core": Core.version, "model": profile.identifier])
        camera.start { [weak self] frame in self?.handOver(frame) }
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
        camera.stop()
        frameThread.stop()
        keyFrameThread.stop()
        pictureThread.stop()
        statusTimer?.cancel()
        statusTimer = nil
    }

    /// The person chose to keep filming after the phone lost its place.
    public func dismissLostPlace() { shared.withLock { $0.lostPlace = false } }

    // MARK: recording and photos

    public func startRecording(settings: TakeRecorder.Settings = .init()) {
        pictureThread.run { [self] in
            guard recorder == nil else { return }
            let url = library.newVideoURL()
            recorder = TakeRecorder(url: url, settings: settings)
            recordingStart = PhoneClock.now
            take?.write("record", ["file": url.lastPathComponent])
        }
    }

    /// Ends the recording; the video, if any picture went into it.
    public func stopRecording() async -> MediaItem? {
        let done: TakeRecorder? = await withCheckedContinuation { result in
            pictureThread.run { [self] in
                result.resume(returning: recorder)
                take?.write("recordEnd", ["dropped": recorder?.dropped ?? 0])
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

        var keyDue = false, showCamera = false, newLens = false
        var epoch = 0, width = Tuning.defaultPictureWidth
        var broke: TrackingEpoch.Break?
        shared.withLock { s in
            if s.lens != frame.lens { s.lens = frame.lens; newLens = true }
            s.tracking = frame.tracking
            s.counts.frameThreadRoom = min(s.counts.frameThreadRoom, room)
            broke = s.epoch.add(frame.position, trackingNormally: frame.tracking == .normal)
            if broke != nil {
                s.counts.breaks += 1
                // Mid-take, the pairing no longer fits what comes after a break.
                if now - s.lastPicture < Tuning.pairingGap { s.lostPlace = true }
            }
            epoch = s.epoch.epoch
            s.counts.frames += 1
            s.framesSinceKey += 1
            keyDue = s.framesSinceKey >= Tuning.keyFrameEvery
            showCamera = now - s.lastPicture > Tuning.pictureTimeout
            width = s.pictureWidth
        }
        if newLens { try? sendDetails(lens: frame.lens) }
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
            isKey = keyFrameThread.tryRun(limit: 1) { [self] in
                keepKeyFrame(image, at: time, rotation: rotation, lens: lens, width: keyWidth, showCamera: plainCamera)
            }
            let accepted = isKey
            shared.withLock { s in
                if accepted { s.framesSinceKey = 0; s.counts.keyFrames += 1 } else { s.counts.keyFramesBusy += 1 }
            }
        }
        do {
            try link.sendPose(time: frame.timestamp, position: frame.position, rotation: frame.rotation,
                              tracking: frame.tracking, epoch: epoch, isKey: isKey)
        } catch {
            log.error("pose not sent: \(String(describing: error), privacy: .public)")
        }
    }

    /// On the key frame thread.
    private func keepKeyFrame(_ image: FrozenPixelBuffer, at time: Double, rotation: simd_quatf, lens: Lens,
                              width: Int, showCamera: Bool) {
        guard let buffer = renderer.keyFrame(from: image.buffer, width: width) else { return }
        let kept = FrozenPixelBuffer(buffer)
        keyFrames.add(KeyImage(image: kept, rotation: rotation, lens: lens), at: time)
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
                    camera.restartTracking()
                    keyFrames.removeAll()
                    poses.removeAll()
                    pictureThread.run { [self] in held.removeAll() }
                    shared.withLock { s in
                        s.epoch.restart()
                        s.lostPlace = false
                        s.pairings += 1
                        // Pictures from before are of the old pairing.
                        s.aligned = false
                        s.lastPicture = -.infinity
                    }
                }
                _ = address
            case .videoOpened:
                log.info("video opened")
                take?.write("videoOpen", at: now)
            case .videoClosed:
                log.info("video closed")
                take?.write("videoClose", at: now)
            }
        }
    }

    private func sendDetails(lens: Lens?) throws {
        try link.setDetails(PhoneDetails(model: profile.identifier, qrMillimetres: Tuning.qrMillimetres,
                                         leverMillimetres: profile.leverMillimetres, lens: lens))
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
        let composed = Compositor.compose(video: frame.pixelBuffer, over: CIImage(cvPixelBuffer: key.image.buffer),
                                          correction: correction)
        guard let picture = renderer.render(Compositor.upright(composed)) else { return }
        present(picture, time: time, shown: Shown(
            moment: frame.timestamp, poseTime: arrival.poseTime, turn: turn, waited: PhoneClock.now - arrival.since,
            turned: correction != nil))
    }

    /// `time`: when the camera image in the picture was taken. `shown`: nil
    /// for the plain camera.
    private func present(_ picture: CVPixelBuffer, time: Double, shown: Shown?) {
        let now = PhoneClock.now
        if let shown {
            take?.write("picture", at: now, [
                "for": shown.moment, "image": time, "from": shown.poseTime, "turn": shown.turn, "turned": shown.turned,
                "waited": shown.waited, "recording": recorder != nil,
            ])
            shared.withLock { s in
                s.lastPicture = now
                s.aligned = true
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
            status.aligned = s.aligned
            status.headsetPairing = linkState?.headsetPairing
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
                    "hellos": linkState.hellos, "pings": linkState.pings, "poses": linkState.posesSent,
                    "packets": linkState.videoPackets, "dropped": linkState.videoDropped,
                ])
            }
            if now - s.counts.since >= Tuning.reportInterval {
                let c = s.counts
                take?.write("counts", at: now, [
                    "since": c.since, "frames": c.frames, "framesBusy": c.framesBusy, "keyFrames": c.keyFrames,
                    "keyFramesBusy": c.keyFramesBusy, "pictures": c.pictures, "unmatched": c.unmatched, "breaks": c.breaks,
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
