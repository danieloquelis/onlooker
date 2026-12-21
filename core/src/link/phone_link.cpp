// The phone's side of the link. PROTOCOL.md: the phone listens on both
// ports, answers hellos and pings at once, sends its poses to whichever
// address last said hello, and reads video packets from one TCP connection.
// Everything is sealed with keys made from the QR's `k`; nothing is taken
// before the key is set, the video only from the address that said hello,
// and a headset gone quiet is called lost.

#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstring>

#include "link.hpp"
#include "tuning.hpp"

namespace onlooker::link {

std::unique_ptr<PhoneLink> PhoneLink::open(int control_port, int video_port, const Cipher& cipher, double now,
                                           std::string& error) {
    Fd control = udp_bound(control_port, error);
    if (!control) return nullptr;
    Fd listener = tcp_listener(video_port, error);
    if (!listener) return nullptr;
    std::unique_ptr<PhoneLink> link(
        new PhoneLink(std::move(control), std::move(listener), control_port, video_port, cipher, now));
    if (!link->waker_.valid()) {
        error = "no pipe for the link's thread";
        return nullptr;
    }
    link->thread_ = std::thread([l = link.get()] { l->run(); });
    return link;
}

PhoneLink::PhoneLink(Fd control, Fd listener, int control_port, int video_port, const Cipher& cipher, double now)
    : cipher_(cipher),
      control_(std::move(control)),
      listener_(std::move(listener)),
      control_port_(control_port),
      video_port_(video_port),
      sid_(random_u64()),
      video_queue_(tuning::kVideoQueued) {
    clock_.set(now);
}

PhoneLink::~PhoneLink() {
    running_ = false;
    waker_.wake();
    if (thread_.joinable()) thread_.join();
}

void PhoneLink::send_sealed(const char* text, size_t size, const sockaddr_in& to) {
    Key key;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!keys_.valid) return;
        key = keys_.phone_control;
    }
    uint8_t sealed[tuning::kMaxDatagram];
    size_t n = seal_datagram(cipher_, key, sid_, count_++, text, size, sealed, sizeof sealed);
    if (n > 0) sendto(control_.get(), sealed, n, 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
}

bool PhoneLink::set_key(const std::string& key) {
    Keys keys = derive_keys(cipher_, key);
    if (!keys.valid) return false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        bool same = keys_.valid && keys_.phone_control == keys.phone_control;
        keys_ = keys;
        state_.has_key = true;
        if (same) return true;
        // Another key: whoever had the old one is a stranger now.
        replay_.forget();
        has_peer_ = false;
        state_.headset_known = false;
        state_.headset.clear();
        state_.lost = false;
    }
    // The video connection is the thread's to close.
    reopen_asked_video_ = true;
    waker_.wake();
    return true;
}

void PhoneLink::set_details(const PhoneDetails& details) {
    char text[512];
    size_t n = 0;
    sockaddr_in to;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        bool changed = !has_details_ || !(details_ == details);
        details_ = details;
        has_details_ = true;
        // A headset that already asked has the old details: tell it now,
        // and again after its next pings, since a datagram can be lost.
        if (!changed || !has_peer_) return;
        info_due_ = tuning::kInfoRepeats;
        to = peer_;
        n = encode_info(clock_.now(), text, sizeof text);
    }
    if (n > 0) send_sealed(text, n, to);
}

size_t PhoneLink::encode_info(double now, char* out, size_t capacity) {
    size_t n = 0;
    if (onlooker_encode_info(details_.model.c_str(), details_.qr_mm, details_.lever_mm,
                             details_.has_intr ? details_.intr : nullptr, details_.takes_sound, details_.takes_depth,
                             details_.no_hands, details_.takes_wearer, details_.world.c_str(), now, out, capacity,
                             &n) != ONLOOKER_OK)
        return 0;
    return n;
}

bool PhoneLink::send_pose(double pt, const float position[3], const float rotation[4], int tracking, int epoch,
                          int key) {
    char text[256];
    size_t n = 0;
    if (onlooker_encode_pose(pt, position, rotation, tracking, epoch, key, text, sizeof text, &n) != ONLOOKER_OK)
        return false;
    sockaddr_in to;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!has_peer_) return false;
        to = peer_;
        state_.poses_sent++;
    }
    // From the caller's thread, so a pose leaves the moment it exists.
    send_sealed(text, n, to);
    return true;
}

