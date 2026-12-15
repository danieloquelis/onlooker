// The core's C API (core/include/onlooker/onlooker.h) in Swift. Thin: types
// that say what the numbers mean, errors instead of status codes, and Swift
// strings and arrays instead of fixed C buffers. No logic of its own.

import COnlooker

public enum Core {
    /// The library's version, e.g. "0.1.0".
    public static var version: String { String(cString: onlooker_version()) }

    /// The protocol version the core speaks (PROTOCOL.md).
    public static let protocolVersion = Int(ONLOOKER_PROTOCOL_VERSION)
    /// The key the stand-ins use (core/tools): for tests only.
    public static let standInKey = ONLOOKER_STAND_IN_KEY

    /// The phone's two ports (PROTOCOL.md, "Roles").
    public static let controlPort = Int(ONLOOKER_CONTROL_PORT)
    public static let videoPort = Int(ONLOOKER_VIDEO_PORT)
}

/// A status other than OK or "no result", with the core's message if it gave one.
public struct OnlookerError: Error, Equatable, CustomStringConvertible {
    public enum Kind: Equatable, Sendable {
        case argument, format, buffer, internalError, unsupported, network, unknown(Int32)
    }

    public let kind: Kind
    public let message: String

    init(_ status: onlooker_status, message: String = "") {
        switch status {
        case ONLOOKER_ERROR_ARGUMENT: kind = .argument
        case ONLOOKER_ERROR_FORMAT: kind = .format
        case ONLOOKER_ERROR_BUFFER: kind = .buffer
        case ONLOOKER_ERROR_INTERNAL: kind = .internalError
        case ONLOOKER_ERROR_UNSUPPORTED: kind = .unsupported
        case ONLOOKER_ERROR_NETWORK: kind = .network
        default: kind = .unknown(status.rawValue)
        }
        self.message = message
    }

    public var description: String { message.isEmpty ? "\(kind)" : "\(kind): \(message)" }
}

extension onlooker_status {
    /// True for OK, false for "no result", throws for an error.
    @discardableResult
    func check(_ message: String = "") throws -> Bool {
        switch self {
        case ONLOOKER_OK: return true
        case ONLOOKER_NO_RESULT: return false
        default: throw OnlookerError(self, message: message)
        }
    }
}

// The C API's fixed-size character arrays arrive in Swift as tuples.
enum CText {
    static func read<T>(_ tuple: T) -> String {
        withUnsafeBytes(of: tuple) { raw in
            let bytes = raw.prefix { $0 != 0 }
            return String(decoding: bytes, as: UTF8.self)
        }
    }

    /// Copies `text` in, cut to fit with room for the nul.
    static func write<T>(_ text: String, into tuple: inout T) {
        withUnsafeMutableBytes(of: &tuple) { raw in
            raw.initializeMemory(as: UInt8.self, repeating: 0)
            let bytes = Array(text.utf8.prefix(raw.count - 1))
            raw.copyBytes(from: bytes)
        }
    }

    /// Calls `body` with a buffer for a message the core may write, and gives it back.
    static func withMessage<R>(_ body: (UnsafeMutablePointer<CChar>, Int) throws -> R) rethrows -> (R, String) {
        var buffer = [CChar](repeating: 0, count: 256)
        let result = try buffer.withUnsafeMutableBufferPointer { try body($0.baseAddress!, $0.count) }
        let message = String(decoding: buffer.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }, as: UTF8.self)
        return (result, message)
    }
}
