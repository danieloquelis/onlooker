import CoreImage
import CoreImage.CIFilterBuiltins

/// A QR code as its grid of modules, without the quiet zone, so it can be
/// drawn at an exact physical size.
public struct QRMatrix: Equatable, Sendable {
    public let size: Int
    private let dark: [Bool]

    public subscript(row: Int, column: Int) -> Bool { dark[row * size + column] }

    /// Nil if the text does not fit in a QR code.
    public init?(_ text: String) {
        let filter = CIFilter.qrCodeGenerator()
        filter.message = Data(text.utf8)
        filter.correctionLevel = "M"
        guard let image = filter.outputImage,
              let cg = CIContext(options: [.useSoftwareRenderer: true]).createCGImage(image, from: image.extent)
        else { return nil }
        let w = cg.width, h = cg.height
        var pixels = [UInt8](repeating: 255, count: w * h)
        let drawn = pixels.withUnsafeMutableBytes { raw -> Bool in
            guard let context = CGContext(data: raw.baseAddress, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w,
                                          space: CGColorSpaceCreateDeviceGray(), bitmapInfo: CGImageAlphaInfo.none.rawValue)
            else { return false }
            context.draw(cg, in: CGRect(x: 0, y: 0, width: w, height: h))
            return true
        }
        guard drawn else { return nil }
        // The generator adds a quiet zone; keep only the modules' bounding box.
        var minX = w, maxX = -1, minY = h, maxY = -1
        for y in 0..<h { for x in 0..<w where pixels[y * w + x] < 128 {
            minX = min(minX, x); maxX = max(maxX, x); minY = min(minY, y); maxY = max(maxY, y)
        } }
        guard maxX >= minX, maxX - minX == maxY - minY else { return nil }
        size = maxX - minX + 1
        dark = (minY...maxY).flatMap { y in (minX...maxX).map { x in pixels[y * w + x] < 128 } }
    }
}
