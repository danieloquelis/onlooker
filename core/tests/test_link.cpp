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

#include <chrono>
#include <cstring>
#include <thread>
#include <vector>

#include "link/link.hpp"
#include "link/net.hpp"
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

onlooker_pair_info pair_to(int port) {
    onlooker_pair_info p{};
    std::strcpy(p.host, "127.0.0.1");
    p.port = port;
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

}  // namespace

TEST(link, hello_info_ping_pong_and_poses) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48800, 48801, phone_now(), &phone, nullptr, 0) == ONLOOKER_OK && phone);
    onlooker_phone_details d = details();
    d.has_intr = 0;   // as before the first camera frame
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);

    onlooker_pair_info pair = pair_to(48800);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48801, headset_now(), &headset, nullptr, 0) == ONLOOKER_OK && headset);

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
    CHECK(onlooker_phone_link_create(48810, 48811, phone_now(), &phone, nullptr, 0) == ONLOOKER_OK && phone);
    onlooker_phone_details d = details();
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    onlooker_pair_info pair = pair_to(48810);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48811, headset_now(), &headset, nullptr, 0) == ONLOOKER_OK && headset);

    onlooker_phone_link_state ps{};
    CHECK(wait_for([&] {
        onlooker_phone_link_get_state(phone, &ps);
        return ps.pings >= 2;
    }, 2));
    CHECK(!ps.pairing_known);   // not said yet: pings leave it out

    CHECK(onlooker_headset_link_set_pairing(headset, ONLOOKER_PAIRING_LINING_UP, 0) == ONLOOKER_OK);
    CHECK(wait_for([&] {
        onlooker_phone_link_get_state(phone, &ps);
        return ps.pairing_known != 0;
    }, 0.1));   // pings are 0.2 s apart: only one sent at once arrives this soon
    CHECK(ps.pairing == ONLOOKER_PAIRING_LINING_UP && ps.pairings == 0);

    CHECK(onlooker_headset_link_set_pairing(headset, ONLOOKER_PAIRING_LOCKED, 1) == ONLOOKER_OK);
    CHECK(wait_for([&] {
        onlooker_phone_link_get_state(phone, &ps);
        return ps.pairing == ONLOOKER_PAIRING_LOCKED;
    }, 0.1));
    CHECK(ps.pairings == 1);

    CHECK(onlooker_headset_link_set_pairing(headset, 3, 1) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_set_pairing(headset, 0, -1) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_headset_link_set_pairing(nullptr, 0, 0) == ONLOOKER_ERROR_ARGUMENT);

    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(phone);
}

TEST(link, video_arrives_byte_for_byte) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48802, 48803, phone_now(), &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_pair_info pair = pair_to(48802);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48803, headset_now(), &headset, nullptr, 0) == ONLOOKER_OK);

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
    CHECK(onlooker_phone_link_create(48814, 48815, phone_now(), &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_details d = details();
    d.takes_sound = 1;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    onlooker_pair_info pair = pair_to(48814);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48815, headset_now(), &headset, nullptr, 0) == ONLOOKER_OK);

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
// core of it (2026-12-14, the phone at "critical" heat). It must rest while
// they cannot be had, and make them again when they can.
TEST(link, a_phone_whose_sockets_die_rests_and_mends_them) {
    using onlooker::link::PhoneLink;
    const int control_port = 48844, video_port = 48845;
    std::string error;
    std::unique_ptr<PhoneLink> phone = PhoneLink::open(control_port, video_port, phone_now(), error);
    CHECK(phone != nullptr);
    onlooker::link::PhoneDetails d;
    d.model = "iPhone16,1";
    d.qr_mm = 50;
    phone->set_details(d);
    onlooker_pair_info pair = pair_to(control_port);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, video_port, headset_now(), &headset, nullptr, 0) == ONLOOKER_OK);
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
    uint64_t pings = phone->state().pings;

    // The ports come free: the link takes them again by itself and answers.
    held_control.reset();
    held_video.reset();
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
    CHECK(onlooker_phone_link_create(48816, 48817, phone_now(), &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_details d = details();
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    onlooker_pair_info pair = pair_to(48816);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48817, headset_now(), &headset, nullptr, 0) == ONLOOKER_OK);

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
    CHECK(onlooker_phone_link_create(48818, 48819, phone_now(), &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_details d = details();
    d.takes_sound = 1;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_OK);
    onlooker_pair_info pair = pair_to(48818);
    onlooker_headset_link* headset = nullptr;
    CHECK(onlooker_headset_link_create(&pair, 48819, headset_now(), &headset, nullptr, 0) == ONLOOKER_OK);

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

    onlooker_headset_link_destroy(headset);
    onlooker_phone_link_destroy(phone);
}

