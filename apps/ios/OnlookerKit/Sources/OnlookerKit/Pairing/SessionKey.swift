/// The key in the pairing code: the headset and phone make their cipher keys
/// from it (PROTOCOL.md, "Version 1"). 16 letters and digits from the
/// system's random source, about 83 bits.
public enum SessionKey {
    public static func make(length: Int = 16) -> String {
        let alphabet = Array("abcdefghijklmnopqrstuvwxyz0123456789")
        var generator = SystemRandomNumberGenerator()
        return String((0..<length).map { _ in alphabet.randomElement(using: &generator)! })
    }
}

/// The id of one tracking map: 16 hex digits (PROTOCOL.md, `w`). A new map
/// gets a new id, and a headset keeps its alignment for that id only.
public enum WorldID {
    public static func make() -> String {
        var generator = SystemRandomNumberGenerator()
        let value = generator.next() as UInt64
        let hex = String(value, radix: 16)
        return String(repeating: "0", count: 16 - hex.count) + hex
    }
}
