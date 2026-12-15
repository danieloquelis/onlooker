// The video packet header, against PROTOCOL.md and the real headset's stream;
// the units of the stream; the packed frame and the layouts encoders take.

#include <cmath>
#include <cstring>
#include <fstream>
#include <vector>

#include "onlooker/onlooker.h"
#include "test.hpp"
#include "video/annexb.hpp"
#include "video/packed.hpp"
#include "video_pattern.hpp"

TEST(video, header_pose_time) {
    // The pose a picture was drawn from, 91.3 ms before the moment it stands
    // for: 913 tenths of a millisecond in the two bytes after the codec.
    onlooker_video_header h{ONLOOKER_VIDEO_FRAME, ONLOOKER_CODEC_HEVC, 1440, 1080, 10, 471939.5, 471939.5 - 0.0913};
    uint8_t b[ONLOOKER_VIDEO_HEADER_SIZE];
    CHECK(onlooker_video_header_write(&h, b) == ONLOOKER_OK);
    CHECK(b[6] == (913 & 255) && b[7] == (913 >> 8));
    onlooker_video_header back;
    CHECK(onlooker_video_header_read(b, &back) == ONLOOKER_OK);
    CHECK(back.timestamp == h.timestamp);
    CHECK_NEAR(back.pose_time, h.pose_time, 0.00005);

    // What the two bytes cannot hold is written as not said.
    for (double pose_time : {h.timestamp, h.timestamp + 0.01, h.timestamp - 7.0, 0.0}) {
        h.pose_time = pose_time;
        CHECK(onlooker_video_header_write(&h, b) == ONLOOKER_OK);
        CHECK(b[6] == 0 && b[7] == 0);
        CHECK(onlooker_video_header_read(b, &back) == ONLOOKER_OK && back.pose_time == h.timestamp);
    }
}

TEST(video, header_layout) {
    onlooker_video_header h{ONLOOKER_VIDEO_KEY_FRAME, ONLOOKER_CODEC_HEVC, 1440, 1080, 123456, 225208.8462};
    uint8_t b[ONLOOKER_VIDEO_HEADER_SIZE];
    CHECK(onlooker_video_header_write(&h, b) == ONLOOKER_OK);
    // PROTOCOL.md: magic, kind, codec, two zero bytes, width, height, size, time; little-endian.
    CHECK(std::memcmp(b, "OLV1", 4) == 0);
    CHECK(b[4] == 1 && b[5] == 1 && b[6] == 0 && b[7] == 0);
    CHECK(b[8] == (1440 & 255) && b[9] == (1440 >> 8));
    CHECK(b[10] == (1080 & 255) && b[11] == (1080 >> 8));
    CHECK(b[12] == (123456 & 255) && b[13] == ((123456 >> 8) & 255) && b[14] == (123456 >> 16) && b[15] == 0);
    double t;
    std::memcpy(&t, b + 16, 8);   // this Mac is little-endian too
    CHECK(t == 225208.8462);

    onlooker_video_header back;
    CHECK(onlooker_video_header_read(b, &back) == ONLOOKER_OK);
    CHECK(back.pose_time == h.timestamp);   // a header that does not say: drawn from the pose of its own time
    CHECK(back.kind == h.kind && back.codec == h.codec && back.width == 1440 && back.height == 1080);
    CHECK(back.payload_size == 123456 && back.timestamp == h.timestamp);
    CHECK(back.distances == 0);

    // A frame that carries distances: the top bit of the codec's byte, and
    // the codec still reads as itself (PROTOCOL.md, "Distances").
    h.distances = 1;
    CHECK(onlooker_video_header_write(&h, b) == ONLOOKER_OK);
    CHECK(b[5] == (0x80 | 1));
    CHECK(onlooker_video_header_read(b, &back) == ONLOOKER_OK);
    CHECK(back.distances == 1 && back.codec == ONLOOKER_CODEC_HEVC && back.width == 1440);
    b[5] = 0x80 | 2;   // no such codec, with or without the bit
    CHECK(onlooker_video_header_read(b, &back) == ONLOOKER_ERROR_FORMAT);
}

