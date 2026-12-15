import OnlookerKit
import SwiftUI

/// Home: the picture fills the screen, the controls sit on one frosted bar
/// at the bottom, as in the system Camera app (apps/ios/DESIGN.md).
struct CameraScreen: View {
    @Bindable var model: CameraModel
    let display: PictureDisplay
    let profile: PhoneProfile
    let permissions: Permissions
    /// A sheet to open at once (demo screens).
    var opens: Sheet?

    enum Sheet { case library, settings }

    @AppStorage(PreferenceKey.quality) private var quality = RecordingQuality.standard
    @AppStorage(PreferenceKey.sound) private var sound = SoundSources.both
    @AppStorage(PreferenceKey.headsetHands) private var hands = HeadsetHands.hidden
    @State private var showsLibrary = false
    @State private var showsSettings = false

    var body: some View {
        ZStack {
            // While pairing, the back camera is on (it keeps track of the
            // phone): its picture stays in view behind the code, blurred.
            PictureView(display: display)
                .blur(radius: model.showsPairing ? Self.pairingBlur : 0)
                .overlay(Color.black.opacity(model.showsPairing ? Self.pairingDim : 0))
                .ignoresSafeArea()
                .accessibilityHidden(model.showsPairing)
            Color.white
                .opacity(model.flash ? 0.85 : 0)
                .animation(.easeOut(duration: 0.16), value: model.flash)
                .ignoresSafeArea()
                .allowsHitTesting(false)

            if model.showsPairing {
                // The library and settings stay in reach while pairing, at
                // their places on the camera bar.
                PairView(status: model.status, profile: profile, localNetwork: permissions.localNetwork,
                         cameraCantSee: model.cameraCantSee,
                         done: model.isPairingAgain && model.status.stage != .code ? { model.donePairingAgain() } : nil,
                         linedUp: model.linedUp) {
                    LastItemButton(item: model.lastItem, library: model.library) { showsLibrary = true }
                } trailing: {
                    GlassCircleButton(glyph: .sliders, label: "Settings", size: Metrics.barButtonSize) {
                        showsSettings = true
                    }
                }
                .transition(.opacity)
            } else {
                controls
            }
        }
        .animation(.smooth(duration: 0.3), value: model.showsPairing)
        .persistentSystemOverlays(.hidden)
        .onAppear {
            UIApplication.shared.isIdleTimerDisabled = true
            showsLibrary = opens == .library
            showsSettings = opens == .settings
        }
        .onDisappear { UIApplication.shared.isIdleTimerDisabled = false }
        // At the start, and whenever the person changes the sound or what
        // they allow: the microphone is asked for the first time it is
        // wanted, and the session told.
        .task(id: "\(sound.rawValue) \(permissions.microphone)") {
            if sound.phone, permissions.microphone == .notAsked { await permissions.requestMicrophone() }
            model.setSound(sound, microphoneAllowed: permissions.microphone == .allowed)
        }
        // And whenever the person changes whether the headset's hands are in the picture.
        .task(id: hands) { model.setHeadsetHands(shown: hands == .shown) }
        .sheet(isPresented: $showsLibrary, onDismiss: { model.refreshLastItem() }) {
            LibraryView(library: model.library, permissions: permissions)
        }
        .sheet(isPresented: $showsSettings) {
            SettingsView(status: model.status, permissions: permissions) {
                showsSettings = false
                model.pairAgain()
            }
        }
        .sensoryFeedback(.impact, trigger: model.isRecording)
        // A tap when a pairing ends: the first one when the headset has
        // lined up, pairing again when the headset says it has locked.
        .sensoryFeedback(.success, trigger: model.status.stage != .code) { was, now in !was && now }
        .sensoryFeedback(.success, trigger: model.linedUp) { _, now in now }
    }

    /// Lighter than the mockup's 26 points at half brightness: the room
    /// stays recognisable (the user's choice, 2026-12-12).
    static let pairingBlur: CGFloat = 12
    static let pairingDim = 0.3

