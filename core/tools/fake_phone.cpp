// onlooker_fake_phone: stands in for the phone, to test a headset alone,
// on the core's link.
//
//   onlooker_fake_phone [--seconds n] [--save stream.olv] [--camera-delay ms] [--no-sound] [--depth] [--no-hands] [--wearer]
//                       [--save-sound sound.wav] [--beeps] [--control port] [--video port] [--key k]
//
// `--key`: the QR's `k` (PROTOCOL.md, "Version 2"); the stand-ins and the
// package's test run share a default, ONLOOKER_STAND_IN_KEY.
//
// Listens on the protocol's ports, answers the headset's hellos and pings,
// and sends a fixed camera pose 30 times a second, every one a key pose,
// with a fixed epoch (PROTOCOL.md: the stand-ins speak a cut-down version).
// With `--camera-delay`, each pose carries a time that long ago, as a real
// phone's do: its camera hands a frame over some 41 ms after taking it
// (measured on an iPhone 15 Pro). Receives the video and, on a Mac, decodes it. Once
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
#include <map>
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

// The sound packets, judged as a recorder would use them: put on one track
// from the first packet's time (PROTOCOL.md, "Sound").
struct Sound {
    onlooker_sound_track* track = nullptr;
    int rate = 0, channels = 0;
    double zero = 0;
    uint64_t packets = 0, written = 0, silence = 0, skipped = 0, breaks = 0, formats = 0;
    std::vector<double> off_count, late, beep_off;
    // For the beeps: how long it has been quiet, in samples.
    uint64_t quiet = 0;
    FILE* wav = nullptr;

    void take(const onlooker_sound_header& h, const uint8_t* samples, double now, const char* save) {
        int count = static_cast<int>(h.payload_size / (2u * static_cast<uint32_t>(h.channels)));
        if (!track || h.rate != rate || h.channels != channels) {
            // The first packet, or the headset's sound changed: a new track.
            if (track) onlooker_sound_track_destroy(track);
            formats++;
            rate = h.rate;
            channels = h.channels;
            zero = h.timestamp;
            written = 0;
            onlooker_sound_track_create(zero, rate, &track);
            if (save && !wav) {
                wav = std::fopen(save, "wb");
                if (!wav) std::fprintf(stderr, "cannot write %s\n", save);
                uint8_t empty[44] = {0};
                if (wav) std::fwrite(empty, 1, sizeof empty, wav);
            }
        }
        packets++;
        late.push_back(now - h.timestamp);
        off_count.push_back(std::fabs(h.timestamp - (zero + static_cast<double>(written) / rate)));
        int64_t position;
        int quiet_first, skip;
        onlooker_sound_track_place(track, h.timestamp, count, &position, &quiet_first, &skip);
        if (quiet_first || skip) breaks += packets > 1;
        silence += static_cast<uint64_t>(quiet_first);
        skipped += static_cast<uint64_t>(skip);
        written += static_cast<uint64_t>(quiet_first + count - skip);
        if (wav) {
            const uint8_t nothing[4] = {0};
            for (int i = 0; i < quiet_first; i++) std::fwrite(nothing, 1, 2u * static_cast<size_t>(channels), wav);
            std::fwrite(samples + static_cast<size_t>(skip) * 2u * static_cast<size_t>(channels), 1,
                        static_cast<size_t>(count - skip) * 2u * static_cast<size_t>(channels), wav);
        }
        // A sound that starts after a fifth of a second of quiet: the first
        // channel's first sample over a twentieth of full scale.
        for (int i = 0; i < count; i++) {
            const uint8_t* p = samples + static_cast<size_t>(i) * 2u * static_cast<size_t>(channels);
            int v = static_cast<int16_t>(static_cast<uint16_t>(p[0] | (p[1] << 8)));
            if (std::abs(v) < 32767 / 20) {
                quiet++;
                continue;
            }
            if (quiet >= static_cast<uint64_t>(rate) / 5) {
                double start = h.timestamp + static_cast<double>(i) / rate;
                beep_off.push_back(std::fabs(start - std::round(start)));
            }
            quiet = 0;
        }
    }

