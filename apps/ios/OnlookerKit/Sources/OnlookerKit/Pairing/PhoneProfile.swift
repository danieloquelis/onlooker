import simd

/// What the app must know about a phone model that iOS does not report: how
/// many points make a millimetre on its screen (to draw the QR at its true
/// size) and where the camera's lens is relative to the screen's centre (the
/// lever, PROTOCOL.md `info`). Measured per model; a model not listed cannot
/// pair, rather than pair wrongly (DESIGN.md, "iPhone app").
public struct PhoneProfile: Equatable, Sendable {
    public let identifier: String
    public let name: String
    /// Screen points per millimetre: pixels per inch / 25.4 / pixels per point.
    public let pointsPerMillimetre: Double
    /// From the main camera's lens to the screen's centre, in millimetres, in
    /// ARKit's camera frame (x along the long side of the phone).
    public let leverMillimetres: SIMD3<Float>

    public static let known: [PhoneProfile] = [
        // iPhone 15 Pro: 460 pixels per inch at 3 pixels per point (Apple's
        // specifications). Lever: Apple's dimensional drawing, from rear
        // camera 2 (the lens ARKit films with) to the centre of the display's
        // active area; depth is the phone's thickness, rounded. A fit to the
        // headset's code readings with the phone upright, upside down and on
        // its side gives [37.5, -23.8, 6], within 3 mm along and across.
        PhoneProfile(identifier: "iPhone16,1", name: "iPhone 15 Pro",
                     pointsPerMillimetre: 460.0 / 25.4 / 3.0, leverMillimetres: [39.9, -21.1, 8]),
    ]

    public static func profile(for identifier: String) -> PhoneProfile? {
        known.first { $0.identifier == identifier }
    }
}