TEST(video, bad_headers_are_refused) {
    onlooker_video_header h{ONLOOKER_VIDEO_FRAME, ONLOOKER_CODEC_H264, 1440, 1080, 10, 1.0};
    uint8_t b[ONLOOKER_VIDEO_HEADER_SIZE];
    CHECK(onlooker_video_header_write(&h, b) == ONLOOKER_OK);
    onlooker_video_header out;
    uint8_t bad[ONLOOKER_VIDEO_HEADER_SIZE];
    std::memcpy(bad, b, sizeof b);
    bad[0] = 'X';
    CHECK(onlooker_video_header_read(bad, &out) == ONLOOKER_ERROR_FORMAT);
    std::memcpy(bad, b, sizeof b);
    bad[4] = 3;
    CHECK(onlooker_video_header_read(bad, &out) == ONLOOKER_ERROR_FORMAT);
    std::memcpy(bad, b, sizeof b);
    bad[5] = 2;
    CHECK(onlooker_video_header_read(bad, &out) == ONLOOKER_ERROR_FORMAT);
    std::memcpy(bad, b, sizeof b);
    bad[15] = 1;   // 16 MiB and more: over the 8 MiB limit
    CHECK(onlooker_video_header_read(bad, &out) == ONLOOKER_ERROR_FORMAT);

    h.payload_size = ONLOOKER_VIDEO_MAX_PAYLOAD + 1;
    CHECK(onlooker_video_header_write(&h, b) == ONLOOKER_ERROR_ARGUMENT);
    h.payload_size = 0;
    h.width = 70000;
    CHECK(onlooker_video_header_write(&h, b) == ONLOOKER_ERROR_ARGUMENT);
}

// The depth experiment: a distance as a video level and back, and what a
// frame's distances say.
TEST(video, distances_as_levels) {
    const float range = onlooker_depth_range();
    CHECK(range > 0);
    CHECK_NEAR(onlooker_depth_level(0), 16, 1e-4);
    CHECK_NEAR(onlooker_depth_level(range), 240, 1e-4);
    CHECK_NEAR(onlooker_depth_level(range / 2), 128, 1e-4);
    // Past the range, and what is no distance at all, stay inside the levels.
    CHECK_NEAR(onlooker_depth_level(10 * range), 240, 1e-4);
    CHECK_NEAR(onlooker_depth_level(-1), 16, 1e-4);
    CHECK_NEAR(onlooker_depth_level(std::nanf("")), 16, 1e-4);
    for (float metres : {0.05f, 0.3f, 1.0f, 2.5f, 4.9f})
        CHECK_NEAR(onlooker_depth_metres(onlooker_depth_level(metres)), metres, 1e-4);
    // A level a decoder hands back a little outside the range.
    CHECK_NEAR(onlooker_depth_metres(12), 0, 1e-6);
    CHECK_NEAR(onlooker_depth_metres(244), range, 1e-6);
    // One level is the step: 2.2 cm with 5 m.
    CHECK_NEAR(onlooker_depth_metres(101) - onlooker_depth_metres(100), range / 224, 1e-5);
}

// The user's two rules (2026-12-14): what is behind the content is covered
// by it, and the headset's drawn hands are never hidden by the real ones.
TEST(video, the_rule_of_depth) {
    onlooker_depth_rule r{};
    onlooker_depth_rule_get(&r);
    CHECK(r.range == onlooker_depth_range() && r.margin > 0 && r.ramp > 0 && r.far_slack >= 1);
    CHECK_NEAR(r.zero_level, 16, 1e-4);
    CHECK_NEAR(r.far_level, 240, 1e-4);
    const float cube = onlooker_depth_level(1.0f);
    // An arm well in front of a cube covers it; behind it, the cube covers the arm.
    CHECK_NEAR(onlooker_real_in_front(0.5f, cube), 1, 1e-6);
    CHECK_NEAR(onlooker_real_in_front(1.5f, cube), 0, 1e-6);
    // A drawn hand on the real hand it follows, 3 cm off either way: the drawn one stays.
    CHECK_NEAR(onlooker_real_in_front(0.97f, cube), 0, 1e-6);
    CHECK_NEAR(onlooker_real_in_front(1.03f, cube), 0, 1e-6);
    // From hidden to shown over the ramp, past the margin.
    CHECK_NEAR(onlooker_real_in_front(1.0f - r.margin, cube), 0, 1e-3);
    CHECK_NEAR(onlooker_real_in_front(1.0f - r.margin - r.ramp / 2, cube), 0.5, 1e-3);
    CHECK_NEAR(onlooker_real_in_front(1.0f - r.margin - r.ramp, cube), 1, 1e-3);
    // Content with no distance stays, whatever is in front; a level the
    // encoder moved a little off far is still far.
    CHECK_NEAR(onlooker_real_in_front(0.3f, r.far_level), 0, 1e-6);
    CHECK_NEAR(onlooker_real_in_front(0.3f, r.far_level - r.far_slack + 1), 0, 1e-6);
    CHECK_NEAR(onlooker_real_in_front(0.3f, r.far_level - r.far_slack - 1), 1, 1e-6);
    // No measure of the real thing: the content stays.
    CHECK_NEAR(onlooker_real_in_front(0, cube), 0, 1e-6);
    CHECK_NEAR(onlooker_real_in_front(-1, cube), 0, 1e-6);
    CHECK_NEAR(onlooker_real_in_front(std::nanf(""), cube), 0, 1e-6);
}

