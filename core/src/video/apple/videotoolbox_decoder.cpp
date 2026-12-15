// The decoder on Apple: VideoToolbox, on iOS and macOS. DESIGN.md, "Decoder,
// Apple". A rewrite of spike 5's Decoder.swift.
//
// Each packet's units are split at their start codes. Parameter sets build
// the format description, and a new decoder session starts whenever they
// change. Picture units go to the decoder with a four-byte length in front
// instead of the start code. Decoding is synchronous: the frame is out before
// decode returns.

#include <CoreFoundation/CoreFoundation.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <VideoToolbox/VideoToolbox.h>

#include <cmath>
#include <deque>
#include <vector>

#include "../annexb.hpp"
#include "../decoder.hpp"
#include "onlooker/onlooker.h"
#include "tuning.hpp"

namespace onlooker::video {

namespace {

// The bytes in front of each picture unit, giving its length (big-endian).
constexpr int kLengthBytes = 4;

class VideoToolboxDecoder final : public Decoder {
public:
    ~VideoToolboxDecoder() override {
        stop();
        for (auto& f : frames_) release_native(f.native);
    }

    bool decode(int codec, const uint8_t* payload, size_t size, double timestamp, bool distances) override {
        stats_.packets++;
        std::vector<std::vector<uint8_t>> found(parameter_set_types(codec).size());
        std::vector<uint8_t> picture;
        for (const Unit& unit : split_units(payload, size)) {
            int type = unit_type(codec, unit.data[0]);
            if (is_parameter_set(codec, type)) {
                auto types = parameter_set_types(codec);
                for (size_t i = 0; i < types.size(); i++)
                    if (types[i] == type) found[i].assign(unit.data, unit.data + unit.size);
            } else if (is_picture(codec, type)) {
                uint32_t n = static_cast<uint32_t>(unit.size);
                for (int i = kLengthBytes - 1; i >= 0; i--) picture.push_back(static_cast<uint8_t>(n >> (8 * i)));
                picture.insert(picture.end(), unit.data, unit.data + unit.size);
            }
        }

        bool complete = true;
        for (const auto& set : found) complete = complete && !set.empty();
        if (complete && (found != settings_ || codec != codec_)) start(codec, found);
        if (picture.empty() || !session_ || codec != codec_) return false;

        uint64_t before = stats_.decoded;
        if (!submit(picture, timestamp, distances)) stats_.failed++;
        return stats_.decoded > before;
    }

    bool next_frame(DecodedFrame& frame) override {
        if (frames_.empty()) return false;
        frame = frames_.front();
        frames_.pop_front();
        return true;
    }

    DecoderStats stats() const override { return stats_; }

private:
    void stop() {
        if (session_) {
            VTDecompressionSessionWaitForAsynchronousFrames(session_);
            VTDecompressionSessionInvalidate(session_);
            CFRelease(session_);
            session_ = nullptr;
        }
        if (format_) {
            CFRelease(format_);
            format_ = nullptr;
        }
        settings_.clear();
    }

