// The link: the two sockets of PROTOCOL.md, version 2, on either device.
// DESIGN.md, "Link". Everything on them is sealed with keys made from the
// QR's `k` (secure.hpp).
//
// Each side runs one thread of its own. It answers what must be answered at
// once (a pong, the phone's info), keeps the protocol's timers (hellos,
// pings, reconnecting the video) and stamps each arrival as it happens. The
// caller polls for the rest. Every public function may be called from any
// thread, at the same time as the others.
#pragma once

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "clock.hpp"
#include "net.hpp"
#include "onlooker/onlooker.h"
#include "secure.hpp"
#include "sound.hpp"

namespace onlooker::link {

// The caller's clock. Each call that gives `now` sets it; between calls the
// link counts on with the steady clock. Over the milliseconds between two
// calls the two clocks do not drift apart measurably.
class CallerClock {
public:
    void set(double now) { offset_.store(now - steady_seconds()); }
    double at(double steady) const { return steady + offset_.load(); }
    double now() const { return at(steady_seconds()); }

private:
    std::atomic<double> offset_{0};
};

// Video packets waiting, header and payload together. When there is no room
// a frame is left out, and since every frame builds on the one before, so is
// every frame after it until the next key frame or stream settings.
class PacketQueue {
public:
    explicit PacketQueue(size_t limit) : limit_(limit) {}
    // False if the packet was left out.
    bool push(int kind, const uint8_t* data, size_t size);
    bool pop(std::vector<uint8_t>& out);
    bool empty() const { return packets_.empty(); }
    std::vector<uint8_t>& front() { return packets_.front(); }
    void pop_front() { packets_.pop_front(); }
    // A new connection: the far side's decoder starts afresh.
    void restart() {
        packets_.clear();
        waiting_for_key_ = true;
    }
    uint64_t dropped = 0;

private:
    size_t limit_;
    std::deque<std::vector<uint8_t>> packets_;
    bool waiting_for_key_ = true;
};

// ------------------------------------------------------------- headset side

struct HeadsetState {
    bool has_details = false;   // an info with lever and intr has arrived
    bool video_open = false;
    bool clock_known = false;
    double clock_offset = 0;    // phone time minus headset time
    double round_trip = 0;
    uint64_t hellos = 0, pings = 0, pongs = 0, infos = 0, poses = 0;
    uint64_t messages_dropped = 0, bad_messages = 0;
    uint64_t video_connections = 0, video_sent = 0, video_bytes = 0, video_dropped = 0;
    bool takes_sound = false;   // the phone's info says so
    bool takes_depth = false;   // the phone's info says so
    bool no_hands = false;      // the phone's info asks for pictures without the drawn hands
    uint64_t sound_sent = 0, sound_dropped = 0;
    bool takes_wearer = false;  // the phone's info says so
    uint64_t wearer_sent = 0, wearer_dropped = 0;
    bool lost = false;          // heard once, then nothing for kHeadsetLostAfter, or a bye
    int phone_sessions = 0;     // the phone's sids heard
    std::string world;          // from the newest info
    bool bye = false, bye_forget = false;
    uint64_t unopened = 0, old_version = 0;
};

class HeadsetLink {
public:
    // `control`: the phone's address and control port, from the QR. `video`:
    // the same address, the video port. Null and `error` on failure.
    // `keys`: made from the QR's `k` with `cipher`. `resumed`: a kept
    // pairing, so the first hello has no reset.
    static std::unique_ptr<HeadsetLink> open(const sockaddr_in& control, const sockaddr_in& video,
                                             const Cipher& cipher, const Keys& keys, bool resumed, double now,
                                             std::string& error);
    ~HeadsetLink();

