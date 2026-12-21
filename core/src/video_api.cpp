// The C API over the packed frame, the encoder and the decoder.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

#include "onlooker/onlooker.h"
#include "video/decoder.hpp"
#include "video/encoder.hpp"
#include "video/packed.hpp"
#include "tuning.hpp"

struct onlooker_encoder {
    std::unique_ptr<onlooker::video::Encoder> encoder;
    onlooker::video::EncoderSettings settings;
};

struct onlooker_decoder {
    std::unique_ptr<onlooker::video::Decoder> decoder;
};

namespace {

void copy_message(const std::string& text, char* out, size_t capacity) {
    if (!out || capacity == 0) return;
    size_t n = std::min(text.size(), capacity - 1);
    std::memcpy(out, text.data(), n);
    out[n] = 0;
}

template <typename F>
onlooker_status guarded(F&& f) {
    try {
        return f();
    } catch (...) {
        return ONLOOKER_ERROR_INTERNAL;
    }
}

}  // namespace

extern "C" {

size_t onlooker_packed_frame_size(int width, int height) { return onlooker::video::packed_frame_bytes(width, height); }

float onlooker_depth_range(void) { return onlooker::tuning::kDepthRange; }
float onlooker_depth_level(float metres) { return onlooker::video::depth_level(metres); }
float onlooker_depth_metres(float level) { return onlooker::video::depth_metres(level); }

void onlooker_depth_rule_get(onlooker_depth_rule* out) {
    if (!out) return;
    out->range = onlooker::tuning::kDepthRange;
    out->zero_level = onlooker::video::depth_level(0);
    out->far_level = onlooker::video::depth_level(onlooker::tuning::kDepthRange);
    out->far_slack = onlooker::tuning::kDepthFarSlack;
    out->margin = onlooker::tuning::kDepthMargin;
    out->ramp = onlooker::tuning::kDepthRamp;
}

float onlooker_real_in_front(float real_metres, float level) {
    return onlooker::video::real_in_front(real_metres, level);
}

onlooker_status onlooker_depth_summary_read(const uint8_t* chroma, size_t stride, int width, int height,
                                            onlooker_depth_summary* out) {
    if (!chroma || !out) return ONLOOKER_ERROR_ARGUMENT;
    onlooker::video::DepthSummary s;
    if (!onlooker::video::depth_summary(chroma, stride, width, height, s)) return ONLOOKER_ERROR_ARGUMENT;
    out->values = s.values;
    out->content = s.content;
    out->nearest = s.nearest;
    out->median = s.median;
    out->farthest = s.farthest;
    return ONLOOKER_OK;
}

onlooker_status onlooker_encoder_create(const onlooker_encoder_settings* s, onlooker_encoder** out, char* message,
                                        size_t capacity) {
    copy_message("", message, capacity);
    if (!out) return ONLOOKER_ERROR_ARGUMENT;
    *out = nullptr;
    if (!s) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        onlooker::video::EncoderSettings settings{s->codec, s->width, s->height, s->fps, s->bitrate, s->distances != 0};
        if (!onlooker::video::settings_valid(settings)) {
            copy_message("settings out of range", message, capacity);
            return ONLOOKER_ERROR_ARGUMENT;
        }
        std::string error;
        auto encoder = onlooker::video::make_encoder(settings, error);
        if (!encoder) {
            copy_message(error, message, capacity);
            return ONLOOKER_ERROR_UNSUPPORTED;
        }
        *out = new onlooker_encoder{std::move(encoder), settings};
        return ONLOOKER_OK;
    });
}

void onlooker_encoder_destroy(onlooker_encoder* encoder) { delete encoder; }

onlooker_status onlooker_encoder_submit(onlooker_encoder* e, const uint8_t* frame, size_t size, double timestamp,
                                        double pose_time) {
    if (!e || !frame || !std::isfinite(timestamp) || timestamp < 0 || !std::isfinite(pose_time) ||
        size != onlooker::video::packed_frame_bytes(e->settings.width, e->settings.height))
        return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        switch (e->encoder->submit(frame, timestamp, pose_time)) {
            case onlooker::video::Submit::Taken: return ONLOOKER_OK;
            case onlooker::video::Submit::NoRoom: return ONLOOKER_NO_RESULT;
            case onlooker::video::Submit::Failed: break;
        }
        return ONLOOKER_ERROR_INTERNAL;
    });
}

