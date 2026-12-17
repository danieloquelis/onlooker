import OnlookerKit
import SwiftUI

/// What the person can choose in Settings.
enum RecordingQuality: String, CaseIterable, Identifiable {
    case standard, high
    var id: String { rawValue }

    var title: LocalizedStringKey {
        switch self {
        case .standard: "Standard"
        case .high: "High"
        }
    }

    /// HEVC either way; High sets a bit rate well above the encoder's own
    /// choice for 1080 by 1440 at 30 a second.
    var settings: TakeRecorder.Settings {
        switch self {
        case .standard: TakeRecorder.Settings(codec: .hevc)
        case .high: TakeRecorder.Settings(codec: .hevc, bitrate: 20_000_000)
        }
    }
}

extension SoundSources {
    var title: LocalizedStringKey {
        switch self {
        case .both: "Both"
        case .headset: "Headset"
        case .phone: "Phone"
        }
    }
}

/// When a person in the camera's picture is drawn in front of the headset's
/// content (docs/DESIGN.md, "Depth"). Off by default: content is in
/// front.
enum RealInFront: String, CaseIterable, Identifiable {
    /// Content is in front of everything, as before depth.
    case never
    /// People are in front of all content, by the camera's person mask.
    case people
    /// A person is in front only where the phone's depth says they are
    /// nearer than the content (docs/PROTOCOL.md, "Distances").
    case depth
    var id: String { rawValue }

    /// What the camera must give for it.
    var needs: CameraExtras {
        switch self {
        case .never: []
        case .people: .people
        case .depth: [.people, .scene]
        }
    }

    /// The choices a phone whose camera gives `extras` can make.
    static func available(with extras: CameraExtras) -> [RealInFront] {
        allCases.filter { extras.isSuperset(of: $0.needs) }
    }

    /// This choice, or the nearest one the phone can make: by depth without
    /// a depth sensor is people always in front.
    func available(with extras: CameraExtras) -> RealInFront {
        if extras.isSuperset(of: needs) { return self }
        return self == .depth ? RealInFront.people.available(with: extras) : .never
    }

    var title: LocalizedStringKey {
        switch self {
        case .never: "Never"
        case .people: "Always"
        case .depth: "By depth"
        }
    }
}

/// Whether the video has the hands the headset draws for its wearer
/// (docs/PROTOCOL.md, `noh`). Hidden unless chosen: the camera already
/// shows the real hands, and the drawn ones never sit quite on them.
enum HeadsetHands: String, CaseIterable, Identifiable {
    case hidden, shown
    var id: String { rawValue }

    var title: LocalizedStringKey {
        switch self {
        case .hidden: "Hidden"
        case .shown: "Shown"
        }
    }
}

/// The margin of the rule of depth a take tries: a person hides content
/// only where nearer by more than this. The core's is chosen, not
/// measured (docs/DESIGN.md, "Depth").
enum DepthMargin: Int, CaseIterable, Identifiable {
    case two = 2, five = 5, core = 0
    var id: Int { rawValue }

    var title: LocalizedStringKey {
        switch self {
        case .two: "2 cm"
        case .five: "5 cm"
        case .core: "10 cm"
        }
    }

    /// Metres; nil for the core's own.
    var metres: Float? { self == .core ? nil : Float(rawValue) / 100 }
}

enum PreferenceKey {
    static let welcomed = "welcomed"
    static let onboarded = "onboarded"
    static let quality = "recordingQuality"
    static let sound = "soundSources"
    static let realInFront = "realInFront"
    static let depthMargin = "depthMargin"
    static let headsetHands = "headsetHands"
}
