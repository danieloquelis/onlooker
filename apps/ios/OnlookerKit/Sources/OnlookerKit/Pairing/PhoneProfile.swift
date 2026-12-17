import simd

/// What the app must know about a phone model that iOS does not report: how
/// wide its display is in millimetres (to draw the QR at its true size) and
/// where the camera's lens is relative to the display's centre (the lever,
/// PROTOCOL.md `info`). Taken from Apple's dimensional drawing of each
/// model; a model not listed cannot pair, rather than pair wrongly
/// (DESIGN.md, "iPhone app").
public struct PhoneProfile: Equatable, Sendable {
    public let identifier: String
    public let name: String
    /// The display's active area across the phone, in millimetres.
    public let displayWidthMillimetres: Double
    /// From the main camera's lens to the display's centre, in millimetres,
    /// in ARKit's camera frame (x along the long side of the phone, towards
    /// its bottom; y across it; z out of the display).
    public let leverMillimetres: SIMD3<Float>

    /// Screen points per millimetre, for a screen `screenWidthPoints` wide
    /// in portrait. Counting the points across the whole display takes the
    /// phone's display zoom into account.
    public func pointsPerMillimetre(screenWidthPoints: Double) -> Double {
        screenWidthPoints / displayWidthMillimetres
    }

    /// A model from the numbers on Apple's dimensional drawing, in
    /// millimetres: the product's `width`, `length` and `thickness`; the
    /// display's active area `displayWidth` across, centred on the front;
    /// the main camera's centre, `lensFromSide` and `lensFromTop`, measured
    /// in the drawing's rear view from the edge nearest the camera. The main
    /// camera is the one ARKit films with: the only one, or the one the
    /// drawing labels rear camera 2, whose keepout cone (84 to 90 degrees)
    /// is the wide lens's. The lens is taken to sit the phone's thickness
    /// behind the display.
    static func fromDrawing(_ identifier: String, _ name: String, width: Double, length: Double,
                            thickness: Double, displayWidth: Double,
                            lensFromSide: Double, lensFromTop: Double) -> PhoneProfile {
        PhoneProfile(identifier: identifier, name: name, displayWidthMillimetres: displayWidth,
                     leverMillimetres: SIMD3(Float(length / 2 - lensFromTop),
                                             Float(lensFromSide - width / 2),
                                             Float(thickness)))
    }

    /// Every model from Apple's drawings, iPhone 15 Pro and newer. Only the
    /// iPhone 15 Pro is checked on the phone: a fit to the headset's code
    /// readings with the phone upright, upside down and on its side puts its
    /// lever within 3 mm of the drawing's along and across (DESIGN.md,
    /// "iPhone app"). The iPhone Duo, which folds, is not listed.
    public static let known: [PhoneProfile] = [
        fromDrawing("iPhone16,1", "iPhone 15 Pro", width: 70.60, length: 146.61, thickness: 8.25,
                    displayWidth: 65.08, lensFromSide: 14.17, lensFromTop: 33.41),
        fromDrawing("iPhone16,2", "iPhone 15 Pro Max", width: 76.73, length: 159.86, thickness: 8.25,
                    displayWidth: 71.21, lensFromSide: 14.17, lensFromTop: 33.41),
        fromDrawing("iPhone17,1", "iPhone 16 Pro", width: 71.45, length: 149.61, thickness: 8.25,
                    displayWidth: 66.57, lensFromSide: 14.17, lensFromTop: 33.41),
        fromDrawing("iPhone17,2", "iPhone 16 Pro Max", width: 77.58, length: 163.03, thickness: 8.25,
                    displayWidth: 72.86, lensFromSide: 14.17, lensFromTop: 33.41),
        fromDrawing("iPhone17,3", "iPhone 16", width: 71.63, length: 147.64, thickness: 7.81,
                    displayWidth: 65.08, lensFromSide: 13.62, lensFromTop: 31.34),
        fromDrawing("iPhone17,4", "iPhone 16 Plus", width: 77.76, length: 160.89, thickness: 7.81,
                    displayWidth: 71.21, lensFromSide: 13.62, lensFromTop: 31.34),
        fromDrawing("iPhone17,5", "iPhone 16e", width: 71.52, length: 146.71, thickness: 7.80,
                    displayWidth: 64.58, lensFromSide: 13.32, lensFromTop: 13.32),
        fromDrawing("iPhone18,1", "iPhone 17 Pro", width: 71.85, length: 150.01, thickness: 8.75,
                    displayWidth: 66.57, lensFromSide: 14.37, lensFromTop: 33.61),
        fromDrawing("iPhone18,2", "iPhone 17 Pro Max", width: 77.98, length: 163.43, thickness: 8.75,
                    displayWidth: 72.86, lensFromSide: 14.37, lensFromTop: 33.61),
        fromDrawing("iPhone18,3", "iPhone 17", width: 71.45, length: 149.61, thickness: 7.95,
                    displayWidth: 66.57, lensFromSide: 13.62, lensFromTop: 31.34),
        fromDrawing("iPhone18,4", "iPhone Air", width: 74.70, length: 156.18, thickness: 5.64,
                    displayWidth: 69.55, lensFromSide: 16.29, lensFromTop: 16.29),
        fromDrawing("iPhone18,5", "iPhone 17e", width: 71.52, length: 146.71, thickness: 7.80,
                    displayWidth: 64.58, lensFromSide: 13.32, lensFromTop: 13.32),
        fromDrawing("iPhone19,2", "iPhone 18 Pro", width: 71.85, length: 150.01, thickness: 8.75,
                    displayWidth: 66.57, lensFromSide: 14.37, lensFromTop: 33.61),
        fromDrawing("iPhone19,3", "iPhone 18 Pro Max", width: 77.98, length: 163.43, thickness: 8.75,
                    displayWidth: 72.86, lensFromSide: 14.37, lensFromTop: 33.61),
    ]

    public static func profile(for identifier: String) -> PhoneProfile? {
        known.first { $0.identifier == identifier }
    }
}
