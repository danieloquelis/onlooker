import CoreImage
import CoreVideo
import Foundation
import OnlookerCore
import simd

/// Lays the headset's content over the camera image (DESIGN.md, "iPhone app").
///
/// A decoded frame is twice the picture's height: the content's colour on
/// top, how solid it is (alpha) below as grey. The colour is already
/// multiplied by alpha, so the result is `colour + camera × (1 − alpha)`,
/// worked out in linear light. Three traps, each paid for in spike 5:
/// the decoded frame must be read without colour management, its values
/// clamped (video can go a little past black and white), and the result's
/// alpha set to one (adding images also adds their alpha). A fourth, found
/// on the Mac (2026-12-14): alpha must be taken from the brightness alone.
///
/// `correction` moves the content to where it belongs when the phone has
/// turned between the pose the picture was drawn from and the camera image
/// (`PictureCorrection`): a matrix on the picture's own pixels, counted from
/// the top left. Where the moved picture no longer covers the image, there is
/// no content, and the camera shows.
///
/// `people` is the camera's person mask for the same image (255 where a
/// person is, coarser than the image). Alone, the camera shows wherever it
/// says person: people in front of all content, right or wrong (the second
/// depth experiment, docs/DESIGN.md, "Depth"). The mask is only stretched
/// to the image, which softens its edge and nothing more.
///
/// With `depth` as well, depth decides (docs/PROTOCOL.md, "Distances").
/// `depth` is the phone's own depth map for the image, metres as 32-bit
/// floats, and `video` must be a frame that carries its content's
/// distances. A person shows in front of content only where the phone
/// measures them nearer than the content, by the core's rule
/// (`DepthRule`, `onlooker_real_in_front`): its numbers are the core's,
/// and the sum here is tested against the core's. `rule` may carry another
/// margin, for a take that tries one.
public enum Compositor {
    /// Why the rule of depth could not be worked out for a picture. The
    /// picture is then made as without depth, which looks like the rule
    /// deciding for the content everywhere: the take log must say so.
    public struct NoRule: Error, Equatable, Sendable {
        public let why: String
    }

    public static func compose(video: CVPixelBuffer, over camera: CIImage, correction: simd_float3x3? = nil,
                               people: CVPixelBuffer? = nil, depth: CVPixelBuffer? = nil,
                               rule: DepthRule = .core) -> CIImage {
        let composed = compose(video: video, over: camera, correction: correction)
        guard let people else { return composed }
        var mask = stretched(CIImage(cvPixelBuffer: people, options: [.colorSpace: NSNull()]), to: camera.extent)
        if let depth {
            // No distances to read: the content stays, as without depth.
            guard let parts = try? realInFront(video: video, depth: depth, in: camera.extent, correction: correction,
                                               rule: rule)
            else { return composed }
            mask = mask.applyingFilter("CIMultiplyCompositing", parameters: [kCIInputBackgroundImageKey: parts.nearer])
        }
        return camera.applyingFilter("CIBlendWithRedMask", parameters: [
            kCIInputBackgroundImageKey: composed,
            kCIInputMaskImageKey: mask,
        ]).cropped(to: camera.extent)
    }

    /// What Core Image, on this device, made of the rule of depth for one
    /// picture: its two inputs and its answer, read back from the images
    /// the picture is made of. For the take log, beside the same things
    /// counted on the processor (`DepthAgreement`): the two must agree. On
    /// the iPhone they once did not, while every test on the Mac passed
    /// (docs/DESIGN.md, "Depth").
    public struct Seen: Equatable, Sendable {
        /// The phone's depth, metres, the mean over the image.
        public let real: Float
        /// The content's distance as the frame carries it, the mean level.
        public let level: Float
        /// Places, of `places`, where a person is shown in front of content.
        public let shown: Int
        /// The same without the mask: where the rule alone says in front.
        public let shownAnywhere: Int
        public let places: Int
    }

