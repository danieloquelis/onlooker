// onlooker_fake_phone: stands in for the phone, to test a headset alone.
// Replaces spike 5's fake_phone.py, on the core's link.
//
//   onlooker_fake_phone [--seconds n] [--save stream.olv] [--control port] [--video port]
//
// Listens on the protocol's ports, answers the headset's hellos and pings,
// and sends a fixed camera pose 30 times a second, every one a key pose,
// with a fixed epoch (PROTOCOL.md: the stand-ins speak a cut-down version).
// Receives the video and, on a Mac, decodes it. Once a second it prints the
// frames that came, their size and their age: from the pose a frame was
// rendered from to the frame being here, so rendering, readback, encoding
// and the network together. At the end, a summary.
//
// A headset app connects here when started with this computer's address
// (DEVELOPING.md, "Testing without the other device").

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "onlooker/onlooker.h"

namespace {

volatile std::sig_atomic_t stop = 0;
void on_signal(int) { stop = 1; }

double clock_now() {
    using namespace std::chrono;
    static const auto start = steady_clock::now();
    return duration<double>(steady_clock::now() - start).count();
}

// As fake_phone.py: a camera at (0, 1, -2) looking along +z, in the wire's
// convention.
const float kPosition[3] = {0.0f, 1.0f, -2.0f};
const float kRotation[4] = {0.0f, -1.0f, 0.0f, 0.0f};
constexpr double kPoseInterval = 1.0 / 30;
constexpr int kEpoch = 1;

double median(std::vector<double> v) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

}  // namespace