onlooker_status onlooker_encoder_next_packet(onlooker_encoder* e, double wait, const uint8_t** packet, size_t* size) {
    if (!e || !packet || !size || !std::isfinite(wait)) return ONLOOKER_ERROR_ARGUMENT;
    *packet = nullptr;
    *size = 0;
    return guarded([&] {
        switch (e->encoder->next_packet(wait, *packet, *size)) {
            case onlooker::video::Take::Packet: return ONLOOKER_OK;
            case onlooker::video::Take::Nothing: return ONLOOKER_NO_RESULT;
            case onlooker::video::Take::Failed: break;
        }
        return ONLOOKER_ERROR_INTERNAL;
    });
}

onlooker_status onlooker_encoder_get_info(const onlooker_encoder* e, onlooker_encoder_info* out) {
    if (!e || !out) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        auto i = e->encoder->info();
        *out = onlooker_encoder_info{};
        copy_message(i.name, out->name, sizeof out->name);
        out->full_settings = i.full_settings;
        out->color_format = i.color_format;
        out->luma_stride = static_cast<int>(i.layout.luma_stride);
        out->luma_rows = i.layout.luma_stride ? static_cast<int>(i.layout.blue_offset / i.layout.luma_stride) : 0;
        out->submitted = i.submitted;
        out->dropped = i.dropped;
        out->encoded = i.encoded;
        out->key_frames = i.key_frames;
        out->bytes = i.bytes;
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_decoder_create(onlooker_decoder** out) {
    if (!out) return ONLOOKER_ERROR_ARGUMENT;
    *out = nullptr;
    return guarded([&] {
        auto decoder = onlooker::video::make_decoder();
        if (!decoder) return ONLOOKER_ERROR_UNSUPPORTED;
        *out = new onlooker_decoder{std::move(decoder)};
        return ONLOOKER_OK;
    });
}

void onlooker_decoder_destroy(onlooker_decoder* decoder) { delete decoder; }

onlooker_status onlooker_decoder_decode(onlooker_decoder* d, const onlooker_video_header* h, const uint8_t* payload) {
    if (!d || !h || (!payload && h->payload_size > 0) || h->payload_size > ONLOOKER_VIDEO_MAX_PAYLOAD ||
        (h->codec != ONLOOKER_CODEC_H264 && h->codec != ONLOOKER_CODEC_HEVC))
        return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        d->decoder->picture_size(h->width, h->height);
        return d->decoder->decode(h->codec, payload, h->payload_size, h->timestamp, h->distances != 0) ? ONLOOKER_OK
                                                                                                         : ONLOOKER_NO_RESULT;
    });
}

onlooker_status onlooker_decoder_next_frame(onlooker_decoder* d, onlooker_video_frame* out) {
    if (!d || !out) return ONLOOKER_ERROR_ARGUMENT;
    *out = onlooker_video_frame{};
    return guarded([&] {
        onlooker::video::DecodedFrame f;
        if (!d->decoder->next_frame(f)) return ONLOOKER_NO_RESULT;
        out->timestamp = f.timestamp;
        out->width = f.width;
        out->height = f.height;
        out->native = f.native;
        out->distances = f.distances;
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_decoder_get_stats(const onlooker_decoder* d, onlooker_decoder_stats* out) {
    if (!d || !out) return ONLOOKER_ERROR_ARGUMENT;
    auto s = d->decoder->stats();
    *out = onlooker_decoder_stats{s.packets, s.decoded, s.failed, s.dropped, s.sessions};
    return ONLOOKER_OK;
}

void onlooker_video_frame_release(onlooker_video_frame* frame) {
    if (!frame) return;
    onlooker::video::release_native(frame->native);
    frame->native = nullptr;
}

onlooker_status onlooker_video_frame_map(const onlooker_video_frame* frame, onlooker_video_planes* out) {
    if (!frame || !frame->native || !out) return ONLOOKER_ERROR_ARGUMENT;
    onlooker::video::FramePlanes p;
    if (!onlooker::video::map_native(frame->native, p)) return ONLOOKER_ERROR_INTERNAL;
    *out = onlooker_video_planes{p.luma, p.luma_stride, p.chroma, p.chroma_stride, p.width, p.height};
    return ONLOOKER_OK;
}

onlooker_status onlooker_video_frame_unmap(const onlooker_video_frame* frame) {
    if (!frame || !frame->native) return ONLOOKER_ERROR_ARGUMENT;
    onlooker::video::unmap_native(frame->native);
    return ONLOOKER_OK;
}

}  // extern "C"