    /// `extent` is the camera image's. Read at the depth map's size.
    public static func seen(video: CVPixelBuffer, people: CVPixelBuffer, depth: CVPixelBuffer, in extent: CGRect,
                            correction: simd_float3x3? = nil, rule: DepthRule = .core,
                            context: CIContext) throws -> Seen {
        let parts = try realInFront(video: video, depth: depth, in: extent, correction: correction, rule: rule)
        let mask = stretched(CIImage(cvPixelBuffer: people, options: [.colorSpace: NSNull()]), to: extent)
            .applyingFilter("CIMultiplyCompositing", parameters: [kCIInputBackgroundImageKey: parts.nearer])
        let width = CVPixelBufferGetWidth(depth), height = CVPixelBufferGetHeight(depth)
        guard let real = reds(of: parts.real, from: extent, width: width, height: height, context: context),
              let level = reds(of: parts.content, from: extent, width: width, height: height, context: context),
              let front = reds(of: mask, from: extent, width: width, height: height, context: context),
              let nearer = reds(of: parts.nearer, from: extent, width: width, height: height, context: context)
        else { throw NoRule(why: "nothing to read back at \(width) by \(height) from \(extent)") }
        let count = Float(width * height)
        return Seen(real: real.reduce(0, +) / count, level: 255 * level.reduce(0, +) / count,
                    shown: front.count { $0 > 0.5 }, shownAnywhere: nearer.count { $0 > 0.5 },
                    places: width * height)
    }

    /// The red of `image` over `extent`, drawn `width` by `height`.
    private static func reds(of image: CIImage, from extent: CGRect, width: Int, height: Int,
                             context: CIContext) -> [Float]? {
        guard width > 0, height > 0, extent.width > 0, extent.height > 0 else { return nil }
        let small = image.cropped(to: extent)
            .transformed(by: CGAffineTransform(scaleX: CGFloat(width) / extent.width, y: CGFloat(height) / extent.height))
        var pixels = [Float](repeating: 0, count: width * height * 4)
        pixels.withUnsafeMutableBytes { bytes in
            context.render(small, toBitmap: bytes.baseAddress!, rowBytes: width * 16,
                           bounds: CGRect(x: 0, y: 0, width: width, height: height), format: .RGBAf, colorSpace: nil)
        }
        return stride(from: 0, to: pixels.count, by: 4).map { pixels[$0] }
    }

    /// `rows` rows of `rowBytes` bytes each, out of memory where a row takes
    /// `stride` bytes. Core Image is handed these, never the memory as it
    /// lies: it wants every row whole, the last one too, and makes an image
    /// of nothing, without a word, from a block that is a few bytes short.
    /// The iPhone's decoder pads its rows (1472 bytes for 1440) and the
    /// Mac's does not, so only the phone showed it: the content's distances
    /// read as none in four takes (2026-12-14; docs/DESIGN.md, "Depth").
    private static func packed(_ base: UnsafeRawPointer, stride: Int, rowBytes: Int, rows: Int) -> Data {
        var data = Data(count: rowBytes * rows)
        data.withUnsafeMutableBytes { out in
            for y in 0..<rows { memcpy(out.baseAddress! + y * rowBytes, base + y * stride, rowBytes) }
        }
        return data
    }

    /// A depth map as an image: red is metres, the 32-bit floats it came
    /// in. The iPhone's Core Image reads them as the processor does
    /// (measured 2026-12-15: means the same to four places).
    private static func metres(of depth: CVPixelBuffer) throws -> CIImage {
        let format = CVPixelBufferGetPixelFormatType(depth)
        guard format == kCVPixelFormatType_DepthFloat32 else { throw NoRule(why: "depth map of format \(format)") }
        CVPixelBufferLockBaseAddress(depth, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(depth, .readOnly) }
        guard let base = CVPixelBufferGetBaseAddress(depth) else { throw NoRule(why: "depth map not in memory") }
        let width = CVPixelBufferGetWidth(depth), height = CVPixelBufferGetHeight(depth)
        guard width > 0, height > 0 else { throw NoRule(why: "depth map \(width) by \(height)") }
        let data = packed(base, stride: CVPixelBufferGetBytesPerRow(depth), rowBytes: 4 * width, rows: height)
        return CIImage(bitmapData: data, bytesPerRow: 4 * width, size: CGSize(width: width, height: height),
                       format: .Rf, colorSpace: nil)
    }

