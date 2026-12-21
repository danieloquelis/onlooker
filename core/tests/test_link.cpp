// The link, both sides in one process, over loopback. Ports 48800 and up, so
// the stand-ins on the protocol's ports can run at the same time.
//
// Pass marks, written before the first run:
// - The phone gets the hello with reset first; the headset gets the info
//   with lever and intr, and stops saying hello.
// - The clock offset from pings is the true one within 2 ms on loopback.
// - Poses arrive with their values, in order.
// - Video packets arrive byte for byte and in order, a 1 MiB one included.
// - A bad header closes the connection and is counted.
// - A headset started before the phone connects once the phone is there,
//   and again after the phone's side restarts.
// - A frame left out takes every frame after it until the next key frame.

#include <arpa/inet.h>
#include <netinet/in.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "link/link.hpp"
#include "link/net.hpp"
#include "link/secure.hpp"
#include "onlooker/onlooker.h"
#include "test.hpp"
#include "tuning.hpp"

namespace {

using onlooker::link::steady_seconds;

// The two devices' clocks: unrelated, as on the real ones.
constexpr double kPhoneEpoch = 1000.0;
double headset_now() { return steady_seconds(); }
double phone_now() { return steady_seconds() + kPhoneEpoch; }

void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

template <typename F>
bool wait_for(F&& done, double seconds) {
    double end = steady_seconds() + seconds;
    while (steady_seconds() < end) {
        if (done()) return true;
        sleep_ms(5);
    }
    return done();
}

// The QR's `k` in every test (PROTOCOL.md, "Version 2").
const char* const kTestKey = "abc123def456ghi7";

onlooker_pair_info pair_to(int port) {
    onlooker_pair_info p{};
    std::strcpy(p.host, "127.0.0.1");
    p.port = port;
    std::strcpy(p.key, kTestKey);
    p.size_mm = 50;
    return p;
}

onlooker_phone_details details() {
    onlooker_phone_details d{};
    std::strcpy(d.model, "test");
    d.qr_mm = 50;
    d.lever_mm[0] = 47;
    d.lever_mm[1] = -21;
    d.lever_mm[2] = 8;
    d.has_intr = 1;
    float intr[6] = {1500, 1500, 960, 720, 1920, 1440};
    std::memcpy(d.intr, intr, sizeof intr);
    return d;
}

std::vector<uint8_t> packet(int kind, uint32_t size, double timestamp, uint8_t seed) {
    onlooker_video_header h{};
    h.kind = kind;
    h.codec = ONLOOKER_CODEC_HEVC;
    h.width = 1440;
    h.height = 1080;
    h.payload_size = size;
    h.timestamp = timestamp;
    std::vector<uint8_t> p(ONLOOKER_VIDEO_HEADER_SIZE + size);
    onlooker_video_header_write(&h, p.data());
    for (uint32_t i = 0; i < size; i++) p[ONLOOKER_VIDEO_HEADER_SIZE + i] = static_cast<uint8_t>(seed + i * 7);
    return p;
}

// Drains the headset's messages, counting them by type.
struct Inbox {
    int infos = 0, pongs = 0, poses = 0;
    std::vector<onlooker_message> pose_list;
    void drain(onlooker_headset_link* h) {
        onlooker_message m;
        double arrival;
        while (onlooker_headset_link_next_message(h, headset_now(), &m, &arrival) == ONLOOKER_OK) {
            if (m.type == ONLOOKER_MESSAGE_INFO) infos++;
            if (m.type == ONLOOKER_MESSAGE_PONG) pongs++;
            if (m.type == ONLOOKER_MESSAGE_POSE) {
                poses++;
                pose_list.push_back(m);
            }
        }
    }
};

const onlooker_phone_details* ptr(const onlooker_phone_details& d) {
    static onlooker_phone_details kept;
    kept = d;
    return &kept;
}

// A hello, sealed with the test key, from a socket of its own on 127.0.0.1:
// what a headset sends first. `sid`: which run of the headset it stands for.
void send_sealed(int control_port, const std::string& message, uint64_t sid = 77, uint64_t count = 0,
                 const char* key = kTestKey) {
    onlooker::link::Cipher cipher(nullptr);
    onlooker::link::Keys keys = onlooker::link::derive_keys(cipher, key);
    uint8_t sealed[512];
    size_t n = onlooker::link::seal_datagram(cipher, keys.headset_control, sid, count, message.data(), message.size(),
                                             sealed, sizeof sealed);
    sockaddr_in to;
    onlooker::link::ipv4_address("127.0.0.1", control_port, to);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    sendto(fd, sealed, n, 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
    close(fd);
}

void say_hello(int control_port) {
    send_sealed(control_port, R"({"t":"hello","v":1})");
    sleep_ms(50);
}

}  // namespace

TEST(link, hello_info_ping_pong_and_poses) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48800, 48801, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK && phone);
    onlooker_phone_link_set_key(phone, kTestKey);
    onlooker_phone_details d = details();
    d.has_intr = 0;   // as before the first camera frame
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);

    onlooker_pair_info pair = pair_to(48800);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48801, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK && headset);

    // The first hello asks for a clean map.
    onlooker_link_event e{};
    CHECK(wait_for([&] { return onlooker_phone_link_next_event(phone, phone_now(), &e) == ONLOOKER_OK; }, 2));
    CHECK(e.kind == ONLOOKER_LINK_HELLO && e.reset == 1);
    CHECK(std::strcmp(e.address, "127.0.0.1") == 0);

    // Without intr the headset keeps asking.
    Inbox inbox;
    onlooker_headset_link_state hs{};
    CHECK(wait_for([&] {
        inbox.drain(headset);
        onlooker_headset_link_get_state(headset, &hs);
        return hs.hellos >= 3;
    }, 2));
    CHECK(!hs.has_details && inbox.infos >= 2);
    // The hellos after the first do not ask for a clean map. (The video
    // connection's opening is among the events too.)
    int plain_hellos = 0, resets = 0;
    onlooker_link_event later{};
    while (onlooker_phone_link_next_event(phone, phone_now(), &later) == ONLOOKER_OK) {
        if (later.kind == ONLOOKER_LINK_HELLO) (later.reset ? resets : plain_hellos)++;
    }
    CHECK(plain_hellos >= 1 && resets == 0);   // the third may still be on its way

    // With it, the hellos stop.
    d.has_intr = 1;
    float intr[6] = {1500, 1500, 960, 720, 1920, 1440};
    std::memcpy(d.intr, intr, sizeof intr);
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    CHECK(wait_for([&] {
        inbox.drain(headset);
        onlooker_headset_link_get_state(headset, &hs);
        return hs.has_details != 0;
    }, 2));
    uint64_t hellos = hs.hellos;
    sleep_ms(700);
    inbox.drain(headset);
    onlooker_headset_link_get_state(headset, &hs);
    CHECK(hs.hellos == hellos);

    // Pings, five a second at first; the offset is the true one.
    CHECK(wait_for([&] {
        inbox.drain(headset);
        onlooker_headset_link_get_state(headset, &hs);
        return hs.pongs >= 5;
    }, 3));
    CHECK(hs.clock_known);
    CHECK_NEAR(hs.clock_offset, kPhoneEpoch, 0.002);
    CHECK(hs.round_trip >= 0 && hs.round_trip < 0.005);

    // Poses, in order, with their values as sent (five decimals).
    inbox.pose_list.clear();
    for (int i = 0; i < 20; i++) {
        float p[3] = {0.1f * i, 1.5f, -2.0f}, q[4] = {0, 0, 0, 1};
        CHECK(onlooker_phone_link_send_pose(phone, 5.0 + i / 60.0, p, q, 2, 3, i % 2) == ONLOOKER_OK);
    }
    CHECK(wait_for([&] {
        inbox.drain(headset);
        return inbox.pose_list.size() >= 20;
    }, 2));
    CHECK(inbox.pose_list.size() == 20);
    for (size_t i = 0; i < inbox.pose_list.size(); i++) {
        const onlooker_message& m = inbox.pose_list[i];
        CHECK_NEAR(m.pt, 5.0 + i / 60.0, 1e-5);
        CHECK_NEAR(m.position[0], 0.1 * i, 1e-5);
        CHECK(m.epoch == 3 && m.key == static_cast<int>(i % 2) && m.state == 2);
    }

    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(phone);
}