    void report(const onlooker_phone_link_state& s, bool beeps, bool asked) {
        if (!asked) {
            std::printf("  sound: not asked for; %llu packets came\n", (unsigned long long)s.sound_packets);
            return;
        }
        if (packets == 0) {
            std::printf("  sound: none came\n");
            return;
        }
        auto median = [](std::vector<double>& v) {
            std::sort(v.begin(), v.end());
            return v[v.size() / 2];
        };
        double seconds = static_cast<double>(written) / rate;
        std::printf("  sound: %llu packets, %d channels at %d samples a second, %.1f s of it (%.1f packets a second); "
                    "%llu not taken in time\n",
                    (unsigned long long)packets, channels, rate, seconds, seconds > 0 ? packets / seconds : 0.0,
                    (unsigned long long)s.sound_dropped);
        double off = median(off_count);
        std::printf("  sound's times: each packet's %.2f ms from the count of samples (median; %.2f ms at most); "
                    "%llu breaks, %.1f ms of silence put in, %.1f ms left out%s\n",
                    off * 1000, off_count.back() * 1000, (unsigned long long)breaks, silence * 1000.0 / rate,
                    skipped * 1000.0 / rate, formats > 1 ? "; the format changed on the way" : "");
        double l = median(late);
        std::printf("  sound here %.0f ms after its moment (median; %.0f ms worst)\n", l * 1000, late.back() * 1000);
        if (beeps && beep_off.empty()) std::printf("  beeps: none heard\n");
        if (beeps && !beep_off.empty()) {
            double b = median(beep_off);
            std::printf("  beeps: %zu, each starting %.2f ms from a whole second of this clock (median; %.2f ms at "
                        "most)\n",
                        beep_off.size(), b * 1000, beep_off.back() * 1000);
        }
        if (wav) {
            // The 44 bytes in front of a WAV file's samples.
            uint32_t bytes = static_cast<uint32_t>(std::ftell(wav)) - 44;
            uint8_t head[44];
            auto put = [&](int at, uint32_t v, int size) {
                for (int i = 0; i < size; i++) head[at + i] = static_cast<uint8_t>(v >> (8 * i));
            };
            std::memcpy(head, "RIFF", 4);
            put(4, 36 + bytes, 4);
            std::memcpy(head + 8, "WAVEfmt ", 8);
            put(16, 16, 4);
            put(20, 1, 2);
            put(22, static_cast<uint32_t>(channels), 2);
            put(24, static_cast<uint32_t>(rate), 4);
            put(28, static_cast<uint32_t>(rate * channels * 2), 4);
            put(32, static_cast<uint32_t>(channels * 2), 2);
            put(34, 16, 2);
            std::memcpy(head + 36, "data", 4);
            put(40, bytes, 4);
            std::fseek(wav, 0, SEEK_SET);
            std::fwrite(head, 1, sizeof head, wav);
            std::fclose(wav);
        }
        if (track) onlooker_sound_track_destroy(track);
    }
};

}  // namespace

