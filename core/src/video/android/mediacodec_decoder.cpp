// The decoder on Android: the NDK's AMediaCodec, into memory. DESIGN.md,
// "Decoder, Android".
//
// Each packet's units are split at their start codes. Parameter sets
// configure the decoder, and a new decoder session starts whenever they
// change. Picture units go in as they are, a start code in front of each.
// decode waits for its frame, so the frame is out before it returns.
//
// The decoder says where its planes are in the output format: the colour
// format, the row stride, the slice height and the crop. Nothing about the
// layout is assumed. The frame handed out is a copy with no padding, blue
// and red taking turns. The memory of frames given back is used again:
// fresh memory for every frame cost more than the decoding did.

#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>

#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <vector>

#include "../annexb.hpp"
#include "../decoder.hpp"
#include "onlooker/onlooker.h"
#include "tuning.hpp"

namespace onlooker::video {

namespace {

// MediaCodecInfo.CodecCapabilities colour formats.
constexpr int32_t kSemiPlanar = 21;   // COLOR_FormatYUV420SemiPlanar
constexpr int32_t kPlanar = 19;       // COLOR_FormatYUV420Planar
constexpr int32_t kPriorityRealTime = 0;
// Keys without an NDK constant at API level 28.
constexpr const char* kKeyLowLatency = "low-latency";
constexpr const char* kKeyCrop = "crop";
constexpr const char* kKeySettings[] = {"csd-0", "csd-1"};

constexpr uint8_t kStartCode[] = {0, 0, 0, 1};

const char* mime(int codec) { return codec == ONLOOKER_CODEC_HEVC ? "video/hevc" : "video/avc"; }

// A decoded frame as it is handed out: `native`.
struct Image {
    Image(int w, int h)
        : width(w), height(h), bytes(new uint8_t[static_cast<size_t>(w) * static_cast<size_t>(h) * 3 / 2]) {}
    uint8_t* luma() { return bytes.get(); }   // width by height
    // Blue and red taking turns: width by height / 2.
    uint8_t* chroma() { return bytes.get() + static_cast<size_t>(width) * static_cast<size_t>(height); }
    int width;
    int height;
    std::unique_ptr<uint8_t[]> bytes;   // not cleared: every byte is written
};

// Images given back, to be used again. A frame can be given back from any
// thread, and after its decoder is gone, so they are kept here and not in a
// decoder. As many as a decoder keeps waiting, and two in a caller's hands.
constexpr size_t kSpareKept = static_cast<size_t>(tuning::kDecodedKept) + 2;
std::mutex spare_lock;
std::vector<std::unique_ptr<Image>> spare;

Image* new_image(int width, int height) {
    {
        std::lock_guard<std::mutex> lock(spare_lock);
        while (!spare.empty()) {
            std::unique_ptr<Image> image = std::move(spare.back());
            spare.pop_back();
            if (image->width == width && image->height == height) return image.release();
        }
    }
    return new Image(width, height);
}

void append_unit(std::vector<uint8_t>& out, const uint8_t* data, size_t size) {
    out.insert(out.end(), kStartCode, kStartCode + sizeof kStartCode);
    out.insert(out.end(), data, data + size);
}

class MediaCodecDecoder final : public Decoder {
public:
    ~MediaCodecDecoder() override {
        stop();
        for (auto& f : frames_) release_native(f.native);
    }

    void picture_size(int width, int height) override {
        width_ = width;
        height_ = height;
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
                append_unit(picture, unit.data, unit.size);
            }
        }

        bool complete = true;
        for (const auto& set : found) complete = complete && !set.empty();
        if (complete && (found != settings_ || codec != codec_)) start(codec, found);
        if (picture.empty() || !decoder_ || codec != codec_) return false;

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
        if (decoder_) {
            AMediaCodec_stop(decoder_);
            AMediaCodec_delete(decoder_);
            decoder_ = nullptr;
        }
        settings_.clear();
        waiting_.clear();
        layout_known_ = false;
    }

