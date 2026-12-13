/// The key in the pairing code. Version 0 of the protocol carries it but does
/// not check it yet; version 1 will (PLAN.md, step 7).
public enum SessionKey {
    public static func make(length: Int = 16) -> String {
        let alphabet = Array("abcdefghijklmnopqrstuvwxyz0123456789")
        var generator = SystemRandomNumberGenerator()
        return String((0..<length).map { _ in alphabet.randomElement(using: &generator)! })
    }
}
