// The link: the two sockets of PROTOCOL.md, version 0, on either device.
// DESIGN.md, "Link".
//
// Each side runs one thread of its own. It answers what must be answered at
// once (a pong, the phone's info), keeps the protocol's timers (hellos,
// pings, reconnecting the video) and stamps each arrival as it happens. The
// caller polls for the rest. Every public function may be called from any
// thread, at the same time as the others.
#pragma once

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
};

class HeadsetLink {
public:
    // `control`: the phone's address and control port, from the QR. `video`:
    // the same address, the video port. Null and `error` on failure.
    static std::unique_ptr<HeadsetLink> open(const sockaddr_in& control, const sockaddr_in& video, double now,
                                             std::string& error);
    ~HeadsetLink();

    // The oldest message not yet taken, with when it arrived on the caller's
    // clock. Sets the clock to `now`.
    bool next_message(double now, onlooker_message& message, double& arrival);
    // One packet, already checked. False if left out: no connection, or no room.
    bool send_video(int kind, const uint8_t* packet, size_t size);
    HeadsetState state();
    // Carried by every ping from now on; a change sends one at once.
    void set_pairing(int pairing, int pairings);

private:
    HeadsetLink(Fd control, const sockaddr_in& video, double now);
    void run();
    void receive_control();
    void video_step(short events, double steady);
    void close_video(double steady);
    void send_control(const char* text, size_t size);

    Fd control_;
    sockaddr_in video_address_;
    Waker waker_;
    CallerClock clock_;
    std::atomic<bool> running_{true};
    std::thread thread_;

    std::mutex mutex_;   // guards everything below
    std::deque<std::pair<onlooker_message, double>> inbox_;
    PacketQueue video_queue_;
    HeadsetState state_;
    ClockSync clock_sync_;
    int pairing_ = -1, pairings_ = 0;   // -1: not set, pings leave them out
    bool ping_soon_ = false;

    // The thread's own.
    Fd video_;
    bool connecting_ = false;
    size_t written_ = 0;   // of the packet at the front of the queue
    double next_connect_ = 0, connect_deadline_ = 0, next_hello_ = 0, next_ping_ = 0;
    int ping_id_ = 0;
};

// --------------------------------------------------------------- phone side

struct PhoneDetails {
    std::string model;
    float qr_mm = 0;
    float lever_mm[3] = {0, 0, 0};
    bool has_intr = false;
    float intr[6] = {0, 0, 0, 0, 0, 0};
};

struct LinkEvent {
    int kind = 0;           // onlooker_link_event_kind
    bool reset = false;     // hello
    std::string address;    // the headset's
    double time = 0;        // caller's clock
};

struct PhoneState {
    bool headset_known = false;
    std::string headset;
    bool video_open = false;
    bool pairing_known = false;   // from the headset's pings
    int pairing = 0, pairings = 0;
    uint64_t hellos = 0, pings = 0, poses_sent = 0, bad_messages = 0;
    uint64_t video_connections = 0, video_packets = 0, video_bytes = 0, video_dropped = 0, bad_packets = 0;
};

class PhoneLink {
public:
    static std::unique_ptr<PhoneLink> open(int control_port, int video_port, double now, std::string& error);
    ~PhoneLink();

    void set_details(const PhoneDetails& details);
    // False if no headset has said hello yet.
    bool send_pose(double pt, const float position[3], const float rotation[4], int state, int epoch, int key);
    bool next_event(double now, LinkEvent& event);
    // The oldest packet not yet taken; `out` holds header and payload.
    bool next_video(std::vector<uint8_t>& out);
    PhoneState state();

private:
    PhoneLink(Fd control, Fd listener, double now);
    void run();
    void receive_control();
    void accept_video();
    void read_video();
    void close_video(bool bad);
    void push_event(int kind, bool reset, const std::string& address);

    Fd control_, listener_;
    Waker waker_;
    CallerClock clock_;
    std::atomic<bool> running_{true};
    std::thread thread_;

    std::mutex mutex_;   // guards everything below
    bool has_peer_ = false;
    sockaddr_in peer_{};
    bool has_details_ = false;
    PhoneDetails details_;
    std::deque<LinkEvent> events_;
    PacketQueue video_queue_;
    PhoneState state_;

    // The thread's own.
    Fd video_;
    std::string video_peer_;
    std::vector<uint8_t> incoming_;   // header, then header and payload
    size_t have_ = 0;
};

}  // namespace onlooker::link
