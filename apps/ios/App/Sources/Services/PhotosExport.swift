import OnlookerKit
import Photos

/// Copies a photo or video into the system Photos library. The app's own
/// library keeps its copy.
enum PhotosExport {
    enum Failure: Error { case notAllowed }

    static func save(_ item: MediaItem, permissions: Permissions) async throws {
        if permissions.photos == .notAsked { await permissions.requestPhotos() }
        guard permissions.photos == .allowed else { throw Failure.notAllowed }
        try await PHPhotoLibrary.shared().performChanges {
            let request = PHAssetCreationRequest.forAsset()
            request.addResource(with: item.kind == .photo ? .photo : .video, fileURL: item.url, options: nil)
        }
    }
}