// The headset's pairing reaches the phone in its pings, at once when it
// changes (PROTOCOL.md, `ping`).
TEST(link, the_pairing_rides_on_the_pings) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48810, 48811, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK && phone);
    onlooker_phone_link_set_key(phone, kTestKey);
    onlooker_phone_details d = details();
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    onlooker_pair_info pair = pair_to(48810);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48811, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK && headset);

    onlooker_phone_link_state ps{};
    CHECK(wait_for([&] {
        onlooker_phone_link_get_state(phone, &ps);
        return ps.pings >= 2;
    }, 2));
    CHECK(!ps.pairing_known);   // not said yet: pings leave it out
    CHECK(ps.drawing == -1 && !ps.pairing_world[0]);

    CHECK(onlooker_headset_link_set_pairing(headset, ONLOOKER_PAIRING_LINING_UP, 0, nullptr) == ONLOOKER_OK);
    CHECK(wait_for([&] {
        onlooker_phone_link_get_state(phone, &ps);
        return ps.pairing_known != 0;
    }, 0.1));   // pings are 0.2 s apart: only one sent at once arrives this soon
    CHECK(ps.pairing == ONLOOKER_PAIRING_LINING_UP && ps.pairings == 0);
    // Said, and no world: it has no alignment. Not lined up with any.
    CHECK(!ps.pairing_world[0] && !onlooker_phone_lined_up(&ps, "00000000000000aa"));

    CHECK(onlooker_headset_link_set_pairing(headset, ONLOOKER_PAIRING_LOCKED, 1, "00000000000000aa") == ONLOOKER_OK);
    CHECK(wait_for([&] {
        onlooker_phone_link_get_state(phone, &ps);
        return ps.pairing == ONLOOKER_PAIRING_LOCKED;
    }, 0.1));
    CHECK(ps.pairings == 1);
    // The world the lock is for comes with it, in the same ping.
    CHECK(std::string(ps.pairing_world) == "00000000000000aa");
    CHECK(onlooker_phone_lined_up(&ps, "00000000000000aa") && !onlooker_phone_lined_up(&ps, "00000000000000bb"));

    // The world alone changing sends a ping at once too.
    CHECK(onlooker_headset_link_set_pairing(headset, ONLOOKER_PAIRING_LOCKED, 1, "00000000000000bb") == ONLOOKER_OK);
    CHECK(wait_for([&] {
        onlooker_phone_link_get_state(phone, &ps);
        return std::string(ps.pairing_world) == "00000000000000bb";
    }, 0.1));

    // Whether the app draws: said at once when it changes.
    CHECK(onlooker_headset_link_set_drawing(headset, 0) == ONLOOKER_OK);
    CHECK(wait_for([&] {
        onlooker_phone_link_get_state(phone, &ps);
        return ps.drawing == 0;
    }, 0.1));
    CHECK(onlooker_headset_link_set_drawing(headset, 1) == ONLOOKER_OK);
    CHECK(wait_for([&] {
        onlooker_phone_link_get_state(phone, &ps);
        return ps.drawing == 1;
    }, 0.1));

    CHECK(onlooker_headset_link_set_pairing(headset, 3, 1, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_set_pairing(headset, 0, -1, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_set_pairing(nullptr, 0, 0, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_set_pairing(headset, 2, 1, "00000000000000aa0") == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_set_drawing(nullptr, 1) == ONLOOKER_ERROR_ARGUMENT);

    // Another run of the headset's app has said nothing yet: the phone
    // does not go by what the last run said.
    onlooker_headset_link_destroy(headset);
    headset = nullptr;
    CHECK(onlooker_headset_link_create_resumed(&pair, 48811, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);
    CHECK(wait_for([&] {
        onlooker_phone_link_get_state(phone, &ps);
        return ps.headset_sessions == 2;
    }, 2));
    CHECK(!ps.pairing_known && ps.drawing == -1 && !ps.pairing_world[0]);
    CHECK(!onlooker_phone_lined_up(&ps, "00000000000000bb"));

    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(phone);
}

TEST(link, video_arrives_byte_for_byte) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48802, 48803, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    // The headset opens the video once the phone has answered a hello.
    onlooker_phone_link_set_details(phone, ptr(details()));
    onlooker_pair_info pair = pair_to(48802);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48803, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);

    onlooker_headset_link_state hs{};
    CHECK(wait_for([&] {
        onlooker_headset_link_get_state(headset, &hs);
        return hs.video_open != 0;
    }, 3));

    // Stream settings, a big key frame, then frames, as an encoder gives them.
    std::vector<std::vector<uint8_t>> sent;
    sent.push_back(packet(ONLOOKER_VIDEO_SETTINGS, 100, 0, 1));
    sent.push_back(packet(ONLOOKER_VIDEO_KEY_FRAME, 1u << 20, 10.0, 2));
    for (int i = 0; i < 12; i++) sent.push_back(packet(ONLOOKER_VIDEO_FRAME, 20000 + i, 10.0 + (i + 1) / 30.0, 3));
    for (const auto& p : sent) CHECK(onlooker_headset_link_send_video(headset, p.data(), p.size()) == ONLOOKER_OK);

    std::vector<std::vector<uint8_t>> got;
    CHECK(wait_for([&] {
        onlooker_video_header h;
        const uint8_t* payload;
        while (onlooker_phone_link_next_video(phone, &h, &payload) == ONLOOKER_OK) {
            std::vector<uint8_t> p(ONLOOKER_VIDEO_HEADER_SIZE + h.payload_size);
            onlooker_video_header_write(&h, p.data());
            std::memcpy(p.data() + ONLOOKER_VIDEO_HEADER_SIZE, payload, h.payload_size);
            got.push_back(std::move(p));
        }
        return got.size() >= sent.size();
    }, 3));
    CHECK(got == sent);

    onlooker_phone_link_state ps{};
    onlooker_phone_link_get_state(phone, &ps);
    CHECK(ps.video_open && ps.video_connections == 1 && ps.video_packets == sent.size());
    CHECK(ps.video_dropped == 0 && ps.bad_packets == 0);
    onlooker_headset_link_get_state(headset, &hs);
    CHECK(hs.video_sent == sent.size() && hs.video_dropped == 0);

    // Not a packet.
    std::vector<uint8_t> bad = sent[2];
    bad.pop_back();
    CHECK(onlooker_headset_link_send_video(headset, bad.data(), bad.size()) == ONLOOKER_ERROR_FORMAT);

    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(phone);
}

TEST(link, sound_goes_between_the_pictures_with_its_time) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48814, 48815, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    onlooker_phone_details d = details();
    d.takes_sound = 1;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    onlooker_pair_info pair = pair_to(48814);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48815, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);

    onlooker_headset_link_state hs{};
    Inbox inbox;
    CHECK(wait_for([&] {
        inbox.drain(headset);
        onlooker_headset_link_get_state(headset, &hs);
        return hs.video_open && hs.clock_known && hs.takes_sound;
    }, 3));

    // What the engine and the speakers take from a hand-over to the ear.
    const double heard_after = 0.095;
    CHECK(onlooker_headset_link_set_sound_delay(headset, -0.001) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_set_sound_delay(headset, 1.5) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_set_sound_delay(nullptr, heard_after) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_set_sound_delay(headset, heard_after) == ONLOOKER_OK);

    // An engine whose clock began at its own zero, handing over three
    // channels in blocks of 256 at 48,000 a second: 4 s of them at once. A
    // ramp, so every sample can be told from the next.
    const int rate = 48000, frames = 256, channels = 3;
    const double length = frames / static_cast<double>(rate);
    const double began = headset_now();   // when sample 0 is handed over
    const int blocks = static_cast<int>(4.0 / length);
    std::vector<float> block(frames * channels);
    int left_out = 0, sent = 0;
    int first_sent = -1;
    std::vector<std::vector<uint8_t>> pictures;
    for (int b = 0; b < blocks; b++) {
        for (int f = 0; f < frames; f++) {
            block[f * channels] = ((b * frames + f) % 1000) / 1000.0f;
            block[f * channels + 1] = -block[f * channels];
            block[f * channels + 2] = 0.9f;   // a third channel: not sent
        }
        // Handed over a little late, by turns, as a real engine does.
        double sample_time = b * length, now = began + sample_time + (b % 3) * 0.004;
        onlooker_status status =
            onlooker_headset_link_send_sound(headset, now, sample_time, rate, channels, block.data(), frames);
        CHECK(status == ONLOOKER_OK || status == ONLOOKER_NO_RESULT);
        if (status == ONLOOKER_OK) {
            if (first_sent < 0) first_sent = b;
            sent++;
            // The phone takes them as they come; here nobody does, so stop
            // before the queue is full.
            if (sent == 40) break;
        } else {
            left_out++;
        }
        if (sent == 20 && pictures.empty()) {
            pictures.push_back(packet(ONLOOKER_VIDEO_KEY_FRAME, 300000, 10.0, 2));
            CHECK(onlooker_headset_link_send_video(headset, pictures[0].data(), pictures[0].size()) == ONLOOKER_OK);
        }
    }
    // Nothing goes before the engine's clock is known: a whole window.
    CHECK(first_sent >= 0 && first_sent * length >= onlooker::tuning::kSoundClockWindow - 0.01);
    CHECK(left_out == first_sent && sent == 40);

    struct Got {
        onlooker_sound_header h;
        std::vector<uint8_t> samples;
    };
    std::vector<Got> got;
    int video = 0;
    CHECK(wait_for([&] {
        onlooker_sound_header h;
        onlooker_video_header v;
        const uint8_t* payload;
        while (onlooker_phone_link_next_sound(phone, &h, &payload) == ONLOOKER_OK)
            got.push_back({h, std::vector<uint8_t>(payload, payload + h.payload_size)});
        while (onlooker_phone_link_next_video(phone, &v, &payload) == ONLOOKER_OK) {
            CHECK(v.payload_size == 300000 && std::memcmp(payload, pictures[0].data() + ONLOOKER_VIDEO_HEADER_SIZE, 300000) == 0);
            video++;
        }
        return got.size() >= 40 && video == 1;
    }, 3));
    CHECK(got.size() == 40);

    // The headset counts a packet once it is written, a moment after the
    // phone has it.
    CHECK(wait_for([&] {
        onlooker_headset_link_get_state(headset, &hs);
        return hs.sound_sent == 40 && hs.video_sent == 1;
    }, 1));
    for (size_t i = 0; i < got.size(); i++) {
        const Got& g = got[i];
        int b = first_sent + static_cast<int>(i);
        CHECK(g.h.channels == 2 && g.h.rate == rate && g.h.payload_size == frames * 4u);
        // The stamp: the sample's time, plus the earliest hand-over (began)
        // and what passes until it is heard, in the phone's clock. No jitter
        // from the hand-overs.
        CHECK_NEAR(g.h.timestamp, b * length + began + heard_after + hs.clock_offset, 0.002);
        if (i > 0) CHECK_NEAR(g.h.timestamp - got[i - 1].h.timestamp, length, 1e-4);
        bool same = true;
        for (int f = 0; f < frames && same; f++) {
            float x = ((b * frames + f) % 1000) / 1000.0f;
            auto at = [&](int n) {
                return static_cast<int16_t>(static_cast<uint16_t>(g.samples[n * 2] | (g.samples[n * 2 + 1] << 8)));
            };
            same = std::abs(at(f * 2) - std::lround(x * 32767)) <= 1 && std::abs(at(f * 2 + 1) + std::lround(x * 32767)) <= 1;
        }
        CHECK(same);
    }

    onlooker_phone_link_state ps{};
    onlooker_phone_link_get_state(phone, &ps);
    CHECK(ps.sound_packets == 40 && ps.sound_dropped == 0 && ps.video_packets == 1 && ps.bad_packets == 0);
    CHECK(hs.sound_sent == 40 && hs.video_sent == 1 && hs.sound_dropped == static_cast<uint64_t>(left_out));

    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(phone);
}

