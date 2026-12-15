// The encoder on Android: the NDK's AMediaCodec, fed from memory. DESIGN.md,
// "Encoder, Android". A rewrite of spike 5's OnlookerEncoder.java in C++, so
// a plugin ships one native library and no Java.
//
// The Java class took frames through getInputImage, which describes the
// encoder's layout plane by plane. The NDK has no such call. Here the encoder
// is asked for a layout it can be told about (semi-planar, else planar), and
// after configuring it says its row stride and slice height in the input
// format. Nothing about the layout is assumed.

#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>

#include <cmath>
#include <cstring>
#include <deque>
#include <vector>

#include "../encoder.hpp"
#include "onlooker/onlooker.h"
#include "tuning.hpp"

namespace onlooker::video {

namespace {

// MediaCodecInfo.CodecCapabilities colour formats.
constexpr int32_t kSemiPlanar = 21;   // COLOR_FormatYUV420SemiPlanar
constexpr int32_t kPlanar = 19;       // COLOR_FormatYUV420Planar
// MediaFormat values.
constexpr int32_t kBitrateConstant = 2;    // BITRATE_MODE_CBR
constexpr int32_t kPriorityRealTime = 0;
constexpr int32_t kStandardBt709 = 1;      // COLOR_STANDARD_BT709
constexpr int32_t kRangeLimited = 2;       // COLOR_RANGE_LIMITED: video range, 16 to 235
constexpr int32_t kTransferSdr = 3;        // COLOR_TRANSFER_SDR_VIDEO
// Keys without an NDK constant at API level 32.
constexpr const char* kKeyMaxBFrames = "max-bframes";
constexpr const char* kKeyPrependHeader = "prepend-sps-pps-to-idr-frames";
// BUFFER_FLAG_KEY_FRAME. The NDK names it from API level 34; the value has
// been the same since API level 16.
constexpr uint32_t kFlagKeyFrame = 1;

const char* mime(int codec) { return codec == ONLOOKER_CODEC_HEVC ? "video/hevc" : "video/avc"; }

AMediaFormat* make_format(const EncoderSettings& s, int32_t color_format, bool full) {
    AMediaFormat* f = AMediaFormat_new();
    AMediaFormat_setString(f, AMEDIAFORMAT_KEY_MIME, mime(s.codec));
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_WIDTH, s.width);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_HEIGHT, 2 * s.height);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_FORMAT, color_format);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_BIT_RATE, s.bitrate);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_FRAME_RATE, s.fps);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, tuning::kKeyFrameInterval);
    if (full) {
        // As spike 5 ran: constant bit rate, real time, nothing that waits for
        // a later frame, settings in front of every key frame, BT.709 video range.
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_BITRATE_MODE, kBitrateConstant);
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_PRIORITY, kPriorityRealTime);
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_OPERATING_RATE, s.fps);
        AMediaFormat_setInt32(f, kKeyMaxBFrames, 0);
        AMediaFormat_setInt32(f, kKeyPrependHeader, 1);
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_STANDARD, kStandardBt709);
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_RANGE, kRangeLimited);
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_TRANSFER, kTransferSdr);
    }
    return f;
}

// An encoder configured with the first colour format and set of settings it
// accepts, or null.
AMediaCodec* open(const EncoderSettings& s, int32_t& color_format, bool& full, std::string& error) {
    for (int32_t format : {kSemiPlanar, kPlanar}) {
        for (bool with_extras : {true, false}) {
            AMediaCodec* codec = AMediaCodec_createEncoderByType(mime(s.codec));
            if (!codec) {
                error = std::string("no encoder for ") + mime(s.codec);
                return nullptr;
            }
            AMediaFormat* f = make_format(s, format, with_extras);
            media_status_t status = AMediaCodec_configure(codec, f, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE);
            AMediaFormat_delete(f);
            if (status == AMEDIA_OK) {
                color_format = format;
                full = with_extras;
                return codec;
            }
            AMediaCodec_delete(codec);
        }
    }
    error = "the encoder refused every input format and setting tried";
    return nullptr;
}

class MediaCodecEncoder final : public Encoder {
public:
    MediaCodecEncoder(const EncoderSettings& settings, AMediaCodec* codec) : settings_(settings), codec_(codec) {}

    ~MediaCodecEncoder() override {
        AMediaCodec_stop(codec_);
        AMediaCodec_delete(codec_);
    }

    // Reads the layout the encoder settled on, then starts it.
    bool start(int32_t color_format, bool full, std::string& error) {
        info_.full_settings = full;
        char* name = nullptr;
        if (AMediaCodec_getName(codec_, &name) == AMEDIA_OK && name) {
            info_.name = name;
            AMediaCodec_releaseName(codec_, name);
        }

        AMediaFormat* input = AMediaCodec_getInputFormat(codec_);
        int32_t reported = color_format, stride = settings_.width, rows = 2 * settings_.height;
        if (input) {
            AMediaFormat_getInt32(input, AMEDIAFORMAT_KEY_COLOR_FORMAT, &reported);
            AMediaFormat_getInt32(input, AMEDIAFORMAT_KEY_STRIDE, &stride);
            AMediaFormat_getInt32(input, AMEDIAFORMAT_KEY_SLICE_HEIGHT, &rows);
            AMediaFormat_delete(input);
        }
        if (stride < settings_.width) stride = settings_.width;
        if (rows < 2 * settings_.height) rows = 2 * settings_.height;
        info_.color_format = reported;
        if (reported == kSemiPlanar) {
            info_.layout = semi_planar_layout(static_cast<size_t>(stride), static_cast<size_t>(rows));
        } else if (reported == kPlanar) {
            info_.layout = planar_layout(static_cast<size_t>(stride), static_cast<size_t>(rows));
        } else {
            error = "the encoder takes input format " + std::to_string(reported) + ", which is not described";
            return false;
        }
        if (AMediaCodec_start(codec_) != AMEDIA_OK) {
            error = "the encoder did not start";
            return false;
        }
        return true;
    }

