import CoreGraphics
import Foundation
import ImageIO
import Photos
import Testing
import UniformTypeIdentifiers
@testable import Onlooker

/// Saving to Photos from the main actor, as the library's Save does. Photos
/// runs the change on its own queue; a change block that belongs to the main
/// actor trapped there (2026-12-13, on the phone, right after the prompt).
///
/// Needs the simulator to allow adding to Photos, granted before the run
/// (docs/DEVELOPING.md): a test cannot answer the system's prompt.
@MainActor
struct PhotosExportTests {
    @Test(.enabled(if: PHPhotoLibrary.authorizationStatus(for: .addOnly) == .authorized,
                   "grant photos-add to dev.onlooker.app in the simulator first"))
    func savesFromTheMainActor() async throws {
        let url = try Self.smallJPEG()
        defer { try? FileManager.default.removeItem(at: url) }
        try await PhotosExport.add(url, kind: .photo)
    }

    /// A 16 by 16 grey picture.
    static func smallJPEG() throws -> URL {
        let url = FileManager.default.temporaryDirectory.appending(path: "photos-export-test.jpg")
        let context = try #require(CGContext(data: nil, width: 16, height: 16, bitsPerComponent: 8, bytesPerRow: 0,
                                             space: CGColorSpaceCreateDeviceRGB(),
                                             bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue))
        context.setFillColor(gray: 0.5, alpha: 1)
        context.fill(CGRect(x: 0, y: 0, width: 16, height: 16))
        let image = try #require(context.makeImage())
        let destination = try #require(CGImageDestinationCreateWithURL(url as CFURL, UTType.jpeg.identifier as CFString, 1, nil))
        CGImageDestinationAddImage(destination, image, nil)
        #expect(CGImageDestinationFinalize(destination))
        return url
    }
}
