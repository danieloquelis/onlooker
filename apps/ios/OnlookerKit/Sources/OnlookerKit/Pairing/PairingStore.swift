import Foundation

/// What the phone keeps between runs of the app, so that a headset can come
/// back without a new scan (PROTOCOL.md, "Keeping a pairing").
public struct KeptPairing: Codable, Equatable, Sendable {
    /// The code's key. Kept for as long as the app is installed: the
    /// headset keeps it too.
    public var key: String
    /// The id of the kept map's world, and the phone's record that a
    /// headset has lined up with that world: it is written only then, and
    /// only together with the map. Nil: there is no pairing to come back
    /// to, whatever map may lie on file.
    public var world: String?

    public init(key: String, world: String? = nil) {
        self.key = key
        self.world = world
    }
}

/// Where the kept pairing and the tracking map live. Tests keep them in memory.
public protocol PairingKeeping: AnyObject, Sendable {
    func load() -> KeptPairing?
    func save(_ pairing: KeptPairing)
    /// The map of the world `load()` names, as the camera source wrote it.
    func loadMap() -> Data?
    func saveMap(_ map: Data)
}

/// Kept for one run only: tests, and runs against a stand-in headset.
public final class PairingInMemory: PairingKeeping, @unchecked Sendable {
    private let lock = NSLock()
    private var kept: KeptPairing?
    private var map: Data?

    public init(_ kept: KeptPairing? = nil, map: Data? = nil) {
        self.kept = kept
        self.map = map
    }

    public func load() -> KeptPairing? { lock.withLock { kept } }
    public func save(_ pairing: KeptPairing) { lock.withLock { kept = pairing } }
    public func loadMap() -> Data? { lock.withLock { map } }
    public func saveMap(_ map: Data) { lock.withLock { self.map = map } }
}

/// Files in a folder of the app's own: `pairing.json` and `world.map`.
/// Measured on an iPhone 15 Pro: maps of 1.3 to 3.5 MB written in 9 ms at
/// most.
public final class PairingStore: PairingKeeping, @unchecked Sendable {
    private let folder: URL
    private var pairingFile: URL { folder.appending(path: "pairing.json") }
    private var mapFile: URL { folder.appending(path: "world.map") }

    public init(folder: URL) throws {
        self.folder = folder
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
    }

    public func load() -> KeptPairing? {
        guard let data = try? Data(contentsOf: pairingFile) else { return nil }
        return try? JSONDecoder().decode(KeptPairing.self, from: data)
    }

    public func save(_ pairing: KeptPairing) {
        guard let data = try? JSONEncoder().encode(pairing) else { return }
        try? data.write(to: pairingFile, options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication])
    }

    public func loadMap() -> Data? { try? Data(contentsOf: mapFile) }

    public func saveMap(_ map: Data) {
        try? map.write(to: mapFile, options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication])
    }
}