// The processor time this process has used, in seconds.
static double processor_seconds() {
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
    auto seconds = [](const timeval& t) { return static_cast<double>(t.tv_sec) + static_cast<double>(t.tv_usec) / 1e6; };
    return seconds(u.ru_utime) + seconds(u.ru_stime);
}

// Puts something that is always "ready" and never a socket under `fd`, as a
// socket the system took away is: waiting on it returns at once and reading
// it fails.
static void kill_socket(int fd) {
    int nothing = open("/dev/null", O_RDONLY);
    CHECK(nothing >= 0 && dup2(nothing, fd) == fd);
    close(nothing);
}

// iOS takes the sockets of an app that was in the background. The link
// thread once waited on the dead ones without waiting, a whole processor
// core of it, and the phone reached "critical" heat. It must rest while
// they cannot be had, and make them again when they can.
TEST(link, a_phone_whose_sockets_die_rests_and_mends_them) {
    using onlooker::link::PhoneLink;
    const int control_port = 48844, video_port = 48845;
    std::string error;
    std::unique_ptr<PhoneLink> phone = PhoneLink::open(control_port, video_port, onlooker::link::Cipher(nullptr), phone_now(), error);
    if (phone) phone->set_key(kTestKey);
    CHECK(phone != nullptr);
    onlooker::link::PhoneDetails d;
    d.model = "iPhone16,1";
    d.qr_mm = 50;
    d.has_intr = true;   // the video waits for the details
    phone->set_details(d);
    onlooker_pair_info pair = pair_to(control_port);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, video_port, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);
    onlooker_headset_link_state hs{};
    Inbox inbox;
    auto headset_state = [&] {
        inbox.drain(headset);
        onlooker_headset_link_get_state(headset, &hs);
    };
    CHECK(wait_for([&] {
        headset_state();
        return hs.video_open && hs.clock_known;
    }, 3));

    uint64_t pings = 0;
#ifdef __linux__
    // Linux and Android: a socket lives on while the link's thread waits on
    // it, and so does its hold on the port. Nothing else can take the ports
    // before the link has them again, so the resting cannot be set up here.
    // The mending is checked.
    kill_socket(phone->control_fd_for_tests());
    kill_socket(phone->listener_fd_for_tests());
    pings = phone->state().pings;
#else
    // Both die, and the ports cannot be had again: something else holds them.
    kill_socket(phone->control_fd_for_tests());
    kill_socket(phone->listener_fd_for_tests());
    onlooker::link::Fd held_control = onlooker::link::udp_bound(control_port, error);
    onlooker::link::Fd held_video = onlooker::link::tcp_listener(video_port, error);
    CHECK(held_control && held_video);

    // The mark: under a tenth of a core over a second, for the whole process
    // (this thread asleep, the headset's link pinging). The loop took a
    // whole one.
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    double before = processor_seconds();
    std::this_thread::sleep_for(std::chrono::seconds(1));
    double used = processor_seconds() - before;
    CHECK(used < 0.1);
    CHECK(phone->state().sockets_reopened == 0);
    pings = phone->state().pings;

    // The ports come free: the link takes them again by itself and answers.
    held_control.reset();
    held_video.reset();
#endif
    CHECK(wait_for([&] {
        phone->set_details(d);
        return phone->state().sockets_reopened == 2 && phone->state().pings > pings + 2;
    }, 3));
    uint64_t pongs = (headset_state(), hs.pongs);
    CHECK(wait_for([&] {
        headset_state();
        return hs.pongs > pongs + 2;
    }, 3));

    // A new connection is taken on the new listener.
    auto connects = [&] {
        uint64_t connections = phone->state().video_connections;
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        to.sin_port = htons(static_cast<uint16_t>(video_port));
        bool taken = connect(fd, reinterpret_cast<sockaddr*>(&to), sizeof to) == 0 &&
                     wait_for([&] { return phone->state().video_connections > connections; }, 3);
        close(fd);
        return taken;
    };
    CHECK(connects());

    // Asked to, it makes both again though neither says it is dead (a
    // listener iOS took says nothing), and the link goes on.
    phone->reopen_sockets();
    CHECK(wait_for([&] { return phone->state().sockets_reopened == 4; }, 3));
    pings = phone->state().pings;
    CHECK(wait_for([&] { return phone->state().pings > pings + 2; }, 3));
    CHECK(connects());

    onlooker_headset_link_destroy(headset);
}

TEST(link, a_phone_that_does_not_ask_gets_no_sound) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48816, 48817, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    onlooker_phone_details d = details();
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    onlooker_pair_info pair = pair_to(48816);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48817, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);

    onlooker_headset_link_state hs{};
    Inbox inbox;
    CHECK(wait_for([&] {
        inbox.drain(headset);
        onlooker_headset_link_get_state(headset, &hs);
        return hs.video_open && hs.clock_known && hs.has_details;
    }, 3));
    CHECK(!hs.takes_sound);

    std::vector<float> block(512 * 2, 0.25f);
    double began = headset_now();
    for (int b = 0; b < 200; b++)
        CHECK(onlooker_headset_link_send_sound(headset, began + b * 512 / 24000.0, b * 512 / 24000.0, 24000, 2,
                                               block.data(), 512) == ONLOOKER_NO_RESULT);
    // A picture still goes through: nothing was put in its way.
    std::vector<uint8_t> p = packet(ONLOOKER_VIDEO_KEY_FRAME, 1000, 10.0, 2);
    CHECK(onlooker_headset_link_send_video(headset, p.data(), p.size()) == ONLOOKER_OK);
    onlooker_video_header v;
    const uint8_t* payload;
    CHECK(wait_for([&] { return onlooker_phone_link_next_video(phone, &v, &payload) == ONLOOKER_OK; }, 3));
    onlooker_phone_link_state ps{};
    onlooker_phone_link_get_state(phone, &ps);
    onlooker_headset_link_get_state(headset, &hs);
    CHECK(ps.sound_packets == 0 && ps.bad_packets == 0 && hs.sound_sent == 0 && hs.sound_dropped == 0);

    CHECK(onlooker_headset_link_send_sound(headset, 1, 1, 0, 2, block.data(), 512) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_send_sound(headset, 1, 1, 24000, 0, block.data(), 512) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_send_sound(headset, 1, 1, 24000, 2, nullptr, 512) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_send_sound(headset, 1, 1, 24000, 2, block.data(), 0) == ONLOOKER_ERROR_ARGUMENT);
    onlooker_sound_header sh;
    CHECK(onlooker_phone_link_next_sound(phone, &sh, &payload) == ONLOOKER_NO_RESULT);
    CHECK(onlooker_phone_link_next_sound(nullptr, &sh, &payload) == ONLOOKER_ERROR_ARGUMENT);

    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(phone);
}

