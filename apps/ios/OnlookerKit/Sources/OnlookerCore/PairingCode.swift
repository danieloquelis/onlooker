import COnlooker

/// What the pairing QR carries (PROTOCOL.md, "The pairing QR"): where the phone
/// listens, the session key, and the code's printed width.
public struct PairingCode: Equatable, Sendable {
    public var host: String
    public var port: Int
    public var key: String
    public var sizeMillimetres: Float

    public init(host: String, port: Int = Core.controlPort, key: String, sizeMillimetres: Float) {
        self.host = host
        self.port = port
        self.key = key
        self.sizeMillimetres = sizeMillimetres
    }

    /// Reads `onlooker://pair?...`. Throws for anything that is not a pairing URL.
    public init(url: String) throws {
        var info = onlooker_pair_info()
        try onlooker_pair_url_parse(url, &info).check("not a pairing URL")
        host = CText.read(info.host)
        port = Int(info.port)
        key = CText.read(info.key)
        sizeMillimetres = info.size_mm
    }

    /// The text to draw as the QR code.
    public func url() throws -> String {
        var info = onlooker_pair_info()
        CText.write(host, into: &info.host)
        CText.write(key, into: &info.key)
        info.port = Int32(port)
        info.size_mm = sizeMillimetres
        var buffer = [CChar](repeating: 0, count: 256)
        try onlooker_pair_url_format(&info, &buffer, buffer.count, nil).check()
        return String(decoding: buffer.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }, as: UTF8.self)
    }
}