    // HEVC takes its three parameter sets in one buffer; H.264 takes the
    // sequence's and the picture's in two.
    AMediaFormat* make_format(int codec, const std::vector<std::vector<uint8_t>>& sets, bool full) const {
        AMediaFormat* f = AMediaFormat_new();
        AMediaFormat_setString(f, AMEDIAFORMAT_KEY_MIME, mime(codec));
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_WIDTH, width_);
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_HEIGHT, 2 * height_);
        if (codec == ONLOOKER_CODEC_HEVC) {
            std::vector<uint8_t> all;
            for (const auto& set : sets) append_unit(all, set.data(), set.size());
            AMediaFormat_setBuffer(f, kKeySettings[0], all.data(), all.size());
        } else {
            for (size_t i = 0; i < sets.size() && i < 2; i++) {
                std::vector<uint8_t> one;
                append_unit(one, sets[i].data(), sets[i].size());
                AMediaFormat_setBuffer(f, kKeySettings[i], one.data(), one.size());
            }
        }
        if (full) {
            // A frame out for each frame in, without holding any back.
            AMediaFormat_setInt32(f, kKeyLowLatency, 1);
            AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_PRIORITY, kPriorityRealTime);
        }
        return f;
    }

    void start(int codec, const std::vector<std::vector<uint8_t>>& sets) {
        stop();
        if (width_ <= 0 || height_ <= 0) return;
        // The extra settings first; the plain ones if they are refused.
        for (bool full : {true, false}) {
            AMediaCodec* decoder = AMediaCodec_createDecoderByType(mime(codec));
            if (!decoder) return;
            AMediaFormat* f = make_format(codec, sets, full);
            media_status_t status = AMediaCodec_configure(decoder, f, nullptr, nullptr, 0);
            AMediaFormat_delete(f);
            if (status == AMEDIA_OK && AMediaCodec_start(decoder) == AMEDIA_OK) {
                decoder_ = decoder;
                settings_ = sets;
                codec_ = codec;
                stats_.sessions++;
                return;
            }
            AMediaCodec_delete(decoder);
        }
    }

    // Hands the picture in and waits for its frame. False if it did not
    // come: the decoder took no input, broke, or gave no frame in time.
    bool submit(const std::vector<uint8_t>& picture, double timestamp, bool distances) {
        const auto wait = std::chrono::duration<double>(tuning::kDecodeWait);
        const auto until = std::chrono::steady_clock::now() + wait;
        auto left = [&] {
            auto micros = std::chrono::duration_cast<std::chrono::microseconds>(until - std::chrono::steady_clock::now());
            return micros.count() > 0 ? static_cast<int64_t>(micros.count()) : 0;
        };

        ssize_t index = AMediaCodec_dequeueInputBuffer(decoder_, left());
        if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER) return false;
        if (index < 0) return broken();
        size_t capacity = 0;
        uint8_t* buffer = AMediaCodec_getInputBuffer(decoder_, static_cast<size_t>(index), &capacity);
        if (!buffer || capacity < picture.size()) return broken();
        std::memcpy(buffer, picture.data(), picture.size());
        // The decoder carries one whole number through. The frame's own
        // timestamp waits here under it, so it comes out exactly as it went in.
        const int64_t number = ++number_;
        if (AMediaCodec_queueInputBuffer(decoder_, static_cast<size_t>(index), 0, picture.size(),
                                         static_cast<uint64_t>(number), 0) != AMEDIA_OK)
            return broken();
        waiting_.push_back({number, timestamp, distances});
        if (waiting_.size() > kWaitingKept) waiting_.pop_front();

        for (;;) {
            AMediaCodecBufferInfo out{};
            index = AMediaCodec_dequeueOutputBuffer(decoder_, &out, left());
            if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
                if (left() == 0) return false;
                continue;
            }
            if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
                read_layout();
                continue;
            }
            if (index == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) continue;
            if (index < 0) return broken();
            if (!layout_known_) read_layout();
            size_t out_capacity = 0;
            const uint8_t* data = AMediaCodec_getOutputBuffer(decoder_, static_cast<size_t>(index), &out_capacity);
            bool usable = data && out.size > 0 && out.offset >= 0 &&
                          static_cast<size_t>(out.offset) + static_cast<size_t>(out.size) <= out_capacity;
            bool taken = usable && take(data + out.offset, static_cast<size_t>(out.size), out.presentationTimeUs);
            AMediaCodec_releaseOutputBuffer(decoder_, static_cast<size_t>(index), false);
            if (out.presentationTimeUs == number) return taken;
        }
    }

    // Nothing is right until the next key frame brings the settings again.
    bool broken() {
        stop();
        return false;
    }

    // Where the decoder puts its planes, from its output format.
    void read_layout() {
        AMediaFormat* f = AMediaCodec_getOutputFormat(decoder_);
        if (!f) return;
        int32_t width = 0, height = 0, stride = 0, rows = 0, format = 0;
        AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_WIDTH, &width);
        AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_HEIGHT, &height);
        AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_STRIDE, &stride);
        AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_SLICE_HEIGHT, &rows);
        AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_COLOR_FORMAT, &format);
        // The part of the buffer that is the picture: the rest is padding.
        int32_t left = 0, top = 0, right = width - 1, bottom = height - 1;
        AMediaFormat_getRect(f, kKeyCrop, &left, &top, &right, &bottom);
        AMediaFormat_delete(f);

        layout_ = Layout{};
        layout_.format = format;
        layout_.stride = static_cast<size_t>(stride > 0 ? stride : width);
        layout_.rows = static_cast<size_t>(rows > 0 ? rows : height);
        layout_.left = left;
        layout_.top = top;
        layout_.width = right - left + 1;
        layout_.height = bottom - top + 1;
        layout_known_ = true;
    }

    // Copies one output buffer into a frame of its own. False if the buffer
    // is not what the format said.
    bool take(const uint8_t* data, size_t size, int64_t number) {
        while (!waiting_.empty() && waiting_.front().number < number) waiting_.pop_front();
        if (waiting_.empty() || waiting_.front().number != number) return false;
        Waiting waiting = waiting_.front();
        waiting_.pop_front();

        const Layout& l = layout_;
        const bool semi = l.format == kSemiPlanar, planar = l.format == kPlanar;
        if (!layout_known_ || (!semi && !planar) || l.width <= 0 || l.height <= 0 || l.width % 2 || l.height % 2 ||
            l.left < 0 || l.top < 0 || l.left % 2 || l.top % 2 ||
            static_cast<size_t>(l.left + l.width) > l.stride || static_cast<size_t>(l.top + l.height) > l.rows)
            return false;
        const size_t w = static_cast<size_t>(l.width), h = static_cast<size_t>(l.height);
        const size_t x = static_cast<size_t>(l.left), y = static_cast<size_t>(l.top);
        const size_t luma_bytes = l.stride * l.rows;
        // Semi-planar: rows of blue and red taking turns, as wide as the
        // luma's. Planar: all blue, then all red, each at half the stride.
        const size_t chroma_stride = semi ? l.stride : l.stride / 2;
        const size_t chroma_rows = l.rows / 2;
        const size_t needed = luma_bytes + (semi ? 1 : 2) * chroma_stride * (y / 2 + h / 2 - 1) +
                              (planar ? chroma_stride * chroma_rows : 0) + (semi ? x + w : x / 2 + w / 2);
        if (size < needed) return false;

        Image* image = new_image(l.width, l.height);
        uint8_t* const luma = image->luma();
        uint8_t* const chroma = image->chroma();
        // Rows without padding go in one piece.
        auto copy_rows = [w](uint8_t* to, const uint8_t* from, size_t stride, size_t rows) {
            if (stride == w) {
                std::memcpy(to, from, w * rows);
                return;
            }
            for (size_t row = 0; row < rows; row++) std::memcpy(to + row * w, from + row * stride, w);
        };
        copy_rows(luma, data + y * l.stride + x, l.stride, h);
        if (semi) {
            copy_rows(chroma, data + luma_bytes + (y / 2) * chroma_stride + x, chroma_stride, h / 2);
        } else {
            const uint8_t* blue = data + luma_bytes + (y / 2) * chroma_stride + x / 2;
            const uint8_t* red = blue + chroma_stride * chroma_rows;
            for (size_t row = 0; row < h / 2; row++) {
                uint8_t* to = chroma + row * w;
                for (size_t i = 0; i < w / 2; i++) {
                    to[2 * i] = blue[row * chroma_stride + i];
                    to[2 * i + 1] = red[row * chroma_stride + i];
                }
            }
        }

        DecodedFrame frame;
        frame.timestamp = waiting.timestamp;
        frame.distances = waiting.distances;
        frame.width = l.width;
        frame.height = l.height;
        frame.native = image;
        if (frames_.size() >= static_cast<size_t>(tuning::kDecodedKept)) {
            release_native(frames_.front().native);
            frames_.pop_front();
            stats_.dropped++;
        }
        frames_.push_back(frame);
        stats_.decoded++;
        return true;
    }

    struct Layout {
        int32_t format = 0;
        size_t stride = 0;   // bytes from one luma row to the next
        size_t rows = 0;     // luma rows in the buffer: the slice height
        int32_t left = 0;    // the picture inside the buffer
        int32_t top = 0;
        int32_t width = 0;
        int32_t height = 0;
    };

    // The timestamps of frames still inside the decoder, under the numbers
    // they went in with. With nothing held back there is one; 16 is room to
    // spare.
    struct Waiting {
        int64_t number;
        double timestamp;
        bool distances;
    };
    static constexpr size_t kWaitingKept = 16;

    AMediaCodec* decoder_ = nullptr;
    std::vector<std::vector<uint8_t>> settings_;
    int codec_ = -1;
    int width_ = 0;    // of the picture, as the packets' headers say
    int height_ = 0;
    int64_t number_ = 0;
    std::deque<Waiting> waiting_;
    Layout layout_;
    bool layout_known_ = false;
    std::deque<DecodedFrame> frames_;
    DecoderStats stats_;
};

}  // namespace

std::unique_ptr<Decoder> make_decoder() { return std::make_unique<MediaCodecDecoder>(); }

void release_native(void* native) {
    if (!native) return;
    std::unique_ptr<Image> image(static_cast<Image*>(native));
    std::lock_guard<std::mutex> lock(spare_lock);
    if (spare.size() < kSpareKept) spare.push_back(std::move(image));
}

bool map_native(void* native, FramePlanes& planes) {
    if (!native) return false;
    auto* image = static_cast<Image*>(native);
    planes.luma = image->luma();
    planes.luma_stride = static_cast<size_t>(image->width);
    planes.chroma = image->chroma();
    planes.chroma_stride = static_cast<size_t>(image->width);
    planes.width = image->width;
    planes.height = image->height;
    return true;
}

void unmap_native(void*) {}

}  // namespace onlooker::video