    void start(int codec, const std::vector<std::vector<uint8_t>>& sets) {
        stop();
        std::vector<const uint8_t*> pointers;
        std::vector<size_t> sizes;
        for (const auto& set : sets) {
            pointers.push_back(set.data());
            sizes.push_back(set.size());
        }
        CMVideoFormatDescriptionRef format = nullptr;
        OSStatus status =
            codec == ONLOOKER_CODEC_HEVC
                ? CMVideoFormatDescriptionCreateFromHEVCParameterSets(kCFAllocatorDefault, sets.size(), pointers.data(),
                                                                      sizes.data(), kLengthBytes, nullptr, &format)
                : CMVideoFormatDescriptionCreateFromH264ParameterSets(kCFAllocatorDefault, sets.size(), pointers.data(),
                                                                      sizes.data(), kLengthBytes, &format);
        if (status != noErr || !format) return;

        CFMutableDictionaryRef attributes = CFDictionaryCreateMutable(
            kCFAllocatorDefault, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        int32_t pixel_format = kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
        CFNumberRef number = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &pixel_format);
        CFDictionaryRef surface = CFDictionaryCreate(kCFAllocatorDefault, nullptr, nullptr, 0,
                                                     &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFDictionarySetValue(attributes, kCVPixelBufferPixelFormatTypeKey, number);
        CFDictionarySetValue(attributes, kCVPixelBufferIOSurfacePropertiesKey, surface);
        CFRelease(number);
        CFRelease(surface);

        VTDecompressionOutputCallbackRecord callback{&VideoToolboxDecoder::output, this};
        VTDecompressionSessionRef session = nullptr;
        status = VTDecompressionSessionCreate(kCFAllocatorDefault, format, nullptr, attributes, &callback, &session);
        CFRelease(attributes);
        if (status != noErr || !session) {
            CFRelease(format);
            return;
        }
        VTSessionSetProperty(session, kVTDecompressionPropertyKey_RealTime, kCFBooleanTrue);
        session_ = session;
        format_ = format;
        settings_ = sets;
        codec_ = codec;
        stats_.sessions++;
    }

    bool submit(const std::vector<uint8_t>& picture, double timestamp, bool distances) {
        CMBlockBufferRef block = nullptr;
        if (CMBlockBufferCreateWithMemoryBlock(kCFAllocatorDefault, nullptr, picture.size(), kCFAllocatorDefault,
                                               nullptr, 0, picture.size(), kCMBlockBufferAssureMemoryNowFlag,
                                               &block) != noErr ||
            !block)
            return false;
        if (CMBlockBufferReplaceDataBytes(picture.data(), block, 0, picture.size()) != noErr) {
            CFRelease(block);
            return false;
        }
        CMSampleTimingInfo timing{kCMTimeInvalid, CMTimeMake(std::llround(timestamp * 1e6), 1000000), kCMTimeInvalid};
        size_t size = picture.size();
        CMSampleBufferRef sample = nullptr;
        OSStatus status =
            CMSampleBufferCreateReady(kCFAllocatorDefault, block, format_, 1, 1, &timing, 1, &size, &sample);
        CFRelease(block);
        if (status != noErr || !sample) return false;

        // The frame's own timestamp rides along, so it comes out exactly as it
        // went in. Safe on the stack: the decode is finished before this returns.
        Pending pending{timestamp, distances, true};
        VTDecodeInfoFlags info = 0;
        status = VTDecompressionSessionDecodeFrame(session_, sample, 0, &pending, &info);
        if (status == noErr) VTDecompressionSessionWaitForAsynchronousFrames(session_);
        CFRelease(sample);
        if (status == kVTInvalidSessionErr) {
            // Nothing is right until the next key frame brings the settings again.
            stop();
            return false;
        }
        return status == noErr && pending.ok;
    }

    struct Pending {
        double timestamp;
        bool distances;
        bool ok;
    };

    static void output(void* self_pointer, void* frame_pointer, OSStatus status, VTDecodeInfoFlags flags,
                       CVImageBufferRef image, CMTime, CMTime) {
        auto* self = static_cast<VideoToolboxDecoder*>(self_pointer);
        auto* pending = static_cast<Pending*>(frame_pointer);
        if (status != noErr || !image || (flags & kVTDecodeInfo_FrameDropped)) {
            if (pending) pending->ok = false;
            return;
        }
        DecodedFrame frame;
        frame.timestamp = pending ? pending->timestamp : 0;
        frame.distances = pending && pending->distances;
        frame.width = static_cast<int>(CVPixelBufferGetWidth(image));
        frame.height = static_cast<int>(CVPixelBufferGetHeight(image));
        frame.native = const_cast<void*>(static_cast<const void*>(CVPixelBufferRetain(image)));
        if (self->frames_.size() >= static_cast<size_t>(tuning::kDecodedKept)) {
            release_native(self->frames_.front().native);
            self->frames_.pop_front();
            self->stats_.dropped++;
        }
        self->frames_.push_back(frame);
        self->stats_.decoded++;
    }

    VTDecompressionSessionRef session_ = nullptr;
    CMVideoFormatDescriptionRef format_ = nullptr;
    std::vector<std::vector<uint8_t>> settings_;
    int codec_ = -1;
    std::deque<DecodedFrame> frames_;
    DecoderStats stats_;
};

CVPixelBufferRef buffer(void* native) { return static_cast<CVPixelBufferRef>(native); }

}  // namespace

std::unique_ptr<Decoder> make_decoder() { return std::make_unique<VideoToolboxDecoder>(); }

void release_native(void* native) {
    if (native) CVPixelBufferRelease(buffer(native));
}

bool map_native(void* native, FramePlanes& planes) {
    if (!native) return false;
    CVPixelBufferRef b = buffer(native);
    if (CVPixelBufferGetPlaneCount(b) != 2) return false;
    if (CVPixelBufferLockBaseAddress(b, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) return false;
    planes.luma = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(b, 0));
    planes.luma_stride = CVPixelBufferGetBytesPerRowOfPlane(b, 0);
    planes.chroma = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(b, 1));
    planes.chroma_stride = CVPixelBufferGetBytesPerRowOfPlane(b, 1);
    planes.width = static_cast<int>(CVPixelBufferGetWidthOfPlane(b, 0));
    planes.height = static_cast<int>(CVPixelBufferGetHeightOfPlane(b, 0));
    return planes.luma && planes.chroma;
}

void unmap_native(void* native) {
    if (native) CVPixelBufferUnlockBaseAddress(buffer(native), kCVPixelBufferLock_ReadOnly);
}

}  // namespace onlooker::video