TEST(link, a_phone_that_changes_its_mind_says_so) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48818, 48819, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    onlooker_phone_details d = details();
    d.takes_sound = 1;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    onlooker_pair_info pair = pair_to(48818);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48819, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);

    onlooker_headset_link_state hs{};
    Inbox inbox;
    auto state = [&] {
        inbox.drain(headset);
        onlooker_headset_link_get_state(headset, &hs);
    };
    CHECK(wait_for([&] { state(); return hs.has_details && hs.takes_sound; }, 3));
    // The headset has what it asked for and says hello no more
    // (PROTOCOL.md): only the phone can bring the news.
    uint64_t infos = hs.infos;

    // The same details again are no news.
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    d.takes_sound = 0;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    CHECK(wait_for([&] { state(); return !hs.takes_sound; }, 3));
    // At once, and after each of the next pings (tuning.hpp): no more.
    CHECK(wait_for([&] { state(); return hs.infos == infos + 1 + onlooker::tuning::kInfoRepeats; }, 5));
    uint64_t pongs = hs.pongs;
    CHECK(wait_for([&] { state(); return hs.pongs >= pongs + 2; }, 5));
    CHECK(hs.infos == infos + 1 + onlooker::tuning::kInfoRepeats && !hs.takes_sound);

    d.takes_sound = 1;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    CHECK(wait_for([&] { state(); return hs.takes_sound; }, 3));

    // The same for frames that carry distances (PROTOCOL.md, `dep`).
    CHECK(!hs.takes_depth);
    d.takes_depth = 1;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    CHECK(wait_for([&] { state(); return hs.takes_depth && hs.takes_sound; }, 3));
    d.takes_depth = 0;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    CHECK(wait_for([&] { state(); return !hs.takes_depth; }, 3));

    // And for pictures without the hands the headset draws (PROTOCOL.md, `noh`).
    CHECK(!hs.no_hands);
    d.no_hands = 1;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    CHECK(wait_for([&] { state(); return hs.no_hands && hs.takes_sound; }, 3));
    d.no_hands = 0;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    CHECK(wait_for([&] { state(); return !hs.no_hands; }, 3));

    // And for wearer packets (PROTOCOL.md, `wr`).
    CHECK(!hs.takes_wearer);
    d.takes_wearer = 1;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    CHECK(wait_for([&] { state(); return hs.takes_wearer && hs.takes_sound; }, 3));
    d.takes_wearer = 0;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    CHECK(wait_for([&] { state(); return !hs.takes_wearer; }, 3));

    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(phone);
}

TEST(link, the_wearers_place_is_there_before_its_picture) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48850, 48851, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    onlooker_phone_details d = details();
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    onlooker_pair_info pair = pair_to(48850);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48851, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);

    onlooker_headset_link_state hs{};
    Inbox inbox;
    auto state = [&] {
        inbox.drain(headset);
        onlooker_headset_link_get_state(headset, &hs);
    };
    CHECK(wait_for([&] { state(); return hs.video_open && hs.has_details; }, 3));

    // A phone that does not ask gets none, and none counts as left out.
    onlooker_wearer w{};
    w.timestamp = 10.0;
    w.head[0] = 0.1f;
    w.head[1] = 0.8f;
    w.head[2] = -1.5f;
    CHECK(!hs.takes_wearer);
    CHECK(onlooker_headset_link_send_wearer(headset, &w) == ONLOOKER_NO_RESULT);
    onlooker_wearer got{};
    CHECK(onlooker_phone_link_next_wearer(phone, &got) == ONLOOKER_NO_RESULT);

    d.takes_wearer = 1;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    CHECK(wait_for([&] { state(); return hs.takes_wearer; }, 3));

    // Ten pictures, each with its place sent first, as the wrapper does.
    for (int i = 0; i < 10; i++) {
        w.timestamp = 10.0 + i / 30.0;
        w.head[2] = -1.5f - 0.01f * static_cast<float>(i);
        CHECK(onlooker_headset_link_send_wearer(headset, &w) == ONLOOKER_OK);
        std::vector<uint8_t> p = packet(i == 0 ? ONLOOKER_VIDEO_KEY_FRAME : ONLOOKER_VIDEO_FRAME, 1000, w.timestamp, 2);
        CHECK(onlooker_headset_link_send_video(headset, p.data(), p.size()) == ONLOOKER_OK);
    }
    // Whenever a picture can be taken, its place can be taken too.
    for (int i = 0; i < 10; i++) {
        onlooker_video_header v;
        const uint8_t* payload;
        CHECK(wait_for([&] { return onlooker_phone_link_next_video(phone, &v, &payload) == ONLOOKER_OK; }, 3));
        CHECK(onlooker_phone_link_next_wearer(phone, &got) == ONLOOKER_OK);
        CHECK(got.timestamp == v.timestamp && got.timestamp == 10.0 + i / 30.0);
        CHECK(got.head[0] == 0.1f && got.head[1] == 0.8f && got.head[2] == -1.5f - 0.01f * static_cast<float>(i));
    }
    CHECK(onlooker_phone_link_next_wearer(phone, &got) == ONLOOKER_NO_RESULT);
    onlooker_phone_link_state ps{};
    onlooker_phone_link_get_state(phone, &ps);
    CHECK(wait_for([&] { state(); return hs.wearer_sent == 10; }, 3));
    CHECK(ps.wearer_packets == 10 && ps.wearer_dropped == 0 && ps.video_packets == 10 && ps.bad_packets == 0);
    CHECK(hs.wearer_dropped == 0 && hs.video_sent == 10);

    w.head[0] = std::nanf("");
    CHECK(onlooker_headset_link_send_wearer(headset, &w) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_send_wearer(headset, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_phone_link_next_wearer(nullptr, &got) == ONLOOKER_ERROR_ARGUMENT);

    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(phone);
}

TEST(link, a_bad_header_closes_the_connection) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48804, 48805, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);

    onlooker_phone_link_set_details(phone, ptr(details()));
    // The phone takes video only from an address that said hello.
    say_hello(48804);

    sockaddr_in to;
    CHECK(onlooker::link::ipv4_address("127.0.0.1", 48805, to));
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(connect(fd, reinterpret_cast<sockaddr*>(&to), sizeof to) == 0);
    // A good record, then one whose sealed header says something else.
    onlooker::link::Cipher cipher(nullptr);
    onlooker::link::Keys keys = onlooker::link::derive_keys(cipher, kTestKey);
    onlooker::link::StreamSealer sealer;
    std::vector<uint8_t> start, good, wrong;
    sealer.start(cipher, keys, start);
    std::vector<uint8_t> plain = packet(ONLOOKER_VIDEO_KEY_FRAME, 50, 1.0, 9);
    sealer.seal(plain.data(), plain.size(), good);
    plain[0] = 'X';
    sealer.seal(plain.data(), plain.size(), wrong);
    CHECK(write(fd, start.data(), start.size()) == static_cast<ssize_t>(start.size()));
    CHECK(write(fd, good.data(), good.size()) == static_cast<ssize_t>(good.size()));
    CHECK(write(fd, wrong.data(), wrong.size()) == static_cast<ssize_t>(wrong.size()));

    std::vector<int> kinds;
    CHECK(wait_for([&] {
        onlooker_link_event e;
        while (onlooker_phone_link_next_event(phone, phone_now(), &e) == ONLOOKER_OK)
            if (e.kind != ONLOOKER_LINK_HELLO) kinds.push_back(e.kind);
        return kinds.size() >= 2;
    }, 2));
    CHECK(kinds.size() == 2 && kinds[0] == ONLOOKER_LINK_VIDEO_OPENED && kinds[1] == ONLOOKER_LINK_VIDEO_CLOSED);

    onlooker_phone_link_state ps{};
    onlooker_phone_link_get_state(phone, &ps);
    CHECK(ps.bad_packets == 1 && ps.video_packets == 1 && !ps.video_open);
    // The connection really is closed: the next read gives the end.
    char c;
    CHECK(wait_for([&] { return read(fd, &c, 1) == 0; }, 1));
    close(fd);
    onlooker_phone_link_destroy(phone);
}

