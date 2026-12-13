import COnlooker
import simd

/// How to lay a picture over a camera image taken after the phone turned a
/// little (the core's `onlooker_picture_correction`; DESIGN.md, "How one
/// frame travels"). The headset draws each picture from the phone's newest
/// pose, some 90 ms before the moment the picture stands for; the phone
/// knows how it was turned at both moments.
public enum PictureCorrection {
    /// The matrix, row by row, that takes a pixel `(u, v, 1)` of the picture
    /// as drawn to where it belongs in the camera image. Pixels count from
    /// the top left, v down, in an image `scale` times the size `lens` is
    /// for. `drawn` and `image` are the camera's rotations at the two
    /// moments, in the phone's tracking space. Nil if they are a quarter
    /// turn or more apart.
    public static func matrix(lens: Lens, scale: Float, drawn: simd_quatf, image: simd_quatf) -> simd_float3x3? {
        let intr: [Float] = [
            lens.focalLength.x * scale, lens.focalLength.y * scale, lens.principalPoint.x * scale,
            lens.principalPoint.y * scale, lens.imageSize.x * scale, lens.imageSize.y * scale,
        ]
        let from = [drawn.imag.x, drawn.imag.y, drawn.imag.z, drawn.real]
        let to = [image.imag.x, image.imag.y, image.imag.z, image.real]
        var m = [Float](repeating: 0, count: 9)
        guard onlooker_picture_correction(intr, from, to, &m) == ONLOOKER_OK else { return nil }
        return simd_float3x3(rows: [SIMD3(m[0], m[1], m[2]), SIMD3(m[3], m[4], m[5]), SIMD3(m[6], m[7], m[8])])
    }
}
