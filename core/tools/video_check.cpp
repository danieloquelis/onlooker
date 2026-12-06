// onlooker_video_check: a file of video packets, as the headset sends them,
// through the decoder.
//
//   onlooker_video_check <stream.olv> [--pattern] [--fps n]
//
// Prints what was decoded and how long it took. With --pattern the stream is
// one onlooker_encode_check made on a device, and every frame is compared
// with the frame it was made from (brightness and colour difference, in dB).

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "onlooker/onlooker.h"
#include "video_pattern.hpp"

int main(int argc, char** argv) {
    const char* path = nullptr;
    bool compare = false;
    int fps = 30;
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--pattern") == 0) compare = true;
        else if (std::strcmp(argv[i], "--fps") == 0 && i + 1 < argc) fps = std::atoi(argv[++i]);
        else path = argv[i];
    }
    if (!path || fps <= 0) {
        std::fprintf(stderr, "usage: onlooker_video_check <stream.olv> [--pattern] [--fps n]\n");
        return 2;
    }
    std::ifstream file(path, std::ios::binary);
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (data.empty()) {
        std::fprintf(stderr, "cannot read %s\n", path);
        return 2;
    }

    onlooker_decoder* decoder = nullptr;
    onlooker_status status = onlooker_decoder_create(&decoder);
    if (status != ONLOOKER_OK) {
        std::fprintf(stderr, "no decoder on this platform (%d)\n", status);
        return 2;
    }

    size_t at = 0;
    int packets = 0, width = 0, height = 0, codec = -1, compared = 0, mismatched = 0;
    std::vector<double> luma, chroma, times;
    while (at + ONLOOKER_VIDEO_HEADER_SIZE <= data.size()) {
        onlooker_video_header h;
        if (onlooker_video_header_read(&data[at], &h) != ONLOOKER_OK) break;
        if (at + ONLOOKER_VIDEO_HEADER_SIZE + h.payload_size > data.size()) break;
        width = h.width;
        height = h.height;
        codec = h.codec;
        auto started = std::chrono::steady_clock::now();
        onlooker_decoder_decode(decoder, &h, &data[at + ONLOOKER_VIDEO_HEADER_SIZE]);
        times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
        at += ONLOOKER_VIDEO_HEADER_SIZE + h.payload_size;
        packets++;

        onlooker_video_frame frame;
        while (onlooker_decoder_next_frame(decoder, &frame) == ONLOOKER_OK) {
            if (frame.timestamp != h.timestamp) mismatched++;
            onlooker_video_planes planes;
            if (compare && onlooker_video_frame_map(&frame, &planes) == ONLOOKER_OK) {
                auto source = pattern::make(width, height, pattern::index(frame.timestamp, fps));
                auto m = pattern::compare(source, width, height, planes);
                onlooker_video_frame_unmap(&frame);
                luma.push_back(m.luma_db);
                chroma.push_back(m.chroma_db);
                compared++;
            }
            onlooker_video_frame_release(&frame);
        }
    }
    onlooker_decoder_stats s;
    onlooker_decoder_get_stats(decoder, &s);
    onlooker_decoder_destroy(decoder);

    std::sort(times.begin(), times.end());
    std::printf("%s: %d packets (%zu of %zu bytes read), %s %dx%d\n", path, packets, at, data.size(),
                codec == ONLOOKER_CODEC_HEVC ? "HEVC" : "H.264", width, height);
    std::printf("decoded %llu, failed %llu, dropped %llu, sessions %llu, timestamps changed %d\n",
                (unsigned long long)s.decoded, (unsigned long long)s.failed, (unsigned long long)s.dropped,
                (unsigned long long)s.sessions, mismatched);
    if (!times.empty())
        std::printf("decode time per packet: median %.2f ms, slowest %.2f ms\n", times[times.size() / 2], times.back());
    if (compare && compared > 0) {
        std::sort(luma.begin(), luma.end());
        std::sort(chroma.begin(), chroma.end());
        std::printf("against the source frames (%d): brightness worst %.1f dB, median %.1f dB; "
                    "colour difference worst %.1f dB, median %.1f dB\n",
                    compared, luma.front(), luma[luma.size() / 2], chroma.front(), chroma[chroma.size() / 2]);
    }
    return s.failed == 0 && mismatched == 0 && at == data.size() ? 0 : 1;
}