    /// The headset pill and numbers at the top, the bar at the bottom.
    private var controls: some View {
        VStack(spacing: 0) {
            if let recording = model.status.recording {
                RecordingTag(seconds: recording.seconds).padding(.top, 8)
            } else {
                CameraTopBar(status: model.status) { model.pairAgain() }
                    .padding(.horizontal, 16)
                    .padding(.top, 8)
            }
            if model.showsLostPlace {
                PairAgainBanner(title: "Lost its place", message: "Content may be off. Pair again to fix it.",
                                pairAgain: { model.pairAgain() }, dismiss: { model.keepFilming() })
                    .padding(.horizontal, 16)
                    .padding(.top, 12)
                    .transition(.move(edge: .top).combined(with: .opacity))
            } else if model.showsNotLinedUp {
                PairAgainBanner(title: "Not lined up", message: "The headset needs to see the code again.",
                                pairAgain: { model.pairAgain() })
                    .padding(.horizontal, 16)
                    .padding(.top, 12)
                    .transition(.move(edge: .top).combined(with: .opacity))
            } else if model.showsHeadsetAway {
                PairAgainBanner(title: "Headset away", message: "Put it on, or open its app.",
                                pairAgain: { model.pairAgain() })
                    .padding(.horizontal, 16)
                    .padding(.top, 12)
                    .transition(.move(edge: .top).combined(with: .opacity))
            }
            Spacer()
            if model.showsMark {
                // The camera only, with the mark: the phone is finding the
                // room, or the first picture is on its way.
                VStack(spacing: 20) {
                    ProgressView()
                        .controlSize(.large)
                        .tint(.white)
                        .accessibilityLabel(model.offersFreshStart ? "Finding the room" : "Waiting for the headset")
                    if model.offersFreshStart {
                        // The tracker never says it has failed: this is
                        // what ends a search that does not end.
                        Button("Pair again") { model.pairAgain() }
                            .font(.outfit(15, .semibold))
                            .foregroundStyle(Palette.ink)
                            .buttonStyle(.plain)
                            .padding(.horizontal, 16)
                            .frame(height: Metrics.chipHeight)
                            .glassChip()
                    }
                }
                .transition(.opacity)
                Spacer()
            }
            CameraBar(model: model,
                      openLibrary: { showsLibrary = true },
                      openSettings: { showsSettings = true },
                      shutter: { model.shutter(quality: quality) })
        }
        .animation(.smooth(duration: 0.3), value: model.showsLostPlace)
        .animation(.smooth(duration: 0.3), value: model.showsNotLinedUp)
        .animation(.smooth(duration: 0.3), value: model.showsHeadsetAway)
        .animation(.smooth(duration: 0.3), value: model.status.stage)
        .transition(.opacity)
    }
}

/// The headset pill and the link's numbers.
private struct CameraTopBar: View {
    let status: LiveStatus
    let pairAgain: () -> Void

    var body: some View {
        HStack {
            Button(action: pairAgain) {
                HStack(spacing: 8) {
                    Tile(glyph: .headset, size: 32)
                    Text("Headset").font(.outfit(15, .semibold))
                    StatusDot(colour: receiving ? Palette.live : Palette.warning)
                    Glyph.down.view(size: 14).foregroundStyle(Palette.ink3)
                }
                .padding(.leading, 6)
                .padding(.trailing, 14)
                .frame(height: Metrics.chipHeight)
                .contentShape(Capsule())
            }
            .buttonStyle(.plain)
            .glassChip()
            .accessibilityLabel(receiving ? "Headset connected" : "Headset not sending")
            .accessibilityHint("Shows the code to pair again")

            Spacer()

            if receiving {
                HStack(spacing: 10) {
                    Text("\(Int(status.picturesPerSecond.rounded())) fps")
                    Rectangle().fill(.white.opacity(0.25)).frame(width: 1, height: 16)
                    Text("\(Int((status.delayMilliseconds ?? 0).rounded())) ms")
                }
                .font(.outfit(15, .medium))
                .monospacedDigit()
                .padding(.horizontal, 16)
                .frame(height: Metrics.chipHeight)
                .glassChip()
                .accessibilityElement(children: .combine)
            }
        }
    }

