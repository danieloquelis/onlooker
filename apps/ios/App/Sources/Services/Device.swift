import Foundation
import OnlookerKit

/// This phone.
enum Device {
    /// The model identifier, e.g. "iPhone16,1". In the simulator, the
    /// simulated model's.
    static var modelIdentifier: String {
        if let simulated = ProcessInfo.processInfo.environment["SIMULATOR_MODEL_IDENTIFIER"] { return simulated }
        var info = utsname()
        uname(&info)
        return withUnsafeBytes(of: &info.machine) { raw in
            String(decoding: raw.prefix { $0 != 0 }, as: UTF8.self)
        }
    }

    /// Nil on a model the app has no measurements for: it cannot pair there.
    static var profile: PhoneProfile? { PhoneProfile.profile(for: modelIdentifier) }

    static var appVersion: String {
        Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "?"
    }
}