    private static func stretched(_ image: CIImage, to extent: CGRect) -> CIImage {
        image.clampedToExtent().transformed(by: CGAffineTransform(scaleX: extent.width / image.extent.width,
                                                                  y: extent.height / image.extent.height))
    }

    /// One channel of `image` times `gain` plus `bias`, kept between 0 and
    /// 1, as grey.
    private static func grey(_ image: CIImage, gain: CGFloat, bias: CGFloat) -> CIImage {
        let row = CIVector(x: gain, y: 0, z: 0, w: 0)
        return image.applyingFilter("CIColorMatrix", parameters: [
            "inputRVector": row, "inputGVector": row, "inputBVector": row,
            "inputBiasVector": CIVector(x: bias, y: bias, z: bias, w: 0),
        ]).applyingFilter("CIColorClamp")
    }

    /// The frame's distances as an image half the picture's size: red is
    /// the level over 255. They are the blue colour difference of the alpha
    /// half, read as the decoder left them, not as a colour.
    private static func distances(of video: CVPixelBuffer) throws -> CIImage {
        let planes = CVPixelBufferGetPlaneCount(video)
        guard planes == 2 else { throw NoRule(why: "frame with \(planes) planes") }
        CVPixelBufferLockBaseAddress(video, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(video, .readOnly) }
        guard let base = CVPixelBufferGetBaseAddressOfPlane(video, 1) else {
            throw NoRule(why: "frame's colour plane not in memory")
        }
        let stride = CVPixelBufferGetBytesPerRowOfPlane(video, 1)
        let width = CVPixelBufferGetWidthOfPlane(video, 1), rows = CVPixelBufferGetHeightOfPlane(video, 1) / 2
        guard width > 0, rows > 0 else { throw NoRule(why: "frame's colour plane \(width) by \(2 * rows)") }
        // The alpha half's rows are the lower half of the plane.
        let data = packed(base + rows * stride, stride: stride, rowBytes: 2 * width, rows: rows)
        return CIImage(bitmapData: data, bytesPerRow: 2 * width, size: CGSize(width: width, height: rows),
                       format: .RG8, colorSpace: nil)
    }

    /// The core's rule of depth as images the camera's size. `nearer`:
    /// white where the real thing is in front of the content, black where
    /// the content stays. `real` and `content` are what it was worked out
    /// from: the phone's depth in metres, and the content's level over 255.
    private struct Rule {
        let nearer, real, content: CIImage
    }

    private static func realInFront(video: CVPixelBuffer, depth: CVPixelBuffer, in extent: CGRect,
                                    correction: simd_float3x3?, rule: DepthRule) throws -> Rule {
        let metres = try metres(of: depth), levels = try distances(of: video)
        let width = CGFloat(CVPixelBufferGetWidth(video)), half = CGFloat(CVPixelBufferGetHeight(video)) / 2
        let picture = CGRect(x: 0, y: 0, width: width, height: half)
        // The content's distance, moved and scaled as its picture is. One
        // value stands for two by two pixels; it is not blended with its
        // neighbours, which may be on another surface.
        var content = levels.samplingNearest().transformed(by: CGAffineTransform(scaleX: width / levels.extent.width,
                                                                              y: half / levels.extent.height))
        if let correction { content = moved(content, by: correction, in: picture) }
        content = content.clampedToExtent()
            .transformed(by: CGAffineTransform(scaleX: extent.width / width, y: extent.width / width))

        let real = stretched(metres, to: extent)

        // In levels over 255, c for the content and r for the real thing:
        // shown = (c - r - margin) * gain, kept between 0 and 1. Worked as
        // c / 2 + (1 - r - margin) / 2, which stays between 0 and 1.
        let metresALevel = CGFloat(rule.range / (rule.farLevel - rule.zeroLevel))
        let margin = CGFloat(rule.margin) / metresALevel / 255
        let gain = 255 * metresALevel / CGFloat(rule.ramp)
        let realHalf = grey(real, gain: -0.5 / (metresALevel * 255), bias: 0.5 * (1 - CGFloat(rule.zeroLevel) / 255 - margin))
        let sum = grey(content, gain: 0.5, bias: 0)
            .applyingFilter("CIAdditionCompositing", parameters: [kCIInputBackgroundImageKey: realHalf])
            .settingAlphaOne(in: extent)
        let nearer = grey(sum, gain: 2 * gain, bias: -gain)
        // Content with no distance stays; so does content where the phone
        // has no depth.
        let known = grey(content, gain: -255, bias: CGFloat(rule.farLevel - rule.farSlack))
        let measured = grey(real, gain: 1000, bias: 0)
        let answer = nearer
            .applyingFilter("CIMultiplyCompositing", parameters: [kCIInputBackgroundImageKey: known])
            .applyingFilter("CIMultiplyCompositing", parameters: [kCIInputBackgroundImageKey: measured])
            .cropped(to: extent)
        return Rule(nearer: answer, real: real, content: content)
    }

