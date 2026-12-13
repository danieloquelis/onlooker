import Foundation
import Synchronization

/// The phone's take log: one JSON line for each thing that happened, so a
/// take can be judged afterwards (docs/PLAN.md, step 6) beside the headset's
/// own (plugins/unity/Runtime/TakeLog.cs). The system log is no record: it
/// cannot be fetched from a phone without a Mac's administrator rights.
///
/// Times: `pt` is the phone's clock (`PhoneClock`, the camera's timebase),
/// seconds. Kept in Documents/Logs, one file for each start of the app;
/// docs/DEVELOPING.md says how to fetch it.
public final class TakeLog: Sendable {
    public let url: URL
    private let file: Mutex<FileHandle?>

    /// `folder` nil: the app's Documents/Logs. Nil if the file cannot be made:
    /// the take goes on without it.
    public init?(folder: URL? = nil) {
        let folder = folder ?? URL.documentsDirectory.appending(path: "Logs", directoryHint: .isDirectory)
        let format = DateFormatter()
        format.locale = Locale(identifier: "en_US_POSIX")
        format.dateFormat = "yyyyMMdd-HHmmss"
        let stamp = format.string(from: .now)
        url = folder.appending(path: "take-\(stamp).jsonl")
        do {
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            guard FileManager.default.createFile(atPath: url.path, contents: nil) else { return nil }
            file = Mutex(try FileHandle(forWritingTo: url))
        } catch {
            return nil
        }
    }

    deinit { file.withLock { try? $0?.close() } }

    /// One line: `t` and `pt`, then the fields given. Values are numbers,
    /// booleans or strings.
    public func write(_ type: String, at time: Double = PhoneClock.now, _ fields: KeyValuePairs<String, Any> = [:]) {
        var line = "{\"t\":\"\(type)\",\"pt\":\(Self.number(time))"
        for (key, value) in fields {
            line += ",\"\(key)\":"
            switch value {
            case let v as Bool: line += v ? "true" : "false"
            case let v as Int: line += String(v)
            case let v as UInt64: line += String(v)
            case let v as Double: line += Self.number(v)
            case let v as Float: line += Self.number(Double(v))
            default: line += Self.quoted(String(describing: value))
            }
        }
        line += "}\n"
        let data = Data(line.utf8)
        file.withLock { try? $0?.write(contentsOf: data) }
    }

    private static func number(_ v: Double) -> String {
        v.isFinite ? String(format: "%.6f", v) : "0"
    }

    private static func quoted(_ s: String) -> String {
        "\"" + s.replacingOccurrences(of: "\\", with: "\\\\").replacingOccurrences(of: "\"", with: "\\\"") + "\""
    }
}
