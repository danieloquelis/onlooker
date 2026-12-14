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

enum PreferenceKey {
    static let welcomed = "welcomed"
    static let onboarded = "onboarded"
    static let quality = "recordingQuality"
    static let sound = "soundSources"
}
