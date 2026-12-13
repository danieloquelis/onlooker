import CoreImage
import CoreVideo

/// Lays the headset's content over the camera image (DESIGN.md, "iPhone app").
///
/// A decoded frame is twice the picture's height: the content's colour on
/// top, how solid it is (alpha) below as grey. The colour is already
/// multiplied by alpha, so the result is `colour + camera × (1 − alpha)`,
/// worked out in linear light. Three traps, each paid for in spike 5:
/// the decoded frame must be read without colour management, its values
/// clamped (video can go a little past black and white), and the result's
/// alpha set to one (adding images also adds their alpha).
public enum Compositor {
    public static func compose(video: CVPixelBuffer, over camera: CIImage) -> CIImage {
        let frame = CIImage(cvPixelBuffer: video, options: [.colorSpace: NSNull()])
        let half = frame.extent.height / 2
        let width = frame.extent.width
        var colour = frame.cropped(to: CGRect(x: 0, y: half, width: width, height: half))
            .transformed(by: CGAffineTransform(translationX: 0, y: -half))
            .applyingFilter("CIColorClamp")
        let alpha = frame.cropped(to: CGRect(x: 0, y: 0, width: width, height: half)).applyingFilter("CIColorClamp")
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

    /// The camera image is in the sensor's landscape orientation; the phone
    /// is held upright. Turns it a quarter and puts its corner at the origin.
    public static func upright(_ image: CIImage) -> CIImage {
        let turned = image.oriented(.right)
        return turned.transformed(by: CGAffineTransform(translationX: -turned.extent.minX, y: -turned.extent.minY))
    }
}