    private static func compose(video: CVPixelBuffer, over camera: CIImage, correction: simd_float3x3?) -> CIImage {
        let frame = CIImage(cvPixelBuffer: video, options: [.colorSpace: NSNull()])
        let half = frame.extent.height / 2
        let width = frame.extent.width
        let picture = CGRect(x: 0, y: 0, width: width, height: half)
        var colour = frame.cropped(to: CGRect(x: 0, y: half, width: width, height: half))
            .transformed(by: CGAffineTransform(translationX: 0, y: -half))
            .applyingFilter("CIColorClamp")
        // Alpha is the lower half's brightness. Its colour difference is
        // not part of it: the blue one may carry distances (docs/DESIGN.md,
        // "Depth"), which as a colour would tint whatever shows through.
        // Red is the brightness as long as the red difference is none, and
        // the headset writes none there.
        let red = CIVector(x: 1, y: 0, z: 0, w: 0)
        var alpha = frame.cropped(to: picture)
            .applyingFilter("CIColorMatrix", parameters: ["inputRVector": red, "inputGVector": red, "inputBVector": red])
            .applyingFilter("CIColorClamp")
        if let correction {
            colour = moved(colour, by: correction, in: picture)
            alpha = moved(alpha, by: correction, in: picture)
        }
        // The colour half was written with the sRGB curve; alpha is a plain number.
        if let srgb = CGColorSpace(name: CGColorSpace.sRGB), let linear = colour.matchedToWorkingSpace(from: srgb) {
            colour = linear
        }
        // The picture has the camera image's shape; only the scale differs.
        let fit = CGAffineTransform(scaleX: camera.extent.width / width, y: camera.extent.width / width)
        let through = alpha.applyingFilter("CIColorInvert").transformed(by: fit)
        let dimmed = camera.applyingFilter("CIMultiplyCompositing", parameters: [kCIInputBackgroundImageKey: through])
        return colour.transformed(by: fit)
            .applyingFilter("CIAdditionCompositing", parameters: [kCIInputBackgroundImageKey: dimmed])
            .settingAlphaOne(in: camera.extent)
            .cropped(to: camera.extent)
    }

    /// `image`, which fills `extent`, with each pixel moved by `matrix`
    /// (pixels from the top left, v down). Black, which is no content and no
    /// alpha, where nothing lands.
    private static func moved(_ image: CIImage, by matrix: simd_float3x3, in extent: CGRect) -> CIImage {
        let height = Float(extent.height)
        func corner(_ u: CGFloat, _ v: CGFloat) -> CIVector {
            let p = matrix * SIMD3(Float(u), Float(v), 1)
            // Core Image counts from the bottom left.
            return CIVector(x: CGFloat(p.x / p.z), y: CGFloat(height - p.y / p.z))
        }
        let black = CIImage(color: .black).cropped(to: extent)
        return image.applyingFilter("CIPerspectiveTransform", parameters: [
            "inputTopLeft": corner(0, 0), "inputTopRight": corner(extent.width, 0),
            "inputBottomRight": corner(extent.width, extent.height), "inputBottomLeft": corner(0, extent.height),
        ]).composited(over: black).cropped(to: extent)
    }

    /// The camera image is in the sensor's landscape orientation; the phone
    /// is held upright. Turns it a quarter and puts its corner at the origin.
    public static func upright(_ image: CIImage) -> CIImage {
        let turned = image.oriented(.right)
        return turned.transformed(by: CGAffineTransform(translationX: -turned.extent.minX, y: -turned.extent.minY))
    }
}