TEST(video, what_a_frames_distances_say) {
    const int w = 64, h = 48;
    std::vector<uint8_t> frame(onlooker_packed_frame_size(w, h), 128);
    onlooker_depth_summary s{};
    const uint8_t* chroma = frame.data() + w * 2 * h;
    CHECK(onlooker_depth_summary_read(chroma, w, w, 47, &s) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_depth_summary_read(chroma, w - 2, w, h, &s) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_depth_summary_read(nullptr, w, w, h, &s) == ONLOOKER_ERROR_ARGUMENT);

    // Far everywhere, but a quarter of the values at 1 m, a row of those at
    // 0.5 m, and one stray value nearer still, which is not the nearest.
    uint8_t* rows = frame.data() + w * 2 * h + (h / 2) * w;   // the distances' rows
    const uint8_t one = static_cast<uint8_t>(std::lround(onlooker_depth_level(1.0f)));
    const uint8_t half = static_cast<uint8_t>(std::lround(onlooker_depth_level(0.5f)));
    for (int y = 0; y < h / 2; y++)
        for (int x = 0; x < w / 2; x++) {
            rows[y * w + 2 * x] = y < h / 8 ? one : 240;
            rows[y * w + 2 * x + 1] = 7;   // the red of the pair: not a distance
        }
    for (int x = 0; x < w / 2; x++) rows[2 * x] = half;
    rows[0] = 20;
    CHECK(onlooker_depth_summary_read(chroma, w, w, h, &s) == ONLOOKER_OK);
    CHECK(s.values == static_cast<uint32_t>(w / 2 * h / 2));
    CHECK(s.content == static_cast<uint32_t>(w / 2 * h / 8));
    CHECK_NEAR(s.nearest, 0.5, 0.012);
    CHECK_NEAR(s.median, 1.0, 0.012);
    CHECK_NEAR(s.farthest, 1.0, 0.012);

    // No content: nothing made up.
    for (int y = 0; y < h / 2; y++)
        for (int x = 0; x < w / 2; x++) rows[y * w + 2 * x] = 240;
    CHECK(onlooker_depth_summary_read(chroma, w, w, h, &s) == ONLOOKER_OK);
    CHECK(s.content == 0 && s.nearest == 0 && s.median == 0 && s.farthest == 0);
}

TEST(video, the_real_headset_stream) {
    // Three seconds of the real headset's stream: 91 packets, 90 frames,
    // three key frames, HEVC, 1440 by 1080 (DESIGN.md, "Decoder, Apple").
    std::ifstream f(ONLOOKER_SPIKES "/05-hardware-encode/Captures/headset-stream.olv", std::ios::binary);
    CHECK(f.good());
    if (!f) return;
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    size_t at = 0;
    int packets = 0, frames = 0, keys = 0, settings = 0, other_codec = 0, other_size = 0;
    double previous = -1;
    bool ordered = true;
    while (at + ONLOOKER_VIDEO_HEADER_SIZE <= data.size()) {
        onlooker_video_header h;
        if (onlooker_video_header_read(&data[at], &h) != ONLOOKER_OK) break;
        at += ONLOOKER_VIDEO_HEADER_SIZE + h.payload_size;
        packets++;
        if (h.kind == ONLOOKER_VIDEO_SETTINGS) settings++;
        else {
            frames++;
            keys += h.kind == ONLOOKER_VIDEO_KEY_FRAME;
            ordered = ordered && h.timestamp > previous;
            previous = h.timestamp;
        }
        other_codec += h.codec != ONLOOKER_CODEC_HEVC;
        other_size += h.width != 1440 || h.height != 1080;
    }
    CHECK(at == data.size());
    CHECK(packets == 91);
    CHECK(frames == 90);
    CHECK(keys == 3);
    CHECK(settings == 1);
    CHECK(other_codec == 0 && other_size == 0);
    CHECK(ordered);
}