    // The oldest message not yet taken, with when it arrived on the caller's
    // clock. Sets the clock to `now`.
    bool next_message(double now, onlooker_message& message, double& arrival);
    // One packet, already checked. False if left out: no connection, or no room.
    bool send_video(int kind, const uint8_t* packet, size_t size);
    // One block of the app's sound (onlooker_headset_link_send_sound). False
    // if left out.
    bool send_sound(double now, double sample_time, int rate, int channels, const float* samples, size_t frames);
    // From a block's hand-over to its being heard (onlooker_headset_link_set_sound_delay).
    void set_sound_delay(double seconds);
    // Where the wearer's head is for one picture (onlooker_headset_link_send_wearer).
    // False if left out.
    bool send_wearer(const onlooker_wearer& wearer);
    HeadsetState state();
    // Carried by every ping from now on; a change sends one at once.
    // `world`: the phone's world the alignment in use was made in, or empty.
    void set_pairing(int pairing, int pairings, const std::string& world);
    // Whether the app is drawing its frames; the same.
    void set_drawing(bool drawing);
    // From the caller's thread, at once (PROTOCOL.md, "Ending").
    void send_bye(bool forget);

private:
    HeadsetLink(Fd control, const sockaddr_in& video, const Cipher& cipher, const Keys& keys, bool resumed, double now);
    void run();
    void receive_control();
    void video_step(short events, double steady);
    void close_video(double steady);
    void send_control(const char* text, size_t size);
    // With the lock held: the phone is gone, or said bye.
    void lose_phone();

    Fd control_;
    sockaddr_in video_address_;
    const Cipher cipher_;
    const Keys keys_;
    const bool resumed_;
    const uint64_t sid_;
    std::atomic<uint64_t> count_{0};   // of datagrams sent, from any thread
    Waker waker_;
    CallerClock clock_;
    std::atomic<bool> running_{true};
    std::thread thread_;

    std::mutex mutex_;   // guards everything below
    std::deque<std::pair<onlooker_message, double>> inbox_;
    PacketQueue video_queue_;
    std::deque<std::vector<uint8_t>> sound_queue_;
    std::deque<std::vector<uint8_t>> wearer_queue_;
    SoundClock sound_clock_;
    int sound_rate_ = 0;
    double sound_delay_ = 0;
    HeadsetState state_;
    ClockSync clock_sync_;
    int pairing_ = -1, pairings_ = 0;   // -1: not set, pings leave them out
    std::string pairing_world_;         // empty: no alignment, pings leave it out
    int drawing_ = -1;                  // -1: not set, pings leave it out
    bool ping_soon_ = false;
    Replay replay_;
    bool heard_ = false;
    double last_heard_ = 0;   // steady clock
    bool close_video_soon_ = false;

    // The thread's own.
    Fd video_;
    bool connecting_ = false;
    StreamSealer sealer_;
    std::vector<uint8_t> current_;   // the record being written; empty between two
    std::vector<uint8_t> plain_;     // the packet it was sealed from
    enum class Current { Start, Video, Sound, Wearer } current_kind_ = Current::Start;
    size_t written_ = 0;             // of it
    double next_connect_ = 0, connect_deadline_ = 0, next_hello_ = 0, next_ping_ = 0;
    bool first_hello_ = true;
    int ping_id_ = 0;
};

// --------------------------------------------------------------- phone side

struct PhoneDetails {
    std::string model;
    float qr_mm = 0;
    float lever_mm[3] = {0, 0, 0};
    bool has_intr = false;
    float intr[6] = {0, 0, 0, 0, 0, 0};
    bool takes_sound = false;
    bool takes_depth = false;
    bool no_hands = false;
    bool takes_wearer = false;
    std::string world;

    bool operator==(const PhoneDetails& o) const {
        return model == o.model && qr_mm == o.qr_mm && std::equal(lever_mm, lever_mm + 3, o.lever_mm) &&
               has_intr == o.has_intr && std::equal(intr, intr + 6, o.intr) && takes_sound == o.takes_sound &&
               takes_depth == o.takes_depth && no_hands == o.no_hands && takes_wearer == o.takes_wearer &&
               world == o.world;
    }
};

struct LinkEvent {
    int kind = 0;           // onlooker_link_event_kind
    bool reset = false;     // hello
    std::string address;    // the headset's
    double time = 0;        // caller's clock
    bool forget = false;    // bye
};

struct PhoneState {
    bool headset_known = false;
    std::string headset;
    bool video_open = false;
    bool pairing_known = false;   // from the headset's pings
    int pairing = 0, pairings = 0;
    std::string pairing_world;    // the world its alignment was made in; empty: none
    int drawing = -1;             // its app is drawing: 1, 0, or -1 not said
    uint64_t hellos = 0, pings = 0, poses_sent = 0, bad_messages = 0;
    uint64_t video_connections = 0, video_packets = 0, video_bytes = 0, video_dropped = 0, bad_packets = 0;
    uint64_t sound_packets = 0, sound_dropped = 0;
    uint64_t wearer_packets = 0, wearer_dropped = 0;
    uint64_t sockets_reopened = 0;   // a listening socket died and was made again
    bool has_key = false;
    bool lost = false;               // heard once, then no ping for kPhoneLostAfter, or a bye
    int headset_sessions = 0;        // the headset's sids heard
    uint64_t unopened = 0, old_version = 0, video_refused = 0;
    bool old_headset = false;        // an older version's datagram came within kPhoneLostAfter
};

class PhoneLink {
public:
    static std::unique_ptr<PhoneLink> open(int control_port, int video_port, const Cipher& cipher, double now,
                                           std::string& error);
    ~PhoneLink();