TEST(link, a_bad_header_closes_the_connection) {
    onlooker_phone_link* phone = nullptr;
    CHECK(onlooker_phone_link_create(48804, 48805, phone_now(), &phone, nullptr, 0) == ONLOOKER_OK);

    sockaddr_in to;
    CHECK(onlooker::link::ipv4_address("127.0.0.1", 48805, to));
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(connect(fd, reinterpret_cast<sockaddr*>(&to), sizeof to) == 0);
    std::vector<uint8_t> good = packet(ONLOOKER_VIDEO_KEY_FRAME, 50, 1.0, 9);
    std::vector<uint8_t> wrong = good;
    wrong[0] = 'X';
    CHECK(write(fd, good.data(), good.size()) == static_cast<ssize_t>(good.size()));
    CHECK(write(fd, wrong.data(), wrong.size()) == static_cast<ssize_t>(wrong.size()));

    std::vector<int> kinds;
    CHECK(wait_for([&] {
        onlooker_link_event e;
        while (onlooker_phone_link_next_event(phone, phone_now(), &e) == ONLOOKER_OK) kinds.push_back(e.kind);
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
    CHECK(onlooker_headset_link_create(&pair, 48807, headset_now(), &headset, nullptr, 0) == ONLOOKER_OK);
    sleep_ms(300);
    float p[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1};
    std::vector<uint8_t> key = packet(ONLOOKER_VIDEO_KEY_FRAME, 10, 1.0, 1);
    CHECK(onlooker_headset_link_send_video(headset, key.data(), key.size()) == ONLOOKER_NO_RESULT);   // nobody there

    onlooker_phone_details d = details();
    for (int round = 1; round <= 2; round++) {
        onlooker_phone_link* phone = nullptr;
        CHECK(onlooker_phone_link_create(48806, 48807, phone_now(), &phone, nullptr, 0) == ONLOOKER_OK);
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
    CHECK(onlooker_phone_link_create(0, 0, 0, nullptr, nullptr, 0) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_phone_link_create(70000, 0, 0, &phone, nullptr, 0) == ONLOOKER_ERROR_ARGUMENT && !phone);
    CHECK(onlooker_headset_link_create(nullptr, 0, 0, &headset, nullptr, 0) == ONLOOKER_ERROR_ARGUMENT);
    onlooker_pair_info pair = pair_to(48808);
    std::strcpy(pair.host, "phone.local");   // IPv4 only
    CHECK(onlooker_headset_link_create(&pair, 0, 0, &headset, message, sizeof message) == ONLOOKER_ERROR_NETWORK);
    CHECK(!headset && std::strstr(message, "phone.local"));

    // A port already taken.
    CHECK(onlooker_phone_link_create(48808, 48809, 0, &phone, nullptr, 0) == ONLOOKER_OK);
    onlooker_phone_link* second = nullptr;
    CHECK(onlooker_phone_link_create(48808, 48810, 0, &second, message, sizeof message) == ONLOOKER_ERROR_NETWORK);
    CHECK(!second && std::strstr(message, "48808"));

    onlooker_phone_details d = details();
    d.qr_mm = 0;
    CHECK(onlooker_phone_link_set_details(phone, &d) == ONLOOKER_ERROR_ARGUMENT);
    float p[3] = {NAN, 0, 0}, q[4] = {0, 0, 0, 1};
    CHECK(onlooker_phone_link_send_pose(phone, 1, p, q, 2, 1, 1) == ONLOOKER_ERROR_ARGUMENT);
    onlooker_phone_link_destroy(phone);
    onlooker_phone_link_destroy(nullptr);     // allowed
    onlooker_headset_link_destroy(nullptr);   // allowed
}