int main(int argc, char** argv) {
    double seconds = 30, camera_delay = 0;
    const char* save = nullptr;
    const char* save_sound = nullptr;
    bool takes_sound = true, takes_depth = false, no_hands = false, takes_wearer = false, beeps = false;
    Sound sound;
    int control_port = 0, video_port = 0;
    std::string key = ONLOOKER_STAND_IN_KEY;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        bool more = i + 1 < argc;
        if (a == "--seconds" && more) seconds = std::atof(argv[++i]);
        else if (a == "--save" && more) save = argv[++i];
        else if (a == "--camera-delay" && more) camera_delay = std::atof(argv[++i]) / 1000;
        else if (a == "--no-sound") takes_sound = false;
        else if (a == "--depth") takes_depth = true;   // asks the headset for its content's distances
        else if (a == "--no-hands") no_hands = true;   // asks for pictures without the hands the headset draws
        else if (a == "--wearer") takes_wearer = true; // asks the headset where its wearer is
        else if (a == "--save-sound" && more) save_sound = argv[++i];
        else if (a == "--beeps") beeps = true;
        else if (a == "--control" && more) control_port = std::atoi(argv[++i]);
        else if (a == "--video" && more) video_port = std::atoi(argv[++i]);
        else if (a == "--key" && more) key = argv[++i];
        else {
            std::fprintf(stderr,
                         "usage: %s [--seconds n] [--save stream.olv] [--camera-delay ms] [--no-sound] [--depth] [--no-hands] [--wearer] "
                         "[--save-sound sound.wav] [--beeps] [--control port] [--video port] [--key k]\n",
                         argv[0]);
            return 2;
        }
    }
    std::signal(SIGINT, on_signal);

    char message[256];
    onlooker_phone_link* link = nullptr;
    if (onlooker_phone_link_create(control_port, video_port, clock_now(), nullptr, &link, message, sizeof message) != ONLOOKER_OK) {
        std::fprintf(stderr, "cannot listen: %s\n", message);
        return 1;
    }
    if (onlooker_phone_link_set_key(link, key.c_str()) != ONLOOKER_OK) {
        std::fprintf(stderr, "not a key: %s\n", key.c_str());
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
    details.takes_sound = takes_sound;
    details.takes_depth = takes_depth;
    details.no_hands = no_hands;
    details.takes_wearer = takes_wearer;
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
    uint64_t with_distances = 0;
    // The wearer's places not yet matched to a picture, by timestamp in
    // microseconds, and what the pictures found.
    std::map<long long, float> places;
    uint64_t with_place = 0;
    std::vector<double> head_metres;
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

        onlooker_sound_header sh;
        const uint8_t* samples;
        while (onlooker_phone_link_next_sound(link, &sh, &samples) == ONLOOKER_OK)
            sound.take(sh, samples, clock_now(), save_sound);

        onlooker_video_header h;
        const uint8_t* payload;
        while (onlooker_phone_link_next_video(link, &h, &payload) == ONLOOKER_OK) {
            if (out) {
                uint8_t head[ONLOOKER_VIDEO_HEADER_SIZE];
                onlooker_video_header_write(&h, head);
                std::fwrite(head, 1, sizeof head, out);
                std::fwrite(payload, 1, h.payload_size, out);
            }
            // A picture's place is on the connection before the picture.
            onlooker_wearer wearer;
            while (onlooker_phone_link_next_wearer(link, &wearer) == ONLOOKER_OK) {
                places[std::llround(wearer.timestamp * 1e6)] = -wearer.head[2];
                if (places.size() > 256) places.erase(places.begin());
            }
            if (h.kind != ONLOOKER_VIDEO_SETTINGS) {
                // The same timestamp, to the microsecond it goes through the encoder in.
                auto place = places.lower_bound(std::llround(h.timestamp * 1e6) - 1);
                if (place != places.end() && place->first <= std::llround(h.timestamp * 1e6) + 1) {
                    with_place++;
                    head_metres.push_back(place->second);
                    places.erase(place);
                }
                frames++;
                total_frames++;
                keys += h.kind == ONLOOKER_VIDEO_KEY_FRAME;
                bytes += h.payload_size;
                double age = clock_now() - h.timestamp;
                ages.push_back(age);
                all_ages.push_back(age);
                pictures.push_back({h.timestamp, h.pose_time});
                with_distances += h.distances != 0;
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
    if (takes_wearer) {
        std::sort(head_metres.begin(), head_metres.end());
        std::printf("  wearer: asked for; %llu places, %llu of %llu frames had theirs; head %.2f to %.2f m along the "
                    "lens's look\n",
                    (unsigned long long)s.wearer_packets, (unsigned long long)with_place,
                    (unsigned long long)total_frames, head_metres.empty() ? 0.0 : head_metres.front(),
                    head_metres.empty() ? 0.0 : head_metres.back());
    }
    if (takes_depth) std::printf("  distances: asked for; %llu frames said they carry them\n", (unsigned long long)with_distances);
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
    sound.report(s, beeps, takes_sound);
    if (out) std::fclose(out);
    onlooker_phone_link_destroy(link);
    return 0;
}
