// onlooker_encode_check: runs on an Android device, from adb shell. Encodes
// synthetic packed frames (tests/video_pattern) with the hardware encoder,
// at the frame rate given, and writes the packets to a file as the video
// channel would carry them.
//
//   onlooker_encode_check <out.olv> [--codec hevc|h264] [--width w] [--height h]
//                         [--fps n] [--mbps n] [--frames n] [--depth blue|both]
//
// Then on a Mac: onlooker_video_check <out.olv> --pattern --fps n
// (and the same --depth, if one was given here).

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "onlooker/onlooker.h"
#include "video_pattern.hpp"

namespace {

double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

}  // namespace

int main(int argc, char** argv) {
    const char* path = nullptr;
    onlooker_encoder_settings s{ONLOOKER_CODEC_HEVC, 1440, 1080, 30, 12000000};
    int frames = 90;
    pattern::Depth depth = pattern::Depth::none;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        const char* v = i + 1 < argc ? argv[i + 1] : nullptr;
        if (a == "--codec" && v) s.codec = std::strcmp(argv[++i], "h264") == 0 ? ONLOOKER_CODEC_H264 : ONLOOKER_CODEC_HEVC;
        else if (a == "--width" && v) s.width = std::atoi(argv[++i]);
        else if (a == "--height" && v) s.height = std::atoi(argv[++i]);
        else if (a == "--fps" && v) s.fps = std::atoi(argv[++i]);
        else if (a == "--mbps" && v) s.bitrate = std::atoi(argv[++i]) * 1000000;
        else if (a == "--frames" && v) frames = std::atoi(argv[++i]);
        else if (a == "--depth" && v) depth = std::strcmp(argv[++i], "both") == 0 ? pattern::Depth::both : pattern::Depth::blue;
        else path = argv[i];
    }
    if (!path || frames <= 0) {
        std::fprintf(stderr, "usage: onlooker_encode_check <out.olv> [--codec hevc|h264] [--width w] [--height h] "
                             "[--fps n] [--mbps n] [--frames n] [--depth blue|both]\n");
        return 2;
    }
    FILE* out = std::fopen(path, "wb");
    if (!out) {
        std::fprintf(stderr, "cannot write %s\n", path);
        return 2;
    }

    // The frames are made before the clock starts, so making them costs nothing below.
    std::vector<std::vector<uint8_t>> source;
    for (int i = 0; i < frames; i++) source.push_back(pattern::make(s.width, s.height, i, depth));

    char message[256];
    onlooker_encoder* encoder = nullptr;
    onlooker_status status = onlooker_encoder_create(&s, &encoder, message, sizeof message);
    if (status != ONLOOKER_OK) {
        std::fprintf(stderr, "no encoder (%d): %s\n", status, message);
        return 1;
    }
    onlooker_encoder_info info;
    onlooker_encoder_get_info(encoder, &info);
    std::printf("encoder %s, %s settings, input format %d, rows of %d bytes, %d luma rows, frame %dx%d\n", info.name,
                info.full_settings ? "full" : "plain", info.color_format, info.luma_stride, info.luma_rows, s.width,
                2 * s.height);

    std::vector<double> submitted_at(static_cast<size_t>(frames), 0), latency, copy;
    int packets = 0, failed = 0;
    auto drain = [&](double wait) {
        const uint8_t* packet = nullptr;
        size_t size = 0;
        onlooker_status r;
        while ((r = onlooker_encoder_next_packet(encoder, wait, &packet, &size)) == ONLOOKER_OK) {
            std::fwrite(packet, 1, size, out);
            packets++;
            onlooker_video_header h;
            onlooker_video_header_read(packet, &h);
            int i = pattern::index(h.timestamp, s.fps);
            if (h.kind != ONLOOKER_VIDEO_SETTINGS && i >= 0 && i < frames && submitted_at[size_t(i)] > 0)
                latency.push_back(now() - submitted_at[size_t(i)]);
            wait = 0;
        }
        if (r == ONLOOKER_ERROR_INTERNAL) failed++;
    };

    const double start = now();
    for (int i = 0; i < frames && !failed; i++) {
        double due = start + double(i) / s.fps;
        while (now() < due) {
            drain(0);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        double before = now();
        status = onlooker_encoder_submit(encoder, source[size_t(i)].data(), source[size_t(i)].size(),
                                         pattern::timestamp(i, s.fps), pattern::timestamp(i, s.fps));
        if (status == ONLOOKER_OK) {
            submitted_at[size_t(i)] = before;
            copy.push_back(now() - before);
        } else if (status != ONLOOKER_NO_RESULT) {
            failed++;
        }
        drain(0);
    }
    // The last frames: wait up to a second for them.
    for (int tries = 0; tries < 20 && !failed; tries++) {
        onlooker_encoder_get_info(encoder, &info);
        if (info.encoded >= info.submitted) break;
        drain(0.05);
    }
    onlooker_encoder_get_info(encoder, &info);
    onlooker_encoder_destroy(encoder);
    std::fclose(out);

    auto median_ms = [](std::vector<double> v) {
        if (v.empty()) return 0.0;
        std::sort(v.begin(), v.end());
        return v[v.size() / 2] * 1000;
    };
    std::printf("submitted %llu, dropped %llu, encoded %llu, key frames %llu, %llu bytes (%.1f Mbit/s), "
                "%d packets, failed %d\n",
                (unsigned long long)info.submitted, (unsigned long long)info.dropped, (unsigned long long)info.encoded,
                (unsigned long long)info.key_frames, (unsigned long long)info.bytes,
                info.encoded ? info.bytes * 8.0 * s.fps / info.encoded / 1e6 : 0.0, packets, failed);
    std::sort(latency.begin(), latency.end());
    std::printf("copy into the encoder: median %.2f ms; submit to packet: median %.1f ms, slowest %.1f ms\n",
                median_ms(copy), median_ms(latency), latency.empty() ? 0.0 : latency.back() * 1000);
    return failed == 0 && info.encoded == info.submitted && info.dropped == 0 ? 0 : 1;
}