    void set_details(const PhoneDetails& details);
    // The QR's `k`. Nothing is taken before. Another key forgets the headset.
    // False, and nothing changed, if the cipher made no keys from it.
    bool set_key(const std::string& key);
    // False if no headset has said hello.
    bool send_bye(bool forget);
    // False if no headset has said hello yet.
    bool send_pose(double pt, const float position[3], const float rotation[4], int state, int epoch, int key);
    bool next_event(double now, LinkEvent& event);
    // The oldest packet not yet taken; `out` holds header and payload.
    bool next_video(std::vector<uint8_t>& out);
    // The oldest sound packet not yet taken, header and samples.
    bool next_sound(std::vector<uint8_t>& out);
    // The oldest wearer packet not yet taken.
    bool next_wearer(onlooker_wearer& out);
    PhoneState state();
    // Makes both listening sockets again, soon, on the link's thread
    // (onlooker_phone_link_reopen).
    void reopen_sockets();
    // For the tests, which break these to see the link mend them.
    int control_fd_for_tests() const { return control_.get(); }
    int listener_fd_for_tests() const { return listener_.get(); }

private:
    PhoneLink(Fd control, Fd listener, int control_port, int video_port, const Cipher& cipher, double now);
    void run();
    // Each is false when its socket is dead: the system took it away (iOS
    // does, from an app that was in the background) and it must be made again.
    bool receive_control();
    bool accept_video();
    // Makes the control socket (true) or the listener again on its port,
    // under the same number. False if the port cannot be had now.
    bool reopen(bool control);
    void read_video();
    void close_video(bool bad);
    void push_event(int kind, bool reset, const std::string& address, bool forget = false);
    // Seals and sends one message to `to`, from any thread.
    void send_sealed(const char* text, size_t size, const sockaddr_in& to);
    // With the lock held: the info for `details_`. 0 if it does not fit.
    size_t encode_info(double now, char* out, size_t capacity);

    const Cipher cipher_;
    Fd control_, listener_;
    const int control_port_, video_port_;
    std::atomic<bool> reopen_asked_{false};
    std::atomic<bool> reopen_asked_video_{false};   // close the video: the key changed
    Waker waker_;
    CallerClock clock_;
    std::atomic<bool> running_{true};
    std::thread thread_;

    const uint64_t sid_;
    std::atomic<uint64_t> count_{0};   // of datagrams sent, from any thread

    std::mutex mutex_;   // guards everything below
    Keys keys_;
    Replay replay_;
    bool has_peer_ = false;
    sockaddr_in peer_{};
    double last_ping_ = 0;   // steady clock
    double last_old_ = 0;    // steady clock: the last datagram of an older version
    bool has_details_ = false;
    PhoneDetails details_;
    int info_due_ = 0;   // pings still to be followed by an info (PROTOCOL.md, `info`)
    std::deque<LinkEvent> events_;
    PacketQueue video_queue_;
    std::deque<std::vector<uint8_t>> sound_queue_;
    std::deque<onlooker_wearer> wearer_queue_;
    PhoneState state_;

    // The thread's own.
    Fd video_;
    std::string video_peer_;
    Keys video_keys_;   // the keys the open connection was taken with
    StreamOpener opener_;
    enum class Reading { Start, Length, Record } reading_ = Reading::Start;
    std::vector<uint8_t> incoming_;   // what is being read: the start, a length, or a record
    size_t have_ = 0;
    std::vector<uint8_t> packet_;     // a record, opened
};

}  // namespace onlooker::link