    private var receiving: Bool {
        if case .receiving = status.link { true } else { false }
    }
}

/// While recording: the time in a red tag.
private struct RecordingTag: View {
    let seconds: Double

    var body: some View {
        Text(Duration.seconds(seconds), format: .time(pattern: .minuteSecond))
            .font(.outfit(20, .medium))
            .monospacedDigit()
            .kerning(0.5)
            .padding(.horizontal, 12)
            .frame(height: 34)
            .background(Palette.recording, in: RoundedRectangle(cornerRadius: 8, style: .continuous))
            .accessibilityLabel("Recording")
            .accessibilityValue(Duration.seconds(seconds).formatted(.units(allowed: [.minutes, .seconds])))
    }
}

/// The bottom bar: modes, the last item, the shutter, settings.
private struct CameraBar: View {
    @Bindable var model: CameraModel
    let openLibrary: () -> Void
    let openSettings: () -> Void
    let shutter: () -> Void

    var body: some View {
        VStack(spacing: 0) {
            Group {
                if let recording = model.status.recording {
                    // The dropped count only when there is something to say.
                    Text(recording.dropped > 0 ? "Recording · \(recording.dropped) dropped" : "Recording")
                        .font(.outfit(13, .medium))
                        .foregroundStyle(.white.opacity(0.6))
                        .monospacedDigit()
                } else {
                    ModePicker(mode: $model.mode)
                }
            }
            .frame(height: 34)
            .padding(.top, 16)

            HStack {
                if model.isRecording {
                    Color.clear.frame(width: Metrics.barButtonSize, height: Metrics.barButtonSize)
                } else {
                    LastItemButton(item: model.lastItem, library: model.library, action: openLibrary)
                }
                Spacer()
                ShutterButton(mode: model.mode, isRecording: model.isRecording, action: shutter)
                Spacer()
                if model.isRecording {
                    Color.clear.frame(width: Metrics.barButtonSize, height: Metrics.barButtonSize)
                } else {
                    GlassCircleButton(glyph: .sliders, label: "Settings", size: Metrics.barButtonSize, action: openSettings)
                }
            }
            .padding(.horizontal, Metrics.barSideInset)
            .padding(.top, 12)
            .padding(.bottom, Metrics.barBottomInset)
        }
        .frame(maxWidth: .infinity)
        .background(.ultraThinMaterial.opacity(0.9))
        .overlay(alignment: .top) { Rectangle().fill(.white.opacity(0.10)).frame(height: 1) }
        .ignoresSafeArea(edges: .bottom)
    }
}

private struct ModePicker: View {
    @Binding var mode: CameraModel.Mode

    var body: some View {
        HStack(spacing: 26) {
            item("PHOTO", .photo)
            item("VIDEO", .video)
        }
        .font(.outfit(14, .semibold))
        .kerning(1.2)
    }

    private func item(_ title: LocalizedStringKey, _ value: CameraModel.Mode) -> some View {
        Button { mode = value } label: {
            Text(title)
                .foregroundStyle(mode == value ? .white : .white.opacity(0.55))
                .padding(.vertical, 4)
                .padding(.horizontal, 2)
        }
        .buttonStyle(.plain)
        .accessibilityAddTraits(mode == value ? .isSelected : [])
    }
}