TEST(link, the_headset_finds_a_phone_that_starts_later_and_restarts) {
    onlooker_pair_info pair = pair_to(48806);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48807, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);
    sleep_ms(300);
    float p[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1};
    std::vector<uint8_t> key = packet(ONLOOKER_VIDEO_KEY_FRAME, 10, 1.0, 1);
    CHECK(onlooker_headset_link_send_video(headset, key.data(), key.size()) == ONLOOKER_NO_RESULT);   // nobody there

    onlooker_phone_details d = details();
    for (int round = 1; round <= 2; round++) {
        onlooker_phone_link* phone = nullptr;
        CHECK(onlooker_phone_link_create(48806, 48807, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
        onlooker_phone_link_set_key(phone, kTestKey);
        CHECK(onlooker_phone_link_send_pose(phone, 1.0, p, q, 2, 1, 1) == ONLOOKER_NO_RESULT);   // nobody said hello
        onlooker_phone_link_set_details(phone, &d);
        Inbox inbox;
        onlooker_headset_link_state hs{};
        // Retries come every second, after a two second timeout at worst.
        CHECK(wait_for([&] {
            inbox.drain(headset);
            onlooker_headset_link_get_state(headset, &hs);
            return hs.video_open && hs.pongs > 0;
        }, 4));
        CHECK(hs.video_connections == static_cast<uint64_t>(round));
        if (round == 1) CHECK(hs.has_details);
        CHECK(onlooker_headset_link_send_video(headset, key.data(), key.size()) == ONLOOKER_OK);
        onlooker_video_header h;
        const uint8_t* payload;
        CHECK(wait_for([&] { return onlooker_phone_link_next_video(phone, &h, &payload) == ONLOOKER_OK; }, 2));
        CHECK(h.kind == ONLOOKER_VIDEO_KEY_FRAME && h.payload_size == 10);

        onlooker_phone_link_destroy(phone);
        CHECK(wait_for([&] {
            onlooker_headset_link_get_state(headset, &hs);
            return !hs.video_open;
        }, 2));
    }
    onlooker_headset_link_destroy(headset);
}

TEST(link, a_frame_left_out_takes_the_frames_after_it) {
    using onlooker::link::PacketQueue;
    PacketQueue q(3);
    uint8_t b[1] = {0};
    // Nothing is queued before a key frame or settings.
    CHECK(!q.push(ONLOOKER_VIDEO_FRAME, b, 1));
    CHECK(q.push(ONLOOKER_VIDEO_SETTINGS, b, 1));
    CHECK(q.push(ONLOOKER_VIDEO_KEY_FRAME, b, 1));
    CHECK(q.push(ONLOOKER_VIDEO_FRAME, b, 1));
    CHECK(!q.push(ONLOOKER_VIDEO_FRAME, b, 1));   // full
    std::vector<uint8_t> out;
    CHECK(q.pop(out) && q.pop(out));
    CHECK(!q.push(ONLOOKER_VIDEO_FRAME, b, 1));   // room again, but the one before was left out
    CHECK(q.push(ONLOOKER_VIDEO_KEY_FRAME, b, 1));
    CHECK(q.push(ONLOOKER_VIDEO_FRAME, b, 1));
    CHECK(q.dropped == 3);
    q.restart();
    CHECK(q.empty() && !q.push(ONLOOKER_VIDEO_FRAME, b, 1));
}

TEST(link, arguments) {
    onlooker_phone_link* phone = nullptr;
    onlooker_headset_link* headset = nullptr;
    char message[128];
    CHECK(onlooker_phone_link_create(0, 0, 0, nullptr, nullptr, nullptr, 0) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_phone_link_create(70000, 0, 0, nullptr, &phone, nullptr, 0) == ONLOOKER_ERROR_ARGUMENT && !phone);
    CHECK(onlooker_headset_link_create(nullptr, 0, 0, nullptr, &headset, nullptr, 0) == ONLOOKER_ERROR_ARGUMENT);
    onlooker_pair_info pair = pair_to(48808);
    pair.key[0] = 0;   // the link needs a key
    CHECK(onlooker_headset_link_create(&pair, 0, 0, nullptr, &headset, message, sizeof message) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(!headset && std::strstr(message, "key"));
    pair = pair_to(48808);
    std::strcpy(pair.host, "phone.local");   // IPv4 only
    CHECK(onlooker_headset_link_create(&pair, 0, 0, nullptr, &headset, message, sizeof message) == ONLOOKER_ERROR_NETWORK);
    CHECK(!headset && std::strstr(message, "phone.local"));

    // A port already taken.
    CHECK(onlooker_phone_link_create(48808, 48809, 0, nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    onlooker_phone_link* second = nullptr;
    CHECK(onlooker_phone_link_create(48808, 48810, 0, nullptr, &second, message, sizeof message) == ONLOOKER_ERROR_NETWORK);
    CHECK(!second && std::strstr(message, "48808"));

    onlooker_phone_details d = details();
    d.qr_mm = 0;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_ERROR_ARGUMENT);
    float p[3] = {NAN, 0, 0}, q[4] = {0, 0, 0, 1};
    CHECK(onlooker_phone_link_send_pose(phone, 1, p, q, 2, 1, 1) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_phone_link_set_key(phone, "") == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_phone_link_set_key(phone, nullptr) == ONLOOKER_ERROR_ARGUMENT);
    onlooker_phone_link_destroy(phone);
    onlooker_phone_link_destroy(nullptr);     // allowed
    onlooker_headset_link_destroy(nullptr);   // allowed
}

// ---- the encryption (PROTOCOL.md, "Version 2")

namespace {

std::vector<uint8_t> hex(const char* text) {
    std::vector<uint8_t> out;
    auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    for (size_t i = 0; text[i] && text[i + 1]; i += 2)
        out.push_back(static_cast<uint8_t>(digit(text[i]) * 16 + digit(text[i + 1])));
    return out;
}

onlooker::link::Key key_of(const char* text) {
    onlooker::link::Key key{};
    std::vector<uint8_t> bytes = hex(text);
    std::memcpy(key.data(), bytes.data(), key.size());
    return key;
}

// A cipher handed in from outside: the core's own, counting its calls, and
// failing where a test asks it to.
struct CountingCipher {
    std::atomic<int> seals{0}, opens{0}, derives{0};
    bool derive_fails = false;
};
int counting_seal(void* context, const uint8_t* key, const uint8_t* nonce, const uint8_t* aad, size_t aad_size,
                  const uint8_t* plain, size_t size, uint8_t* sealed, uint8_t* tag) {
    static_cast<CountingCipher*>(context)->seals++;
    return onlooker_cipher_builtin()->seal(nullptr, key, nonce, aad, aad_size, plain, size, sealed, tag);
}
int counting_open(void* context, const uint8_t* key, const uint8_t* nonce, const uint8_t* aad, size_t aad_size,
                  const uint8_t* sealed, size_t size, const uint8_t* tag, uint8_t* plain) {
    static_cast<CountingCipher*>(context)->opens++;
    return onlooker_cipher_builtin()->open(nullptr, key, nonce, aad, aad_size, sealed, size, tag, plain);
}
int counting_derive(void* context, const uint8_t* key, size_t key_size, const uint8_t* salt, size_t salt_size,
                    const uint8_t* info, size_t info_size, uint8_t* out, size_t out_size) {
    auto* counting = static_cast<CountingCipher*>(context);
    counting->derives++;
    if (counting->derive_fails) return 1;
    return onlooker_cipher_builtin()->derive(nullptr, key, key_size, salt, salt_size, info, info_size, out, out_size);
}
onlooker_cipher handed_in(CountingCipher& counting) {
    return onlooker_cipher{&counting, counting_seal, counting_open, counting_derive};
}

}  // namespace

// The core's own cipher against the standards' own examples: RFC 8439,
// 2.8.2, and RFC 5869's first case worked with SHA-512.
TEST(link, the_cipher_is_the_standards) {
    const onlooker_cipher* cipher = onlooker_cipher_builtin();
    CHECK(cipher && cipher->seal && cipher->open && cipher->derive);
    std::vector<uint8_t> key = hex("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f");
    std::vector<uint8_t> nonce = hex("070000004041424344454647"), aad = hex("50515253c0c1c2c3c4c5c6c7");
    const char text[] = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, "
                        "sunscreen would be it.";
    size_t size = sizeof text - 1;
    std::vector<uint8_t> wanted = hex(
        "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b"
        "1a71de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc"
        "3ff4def08e4b7a9de576d26586cec64b6116");
    std::vector<uint8_t> wanted_tag = hex("1ae10b594f09e26a7e902ecbd0600691");
    std::vector<uint8_t> sealed(size), tag(16), plain(size);
    CHECK(cipher->seal(nullptr, key.data(), nonce.data(), aad.data(), aad.size(),
                       reinterpret_cast<const uint8_t*>(text), size, sealed.data(), tag.data()) == 0);
    CHECK(sealed == wanted && tag == wanted_tag);
    CHECK(cipher->open(nullptr, key.data(), nonce.data(), aad.data(), aad.size(), sealed.data(), size, tag.data(),
                       plain.data()) == 0);
    CHECK(std::memcmp(plain.data(), text, size) == 0);
    aad[0] ^= 1;   // what is only signed counts too
    CHECK(cipher->open(nullptr, key.data(), nonce.data(), aad.data(), aad.size(), sealed.data(), size, tag.data(),
                       plain.data()) != 0);

    std::vector<uint8_t> ikm(22, 0x0b), salt = hex("000102030405060708090a0b0c"), info = hex("f0f1f2f3f4f5f6f7f8f9");
    std::vector<uint8_t> out(42);
    CHECK(cipher->derive(nullptr, ikm.data(), ikm.size(), salt.data(), salt.size(), info.data(), info.size(),
                         out.data(), out.size()) == 0);
    CHECK(out == hex("832390086cda71fb47625bb5ceb168e4c8e26a1a16ed34d9fc7fe92c1481579338da362cb8d9f925d7cb"));
}

// The keys PROTOCOL.md says come from a `k`, worked out apart from the core.
TEST(link, the_keys_are_the_protocols) {
    using namespace onlooker::link;
    Cipher cipher(nullptr);
    Keys keys = derive_keys(cipher, ONLOOKER_STAND_IN_KEY);
    CHECK(keys.valid);
    CHECK(keys.headset_control == key_of("1faf1e6c7370be9160fb15e2b72cf106a6ffd60691e46c9d0630b5264904b8ae"));
    CHECK(keys.phone_control == key_of("dfd98e90fd144d05122cac8753a183e4ec8ebceb99c50edf2f0e8a9d5b409900"));
    // A video connection's key, for the 16 bytes 00 to 0f after its marker.
    Key video{};
    std::string info = "video";
    for (int i = 0; i < 16; i++) info.push_back(static_cast<char>(i));
    CHECK(cipher.derive(ONLOOKER_STAND_IN_KEY, info, video));
    CHECK(video == key_of("68652cfc7b5acfe5317f048dd9b8ad939db03456b122deb10a0ad0c7582b6ad8"));
}

TEST(link, sealed_datagrams_open_only_with_their_key) {
    using namespace onlooker::link;
    Cipher cipher(nullptr);
    Keys a = derive_keys(cipher, "abc123def456ghi7"), b = derive_keys(cipher, "zzz123def456ghi7");
    CHECK(a.valid && b.valid && !derive_keys(cipher, "").valid);
    // Each direction has a key of its own.
    CHECK(a.headset_control != a.phone_control);
    const char text[] = R"({"t":"hello","v":2})";
    uint8_t sealed[256];
    size_t n = seal_datagram(cipher, a.headset_control, 5, 9, text, sizeof text - 1, sealed, sizeof sealed);
    CHECK(n == kDatagramOverhead + sizeof text - 1 && std::memcmp(sealed, "OLC2", 4) == 0);
    uint64_t sid = 0, count = 0;
    std::string out;
    CHECK(open_datagram(cipher, a.headset_control, sealed, n, sid, count, out) && sid == 5 && count == 9 && out == text);
    CHECK(!open_datagram(cipher, b.headset_control, sealed, n, sid, count, out));   // another key
    CHECK(!open_datagram(cipher, a.phone_control, sealed, n, sid, count, out));     // the other direction
    sealed[40] ^= 1;
    CHECK(!open_datagram(cipher, a.headset_control, sealed, n, sid, count, out));   // changed on the way
    CHECK(seal_datagram(cipher, a.headset_control, 5, 9, text, sizeof text - 1, sealed, 20) == 0);   // no room
    // The same message twice is two different datagrams: the nonce is new each time.
    uint8_t again[256];
    seal_datagram(cipher, a.headset_control, 5, 9, text, sizeof text - 1, sealed, sizeof sealed);
    seal_datagram(cipher, a.headset_control, 5, 9, text, sizeof text - 1, again, sizeof again);
    CHECK(std::memcmp(sealed, again, n) != 0);
    CHECK(sid_text(0x00ab) == "00000000000000ab");
}

TEST(link, a_datagram_seen_before_is_dropped) {
    using onlooker::link::Replay;
    Replay r;
    CHECK(r.check(1, 0) == Replay::Verdict::NewSid);
    CHECK(r.check(1, 1) == Replay::Verdict::Same);
    CHECK(r.check(1, 1) == Replay::Verdict::Drop);    // again
    CHECK(r.check(1, 5) == Replay::Verdict::Same);    // a gap: lost on the way
    CHECK(r.check(1, 3) == Replay::Verdict::Same);    // late, not seen
    CHECK(r.check(1, 3) == Replay::Verdict::Drop);
    CHECK(r.check(1, 100) == Replay::Verdict::Same);
    CHECK(r.check(1, 30) == Replay::Verdict::Drop);   // more than 64 behind
    CHECK(r.check(2, 0) == Replay::Verdict::NewSid);  // the sender's app started again
    CHECK(r.check(1, 101) == Replay::Verdict::Drop);  // its old run does not come back
    CHECK(r.check(2, 1) == Replay::Verdict::Same);
}

TEST(link, a_sealed_stream_opens_in_order_only) {
    using namespace onlooker::link;
    Cipher cipher(nullptr);
    Keys keys = derive_keys(cipher, kTestKey);
    StreamSealer sealer;
    StreamOpener opener;
    std::vector<uint8_t> start, first, second, out;
    CHECK(sealer.start(cipher, keys, start));
    CHECK(start.size() == kStreamStartSize && std::memcmp(start.data(), "OLS2", 4) == 0);
    std::vector<uint8_t> a = packet(ONLOOKER_VIDEO_KEY_FRAME, 100, 1.0, 1), b = packet(ONLOOKER_VIDEO_FRAME, 50, 1.1, 2);
    CHECK(sealer.seal(a.data(), a.size(), first) && sealer.seal(b.data(), b.size(), second));
    CHECK(first.size() == kRecordLengthSize + a.size() + kTagSize);
    auto body = [](const std::vector<uint8_t>& record) { return record.data() + kRecordLengthSize; };
    auto length = [](const std::vector<uint8_t>& record) { return record.size() - kRecordLengthSize; };
    CHECK(opener.start(cipher, keys, start.data()));
    // Out of order does not open: the record's number is its nonce.
    CHECK(!opener.open(body(second), length(second), out));
    StreamOpener fresh;
    CHECK(fresh.start(cipher, keys, start.data()));
    CHECK(fresh.open(body(first), length(first), out) && out == a);
    CHECK(fresh.open(body(second), length(second), out) && out == b);
    StreamOpener wrong;
    CHECK(wrong.start(cipher, derive_keys(cipher, "zzz"), start.data()));
    CHECK(!wrong.open(body(first), length(first), out));
    // A record cut short does not open either: its length is signed with it.
    StreamOpener cut;
    CHECK(cut.start(cipher, keys, start.data()));
    CHECK(!cut.open(body(first), length(first) - 1, out));
    CHECK(!opener.start(cipher, keys, reinterpret_cast<const uint8_t*>("OLS1................")));
}

// Two connections under one `k` share no key: what was recorded on one
// opens on no other.
TEST(link, each_video_connection_has_its_own_key) {
    using namespace onlooker::link;
    Cipher cipher(nullptr);
    Keys keys = derive_keys(cipher, kTestKey);
    StreamSealer one, two;
    std::vector<uint8_t> start_one, start_two, record_one, record_two, out;
    CHECK(one.start(cipher, keys, start_one) && two.start(cipher, keys, start_two));
    CHECK(start_one != start_two);
    std::vector<uint8_t> a = packet(ONLOOKER_VIDEO_KEY_FRAME, 100, 1.0, 1);
    CHECK(one.seal(a.data(), a.size(), record_one) && two.seal(a.data(), a.size(), record_two));
    CHECK(record_one != record_two);   // the same packet, the same number
    StreamOpener opener;
    CHECK(opener.start(cipher, keys, start_two.data()));
    CHECK(!opener.open(record_one.data() + kRecordLengthSize, record_one.size() - kRecordLengthSize, out));
}

// A link made with a cipher from outside uses it, and talks to one on the
// core's own.
TEST(link, a_cipher_handed_in_is_the_one_used) {
    CountingCipher counting;
    onlooker_cipher cipher = handed_in(counting);
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48834, 48835, phone_now(), &cipher, &phone, nullptr, 0) == ONLOOKER_OK);
    CHECK(onlooker_phone_link_set_key(phone, kTestKey) == ONLOOKER_OK);
    CHECK(counting.derives == 2);   // the two control keys
    onlooker_phone_link_set_details(phone, ptr(details()));
    onlooker_pair_info pair = pair_to(48834);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48835, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);
    onlooker_headset_link_state hs{};
    CHECK(wait_for([&] { onlooker_headset_link_get_state(headset, &hs); return hs.has_details && hs.video_open; }, 3));
    std::vector<uint8_t> sent = packet(ONLOOKER_VIDEO_KEY_FRAME, 5000, 1.0, 3);
    CHECK(onlooker_headset_link_send_video(headset, sent.data(), sent.size()) == ONLOOKER_OK);
    onlooker_video_header got{};
    const uint8_t* payload = nullptr;
    CHECK(wait_for([&] { return onlooker_phone_link_next_video(phone, &got, &payload) == ONLOOKER_OK; }, 3));
    CHECK(got.payload_size == sent.size() - ONLOOKER_VIDEO_HEADER_SIZE);
    onlooker_phone_link_state ps{};
    onlooker_phone_link_get_state(phone, &ps);
    CHECK(ps.unopened == 0 && hs.unopened == 0);
    CHECK(counting.derives == 3);   // and the video connection's
    CHECK(counting.seals > 0 && counting.opens > 1);
    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(phone);
}

