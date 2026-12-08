// onlooker_fake_headset: stands in for the headset, to test a phone alone.
// Replaces spike 5's fake_headset.py, on the core's link.
//
//   onlooker_fake_headset <phone address> <stream.olv> [--seconds n] [--control port] [--video port]
//
// Says hello as after reading the QR, pings, and takes the phone's poses.
// For each key pose it sends the next packet of a recorded stream, stamped
// with that pose's time; the stream plays over and over. Once a second it
// prints the poses that came and the frames that went. At the end, a summary.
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

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <phone address> <stream.olv> [--seconds n] [--control port] [--video port]\n",
                     argv[0]);
        return 2;
    }
    double seconds = 20;
    int control_port = ONLOOKER_CONTROL_PORT, video_port = 0;
    for (int i = 3; i < argc; i++) {
        std::string a = argv[i];
        bool more = i + 1 < argc;
        if (a == "--seconds" && more) seconds = std::atof(argv[++i]);
        else if (a == "--control" && more) control_port = std::atoi(argv[++i]);
        else if (a == "--video" && more) video_port = std::atoi(argv[++i]);
        else {
            std::fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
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
    pair.size_mm = 50;
    char message[256];
    onlooker_headset_link* link = nullptr;
    if (onlooker_headset_link_create(&pair, video_port, clock_now(), &link, message, sizeof message) != ONLOOKER_OK) {
        std::fprintf(stderr, "cannot reach the phone: %s\n", message);
        return 1;
    }

    size_t next = 0;
    bool told_info = false, was_open = false;
    double tick = clock_now(), end = clock_now() + seconds, first_pose = -1;
    int poses = 0, key_poses = 0, sent = 0;
    uint64_t total_poses = 0, total_keys = 0, total_sent = 0, left_out = 0, tracking = 0;
    int last_epoch = -1;
    while (!stop && clock_now() < end) {
        double now = clock_now();
        onlooker_message m;
        double arrival;
        while (onlooker_headset_link_next_message(link, now, &m, &arrival) == ONLOOKER_OK) {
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
            // The next packet, stamped with this pose's time.
            std::vector<uint8_t>& p = packets[next];
            onlooker_video_header h;
            onlooker_video_header_read(p.data(), &h);
            h.timestamp = m.pt;
            onlooker_video_header_write(&h, p.data());
            if (onlooker_headset_link_send_video(link, p.data(), p.size()) == ONLOOKER_OK) {
                sent++;
                total_sent++;
                next = (next + 1) % packets.size();
            } else {
                left_out++;
            }
        }

        onlooker_headset_link_state s{};
        onlooker_headset_link_get_state(link, &s);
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
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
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
    onlooker_headset_link_destroy(link);
    return 0;
}
