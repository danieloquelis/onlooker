import CoreVideo
import OnlookerKit
import SwiftUI

/// Debug builds only: opens one screen with made-up state, so every screen
/// can be looked at in the simulator, which has no camera to track.
///
///     xcrun simctl launch <simulator> dev.onlooker.app -demo camera
enum Demo: String, CaseIterable {
    case welcome, permissions, refused, unsupported, pair, pairCantSee, camera, photo, recording, lostPlace
    /// One for each stage that is not the code or the pictures (PROTOCOL.md, "What the phone shows").
    case findingRoom, headsetAway, notLinedUp, connecting
    /// A headset whose package is too old is calling: over the code, and over another notice.
    case pairNeedsUpdate, needsUpdate
    case library, settings

    static var current: Demo? {
        #if DEBUG
        UserDefaults.standard.string(forKey: "demo").flatMap(Demo.init(rawValue:))
        #else
        nil
        #endif
    }

    var stage: AppModel.Stage {
        switch self {
        case .welcome: .welcome
        case .permissions: .permissions
        default: .camera
        }
    }

    var status: LiveStatus {
        switch self {
        case .pair: .preview(.waiting)
        case .pairCantSee: .preview(.waiting, tracking: .limited)
        case .recording: .preview(recording: .init(seconds: 42, dropped: 3))
        case .lostPlace: .preview(lostPlace: true)
        case .findingRoom: .preview(.connected(headset: "Headset"), stage: .findingRoom)
        case .headsetAway: .preview(.waiting, stage: .headsetAway)
        case .notLinedUp: .preview(.connected(headset: "Headset"), stage: .notLinedUp)
        case .connecting: .preview(.connected(headset: "Headset"), stage: .connecting)
        case .pairNeedsUpdate: .preview(.waiting, headsetNeedsUpdate: true)
        case .needsUpdate: .preview(.waiting, stage: .headsetAway, headsetNeedsUpdate: true)
        default: .preview()
        }
    }
}

/// A stand-in for the camera picture: a room with some detail, so the blur
/// over it can be judged.
struct DemoScene: View {
    var body: some View {
        GeometryReader { space in
            let w = space.size.width, h = space.size.height
            ZStack(alignment: .topLeading) {
                LinearGradient(colors: [Color(red: 0.42, green: 0.40, blue: 0.38), Color(red: 0.22, green: 0.21, blue: 0.20)],
                               startPoint: .top, endPoint: .bottom)
                // A window with its frame.
                RoundedRectangle(cornerRadius: 4)
                    .fill(LinearGradient(colors: [Color(red: 0.75, green: 0.85, blue: 0.95), Color(red: 0.55, green: 0.70, blue: 0.85)],
                                         startPoint: .top, endPoint: .bottom))
                    .overlay { Rectangle().fill(.white.opacity(0.8)).frame(width: 4) }
                    .overlay { Rectangle().fill(.white.opacity(0.8)).frame(height: 4) }
                    .frame(width: w * 0.36, height: h * 0.26)
                    .offset(x: w * 0.08, y: h * 0.08)
                // A lamp.
                Circle().fill(Color(red: 1, green: 0.85, blue: 0.55))
                    .frame(width: w * 0.12)
                    .shadow(color: .orange, radius: 20)
                    .offset(x: w * 0.75, y: h * 0.12)
                // The floor and a table.
                Rectangle().fill(Color(red: 0.30, green: 0.22, blue: 0.16))
                    .frame(width: w, height: h * 0.3)
                    .offset(y: h * 0.7)
                RoundedRectangle(cornerRadius: 6).fill(Color(red: 0.52, green: 0.36, blue: 0.24))
                    .frame(width: w * 0.6, height: h * 0.05)
                    .offset(x: w * 0.2, y: h * 0.62)
                // The headset's content: a violet cube.
                RoundedRectangle(cornerRadius: 20, style: .continuous)
                    .fill(Palette.brand.opacity(0.8))
                    .frame(width: w * 0.3, height: w * 0.3)
                    .rotationEffect(.degrees(18))
                    .shadow(color: Palette.brand, radius: 24)
                    .offset(x: w * 0.42, y: h * 0.42)
            }
        }
    }
}

/// Feeds the real display with a made-up camera picture, so the demo screens
/// and previews go through the same layer, blur and all, as on the phone.
enum DemoFeed {
    static func start(_ display: PictureDisplay) {
        guard let picture = makePicture() else { return }
        Task {
            while !Task.isCancelled {
                display.show(picture.buffer)
                try? await Task.sleep(for: .milliseconds(100))
            }
        }
    }

    /// DemoScene, at the size of the composited picture (1080 by 1440).
    private static func makePicture() -> FrozenPixelBuffer? {
        let renderer = ImageRenderer(content: DemoScene().frame(width: 360, height: 480))
        renderer.scale = 3
        guard let image = renderer.cgImage else { return nil }
        var made: CVPixelBuffer?
        CVPixelBufferCreate(nil, image.width, image.height, kCVPixelFormatType_32BGRA,
                            [kCVPixelBufferIOSurfacePropertiesKey: [:]] as CFDictionary, &made)
        guard let buffer = made else { return nil }
        CVPixelBufferLockBaseAddress(buffer, [])
        defer { CVPixelBufferUnlockBaseAddress(buffer, []) }
        guard let context = CGContext(
            data: CVPixelBufferGetBaseAddress(buffer), width: image.width, height: image.height, bitsPerComponent: 8,
            bytesPerRow: CVPixelBufferGetBytesPerRow(buffer), space: CGColorSpace(name: CGColorSpace.sRGB)!,
            bitmapInfo: CGImageAlphaInfo.premultipliedFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue)
        else { return nil }
        context.draw(image, in: CGRect(x: 0, y: 0, width: image.width, height: image.height))
        return FrozenPixelBuffer(buffer)
    }
}
