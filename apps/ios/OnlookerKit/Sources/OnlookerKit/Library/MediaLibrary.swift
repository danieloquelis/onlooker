import AVFoundation
import CoreGraphics
import Foundation
import ImageIO

/// A photo or a video the app made.
public struct MediaItem: Identifiable, Hashable, Sendable {
    public enum Kind: Sendable { case photo, video }

    public let url: URL
    public let kind: Kind
    public let date: Date
    public var id: URL { url }
}

/// The photos and videos the app made, kept in its own folder until the
/// person deletes them or saves them to Photos. Nothing leaves the phone
/// unless they share it. Thread-safe.
public final class MediaLibrary: Sendable {
    public let folder: URL

    /// `folder` nil: the app's Documents/Media.
    public init(folder: URL? = nil) throws {
        let folder = folder ?? URL.documentsDirectory.appending(path: "Media", directoryHint: .isDirectory)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        self.folder = folder
    }

    /// Newest first.
    public func items() -> [MediaItem] {
        let keys: [URLResourceKey] = [.creationDateKey]
        let urls = (try? FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: keys)) ?? []
        return urls.compactMap { listed -> MediaItem? in
            // Named from the folder as given: the system may list it by another
            // path to the same place (/private/var for /var).
            let url = folder.appending(path: listed.lastPathComponent)
            let kind: MediaItem.Kind
            switch url.pathExtension.lowercased() {
            case "heic": kind = .photo
            case "mov": kind = .video
            default: return nil
            }
            let date = (try? url.resourceValues(forKeys: Set(keys)).creationDate) ?? .distantPast
            return MediaItem(url: url, kind: kind, date: date)
        }
        .sorted { $0.date > $1.date }
    }

    /// Where a new video goes. It appears in `items()` once something is written.
    public func newVideoURL(at date: Date = .now) -> URL {
        folder.appending(path: Self.name(date) + ".mov")
    }

    public func savePhoto(_ data: Data, at date: Date = .now) throws -> MediaItem {
        let url = folder.appending(path: Self.name(date) + ".heic")
        try data.write(to: url, options: .atomic)
        return MediaItem(url: url, kind: .photo, date: date)
    }

    public func delete(_ item: MediaItem) throws {
        try FileManager.default.removeItem(at: item.url)
    }

    /// A small picture of the item, the long side about `size` pixels.
    public func thumbnail(of item: MediaItem, size: Int) async -> CGImage? {
        switch item.kind {
        case .photo:
            guard let source = CGImageSourceCreateWithURL(item.url as CFURL, nil) else { return nil }
            let options: [CFString: Any] = [
                kCGImageSourceCreateThumbnailFromImageAlways: true,
                kCGImageSourceThumbnailMaxPixelSize: size,
                kCGImageSourceCreateThumbnailWithTransform: true,
            ]
            return CGImageSourceCreateThumbnailAtIndex(source, 0, options as CFDictionary)
        case .video:
            let generator = AVAssetImageGenerator(asset: AVURLAsset(url: item.url))
            generator.appliesPreferredTrackTransform = true
            generator.maximumSize = CGSize(width: size, height: size)
            return try? await generator.image(at: .zero).image
        }
    }

    /// File names sort by time, and two in the same second do not clash.
    private static func name(_ date: Date) -> String {
        let format = Date.VerbatimFormatStyle(
            format: "\(year: .defaultDigits)\(month: .twoDigits)\(day: .twoDigits)-\(hour: .twoDigits(clock: .twentyFourHour, hourCycle: .zeroBased))\(minute: .twoDigits)\(second: .twoDigits)",
            timeZone: .current, calendar: .current)
        let millis = Int(date.timeIntervalSince1970 * 1000) % 1000
        return "Onlooker-\(date.formatted(format))-\(String(format: "%03d", millis))"
    }
}
