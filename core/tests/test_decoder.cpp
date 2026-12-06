// The decoder, on the real headset's stream: the check of step 2 of the first
// release (docs/PLAN.md). On a Mac, all 90 frames of
// spikes/05-hardware-encode/Captures/headset-stream.olv decode.
//
// Pass marks, written before the first run:
// - 90 frames decoded, none failed, one decoder session;
// - every frame 1440 by 2160 (twice the picture's 1080), its timestamp
//   exactly the packet header's;
// - started at the second key frame instead, the 60 frames from there decode;
// - the content is a packed frame: the alpha half's colour difference within
//   2 of neutral (128) on average, and where alpha is clear (brightness at
//   most 18) the colour is dark too (at most 24) for at least 99% of pixels,
//   because the colour is multiplied by alpha.

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

#include "onlooker/onlooker.h"
#include "test.hpp"

namespace {

struct Packet {
    onlooker_video_header header;
    const uint8_t* payload;
};

std::vector<uint8_t> read_stream() {
    std::ifstream f(ONLOOKER_SPIKES "/05-hardware-encode/Captures/headset-stream.olv", std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

std::vector<Packet> packets(const std::vector<uint8_t>& data) {
    std::vector<Packet> out;
    size_t at = 0;
    while (at + ONLOOKER_VIDEO_HEADER_SIZE <= data.size()) {
        Packet p;
        if (onlooker_video_header_read(&data[at], &p.header) != ONLOOKER_OK) break;
        p.payload = &data[at + ONLOOKER_VIDEO_HEADER_SIZE];
        at += ONLOOKER_VIDEO_HEADER_SIZE + p.header.payload_size;
        if (at > data.size()) break;
        out.push_back(p);
    }
    return out;
}

struct Content {
    double alpha_chroma_off = 0;   // mean distance from 128
    double clear_and_dark = 0;     // fraction
    int clear = 0;
};

Content content(const onlooker_video_planes& p) {
    Content c;
    const int w = p.width, h = p.height / 2;
    double off = 0;
    long count = 0;
    for (int y = h / 2; y < h; y++)
        for (int x = 0; x < w; x++) {
            off += std::fabs(double(p.chroma[size_t(y) * p.chroma_stride + size_t(x)]) - 128);
            count++;
        }
    c.alpha_chroma_off = off / double(count);
    int dark = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t alpha = p.luma[size_t(y + h) * p.luma_stride + size_t(x)];
            if (alpha > 18) continue;
            c.clear++;
            dark += p.luma[size_t(y) * p.luma_stride + size_t(x)] <= 24;
        }
    c.clear_and_dark = c.clear ? double(dark) / c.clear : 1;
    return c;
}

}  // namespace

TEST(decoder, the_real_headset_stream) {
    onlooker_decoder* d = nullptr;
    onlooker_status status = onlooker_decoder_create(&d);
#ifdef __APPLE__
    CHECK(status == ONLOOKER_OK && d);
#endif
    if (status != ONLOOKER_OK) {
        CHECK(status == ONLOOKER_ERROR_UNSUPPORTED && !d);
        return;
    }
    auto data = read_stream();
    auto all = packets(data);
    CHECK(all.size() == 91);

    int frames = 0, wrong_size = 0, wrong_time = 0, checked = 0;
    double worst_off = 0, worst_dark = 1;
    for (const Packet& p : all) {
        status = onlooker_decoder_decode(d, &p.header, p.payload);
        CHECK(status == ONLOOKER_OK || (status == ONLOOKER_NO_RESULT && p.header.kind == ONLOOKER_VIDEO_SETTINGS));
        onlooker_video_frame f;
        while (onlooker_decoder_next_frame(d, &f) == ONLOOKER_OK) {
            frames++;
            wrong_size += f.width != 1440 || f.height != 2160;
            wrong_time += f.timestamp != p.header.timestamp;
            onlooker_video_planes planes;
            if (frames % 10 == 1 && onlooker_video_frame_map(&f, &planes) == ONLOOKER_OK) {
                Content c = content(planes);
                onlooker_video_frame_unmap(&f);
                worst_off = std::fmax(worst_off, c.alpha_chroma_off);
                worst_dark = std::fmin(worst_dark, c.clear_and_dark);
                checked++;
            }
            onlooker_video_frame_release(&f);
            CHECK(f.native == nullptr);
        }
    }
    onlooker_decoder_stats s;
    CHECK(onlooker_decoder_get_stats(d, &s) == ONLOOKER_OK);
    onlooker_decoder_destroy(d);

    CHECK(frames == 90);
    CHECK(s.packets == 91 && s.decoded == 90 && s.failed == 0 && s.dropped == 0 && s.sessions == 1);
    CHECK(wrong_size == 0 && wrong_time == 0);
    CHECK(checked == 9);
    CHECK(worst_off < 2.0);
    CHECK(worst_dark >= 0.99);
    if (std::getenv("ONLOOKER_VERBOSE"))
        std::printf("    alpha half colour difference off by %.3f at most; clear and dark %.4f at least\n", worst_off,
                    worst_dark);
}

TEST(decoder, starts_at_any_key_frame) {
    onlooker_decoder* d = nullptr;
    if (onlooker_decoder_create(&d) != ONLOOKER_OK) return;
    auto data = read_stream();
    auto all = packets(data);
    int keys = 0, frames = 0;
    for (const Packet& p : all) {
        keys += p.header.kind == ONLOOKER_VIDEO_KEY_FRAME;
        if (keys < 2) continue;
        onlooker_decoder_decode(d, &p.header, p.payload);
        onlooker_video_frame f;
        while (onlooker_decoder_next_frame(d, &f) == ONLOOKER_OK) {
            frames++;
            onlooker_video_frame_release(&f);
        }
    }
    onlooker_decoder_stats s;
    onlooker_decoder_get_stats(d, &s);
    onlooker_decoder_destroy(d);
    CHECK(frames == 60);
    CHECK(s.failed == 0 && s.sessions == 1);
}

TEST(decoder, frames_not_taken_are_dropped_oldest_first) {
    onlooker_decoder* d = nullptr;
    if (onlooker_decoder_create(&d) != ONLOOKER_OK) return;
    auto data = read_stream();
    auto all = packets(data);
    for (size_t i = 0; i < 12 && i < all.size(); i++) onlooker_decoder_decode(d, &all[i].header, all[i].payload);
    // Packet 0 is the stream settings: 11 frames, of which the newest 4 are kept.
    onlooker_decoder_stats s;
    onlooker_decoder_get_stats(d, &s);
    CHECK(s.decoded == 11 && s.dropped == 7);
    onlooker_video_frame f;
    CHECK(onlooker_decoder_next_frame(d, &f) == ONLOOKER_OK);
    CHECK(f.timestamp == all[8].header.timestamp);
    onlooker_video_frame_release(&f);
    onlooker_decoder_destroy(d);   // frames still queued are released with it
}

TEST(decoder, arguments) {
    CHECK(onlooker_decoder_create(nullptr) == ONLOOKER_ERROR_ARGUMENT);
    onlooker_decoder_destroy(nullptr);
    onlooker_video_frame_release(nullptr);
    onlooker_video_frame empty{};
    onlooker_video_planes planes;
    CHECK(onlooker_video_frame_map(&empty, &planes) == ONLOOKER_ERROR_ARGUMENT);
    onlooker_decoder* d = nullptr;
    if (onlooker_decoder_create(&d) != ONLOOKER_OK) return;
    onlooker_video_header h{ONLOOKER_VIDEO_FRAME, 7, 1440, 1080, 0, 1.0};
    CHECK(onlooker_decoder_decode(d, &h, nullptr) == ONLOOKER_ERROR_ARGUMENT);   // unknown codec
    h.codec = ONLOOKER_CODEC_HEVC;
    CHECK(onlooker_decoder_decode(d, &h, nullptr) == ONLOOKER_NO_RESULT);        // empty: nothing to decode
    const uint8_t junk[] = {0, 0, 1, 0x26, 1, 2, 3};
    h.payload_size = sizeof junk;
    CHECK(onlooker_decoder_decode(d, &h, junk) == ONLOOKER_NO_RESULT);           // a picture before any settings
    onlooker_decoder_destroy(d);
}