    Submit submit(const uint8_t* packed, double timestamp, double pose_time) override {
        if (failed_) return Submit::Failed;
        ssize_t index = AMediaCodec_dequeueInputBuffer(codec_, 0);
        if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
            info_.dropped++;
            return Submit::NoRoom;
        }
        if (index < 0) return fail();
        size_t capacity = 0;
        uint8_t* buffer = AMediaCodec_getInputBuffer(codec_, static_cast<size_t>(index), &capacity);
        if (!buffer || !copy_packed(packed, settings_.width, settings_.height, info_.layout, buffer, capacity))
            return fail();
        // Whole microseconds: the timestamp comes back within a microsecond
        // (PROTOCOL.md, "The timestamp and the pose age").
        auto micros = static_cast<uint64_t>(std::llround(timestamp * 1e6));
        // The whole buffer, as the Java class queued it: the encoder's own
        // padding included.
        if (AMediaCodec_queueInputBuffer(codec_, static_cast<size_t>(index), 0, capacity, micros, 0) != AMEDIA_OK)
            return fail();
        // The encoder carries one time through. The pose's waits here for
        // the frame to come out.
        waiting_.push_back({static_cast<int64_t>(micros), pose_time});
        if (waiting_.size() > kWaitingKept) waiting_.pop_front();
        info_.submitted++;
        return Submit::Taken;
    }

    Take next_packet(double wait, const uint8_t*& data, size_t& size) override {
        if (failed_) return Take::Failed;
        auto timeout = static_cast<int64_t>(std::llround((wait > 0 ? wait : 0) * 1e6));
        for (;;) {
            AMediaCodecBufferInfo out{};
            ssize_t index = AMediaCodec_dequeueOutputBuffer(codec_, &out, timeout);
            if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER) return Take::Nothing;
            if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED || index == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED)
                continue;
            if (index < 0) {
                failed_ = true;
                return Take::Failed;
            }
            size_t capacity = 0;
            uint8_t* buffer = AMediaCodec_getOutputBuffer(codec_, static_cast<size_t>(index), &capacity);
            bool usable = buffer && out.size > 0 && out.offset >= 0 &&
                          static_cast<size_t>(out.offset) + static_cast<size_t>(out.size) <= capacity &&
                          static_cast<uint32_t>(out.size) <= ONLOOKER_VIDEO_MAX_PAYLOAD;
            if (usable) pack(buffer + out.offset, static_cast<size_t>(out.size), out);
            AMediaCodec_releaseOutputBuffer(codec_, static_cast<size_t>(index), false);
            if (!usable) continue;
            data = packet_.data();
            size = packet_.size();
            return Take::Packet;
        }
    }

    EncoderInfo info() const override { return info_; }

private:
    Submit fail() {
        failed_ = true;
        return Submit::Failed;
    }

    void pack(const uint8_t* payload, size_t size, const AMediaCodecBufferInfo& out) {
        bool settings = (out.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) != 0;
        bool key = (out.flags & kFlagKeyFrame) != 0;
        onlooker_video_header h{};
        h.kind = settings ? ONLOOKER_VIDEO_SETTINGS : key ? ONLOOKER_VIDEO_KEY_FRAME : ONLOOKER_VIDEO_FRAME;
        h.codec = settings_.codec;
        h.distances = settings_.distances;
        h.width = settings_.width;
        h.height = settings_.height;
        h.payload_size = static_cast<uint32_t>(size);
        h.timestamp = static_cast<double>(out.presentationTimeUs) / 1e6;
        h.pose_time = h.timestamp;   // not said, unless the frame's is found
        if (!settings) {
            // Frames come out in the order they went in; the ones before
            // this one are done with.
            while (!waiting_.empty() && waiting_.front().micros < out.presentationTimeUs) waiting_.pop_front();
            if (!waiting_.empty() && waiting_.front().micros == out.presentationTimeUs) {
                h.pose_time = waiting_.front().pose_time;
                waiting_.pop_front();
            }
        }
        packet_.resize(ONLOOKER_VIDEO_HEADER_SIZE + size);
        onlooker_video_header_write(&h, packet_.data());
        std::memcpy(packet_.data() + ONLOOKER_VIDEO_HEADER_SIZE, payload, size);
        if (!settings) {
            info_.encoded++;
            if (key) info_.key_frames++;
            info_.bytes += size;
        }
    }

    EncoderSettings settings_;
    AMediaCodec* codec_;
    EncoderInfo info_;
    std::vector<uint8_t> packet_;
    // The pose times of frames still inside the encoder, under the
    // presentation times they went in with. A hardware encoder holds a
    // frame or two; 16 is room to spare.
    struct Waiting {
        int64_t micros;
        double pose_time;
    };
    static constexpr size_t kWaitingKept = 16;
    std::deque<Waiting> waiting_;
    bool failed_ = false;
};

}  // namespace

std::unique_ptr<Encoder> make_encoder(const EncoderSettings& settings, std::string& error) {
    if (!settings_valid(settings)) {
        error = "settings out of range";
        return nullptr;
    }
    int32_t color_format = 0;
    bool full = false;
    AMediaCodec* codec = open(settings, color_format, full, error);
    if (!codec) return nullptr;
    auto encoder = std::make_unique<MediaCodecEncoder>(settings, codec);
    if (!encoder->start(color_format, full, error)) return nullptr;
    return encoder;
}

}  // namespace onlooker::video
