import CoreImage
import CoreVideo
import simd

/// Lays the headset's content over the camera image (DESIGN.md, "iPhone app").
///
/// A decoded frame is twice the picture's height: the content's colour on
/// top, how solid it is (alpha) below as grey. The colour is already
/// multiplied by alpha, so the result is `colour + camera × (1 − alpha)`,
/// worked out in linear light. Three traps, each paid for in spike 5:
/// the decoded frame must be read without colour management, its values
/// clamped (video can go a little past black and white), and the result's
/// alpha set to one (adding images also adds their alpha).
///
/// `correction` moves the content to where it belongs when the phone has
/// turned between the pose the picture was drawn from and the camera image
/// (`PictureCorrection`): a matrix on the picture's own pixels, counted from
/// the top left. Where the moved picture no longer covers the image, there is
/// no content, and the camera shows.
public enum Compositor {
    public static func compose(video: CVPixelBuffer, over camera: CIImage, correction: simd_float3x3? = nil) -> CIImage {
        let frame = CIImage(cvPixelBuffer: video, options: [.colorSpace: NSNull()])
        let half = frame.extent.height / 2
        let width = frame.extent.width
        let picture = CGRect(x: 0, y: 0, width: width, height: half)
        var colour = frame.cropped(to: CGRect(x: 0, y: half, width: width, height: half))
            .transformed(by: CGAffineTransform(translationX: 0, y: -half))
            .applyingFilter("CIColorClamp")
        var alpha = frame.cropped(to: picture).applyingFilter("CIColorClamp")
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
