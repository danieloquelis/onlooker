import OnlookerKit
import Photos

/// Copies a photo or video into the system Photos library. The app's own
/// library keeps its copy.
enum PhotosExport {
    enum Failure: Error { case notAllowed }

    static func save(_ item: MediaItem, permissions: Permissions) async throws {
        if permissions.photos == .notAsked { await permissions.requestPhotos() }
        guard permissions.photos == .allowed else { throw Failure.notAllowed }
        try await add(item.url, kind: item.kind)
    }

    static func add(_ url: URL, kind: MediaItem.Kind) async throws {
        try await PHPhotoLibrary.shared().performChanges(creation(of: url, as: kind == .photo ? .photo : .video))
    }

    /// The change block, made outside the main actor. Photos runs it on its
    /// own queue; this app's code is main-actor by default, so a block
    /// written inline above would belong to the main actor, and Swift 6
    /// checks that when it runs: the app trapped on the phone right after
    /// the Photos prompt (2026-12-13). PhotosExportTests covers it.
    nonisolated private static func creation(of url: URL, as type: PHAssetResourceType) -> @Sendable () -> Void {
        { PHAssetCreationRequest.forAsset().addResource(with: type, fileURL: url, options: nil) }
    }
}
