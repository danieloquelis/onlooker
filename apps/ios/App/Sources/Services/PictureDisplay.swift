import AVFoundation
import CoreMedia
import OnlookerKit
import UIKit

/// Shows the session's pictures as they come, on a sample buffer display
/// layer: no copy into an image, no work on the main thread.
nonisolated final class PictureDisplay: PictureSink, @unchecked Sendable {
    let layer = AVSampleBufferDisplayLayer()
    /// Fed from the picture queue: the renderer takes samples from any thread.
    private let renderer: AVSampleBufferVideoRenderer

    @MainActor init() {
        layer.videoGravity = .resizeAspectFill
        layer.backgroundColor = UIColor.black.cgColor
        renderer = layer.sampleBufferRenderer
    }

    func show(_ picture: CVPixelBuffer) {
        var format: CMVideoFormatDescription?
        guard CMVideoFormatDescriptionCreateForImageBuffer(allocator: nil, imageBuffer: picture,
                                                           formatDescriptionOut: &format) == noErr, let format
        else { return }
        var timing = CMSampleTimingInfo(duration: .invalid, presentationTimeStamp: .zero, decodeTimeStamp: .invalid)
        var sample: CMSampleBuffer?
        guard CMSampleBufferCreateReadyWithImageBuffer(allocator: nil, imageBuffer: picture, formatDescription: format,
                                                       sampleTiming: &timing, sampleBufferOut: &sample) == noErr, let sample
        else { return }
        // Shown at once, whatever its time.
        if let attachments = CMSampleBufferGetSampleAttachmentsArray(sample, createIfNecessary: true),
           CFArrayGetCount(attachments) > 0 {
            let first = unsafeBitCast(CFArrayGetValueAtIndex(attachments, 0), to: CFMutableDictionary.self)
            CFDictionarySetValue(first, Unmanaged.passUnretained(kCMSampleAttachmentKey_DisplayImmediately).toOpaque(),
                                 Unmanaged.passUnretained(kCFBooleanTrue).toOpaque())
        }
        if renderer.status == .failed { renderer.flush() }
        renderer.enqueue(sample)
    }
}