TEST(link, a_cipher_that_cannot_work_is_refused) {
    onlooker_phone_link* phone = nullptr;
    onlooker_headset_link* headset = nullptr;
    char message[128];
    onlooker_pair_info pair = pair_to(48836);
    // One of its functions is missing.
    onlooker_cipher half = *onlooker_cipher_builtin();
    half.derive = nullptr;
    CHECK(onlooker_phone_link_create(48836, 48837, phone_now(), &half, &phone, message, sizeof message) ==
          ONLOOKER_ERROR_UNSUPPORTED);
    CHECK(!phone && std::strstr(message, "cipher"));
    CHECK(onlooker_headset_link_create(&pair, 48837, headset_now(), &half, &headset, nullptr, 0) ==
          ONLOOKER_ERROR_UNSUPPORTED);
    CHECK(!headset);
    // It makes no keys.
    CountingCipher counting;
    counting.derive_fails = true;
    onlooker_cipher broken = handed_in(counting);
    CHECK(onlooker_headset_link_create(&pair, 48837, headset_now(), &broken, &headset, message, sizeof message) ==
          ONLOOKER_ERROR_INTERNAL);
    CHECK(!headset && std::strstr(message, "keys"));
    CHECK(onlooker_phone_link_create(48836, 48837, phone_now(), &broken, &phone, nullptr, 0) == ONLOOKER_OK);
    CHECK(onlooker_phone_link_set_key(phone, kTestKey) == ONLOOKER_ERROR_INTERNAL);
    onlooker_phone_link_state ps{};
    onlooker_phone_link_get_state(phone, &ps);
    CHECK(!ps.has_key);
    onlooker_phone_link_destroy(phone);
}