// ---- Annex B units

TEST(video, units_between_start_codes) {
    // Junk before the first start code; a four-byte and a three-byte start
    // code; a zero at the end of a unit that belongs to the next start code.
    const uint8_t s[] = {9, 9, 0, 0, 0, 1, 0x40, 1, 2, 0, 0, 0, 1, 0x42, 3, 0, 0, 1, 0x26, 7, 0};
    auto units = onlooker::video::split_units(s, sizeof s);
    CHECK(units.size() == 3);
    if (units.size() != 3) return;
    CHECK(units[0].size == 3 && units[0].data[0] == 0x40 && units[0].data[2] == 2);
    CHECK(units[1].size == 2 && units[1].data[0] == 0x42);
    CHECK(units[2].size == 3 && units[2].data[2] == 0);   // the last unit keeps its own bytes
    CHECK(onlooker::video::split_units(s, 2).empty());
    CHECK(onlooker::video::split_units(nullptr, 10).empty());
}

TEST(video, unit_types) {
    using namespace onlooker::video;
    // HEVC: the type is bits 1 to 6 of the first byte. 0x40 VPS, 0x42 SPS,
    // 0x44 PPS, 0x26 an IDR picture, 0x02 another picture, 0x4e SEI.
    CHECK(unit_type(ONLOOKER_CODEC_HEVC, 0x40) == 32 && is_parameter_set(ONLOOKER_CODEC_HEVC, 32));
    CHECK(unit_type(ONLOOKER_CODEC_HEVC, 0x44) == 34 && is_parameter_set(ONLOOKER_CODEC_HEVC, 34));
    CHECK(unit_type(ONLOOKER_CODEC_HEVC, 0x26) == 19 && is_picture(ONLOOKER_CODEC_HEVC, 19));
    CHECK(is_picture(ONLOOKER_CODEC_HEVC, unit_type(ONLOOKER_CODEC_HEVC, 0x02)));
    CHECK(!is_picture(ONLOOKER_CODEC_HEVC, 39) && !is_parameter_set(ONLOOKER_CODEC_HEVC, 39));
    // H.264: the low five bits. 0x67 SPS, 0x68 PPS, 0x65 IDR, 0x41 another picture, 0x06 SEI.
    CHECK(unit_type(ONLOOKER_CODEC_H264, 0x67) == 7 && is_parameter_set(ONLOOKER_CODEC_H264, 7));
    CHECK(unit_type(ONLOOKER_CODEC_H264, 0x68) == 8 && is_parameter_set(ONLOOKER_CODEC_H264, 8));
    CHECK(is_picture(ONLOOKER_CODEC_H264, unit_type(ONLOOKER_CODEC_H264, 0x65)));
    CHECK(is_picture(ONLOOKER_CODEC_H264, unit_type(ONLOOKER_CODEC_H264, 0x41)));
    CHECK(!is_picture(ONLOOKER_CODEC_H264, 6) && !is_parameter_set(ONLOOKER_CODEC_H264, 6));
    CHECK(parameter_set_types(ONLOOKER_CODEC_HEVC).size() == 3 && parameter_set_types(ONLOOKER_CODEC_H264).size() == 2);
}

// ---- The packed frame

TEST(video, packed_frame_size) {
    CHECK(onlooker_packed_frame_size(1440, 1080) == 1440u * 3240u);
    CHECK(onlooker_packed_frame_size(1441, 1080) == 0);   // odd
    CHECK(onlooker_packed_frame_size(1440, 0) == 0);
    CHECK(onlooker_packed_frame_size(70000, 2) == 0);     // over the header's 16 bits
}

