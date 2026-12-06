// The video packet header, against PROTOCOL.md and the real headset's stream.

#include <cstring>
#include <fstream>
#include <vector>

#include "onlooker/onlooker.h"
#include "test.hpp"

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
    CHECK(back.kind == h.kind && back.codec == h.codec && back.width == 1440 && back.height == 1080);
    CHECK(back.payload_size == 123456 && back.timestamp == h.timestamp);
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
