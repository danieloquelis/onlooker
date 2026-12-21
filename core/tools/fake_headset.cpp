// onlooker_fake_headset: stands in for the headset, to test a phone alone,
// on the core's link.
//
//   onlooker_fake_headset <phone address> <stream.olv> [--seconds n] [--hz n] [--lead ms]
//                         [--sound] [--control port] [--video port]
//
// Says hello as after reading the QR, pings, and takes the phone's poses.
// It keeps frames as a headset does: `--hz` a second (72), each for a moment
// `--lead` ms ahead (40: what the Quest 3 gave on the desk, DESIGN.md "How
// one frame travels"). For each frame it asks the core's aligner, with a
// made-up alignment, whether to draw a picture, as the Unity package does;
// when it says yes, the next packet of a recorded stream goes out, stamped
// with the frame's moment and the time of the pose the aligner gave. The
// stream plays over and over. Once a second it prints the poses that came
// and the frames that went. At the end, a summary.
//
// With `--sound` it also makes sound as the Quest 3 with Unity does
// (DESIGN.md, "Sound"): blocks of 512 samples at 24,000 a second, handed
// over when a burst of 480 first needs them, so up to 19 ms early. The sound
// is a beep of a tenth of a second at each whole second of the phone's
// clock, which the stand-in phone looks for with `--beeps`.
//
// It never sends `reset` again or anything the stand-in does not need
// (PROTOCOL.md: the stand-ins speak a cut-down version).

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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

// The sound engine stood in for (measured on the Quest 3; the
// burst is a guess that gives hand-overs as uneven as the ones measured).
constexpr int kSoundRate = 24000, kSoundBlock = 512, kSoundBurst = 480;
// The earliest a block is handed over before its first sample's turn, in
// samples: the burst less what the two sizes have in common (32).
constexpr int kSoundEarliest = kSoundBurst - 32;
constexpr double kBeepHz = 1000, kBeepSeconds = 0.1, kBeepLevel = 0.25;

bool load(const char* path, std::vector<std::vector<uint8_t>>& packets) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    for (;;) {
        uint8_t head[ONLOOKER_VIDEO_HEADER_SIZE];
        if (std::fread(head, 1, sizeof head, f) != sizeof head) break;
        onlooker_video_header h;
        if (onlooker_video_header_read(head, &h) != ONLOOKER_OK) break;
        std::vector<uint8_t> p(sizeof head + h.payload_size);
        std::memcpy(p.data(), head, sizeof head);
        if (std::fread(p.data() + sizeof head, 1, h.payload_size, f) != h.payload_size) break;
        packets.push_back(std::move(p));
    }
    std::fclose(f);
    return !packets.empty();
}

}  // namespace