namespace {

// Reads sample (x, y) of a plane back out of an encoder's buffer.
struct Reader {
    const std::vector<uint8_t>& b;
    const onlooker::video::PlaneLayout& l;
    uint8_t luma(size_t x, size_t y) const { return b[l.luma_offset + y * l.luma_stride + x]; }
    uint8_t blue(size_t x, size_t y) const { return b[l.blue_offset + y * l.chroma_stride + x * l.chroma_step]; }
    uint8_t red(size_t x, size_t y) const { return b[l.red_offset + y * l.chroma_stride + x * l.chroma_step]; }
};

// Every sample of the packed frame is where the layout says, in the buffer.
bool same(const std::vector<uint8_t>& packed, int width, int height, const std::vector<uint8_t>& buffer,
          const onlooker::video::PlaneLayout& layout) {
    Reader r{buffer, layout};
    const size_t w = width, rows = 2 * size_t(height);
    for (size_t y = 0; y < rows; y++)
        for (size_t x = 0; x < w; x++)
            if (r.luma(x, y) != packed[y * w + x]) return false;
    const uint8_t* c = packed.data() + w * rows;
    for (size_t y = 0; y < rows / 2; y++)
        for (size_t x = 0; x < w / 2; x++)
            if (r.blue(x, y) != c[y * w + 2 * x] || r.red(x, y) != c[y * w + 2 * x + 1]) return false;
    return true;
}

}  // namespace

TEST(video, packed_frame_into_encoder_layouts) {
    using namespace onlooker::video;
    const int w = 1440, h = 1080;
    auto packed = pattern::make(w, h, 7);
    CHECK(packed.size() == onlooker_packed_frame_size(w, h));

    // The pattern's alpha half has neutral colour difference.
    bool neutral = true;
    for (size_t i = size_t(w) * 2 * h + size_t(w) * h / 2; i < packed.size(); i++) neutral = neutral && packed[i] == 128;
    CHECK(neutral);

    // Semi-planar with the padding spike 5 met on the Quest 3: rows of 1536
    // bytes for a frame 1440 wide, and a luma plane taller than the frame.
    PlaneLayout nv12 = semi_planar_layout(1536, 2176);
    size_t need = layout_bytes(nv12, w, h);
    CHECK(need == 1536u * 2176u + 1536u * 1079u + 1440u);
    std::vector<uint8_t> buffer(need, 0xee);
    CHECK(copy_packed(packed.data(), w, h, nv12, buffer.data(), buffer.size()));
    CHECK(same(packed, w, h, buffer, nv12));
    CHECK(buffer[1440] == 0xee);   // padding untouched

    // Planar, tight and padded.
    for (PlaneLayout l : {planar_layout(1440, 2160), planar_layout(1536, 2176)}) {
        std::vector<uint8_t> b(layout_bytes(l, w, h), 0xee);
        CHECK(copy_packed(packed.data(), w, h, l, b.data(), b.size()));
        CHECK(same(packed, w, h, b, l));
    }

    // Red first, as some encoders want (NV21).
    PlaneLayout nv21 = nv12;
    std::swap(nv21.blue_offset, nv21.red_offset);
    std::vector<uint8_t> b21(layout_bytes(nv21, w, h), 0xee);
    CHECK(copy_packed(packed.data(), w, h, nv21, b21.data(), b21.size()));
    CHECK(same(packed, w, h, b21, nv21));

    // Refused: a buffer one byte short, a stride narrower than the frame.
    CHECK(!copy_packed(packed.data(), w, h, nv12, buffer.data(), need - 1));
    CHECK(!copy_packed(packed.data(), w, h, semi_planar_layout(1400, 2160), buffer.data(), buffer.size()));
    CHECK(layout_bytes(semi_planar_layout(1400, 2160), w, h) == 0);
}

TEST(video, no_encoder_off_android) {
#ifndef __ANDROID__
    onlooker_encoder_settings s{ONLOOKER_CODEC_HEVC, 1440, 1080, 30, 12000000};
    onlooker_encoder* e = reinterpret_cast<onlooker_encoder*>(1);
    char message[64];
    CHECK(onlooker_encoder_create(&s, &e, message, sizeof message) == ONLOOKER_ERROR_UNSUPPORTED && !e);
    CHECK(std::strlen(message) > 0);
    s.width = 1441;
    CHECK(onlooker_encoder_create(&s, &e, nullptr, 0) == ONLOOKER_ERROR_ARGUMENT && !e);
#endif
}