TEST(link, a_phone_with_another_key_cannot_join) {
    onlooker_phone_link* stranger = nullptr;
    CHECK(onlooker_phone_link_create(48820, 48821, phone_now(), nullptr, &stranger, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(stranger, "zzz123def456ghi7");
    onlooker_phone_link_set_details(stranger, ptr(details()));
    onlooker_pair_info pair = pair_to(48820);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48821, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_state ps{};
    CHECK(wait_for([&] { onlooker_phone_link_get_state(stranger, &ps); return ps.unopened >= 3; }, 3));
    CHECK(!ps.headset_known && ps.hellos == 0 && ps.pings == 0);
    // A pose sent anyway, as a stranger would, to where the headset is.
    float p[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1};
    CHECK(onlooker_phone_link_send_pose(stranger, 1.0, p, q, 2, 1, 1) == ONLOOKER_NO_RESULT);
    sleep_ms(300);
    onlooker_headset_link_state hs{};
    onlooker_headset_link_get_state(headset, &hs);
    CHECK(!hs.has_details && hs.infos == 0 && hs.pongs == 0 && hs.poses == 0 && !hs.video_open);
    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(stranger);
}

TEST(link, the_phone_takes_video_only_from_who_said_hello) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48822, 48823, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    sockaddr_in to;
    CHECK(onlooker::link::ipv4_address("127.0.0.1", 48823, to));
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(connect(fd, reinterpret_cast<sockaddr*>(&to), sizeof to) == 0);
    char c;
    CHECK(wait_for([&] { return read(fd, &c, 1) == 0; }, 1));   // closed at once
    close(fd);
    onlooker_phone_link_state ps{};
    onlooker_phone_link_get_state(phone, &ps);
    CHECK(ps.video_refused == 1 && ps.video_connections == 0);
    onlooker_phone_link_destroy(phone);
}

TEST(link, older_versions_are_told_apart) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48824, 48825, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    sockaddr_in to;
    onlooker::link::ipv4_address("127.0.0.1", 48824, to);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    // Version 0's hello, in the clear, and a version 1 datagram by its marker.
    const char hello[] = R"({"t":"hello","reset":true})";
    sendto(fd, hello, sizeof hello - 1, 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
    uint8_t version1[80] = {'O', 'L', 'C', '1'};
    sendto(fd, version1, sizeof version1, 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
    close(fd);
    onlooker_phone_link_state ps{};
    CHECK(wait_for([&] { onlooker_phone_link_get_state(phone, &ps); return ps.old_version == 2; }, 1));
    CHECK(!ps.headset_known && ps.unopened == 0);
    // Such a headset is calling, until it has been quiet for the lost time.
    CHECK(ps.old_headset);
    CHECK(wait_for([&] { onlooker_phone_link_get_state(phone, &ps); return !ps.old_headset; },
                   onlooker::tuning::kPhoneLostAfter + 1));
    CHECK(ps.old_version == 2);
    onlooker_phone_link_destroy(phone);
}

TEST(link, a_lost_phone_comes_back_without_a_scan) {
    onlooker_phone_details d = details();
    std::strcpy(d.world, "00000000000000aa");
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48826, 48827, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    onlooker_phone_link_set_details(phone, &d);
    onlooker_pair_info pair = pair_to(48826);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48827, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);
    Inbox inbox;
    onlooker_headset_link_state hs{};
    auto state = [&] {
        inbox.drain(headset);
        onlooker_headset_link_get_state(headset, &hs);
    };
    CHECK(wait_for([&] { state(); return hs.video_open && hs.has_details; }, 4));
    CHECK(hs.phone_sessions == 1 && !hs.lost && std::string(hs.world) == "00000000000000aa");

    // The phone's app is killed. Nothing for kHeadsetLostAfter: lost, and the video closes.
    onlooker_phone_link_destroy(phone);
    double gone = steady_seconds();
    CHECK(wait_for([&] { state(); return hs.lost; }, onlooker::tuning::kHeadsetLostAfter + 1));
    double took = steady_seconds() - gone;
    CHECK(took > onlooker::tuning::kHeadsetLostAfter - 0.5);
    CHECK(wait_for([&] { state(); return !hs.video_open && !hs.has_details; }, 1));
    uint64_t hellos = hs.hellos;
    CHECK(wait_for([&] { state(); return hs.hellos >= hellos + 2; }, 2));   // it keeps calling

    // It starts again with the same key: the headset hears a new run, and
    // the video comes back, with no new scan and no reset.
    CHECK(onlooker_phone_link_create(48826, 48827, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    onlooker_phone_link_set_details(phone, &d);
    CHECK(wait_for([&] { state(); return hs.video_open && hs.has_details && !hs.lost; }, 4));
    CHECK(hs.phone_sessions == 2);
    onlooker_link_event e;
    bool hello = false, reset = false;
    while (onlooker_phone_link_next_event(phone, phone_now(), &e) == ONLOOKER_OK)
        if (e.kind == ONLOOKER_LINK_HELLO) {
            hello = true;
            reset = reset || e.reset;
        }
    CHECK(hello && !reset);
    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(phone);
}

TEST(link, a_restarted_headset_resumes_without_reset) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48828, 48829, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    onlooker_phone_link_set_details(phone, ptr(details()));
    onlooker_pair_info pair = pair_to(48828);
    auto first_hello = [&](bool resumed) {
        onlooker_headset_link* headset = nullptr;
        CHECK((resumed ? onlooker_headset_link_create_resumed : onlooker_headset_link_create)(
                  &pair, 48829, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);
        onlooker_link_event e{};
        bool got = wait_for([&] {
            return onlooker_phone_link_next_event(phone, phone_now(), &e) == ONLOOKER_OK && e.kind == ONLOOKER_LINK_HELLO;
        }, 2);
        CHECK(got);
        onlooker_headset_link_destroy(headset);
        sleep_ms(100);
        onlooker_link_event drop;
        while (onlooker_phone_link_next_event(phone, phone_now(), &drop) == ONLOOKER_OK) {}
        return e.reset;
    };
    CHECK(first_hello(false) == 1);
    CHECK(first_hello(true) == 0);
    onlooker_phone_link_state ps{};
    onlooker_phone_link_get_state(phone, &ps);
    CHECK(ps.headset_sessions == 2);
    onlooker_phone_link_destroy(phone);
}

TEST(link, bye_says_lost_at_once_and_may_forget) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48830, 48831, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    onlooker_phone_link_set_details(phone, ptr(details()));
    CHECK(onlooker_phone_link_send_bye(phone, 0) == ONLOOKER_NO_RESULT);   // nobody to say it to
    onlooker_pair_info pair = pair_to(48830);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48831, headset_now(), nullptr, &headset, nullptr, 0) == ONLOOKER_OK);
    onlooker_headset_link_state hs{};
    onlooker_message m;
    double arrival;
    bool bye_seen = false;
    auto state = [&] {
        while (onlooker_headset_link_next_message(headset, headset_now(), &m, &arrival) == ONLOOKER_OK)
            if (m.type == ONLOOKER_MESSAGE_BYE) bye_seen = m.forget == 1;
        onlooker_headset_link_get_state(headset, &hs);
    };
    CHECK(wait_for([&] { state(); return hs.video_open; }, 4));

    // The phone's person starts over.
    CHECK(onlooker_phone_link_send_bye(phone, 1) == ONLOOKER_OK);
    CHECK(wait_for([&] { state(); return hs.bye && hs.bye_forget && hs.lost; }, 1));
    CHECK(bye_seen);
    CHECK(wait_for([&] { state(); return !hs.video_open; }, 1));

    // The headset's app closes on purpose.
    CHECK(onlooker_headset_link_send_bye(headset, 0) == ONLOOKER_OK);
    onlooker_link_event e;
    bool bye = false;
    CHECK(wait_for([&] {
        while (onlooker_phone_link_next_event(phone, phone_now(), &e) == ONLOOKER_OK)
            if (e.kind == ONLOOKER_LINK_BYE) bye = e.forget == 0;
        return bye;
    }, 1));
    onlooker_phone_link_state ps{};
    onlooker_phone_link_get_state(phone, &ps);
    CHECK(ps.lost);
    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(phone);
}