/// White ring; inside, a white disc for a photo, a red one for a video, a
/// red square while recording.
private struct ShutterButton: View {
    let mode: CameraModel.Mode
    let isRecording: Bool
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            ZStack {
                Circle().strokeBorder(.white, lineWidth: 4)
                RoundedRectangle(cornerRadius: isRecording ? 7 : 31, style: .continuous)
                    .fill(mode == .photo ? Color.white : Palette.recording)
                    .frame(width: isRecording ? 30 : 62, height: isRecording ? 30 : 62)
            }
            .frame(width: Metrics.shutterSize, height: Metrics.shutterSize)
            .animation(.spring(duration: 0.3), value: isRecording)
        }
        .buttonStyle(.plain)
        .accessibilityLabel(label)
    }

    private var label: LocalizedStringKey {
        switch (mode, isRecording) {
        case (.photo, _): "Take photo"
        case (.video, false): "Start recording"
        case (.video, true): "Stop recording"
        }
    }
}

/// The last photo or video; opens the library.
private struct LastItemButton: View {
    let item: MediaItem?
    let library: MediaLibrary
    let action: () -> Void
    @State private var image: CGImage?

    var body: some View {
        Button(action: action) {
            ZStack {
                if let image {
                    Image(decorative: image, scale: 1).resizable().scaledToFill()
                } else {
                    Rectangle().fill(.white.opacity(0.12))
                    Glyph.photos.view(size: 22).foregroundStyle(Palette.ink2)
                }
            }
            .frame(width: Metrics.barButtonSize, height: Metrics.barButtonSize)
            .clipShape(Superellipse())
        }
        .buttonStyle(.plain)
        .accessibilityLabel("Photos and videos")
        .task(id: item) {
            guard let item else { image = nil; return }
            image = await library.thumbnail(of: item, size: 162)
        }
    }
}

/// The phone jumped in its tracking: what is drawn may be off. A banner
/// under the top bar, so filming, the library and settings go on.
private struct PairAgainBanner: View {
    let title: LocalizedStringKey
    let message: LocalizedStringKey
    let pairAgain: () -> Void
    /// Nil where keeping on without pairing again makes no sense.
    var dismiss: (() -> Void)?

    var body: some View {
        HStack(alignment: .center, spacing: 12) {
            Tile(glyph: .alert, tone: .warn, size: 36)
            VStack(alignment: .leading, spacing: 2) {
                Text(title).font(.outfit(15, .semibold)).lineLimit(1)
                Text(message)
                    .font(.detail)
                    .foregroundStyle(Palette.ink2)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 4)
            Button("Pair again", action: pairAgain)
                .font(.outfit(15, .semibold))
                .foregroundStyle(Palette.ink)
                .buttonStyle(.plain)
                .padding(.horizontal, 12)
                .frame(height: 34)
                .background(.white.opacity(0.16), in: Capsule())
            if let dismiss {
                Button(action: dismiss) {
                    Glyph.close.view(size: 14).foregroundStyle(Palette.ink2).frame(width: 28, height: 34)
                        .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Keep filming")
            }
        }
        .padding(.leading, 10)
        .padding(.trailing, 8)
        .padding(.vertical, 10)
        .foregroundStyle(Palette.ink)
        .glass(in: RoundedRectangle(cornerRadius: 22, style: .continuous))
        .accessibilityElement(children: .contain)
    }
}

// MARK: previews

@MainActor private func previewScreen(_ status: LiveStatus) -> some View {
    let library = try! MediaLibrary(folder: FileManager.default.temporaryDirectory.appending(path: "preview-library"))
    let display = PictureDisplay()
    DemoFeed.start(display)
    return CameraScreen(model: CameraModel(session: PreviewCameraSession(status), library: library),
                        display: display, profile: PhoneProfile.known[0],
                        permissions: Permissions(defaults: UserDefaults(suiteName: "preview")!))
        .foregroundStyle(Palette.ink)
}

#Preview("Camera") { previewScreen(.preview()) }
#Preview("Recording") { previewScreen(.preview(recording: .init(seconds: 42, dropped: 3))) }
#Preview("Lost its place") { previewScreen(.preview(lostPlace: true)) }
#Preview("Pairing") { previewScreen(.preview(.waiting)) }
