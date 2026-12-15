import CoreImage
import CoreVideo
import Synchronization

/// Draws images into pixel buffers from reusable pools. Thread-safe.
public final class PictureRenderer: Sendable {
    public let context = CIContext(options: [.cacheIntermediates: false])
    private let pools = Mutex<[PoolKey: PixelBufferPool]>([:])

    private struct PoolKey: Hashable { let width: Int, height: Int, format: OSType }

    public init() {}

    /// A camera image scaled to `width`, kept as a key frame. BGRA, as spike
    /// 5 proved on the phone. 4:2:0 would take half the memory; it is not
    /// measured on the phone yet (its first try met the stack fault above
    /// ARCameraSource, which is not about the format).
    public func keyFrame(from camera: CVPixelBuffer, width: Int) -> CVPixelBuffer? {
        let source = CIImage(cvPixelBuffer: camera)
        let scale = CGFloat(width) / source.extent.width
        let height = Int((source.extent.height * scale).rounded() / 2) * 2
        guard let buffer = buffer(width: width, height: height, format: kCVPixelFormatType_32BGRA)
        else { return nil }
        context.render(source.transformed(by: CGAffineTransform(scaleX: scale, y: scale)), to: buffer)
        return buffer
    }

    /// A copy of a person mask (one byte a pixel) or a depth map (one
    /// 32-bit float a pixel), to keep with a key frame: the camera's own
    /// must go back to it.
    public func copy(mask: CVPixelBuffer) -> CVPixelBuffer? {
        let format = CVPixelBufferGetPixelFormatType(mask)
        let bytes: Int
        switch format {
        case kCVPixelFormatType_OneComponent8: bytes = 1
        case kCVPixelFormatType_DepthFloat32: bytes = 4
        default: return nil
        }
        let width = CVPixelBufferGetWidth(mask), height = CVPixelBufferGetHeight(mask)
        guard let out = buffer(width: width, height: height, format: format) else { return nil }
        CVPixelBufferLockBaseAddress(mask, .readOnly)
        CVPixelBufferLockBaseAddress(out, [])
        defer {
            CVPixelBufferUnlockBaseAddress(out, [])
            CVPixelBufferUnlockBaseAddress(mask, .readOnly)
        }
        guard let from = CVPixelBufferGetBaseAddress(mask), let to = CVPixelBufferGetBaseAddress(out) else { return nil }
        let fromStride = CVPixelBufferGetBytesPerRow(mask), toStride = CVPixelBufferGetBytesPerRow(out)
        for y in 0..<height { memcpy(to + y * toStride, from + y * fromStride, width * bytes) }
        return out
    }

    /// `image` drawn into a BGRA buffer of its own size: what goes to the
    /// screen, the recording and photos.
    public func render(_ image: CIImage) -> CVPixelBuffer? {
        let extent = image.extent.integral
        guard let buffer = buffer(width: Int(extent.width), height: Int(extent.height), format: kCVPixelFormatType_32BGRA)
        else { return nil }
        context.render(image, to: buffer)
        return buffer
    }

    /// A still of `buffer`, as HEIF.
    public func heif(of buffer: CVPixelBuffer, quality: Double = 0.9) -> Data? {
        guard let srgb = CGColorSpace(name: CGColorSpace.sRGB) else { return nil }
        let key = CIImageRepresentationOption(rawValue: kCGImageDestinationLossyCompressionQuality as String)
        return context.heifRepresentation(of: CIImage(cvPixelBuffer: buffer), format: .RGBA8, colorSpace: srgb,
                                          options: [key: quality])
    }

    private func buffer(width: Int, height: Int, format: OSType) -> CVPixelBuffer? {
        let key = PoolKey(width: width, height: height, format: format)
        let pool: PixelBufferPool? = pools.withLock { pools in
            if let pool = pools[key] { return pool }
            guard let made = PixelBufferPool(width: width, height: height, format: format) else { return nil }
            pools[key] = made
            return made
        }
        return pool?.make()
    }
}

/// A CVPixelBufferPool, which is thread-safe.
final class PixelBufferPool: @unchecked Sendable {
    private let pool: CVPixelBufferPool

    init?(width: Int, height: Int, format: OSType) {
        let attributes: [CFString: Any] = [
            kCVPixelBufferPixelFormatTypeKey: format,
            kCVPixelBufferWidthKey: width,
            kCVPixelBufferHeightKey: height,
            kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary,
        ]
        var made: CVPixelBufferPool?
        guard CVPixelBufferPoolCreate(nil, nil, attributes as CFDictionary, &made) == kCVReturnSuccess, let made
        else { return nil }
        pool = made
    }

    func make() -> CVPixelBuffer? {
        var buffer: CVPixelBuffer?
        CVPixelBufferPoolCreatePixelBuffer(nil, pool, &buffer)
        return buffer
    }
}