TEST(link, the_phone_calls_a_quiet_headset_lost) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48832, 48833, phone_now(), nullptr, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link_set_key(phone, kTestKey);
    onlooker_phone_link_set_details(phone, ptr(details()));
    say_hello(48832);
    onlooker_phone_link_state ps{};
    onlooker_phone_link_get_state(phone, &ps);
    CHECK(ps.headset_known && !ps.lost);
    CHECK(wait_for([&] { onlooker_phone_link_get_state(phone, &ps); return ps.lost; },
                   onlooker::tuning::kPhoneLostAfter + 1));
    bool lost_event = false;
    onlooker_link_event e;
    while (onlooker_phone_link_next_event(phone, phone_now(), &e) == ONLOOKER_OK)
        lost_event = lost_event || e.kind == ONLOOKER_LINK_LOST;
    CHECK(lost_event);
    send_sealed(48832, R"({"t":"ping","id":1,"ts":5})", 77, 1);
    CHECK(wait_for([&] { onlooker_phone_link_get_state(phone, &ps); return !ps.lost; }, 1));
    onlooker_phone_link_destroy(phone);
}

// PROTOCOL.md, "What the phone shows": the first row that fits, from facts
// alone. Every row, and the cases that once went wrong on the devices.
TEST(link, the_phone_shows_one_stage_from_facts) {
    const char* w = "00000000000000aa";
    auto link = [](bool heard, bool lost, int drawing, int pairing, const char* world) {
        onlooker_phone_link_state s{};
        s.headset_known = heard;
        s.lost = lost;
        s.drawing = drawing;
        s.pairing_known = pairing >= 0;
        s.pairing = pairing < 0 ? 0 : pairing;
        if (world) std::snprintf(s.pairing_world, sizeof s.pairing_world, "%s", world);
        return s;
    };
    auto stage = [&](int paired, int finding, int pictures, const onlooker_phone_link_state& s) {
        onlooker_phone_facts f{paired, finding, pictures};
        return onlooker_phone_stage_of(&f, &s, w);
    };
    onlooker_phone_link_state nobody = link(false, false, -1, -1, nullptr);
    onlooker_phone_link_state here = link(true, false, 1, ONLOOKER_PAIRING_LOCKED, w);

    // Never paired: the code, whatever else holds. A kept map is not a
    // pairing, and a silent headset is not a locked one.
    CHECK(stage(0, 0, 0, nobody) == ONLOOKER_PHONE_CODE);
    CHECK(stage(0, 1, 0, nobody) == ONLOOKER_PHONE_CODE);
    CHECK(stage(0, 0, 1, here) == ONLOOKER_PHONE_CODE);

    // Paired, and the tracker is looking for its place: that first, since
    // nothing drawn meanwhile would be in the right place.
    CHECK(stage(1, 1, 0, nobody) == ONLOOKER_PHONE_FINDING_ROOM);
    CHECK(stage(1, 1, 1, here) == ONLOOKER_PHONE_FINDING_ROOM);

    // The room found, and no headset: never heard, gone quiet, or not drawing.
    CHECK(stage(1, 0, 0, nobody) == ONLOOKER_PHONE_HEADSET_AWAY);
    CHECK(stage(1, 0, 0, link(true, true, 1, ONLOOKER_PAIRING_LOCKED, w)) == ONLOOKER_PHONE_HEADSET_AWAY);
    // Off the wearer's head: it pings "locked" and draws nothing (15:15:48).
    CHECK(stage(1, 0, 0, link(true, false, 0, ONLOOKER_PAIRING_LOCKED, w)) == ONLOOKER_PHONE_HEADSET_AWAY);

    // There, and its alignment is not for this world: none, or another's.
    CHECK(stage(1, 0, 0, link(true, false, 1, ONLOOKER_PAIRING_WAITING, nullptr)) == ONLOOKER_PHONE_NOT_LINED_UP);
    CHECK(stage(1, 0, 0, link(true, false, 1, ONLOOKER_PAIRING_LOCKED, "00000000000000bb")) ==
          ONLOOKER_PHONE_NOT_LINED_UP);
    // Locked with no world said is not "locked for mine".
    CHECK(stage(1, 0, 0, link(true, false, 1, ONLOOKER_PAIRING_LOCKED, nullptr)) == ONLOOKER_PHONE_NOT_LINED_UP);

    // There and lined up: pictures or not. Pairing again keeps the old
    // alignment in use (`pa: 1` with the same `pw`), and stays lined up.
    CHECK(stage(1, 0, 0, here) == ONLOOKER_PHONE_CONNECTING);
    CHECK(stage(1, 0, 1, here) == ONLOOKER_PHONE_RECEIVING);
    CHECK(stage(1, 0, 1, link(true, false, 1, ONLOOKER_PAIRING_LINING_UP, w)) == ONLOOKER_PHONE_RECEIVING);
    // It said hello and has not pinged its pairing yet: wait for its word.
    CHECK(stage(1, 0, 0, link(true, false, -1, -1, nullptr)) == ONLOOKER_PHONE_CONNECTING);
    // Pictures arriving are a fact, and beat a headset that says it does not draw.
    CHECK(stage(1, 0, 1, link(true, false, 0, ONLOOKER_PAIRING_LOCKED, w)) == ONLOOKER_PHONE_RECEIVING);
    // Gone is gone, whatever it last said of its alignment.
    CHECK(stage(1, 0, 0, link(true, true, 1, ONLOOKER_PAIRING_LOCKED, "00000000000000bb")) ==
          ONLOOKER_PHONE_HEADSET_AWAY);
    // There, and not lined up: its pictures, if any still come, are not for this world.
    CHECK(stage(1, 0, 1, link(true, false, 1, ONLOOKER_PAIRING_WAITING, nullptr)) == ONLOOKER_PHONE_NOT_LINED_UP);

    // Lined up means there, said, and the same world.
    CHECK(onlooker_phone_lined_up(&here, w) == 1);
    CHECK(onlooker_phone_lined_up(&nobody, w) == 0);
    CHECK(onlooker_phone_lined_up(&here, "") == 0 && onlooker_phone_lined_up(&here, nullptr) == 0);
    CHECK(onlooker_phone_lined_up(nullptr, w) == 0);
    onlooker_phone_link_state lost = link(true, true, 1, ONLOOKER_PAIRING_LOCKED, w);
    CHECK(onlooker_phone_lined_up(&lost, w) == 0);

    onlooker_phone_facts f{1, 0, 1};
    CHECK(onlooker_phone_stage_of(nullptr, &here, w) == ONLOOKER_PHONE_CODE);
    CHECK(onlooker_phone_stage_of(&f, nullptr, w) == ONLOOKER_PHONE_CODE);
    CHECK(onlooker_phone_stage_of(&f, &here, nullptr) == ONLOOKER_PHONE_CODE);
}
