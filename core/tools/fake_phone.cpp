// onlooker_fake_phone: stands in for the phone, to test a headset alone.
// Replaces spike 5's fake_phone.py, on the core's link.
//
//   onlooker_fake_phone [--seconds n] [--save stream.olv] [--camera-delay ms] [--control port]
//                       [--video port]
//
// Listens on the protocol's ports, answers the headset's hellos and pings,
// and sends a fixed camera pose 30 times a second, every one a key pose,
// with a fixed epoch (PROTOCOL.md: the stand-ins speak a cut-down version).
// With `--camera-delay`, each pose carries a time that long ago, as a real
// phone's do: its camera hands a frame over some 41 ms after taking it
// (step 6's first take). Receives the video and, on a Mac, decodes it. Once
// a second it prints the frames that came, their size and how long after
// the moment they stand for they got here. At the end, a summary: how near
// each picture's moment is to a key image, which is what the headset is
// asked to get right, and whether its pose is one sent from here.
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
    double seconds = 30, camera_delay = 0;
    const char* save = nullptr;
    int control_port = 0, video_port = 0;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        bool more = i + 1 < argc;
        if (a == "--seconds" && more) seconds = std::atof(argv[++i]);
        else if (a == "--save" && more) save = argv[++i];
        else if (a == "--camera-delay" && more) camera_delay = std::atof(argv[++i]) / 1000;
        else if (a == "--control" && more) control_port = std::atoi(argv[++i]);
        else if (a == "--video" && more) video_port = std::atoi(argv[++i]);
        else {
            std::fprintf(stderr,
                         "usage: %s [--seconds n] [--save stream.olv] [--camera-delay ms] [--control port] "
                         "[--video port]\n",
                         argv[0]);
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

    // Pose times sent, as the wire carries them (five decimals): every one
    // is a key image's time here. A picture often arrives before the pose of
    // its key image has gone out, so the pictures are judged at the end.
    std::set<long long> sent_times;
    struct Picture {
        double timestamp, pose_time;
    };
    std::vector<Picture> pictures;
    double next_pose = clock_now(), tick = clock_now(), end = clock_now() + seconds;
    int frames = 0, keys = 0;
    uint64_t bytes = 0, total_frames = 0, decoded = 0;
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
            // A camera keeps exact time: the pose carries the moment it was
            // due, not the moment this loop got round to it.
            if (next_pose < now - 0.1) next_pose = now;
            double pt = std::round((next_pose - camera_delay) * 1e5) / 1e5;
            next_pose += kPoseInterval;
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
                pictures.push_back({h.timestamp, h.pose_time});
            }
            if (decoding && onlooker_decoder_decode(decoder, &h, payload) == ONLOOKER_OK) {
                onlooker_video_frame f;
                while (onlooker_decoder_next_frame(decoder, &f) == ONLOOKER_OK) {
                    decoded++;
                    onlooker_video_frame_release(&f);
                }
            }
        }

        if (now - tick >= 1.0) {
            if (frames) {
                std::printf("%5.1f frames/s  %5.2f Mbit/s  %5.1f kB each  %d key  here %4.0f ms after its moment "
                            "(median), %4.0f ms at worst\n",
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
    // Each picture against the key images: how far its moment is from the
    // nearest, whether two pictures took the same one, which key images
    // between the first and the last picture got none, and whether its pose
    // is one sent from here (microseconds through the encoder, a tenth of a
    // millisecond in the header, five decimals on the wire).
    std::vector<double> off_key, pose_ages;
    std::set<long long> used;
    uint64_t twice = 0, own_pose = 0, same_time = 0;
    for (const Picture& p : pictures) {
        auto after = sent_times.lower_bound(std::llround(p.timestamp * 1e5));
        long long nearest = -1;
        double best = 1e9;
        for (auto it : {after, after == sent_times.begin() ? after : std::prev(after)}) {
            if (it == sent_times.end()) continue;
            double d = std::fabs(*it / 1e5 - p.timestamp);
            if (d < best) {
                best = d;
                nearest = *it;
            }
        }
        if (nearest < 0) continue;
        off_key.push_back(best);
        if (!used.insert(nearest).second) twice++;
        if (p.pose_time == p.timestamp) {
            same_time++;
        } else {
            pose_ages.push_back(p.timestamp - p.pose_time);
            auto near_pose = sent_times.lower_bound(std::llround((p.pose_time - 0.0001) * 1e5));
            if (near_pose != sent_times.end() && std::fabs(*near_pose / 1e5 - p.pose_time) <= 0.0001) own_pose++;
        }
    }
    if (!off_key.empty()) {
        uint64_t without = 0;
        for (auto it = sent_times.lower_bound(*used.begin()); it != sent_times.end() && *it <= *used.rbegin(); ++it)
            without += !used.count(*it);
        std::printf("  pictures: %zu; each %.1f ms from its key image (median; %.1f ms at most); %llu key images "
                    "got two, %llu between the first and the last got none\n",
                    off_key.size(), median(off_key) * 1000, *std::max_element(off_key.begin(), off_key.end()) * 1000,
                    (unsigned long long)twice, (unsigned long long)without);
        if (pose_ages.empty())
            std::printf("  poses: no picture says which pose it was drawn from (an older headset)\n");
        else
            std::printf("  poses: %llu pictures drawn from a pose sent here, %zu not, %llu do not say; the pose %.0f ms "
                        "before the picture's moment (median; %.0f ms at most)\n",
                        (unsigned long long)own_pose, pose_ages.size() - static_cast<size_t>(own_pose),
                        (unsigned long long)same_time,
                        median(pose_ages) * 1000, *std::max_element(pose_ages.begin(), pose_ages.end()) * 1000);
    }
    if (!all_ages.empty())
        std::printf("  here after its moment: %.0f ms median, %.0f ms worst; the camera's image for it comes %.0f ms "
                    "after the moment\n",
                    median(all_ages) * 1000, *std::max_element(all_ages.begin(), all_ages.end()) * 1000,
                    camera_delay * 1000);
    if (decoding) {
        onlooker_decoder_stats d{};
        onlooker_decoder_get_stats(decoder, &d);
        std::printf("  decoded: %llu, failed %llu, sessions %llu; %llu taken\n", (unsigned long long)d.decoded,
                    (unsigned long long)d.failed, (unsigned long long)d.sessions, (unsigned long long)decoded);
        onlooker_decoder_destroy(decoder);
    }
    if (out) std::fclose(out);
    onlooker_phone_link_destroy(link);
    return 0;
}