// How far in front of the phone's lens the stand-in's wearer stands, metres.
// Chosen: a usual distance for a take.
static const float kWearerAhead = 1.5f;

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr,
                     "usage: %s <phone address> <stream.olv> [--seconds n] [--hz n] [--lead ms] [--sound] "
                     "[--control port] [--video port] [--key k]\n",
                     argv[0]);
        return 2;
    }
    double seconds = 20, hz = 72, lead = 0.040;
    bool sound = false;
    int control_port = ONLOOKER_CONTROL_PORT, video_port = 0;
    std::string key = ONLOOKER_STAND_IN_KEY;   // the QR's `k` (PROTOCOL.md, "Version 2")
    for (int i = 3; i < argc; i++) {
        std::string a = argv[i];
        bool more = i + 1 < argc;
        if (a == "--seconds" && more) seconds = std::atof(argv[++i]);
        else if (a == "--hz" && more) hz = std::atof(argv[++i]);
        else if (a == "--lead" && more) lead = std::atof(argv[++i]) / 1000;
        else if (a == "--sound") sound = true;
        else if (a == "--control" && more) control_port = std::atoi(argv[++i]);
        else if (a == "--video" && more) video_port = std::atoi(argv[++i]);
        else if (a == "--key" && more) key = argv[++i];
        else {
            std::fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
    }
    if (!(hz > 0)) {
        std::fprintf(stderr, "--hz must be more than 0\n");
        return 2;
    }
    std::vector<std::vector<uint8_t>> packets;
    if (!load(argv[2], packets)) {
        std::fprintf(stderr, "no video packets in %s\n", argv[2]);
        return 1;
    }
    std::printf("%zu packets of recorded video\n", packets.size());
    std::signal(SIGINT, on_signal);

    onlooker_pair_info pair{};
    std::snprintf(pair.host, sizeof pair.host, "%s", argv[1]);
    pair.port = control_port;
    std::snprintf(pair.key, sizeof pair.key, "%s", key.c_str());
    pair.size_mm = 50;
    char message[256];
    onlooker_headset_link* link = nullptr;
    if (onlooker_headset_link_create(&pair, video_port, clock_now(), nullptr, &link, message, sizeof message) != ONLOOKER_OK) {
        std::fprintf(stderr, "cannot reach the phone: %s\n", message);
        return 1;
    }

    // The aligner, as in the package, with an alignment made up: the phone's
    // space is the headset's.
    onlooker_tracker_profile profile;
    onlooker_tracker_profile_quest3(&profile);
    onlooker_aligner* aligner = nullptr;
    onlooker_aligner_create(&profile, &aligner);
    const float no_offset[3] = {0, 0, 0};
    onlooker_aligner_force(aligner, 0, 1, no_offset, clock_now());
    // A stand-in is always drawing.
    onlooker_headset_link_set_drawing(link, 1);

    size_t next = 0;
    bool told_info = false, was_open = false;
    double tick = clock_now(), end = clock_now() + seconds, first_pose = -1;
    double next_frame = clock_now(), last_key = 0;
    int poses = 0, key_poses = 0, sent = 0;
    uint64_t total_poses = 0, total_keys = 0, total_sent = 0, left_out = 0, tracking = 0;
    std::vector<double> off_key, pose_ages;
    int last_epoch = -1;
    long sound_blocks = 0;
    double sound_started = -1;
    uint64_t sound_handed = 0, sound_left_out = 0;
    std::vector<float> block(kSoundBlock * 2);
    while (!stop && clock_now() < end) {
        double now = clock_now();
        onlooker_message m;
        double arrival;
        // As the package does once a frame: where the pairing stands, and
        // for which of the phone's worlds (PROTOCOL.md, `ping`).
        char world[ONLOOKER_ID_LENGTH + 1];
        if (onlooker_aligner_get_world(aligner, world, sizeof world) == ONLOOKER_OK)
            onlooker_headset_link_set_pairing(link, ONLOOKER_PAIRING_LOCKED, 1, world);
        while (onlooker_headset_link_next_message(link, now, &m, &arrival) == ONLOOKER_OK) {
            onlooker_aligner_add_message(aligner, &m, arrival);
            if (m.type == ONLOOKER_MESSAGE_INFO && m.has_lever && m.has_intr && !told_info) {
                told_info = true;
                std::printf("phone: %s, code %.0f mm, lever [%.0f, %.0f, %.0f] mm, lens %.1f %.1f %.1f %.1f, image %.0fx%.0f\n",
                            m.model, m.qr_mm, m.lever[0] * 1000, m.lever[1] * 1000, m.lever[2] * 1000, m.intr[0],
                            m.intr[1], m.intr[2], m.intr[3], m.intr[4], m.intr[5]);
            }
            if (m.type != ONLOOKER_MESSAGE_POSE) continue;
            if (first_pose < 0) first_pose = arrival;
            poses++;
            total_poses++;
            tracking += m.state == 2;
            if (m.epoch != last_epoch) {
                std::printf("phone epoch %d\n", m.epoch);
                last_epoch = m.epoch;
            }
            if (!m.key) continue;
            key_poses++;
            total_keys++;
        }

        onlooker_headset_link_state s{};
        onlooker_headset_link_get_state(link, &s);
        // One of the headset's frames: a picture, if the aligner says this
        // is the frame for the phone's next key image.
        if (now >= next_frame) {
            double frame = next_frame;
            next_frame = std::max(next_frame + 1 / hz, now - 0.1);
            onlooker_picture picture;
            double moment = frame + lead + s.clock_offset;   // the frame's display time, phone clock
            if (s.clock_known && s.video_open &&
                onlooker_aligner_picture(aligner, moment, 1 / hz, last_key, 0, &picture) == ONLOOKER_OK) {
                last_key = picture.key_time;
                off_key.push_back(std::fabs(moment - picture.key_time));
                pose_ages.push_back(moment - picture.pose_time);
                // A phone that asks is told where the wearer's head is for this
                // picture, before the picture (PROTOCOL.md, "The wearer's
                // place"): the stand-in's wearer stands kWearerAhead in front
                // of the lens. Left out unless the phone asks.
                onlooker_wearer wearer{};
                wearer.timestamp = moment;
                wearer.head[2] = -kWearerAhead;
                onlooker_headset_link_send_wearer(link, &wearer);
                // The next frame of the stream, with any stream settings in
                // front of it, stamped with the frame's moment and the
                // pose's time.
                for (bool frame_sent = false; !frame_sent;) {
                    std::vector<uint8_t>& p = packets[next];
                    onlooker_video_header h;
                    onlooker_video_header_read(p.data(), &h);
                    h.timestamp = moment;
                    h.pose_time = picture.pose_time;
                    onlooker_video_header_write(&h, p.data());
                    if (onlooker_headset_link_send_video(link, p.data(), p.size()) != ONLOOKER_OK) {
                        left_out++;
                        break;
                    }
                    next = (next + 1) % packets.size();
                    frame_sent = h.kind != ONLOOKER_VIDEO_SETTINGS;
                    if (frame_sent) {
                        sent++;
                        total_sent++;
                    }
                }
            }
        }

        // The sound engine: every block whose burst has come.
        while (sound) {
            if (sound_started < 0) sound_started = now;
            double sample_time = sound_blocks * static_cast<double>(kSoundBlock) / kSoundRate;
            double burst = std::floor(sound_blocks * static_cast<double>(kSoundBlock) / kSoundBurst) * kSoundBurst;
            if (sound_started + burst / kSoundRate > now) break;
            // When a sample is handed over at the earliest, in the phone's
            // clock: what the link will stamp it with.
            double earliest = sound_started - static_cast<double>(kSoundEarliest) / kSoundRate + s.clock_offset;
            for (int f = 0; f < kSoundBlock; f++) {
                double moment = sample_time + static_cast<double>(f) / kSoundRate + earliest;
                double into = moment - std::floor(moment);
                float x = s.clock_known && into < kBeepSeconds
                              ? static_cast<float>(kBeepLevel * std::sin(2 * 3.14159265358979323846 * kBeepHz * into))
                              : 0;
                block[f * 2] = block[f * 2 + 1] = x;
            }
            if (onlooker_headset_link_send_sound(link, now, sample_time, kSoundRate, 2, block.data(), kSoundBlock) ==
                ONLOOKER_OK)
                sound_handed++;
            else
                sound_left_out++;
            sound_blocks++;
        }

        if (s.video_open != was_open) {
            std::printf(s.video_open ? "video connected\n" : "video not connected\n");
            was_open = s.video_open;
            next = 0;   // a new connection starts at the stream's beginning
        }
        if (now - tick >= 1.0) {
            std::printf("%5.1f poses/s  %4.1f key/s  %4.1f frames/s sent  clock offset %s  round trip %.1f ms\n",
                        poses / (now - tick), key_poses / (now - tick), sent / (now - tick),
                        s.clock_known ? std::to_string(s.clock_offset).c_str() : "unknown", s.round_trip * 1000);
            poses = key_poses = sent = 0;
            tick = now;
        }
        std::fflush(stdout);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    onlooker_headset_link_state s{};
    onlooker_headset_link_get_state(link, &s);
    double span = first_pose >= 0 ? clock_now() - first_pose : 0;
    std::printf("\nsummary\n");
    std::printf("  control: %llu hellos, %llu pings, %llu pongs, details %s, %llu bad messages\n",
                (unsigned long long)s.hellos, (unsigned long long)s.pings, (unsigned long long)s.pongs,
                s.has_details ? "received" : "missing", (unsigned long long)s.bad_messages);
    std::printf("  poses: %llu (%.1f a second), %llu tracking normally, %llu key\n", (unsigned long long)total_poses,
                span > 0 ? total_poses / span : 0.0, (unsigned long long)tracking, (unsigned long long)total_keys);
    std::printf("  clock: offset %s, round trip %.1f ms\n",
                s.clock_known ? std::to_string(s.clock_offset).c_str() : "unknown", s.round_trip * 1000);
    std::printf("  video: %llu connections, %llu frames handed over, %llu written, %llu left out\n",
                (unsigned long long)s.video_connections, (unsigned long long)total_sent,
                (unsigned long long)s.video_sent, (unsigned long long)left_out);
    if (!off_key.empty()) {
        std::sort(off_key.begin(), off_key.end());
        std::sort(pose_ages.begin(), pose_ages.end());
        std::printf("  pictures: each drawn %.1f ms from its key image (median; %.1f ms at most), from a pose "
                    "%.0f ms old (median; %.0f ms at most)\n",
                    off_key[off_key.size() / 2] * 1000, off_key.back() * 1000,
                    pose_ages[pose_ages.size() / 2] * 1000, pose_ages.back() * 1000);
    }
    if (s.takes_wearer)
        std::printf("  wearer: asked for; %llu places written, %llu left out\n", (unsigned long long)s.wearer_sent,
                    (unsigned long long)s.wearer_dropped);
    if (sound)
        std::printf("  sound: %llu blocks handed over, %llu written, %llu left out (%s)\n",
                    (unsigned long long)sound_handed, (unsigned long long)s.sound_sent,
                    (unsigned long long)sound_left_out,
                    s.takes_sound ? "the first 2 s teach the clock" : "the phone does not take sound");
    onlooker_aligner_destroy(aligner);
    onlooker_headset_link_destroy(link);
    return 0;
}