bool PhoneLink::send_bye(bool forget) {
    char text[64];
    size_t n = 0;
    if (onlooker_encode_bye(forget ? 1 : 0, text, sizeof text, &n) != ONLOOKER_OK) return false;
    sockaddr_in to;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!has_peer_) return false;
        to = peer_;
    }
    for (int i = 0; i < tuning::kByeRepeats; i++) send_sealed(text, n, to);
    return true;
}

bool PhoneLink::next_event(double now, LinkEvent& event) {
    clock_.set(now);
    std::lock_guard<std::mutex> lock(mutex_);
    if (events_.empty()) return false;
    event = std::move(events_.front());
    events_.pop_front();
    return true;
}

bool PhoneLink::next_video(std::vector<uint8_t>& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    return video_queue_.pop(out);
}

bool PhoneLink::next_sound(std::vector<uint8_t>& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (sound_queue_.empty()) return false;
    out = std::move(sound_queue_.front());
    sound_queue_.pop_front();
    return true;
}

bool PhoneLink::next_wearer(onlooker_wearer& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (wearer_queue_.empty()) return false;
    out = wearer_queue_.front();
    wearer_queue_.pop_front();
    return true;
}

PhoneState PhoneLink::state() {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

void PhoneLink::push_event(int kind, bool reset, const std::string& address, bool forget) {
    // Called with the lock held. Events are few: hellos, connections.
    LinkEvent e;
    e.kind = kind;
    e.reset = reset;
    e.address = address;
    e.time = clock_.now();
    e.forget = forget;
    if (static_cast<int>(events_.size()) >= tuning::kMessagesKept) events_.pop_front();
    events_.push_back(std::move(e));
}

void PhoneLink::run() {
    // A dead socket is always "ready", so waiting on it does not wait: left
    // in, this loop takes a whole processor core and heats the phone (an
    // iPhone app back from the background). A dead one is
    // left out of the wait and made again, tried once each time round at
    // most, so the wait is the pause between tries.
    const short gone = POLLERR | POLLHUP | POLLNVAL;
    bool control_dead = false, listener_dead = false;
    double next_try = 0;
    while (running_) {
        // Asked for from outside: a listener the system took says nothing
        // here, it only stops taking connections.
        if (reopen_asked_.exchange(false)) {
            control_dead = listener_dead = true;
            next_try = 0;
        }
        if (reopen_asked_video_.exchange(false) && video_) close_video(false);
        if ((control_dead || listener_dead) && steady_seconds() >= next_try) {
            next_try = steady_seconds() + tuning::kLinkIdle;
            if (control_dead) control_dead = !reopen(true);
            if (listener_dead) listener_dead = !reopen(false);
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (has_peer_ && !state_.lost && steady_seconds() - last_ping_ > tuning::kPhoneLostAfter) {
                state_.lost = true;
                push_event(ONLOOKER_LINK_LOST, false, state_.headset);
            }
            // A headset of an older version calls for as long as it runs.
            // Quiet for the lost time, it is gone too.
            if (state_.old_headset && steady_seconds() - last_old_ > tuning::kPhoneLostAfter) state_.old_headset = false;
        }
        pollfd fds[4] = {{control_dead ? -1 : control_.get(), POLLIN, 0},
                         {listener_dead ? -1 : listener_.get(), POLLIN, 0},
                         {waker_.fd(), POLLIN, 0},
                         {video_.get(), POLLIN, 0}};
        nfds_t count = video_ ? 4 : 3;
        if (poll(fds, count, static_cast<int>(tuning::kLinkIdle * 1000)) < 0 && errno != EINTR) break;
        if (fds[2].revents) waker_.drain();
        if (fds[0].revents & POLLIN) control_dead = !receive_control();
        else if (fds[0].revents & gone) control_dead = true;
        if (count == 4 && fds[3].revents) read_video();
        if (fds[1].revents & POLLIN) listener_dead = !accept_video();
        else if (fds[1].revents & gone) listener_dead = true;
    }
}

void PhoneLink::reopen_sockets() {
    reopen_asked_ = true;
    waker_.wake();
}

bool PhoneLink::reopen(bool control) {
    Fd& socket = control ? control_ : listener_;
    std::string error;
    // The dead one may still hold the port: a socket bound to nothing takes
    // its number first, which closes it, and then the new one does.
    if (!socket.replace(unbound(control, error))) return false;
    if (!socket.replace(control ? udp_bound(control_port_, error) : tcp_listener(video_port_, error))) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    state_.sockets_reopened++;
    return true;
}

bool PhoneLink::receive_control() {
    uint8_t data[tuning::kMaxDatagram];
    char reply[512], again[512];
    std::string text;
    for (;;) {
        sockaddr_in from{};
        socklen_t size = sizeof from;
        ssize_t n = recvfrom(control_.get(), data, sizeof data, 0, reinterpret_cast<sockaddr*>(&from), &size);
        // Nothing more to read is the usual end; any other error and the socket is dead.
        if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
        double now = clock_.now();
        size_t length = 0, again_length = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (is_older_version(data, static_cast<size_t>(n))) {
                state_.old_version++;
                state_.old_headset = true;
                last_old_ = steady_seconds();
                continue;
            }
            uint64_t sid = 0, number = 0;
            if (!keys_.valid ||
                !open_datagram(cipher_, keys_.headset_control, data, static_cast<size_t>(n), sid, number, text)) {
                state_.unopened++;
                continue;
            }
            Replay::Verdict verdict = replay_.check(sid, number);
            if (verdict == Replay::Verdict::Drop) continue;
            if (verdict == Replay::Verdict::NewSid) {
                state_.headset_sessions++;
                // Another run of the headset's app: what the last one said
                // of its pairing is not this one's word.
                state_.pairing_known = false;
                state_.pairing = state_.pairings = 0;
                state_.pairing_world.clear();
                state_.drawing = -1;
            }
            onlooker_message m;
            onlooker_status status = onlooker_message_decode(text.data(), text.size(), &m);
            if (status == ONLOOKER_ERROR_FORMAT) state_.bad_messages++;
            if (status != ONLOOKER_OK) continue;
            if (m.type == ONLOOKER_MESSAGE_HELLO) {
                // Control goes back to whoever said hello last.
                has_peer_ = true;
                peer_ = from;
                last_ping_ = steady_seconds();
                state_.lost = false;
                state_.hellos++;
                state_.headset_known = true;
                state_.headset = address_text(from);
                push_event(ONLOOKER_LINK_HELLO, m.reset != 0, state_.headset);
                // Without the phone's details there is nothing to answer
                // with; the headset asks again in half a second.
                if (has_details_) length = encode_info(now, reply, sizeof reply);
            } else if (m.type == ONLOOKER_MESSAGE_PING) {
                state_.pings++;
                last_ping_ = steady_seconds();
                state_.lost = false;
                if (m.has_pairing) {
                    state_.pairing_known = true;
                    state_.pairing = m.pairing;
                    state_.pairings = m.pairings;
                    // With `pa` and no `pw`, the headset has no alignment.
                    state_.pairing_world.assign(m.world, strnlen(m.world, sizeof m.world));
                }
                if (m.has_drawing) state_.drawing = m.drawing;
                onlooker_encode_pong(m.id, m.ts, now, reply, sizeof reply, &length);
                if (info_due_ > 0) {
                    info_due_--;
                    again_length = encode_info(now, again, sizeof again);
                }
            } else if (m.type == ONLOOKER_MESSAGE_BYE) {
                state_.lost = true;
                push_event(ONLOOKER_LINK_BYE, false, address_text(from), m.forget != 0);
                if (m.forget) {
                    has_peer_ = false;
                    state_.headset_known = false;
                }
            }
        }
        if (length > 0) send_sealed(reply, length, from);
        if (again_length > 0) send_sealed(again, again_length, from);
    }
}

