// onlooker_video_check: a file of video packets, as the headset sends them,
// through the decoder.
//
//   onlooker_video_check <stream.olv> [--pattern] [--fps n] [--depth blue|both] [--distances]
//
// Prints what was decoded and how long it took. With --pattern the stream is
// one onlooker_encode_check made on a device, and every frame is compared
// with the frame it was made from (brightness and colour difference, in dB).
// With --depth as well, the stream was made with that option, and the
// distances it carries are compared too (the depth experiment).
// With --distances the stream is a headset's with distances in it: says
// what they are, and whether they sit where the alpha says content is.

#include <algorithm>
#include <chrono>
#include <cmath>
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
    bool compare = false, distances = false;
    // --distances: one line every so many frames, and the sums.
    struct {
        std::vector<double> nearest, median, farthest, share;
        uint64_t solid = 0, solid_far = 0, empty = 0, empty_near = 0;
        int frames = 0;
    } seen;
    int fps = 30;
    pattern::Depth depth = pattern::Depth::none;
    pattern::DepthErrors depth_errors;
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--pattern") == 0) compare = true;
        else if (std::strcmp(argv[i], "--distances") == 0) distances = true;
        else if (std::strcmp(argv[i], "--depth") == 0 && i + 1 < argc)
            depth = std::strcmp(argv[++i], "both") == 0 ? pattern::Depth::both : pattern::Depth::blue;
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
    std::vector<double> luma, chroma, colour_chroma, times;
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
            if (distances && onlooker_video_frame_map(&frame, &planes) == ONLOOKER_OK) {
                onlooker_depth_summary d;
                if (onlooker_depth_summary_read(planes.chroma, planes.chroma_stride, width, height, &d) == ONLOOKER_OK) {
                    seen.frames++;
                    seen.share.push_back(d.values ? double(d.content) / d.values : 0);
                    if (d.content) {
                        seen.nearest.push_back(d.nearest);
                        seen.median.push_back(d.median);
                        seen.farthest.push_back(d.farthest);
                    }
                    // Against the alpha: each distance stands for two by two
                    // pixels. Solid: all four at full alpha. Empty: all four,
                    // and the blocks around, at none.
                    const int far = int(std::lround(onlooker_depth_level(onlooker_depth_range()))) - 4;
                    auto alpha = [&](int x, int y) { return planes.luma[size_t(height + y) * planes.luma_stride + size_t(x)]; };
                    for (int y = 1; y < height / 2 - 1; y++)
                        for (int x = 1; x < width / 2 - 1; x++) {
                            int level = planes.chroma[size_t(height / 2 + y) * planes.chroma_stride + size_t(2 * x)];
                            int low = 255, high = 0;
                            for (int dy = -2; dy < 4; dy++)
                                for (int dx = -2; dx < 4; dx++) {
                                    int a = alpha(2 * x + dx, 2 * y + dy);
                                    bool inner = dx >= 0 && dx < 2 && dy >= 0 && dy < 2;
                                    if (inner && a < low) low = a;
                                    if (a > high) high = a;
                                }
                            if (low >= 230) {
                                seen.solid++;
                                if (level >= far) seen.solid_far++;
                            } else if (high <= 20) {
                                seen.empty++;
                                if (level < far) seen.empty_near++;
                            }
                        }
                }
                onlooker_video_frame_unmap(&frame);
            }
            if (compare && onlooker_video_frame_map(&frame, &planes) == ONLOOKER_OK) {
                auto source = pattern::make(width, height, pattern::index(frame.timestamp, fps), depth);
                auto m = pattern::compare(source, width, height, planes);
                pattern::compare_depth(source, width, height, planes, depth, depth_errors);
                onlooker_video_frame_unmap(&frame);
                luma.push_back(m.luma_db);
                chroma.push_back(m.chroma_db);
                colour_chroma.push_back(m.colour_chroma_db);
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
        std::sort(colour_chroma.begin(), colour_chroma.end());
        std::printf("the colour half's colour difference alone: worst %.1f dB, median %.1f dB\n", colour_chroma.front(),
                    colour_chroma[colour_chroma.size() / 2]);
    }
    if (compare && depth != pattern::Depth::none) {
        auto say = [](const char* where, const std::vector<uint64_t>& errors) {
            uint64_t total = 0;
            for (uint64_t n : errors) total += n;
            if (total == 0) return;
            auto at = [&](double share) {
                uint64_t seen = 0;
                for (size_t e = 0; e < errors.size(); e++) {
                    seen += errors[e];
                    if (double(seen) >= share * double(total)) return int(e);
                }
                return 255;
            };
            int worst = 255;
            while (worst > 0 && errors[size_t(worst)] == 0) worst--;
            std::printf("distances %s (%llu values): off by %d levels at the median, %d at 95 in 100, %d at 99 in 100, "
                        "%d at 999 in 1000, %d at worst\n",
                        where, (unsigned long long)total, at(0.5), at(0.95), at(0.99), at(0.999), worst);
        };
        say("where the scene is smooth", depth_errors.inside);
        say("within two values of an edge", depth_errors.edge);
    }
    if (distances && seen.frames > 0) {
        auto middle = [](std::vector<double> v) {
            if (v.empty()) return 0.0;
            std::sort(v.begin(), v.end());
            return v[v.size() / 2];
        };
        auto least = [](const std::vector<double>& v) { return v.empty() ? 0.0 : *std::min_element(v.begin(), v.end()); };
        auto most = [](const std::vector<double>& v) { return v.empty() ? 0.0 : *std::max_element(v.begin(), v.end()); };
        std::printf("distances in %d frames, of %zu with content: share of the picture %.3f (median); "
                    "nearest %.2f m (median; %.2f to %.2f); middle %.2f m (%.2f to %.2f); farthest %.2f m (%.2f to %.2f)\n",
                    seen.frames, seen.nearest.size(), middle(seen.share), middle(seen.nearest), least(seen.nearest),
                    most(seen.nearest), middle(seen.median), least(seen.median), most(seen.median),
                    middle(seen.farthest), least(seen.farthest), most(seen.farthest));
        std::printf("against the alpha: solid content with no distance %llu of %llu (%.4f); "
                    "a distance where nothing is drawn %llu of %llu (%.4f)\n",
                    (unsigned long long)seen.solid_far, (unsigned long long)seen.solid,
                    seen.solid ? double(seen.solid_far) / seen.solid : 0.0, (unsigned long long)seen.empty_near,
                    (unsigned long long)seen.empty, seen.empty ? double(seen.empty_near) / seen.empty : 0.0);
    }
    return s.failed == 0 && mismatched == 0 && at == data.size() ? 0 : 1;
}