int main(int argc, char** argv) {
    double seconds = 30;
    const char* save = nullptr;
    int control_port = 0, video_port = 0;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        bool more = i + 1 < argc;
        if (a == "--seconds" && more) seconds = std::atof(argv[++i]);
        else if (a == "--save" && more) save = argv[++i];
        else if (a == "--control" && more) control_port = std::atoi(argv[++i]);
        else if (a == "--video" && more) video_port = std::atoi(argv[++i]);
        else {
            std::fprintf(stderr, "usage: %s [--seconds n] [--save stream.olv] [--control port] [--video port]\n", argv[0]);
            return 2;
        }
    }
    std::signal(SIGINT, on_signal);

    char message[256];
    onlooker_phone_link* link = nullptr;
    if (onlooker_phone_link_create(control_port, video_port, clock_now(), &link, message, sizeof message) != ONLOOKER_OK) {
        std::fprintf(stderr, "cannot listen: %s\n", message);
        return 1;
    }
    onlooker_phone_details details{};
    std::snprintf(details.model, sizeof details.model, "stand-in");
    details.qr_mm = 50;
    details.lever_mm[0] = 47;
    details.lever_mm[1] = -21;
    details.lever_mm[2] = 8;
    details.has_intr = 1;
    const float intr[6] = {1500, 1500, 960, 720, 1920, 1440};
    std::memcpy(details.intr, intr, sizeof intr);
    onlooker_phone_link_set_details(link, &details);

    onlooker_decoder* decoder = nullptr;
    bool decoding = onlooker_decoder_create(&decoder) == ONLOOKER_OK;
    FILE* out = save ? std::fopen(save, "wb") : nullptr;
    if (save && !out) std::fprintf(stderr, "cannot write %s\n", save);

    std::printf("waiting for the headset (%.0f s)%s\n", seconds, decoding ? ", decoding" : "");
    std::fflush(stdout);

    // Pose times sent, as the wire carries them (five decimals), to check
    // that each frame's timestamp is one of them.
    std::set<long long> sent_times;
    double next_pose = 0, tick = clock_now(), end = clock_now() + seconds;
    int frames = 0, keys = 0;
    uint64_t bytes = 0, total_frames = 0, matched = 0, unmatched = 0, decoded_matched = 0;
    std::vector<double> ages, all_ages;
    while (!stop && clock_now() < end) {
        double now = clock_now();
        onlooker_link_event e;
        while (onlooker_phone_link_next_event(link, now, &e) == ONLOOKER_OK) {
            if (e.kind == ONLOOKER_LINK_HELLO && e.reset) std::printf("hello from %s, a new pairing\n", e.address);
            if (e.kind == ONLOOKER_LINK_VIDEO_OPENED) std::printf("video from %s\n", e.address);
            if (e.kind == ONLOOKER_LINK_VIDEO_CLOSED) std::printf("video closed\n");
        }
        if (now >= next_pose) {
            next_pose = std::max(next_pose + kPoseInterval, now - 0.1);
            double pt = std::round(now * 1e5) / 1e5;
            if (onlooker_phone_link_send_pose(link, pt, kPosition, kRotation, 2, kEpoch, 1) == ONLOOKER_OK)
                sent_times.insert(std::llround(pt * 1e5));
        }

        onlooker_video_header h;
        const uint8_t* payload;
        while (onlooker_phone_link_next_video(link, &h, &payload) == ONLOOKER_OK) {
            if (out) {
                uint8_t head[ONLOOKER_VIDEO_HEADER_SIZE];
                onlooker_video_header_write(&h, head);
                std::fwrite(head, 1, sizeof head, out);
                std::fwrite(payload, 1, h.payload_size, out);
            }
            if (h.kind != ONLOOKER_VIDEO_SETTINGS) {
                frames++;
                total_frames++;
                keys += h.kind == ONLOOKER_VIDEO_KEY_FRAME;
                bytes += h.payload_size;
                double age = clock_now() - h.timestamp;
                ages.push_back(age);
                all_ages.push_back(age);
                // Microseconds through the encoder; five decimals on the wire.
                bool known = sent_times.count(std::llround(h.timestamp * 1e5)) &&
                             std::fabs(h.timestamp * 1e5 - std::round(h.timestamp * 1e5)) < 0.1;
                (known ? matched : unmatched)++;
            }
            if (decoding && onlooker_decoder_decode(decoder, &h, payload) == ONLOOKER_OK) {
                onlooker_video_frame f;
                while (onlooker_decoder_next_frame(decoder, &f) == ONLOOKER_OK) {
                    if (sent_times.count(std::llround(f.timestamp * 1e5))) decoded_matched++;
                    onlooker_video_frame_release(&f);
                }
            }
        }

        if (now - tick >= 1.0) {
            if (frames) {
                std::printf("%5.1f frames/s  %5.2f Mbit/s  %5.1f kB each  %d key  age %4.0f ms median, %4.0f ms worst\n",
                            frames / (now - tick), bytes * 8 / (now - tick) / 1e6, bytes / 1024.0 / frames, keys,
                            median(ages) * 1000, *std::max_element(ages.begin(), ages.end()) * 1000);
            }
            frames = keys = 0;
            bytes = 0;
            ages.clear();
            tick = now;
        }
        std::fflush(stdout);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    onlooker_phone_link_state s{};
    onlooker_phone_link_get_state(link, &s);
    std::printf("\nsummary\n");
    std::printf("  control: %llu hellos, %llu pings answered, %llu poses sent, %llu bad messages\n",
                (unsigned long long)s.hellos, (unsigned long long)s.pings, (unsigned long long)s.poses_sent,
                (unsigned long long)s.bad_messages);
    std::printf("  video: %llu connections, %llu packets, %llu frames, %llu bad headers, %llu not taken in time\n",
                (unsigned long long)s.video_connections, (unsigned long long)s.video_packets,
                (unsigned long long)total_frames, (unsigned long long)s.bad_packets,
                (unsigned long long)s.video_dropped);
    std::printf("  timestamps: %llu frames carry the time of a pose sent here, %llu do not\n",
                (unsigned long long)matched, (unsigned long long)unmatched);
    if (!all_ages.empty())
        std::printf("  age on arrival: %.0f ms median, %.0f ms worst\n", median(all_ages) * 1000,
                    *std::max_element(all_ages.begin(), all_ages.end()) * 1000);
    if (decoding) {
        onlooker_decoder_stats d{};
        onlooker_decoder_get_stats(decoder, &d);
        std::printf("  decoded: %llu, failed %llu, sessions %llu; %llu with a pose's time\n",
                    (unsigned long long)d.decoded, (unsigned long long)d.failed, (unsigned long long)d.sessions,
                    (unsigned long long)decoded_matched);
        onlooker_decoder_destroy(decoder);
    }
    if (out) std::fclose(out);
    onlooker_phone_link_destroy(link);
    return 0;
}