bool PhoneLink::accept_video() {
    sockaddr_in from{};
    socklen_t size = sizeof from;
    int fd = accept(listener_.get(), reinterpret_cast<sockaddr*>(&from), &size);
    // The caller gave up meanwhile, or nobody is there: the listener is
    // well. Any other error and it is dead.
    if (fd < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == ECONNABORTED;
    {
        // The video only from the address that said hello (PROTOCOL.md, "Video channel").
        std::lock_guard<std::mutex> lock(mutex_);
        if (!has_peer_ || !keys_.valid || from.sin_addr.s_addr != peer_.sin_addr.s_addr) {
            state_.video_refused++;
            Fd refused(fd);
            return true;
        }
        video_keys_ = keys_;
    }
    prepare_stream(fd);
    // A new connection replaces the old one: the headset restarted its side.
    if (video_) close_video(false);
    video_.reset(fd);
    video_peer_ = address_text(from);
    reading_ = Reading::Start;
    incoming_.assign(kStreamStartSize, 0);
    have_ = 0;
    std::lock_guard<std::mutex> lock(mutex_);
    video_queue_.restart();
    sound_queue_.clear();
    wearer_queue_.clear();
    state_.video_open = true;
    state_.video_connections++;
    push_event(ONLOOKER_LINK_VIDEO_OPENED, false, video_peer_);
    return true;
}

void PhoneLink::read_video() {
    for (;;) {
        ssize_t n = recv(video_.get(), incoming_.data() + have_, incoming_.size() - have_, 0);
        if (n == 0) {
            close_video(false);
            return;
        }
        if (n < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) close_video(false);
            return;
        }
        have_ += static_cast<size_t>(n);
        if (have_ < incoming_.size()) continue;

        if (reading_ == Reading::Start) {
            if (!opener_.start(cipher_, video_keys_, incoming_.data())) {
                close_video(true);
                return;
            }
            reading_ = Reading::Length;
            incoming_.assign(kRecordLengthSize, 0);
            have_ = 0;
            continue;
        }
        if (reading_ == Reading::Length) {
            uint32_t length = 0;
            for (int i = 0; i < 4; i++) length |= static_cast<uint32_t>(incoming_[static_cast<size_t>(i)]) << (8 * i);
            // PROTOCOL.md: no packet is longer than its header and the largest payload.
            if (length < ONLOOKER_VIDEO_HEADER_SIZE || length > ONLOOKER_VIDEO_HEADER_SIZE + ONLOOKER_VIDEO_MAX_PAYLOAD) {
                close_video(true);
                return;
            }
            reading_ = Reading::Record;
            incoming_.assign(length + kTagSize, 0);
            have_ = 0;
            continue;
        }

        // A whole record: open it, then read the packet inside.
        if (!opener_.open(incoming_.data(), incoming_.size(), packet_)) {
            close_video(true);
            return;
        }
        reading_ = Reading::Length;
        incoming_.assign(kRecordLengthSize, 0);
        have_ = 0;

        // A wearer packet is read whole.
        if (packet_.size() >= ONLOOKER_VIDEO_HEADER_SIZE && packet_[4] == ONLOOKER_WEARER_KIND) {
            onlooker_wearer wearer{};
            if (onlooker_wearer_packet_read(packet_.data(), packet_.size(), &wearer) != ONLOOKER_OK) {
                close_video(true);
                return;
            }
            std::lock_guard<std::mutex> lock(mutex_);
            state_.wearer_packets++;
            if (static_cast<int>(wearer_queue_.size()) >= tuning::kWearerQueued) {
                wearer_queue_.pop_front();
                state_.wearer_dropped++;
            }
            wearer_queue_.push_back(wearer);
            continue;
        }
        // A sound packet has the same 24 bytes with other fields.
        bool sound = packet_[4] == ONLOOKER_SOUND_KIND;
        onlooker_video_header h{};
        onlooker_sound_header sh{};
        if ((sound ? onlooker_sound_header_read(packet_.data(), &sh)
                   : onlooker_video_header_read(packet_.data(), &h)) != ONLOOKER_OK ||
            packet_.size() != ONLOOKER_VIDEO_HEADER_SIZE + (sound ? sh.payload_size : h.payload_size)) {
            // PROTOCOL.md: the phone closes the connection on a bad header.
            close_video(true);
            return;
        }
        if (sound) {
            std::lock_guard<std::mutex> lock(mutex_);
            state_.sound_packets++;
            if (static_cast<int>(sound_queue_.size()) >= tuning::kSoundQueued) {
                sound_queue_.pop_front();
                state_.sound_dropped++;
            }
            sound_queue_.push_back(packet_);
        } else {
            std::lock_guard<std::mutex> lock(mutex_);
            state_.video_packets++;
            state_.video_bytes += h.payload_size;
            uint64_t before = video_queue_.dropped;
            video_queue_.push(h.kind, packet_.data(), packet_.size());
            state_.video_dropped += video_queue_.dropped - before;
        }
    }
}

void PhoneLink::close_video(bool bad) {
    video_.reset();
    std::lock_guard<std::mutex> lock(mutex_);
    state_.video_open = false;
    if (bad) state_.bad_packets++;
    push_event(ONLOOKER_LINK_VIDEO_CLOSED, false, video_peer_);
}

}  // namespace onlooker::link
