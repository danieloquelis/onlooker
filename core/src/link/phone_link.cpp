// The phone's side of the link. PROTOCOL.md: the phone listens on both
// ports, answers hellos and pings at once, sends its poses to whichever
// address last said hello, and reads video packets from one TCP connection.

#include <poll.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstring>

#include "link.hpp"
#include "tuning.hpp"

namespace onlooker::link {

std::unique_ptr<PhoneLink> PhoneLink::open(int control_port, int video_port, double now, std::string& error) {
    Fd control = udp_bound(control_port, error);
    if (!control) return nullptr;
    Fd listener = tcp_listener(video_port, error);
    if (!listener) return nullptr;
    std::unique_ptr<PhoneLink> link(new PhoneLink(std::move(control), std::move(listener), control_port, video_port, now));
    if (!link->waker_.valid()) {
        error = "no pipe for the link's thread";
        return nullptr;
    }
    link->thread_ = std::thread([l = link.get()] { l->run(); });
    return link;
}

PhoneLink::PhoneLink(Fd control, Fd listener, int control_port, int video_port, double now)
    : control_(std::move(control)),
      listener_(std::move(listener)),
      control_port_(control_port),
      video_port_(video_port),
      video_queue_(tuning::kVideoQueued) {
    clock_.set(now);
}

PhoneLink::~PhoneLink() {
    running_ = false;
    waker_.wake();
    if (thread_.joinable()) thread_.join();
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
    if (n > 0) sendto(control_.get(), text, n, 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
}

size_t PhoneLink::encode_info(double now, char* out, size_t capacity) {
    size_t n = 0;
    if (onlooker_encode_info(details_.model.c_str(), details_.qr_mm, details_.lever_mm,
                             details_.has_intr ? details_.intr : nullptr, details_.takes_sound, details_.takes_depth,
                             details_.no_hands, now, out, capacity, &n) != ONLOOKER_OK)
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
    sendto(control_.get(), text, n, 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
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

PhoneState PhoneLink::state() {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

void PhoneLink::push_event(int kind, bool reset, const std::string& address) {
    // Called with the lock held. Events are few: hellos, connections.
    LinkEvent e;
    e.kind = kind;
    e.reset = reset;
    e.address = address;
    e.time = clock_.now();
    if (static_cast<int>(events_.size()) >= tuning::kMessagesKept) events_.pop_front();
    events_.push_back(std::move(e));
}

void PhoneLink::run() {
    // A dead socket is always "ready", so waiting on it does not wait: left
    // in, this loop took a whole processor core and heated the phone
    // (2026-12-14, an iPhone app back from the background). A dead one is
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
        if ((control_dead || listener_dead) && steady_seconds() >= next_try) {
            next_try = steady_seconds() + tuning::kLinkIdle;
            if (control_dead) control_dead = !reopen(true);
            if (listener_dead) listener_dead = !reopen(false);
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
    char data[tuning::kMaxDatagram];
    char reply[512], again[512];
    for (;;) {
        sockaddr_in from{};
        socklen_t size = sizeof from;
        ssize_t n = recvfrom(control_.get(), data, sizeof data, 0, reinterpret_cast<sockaddr*>(&from), &size);
        // Nothing more to read is the usual end; any other error and the socket is dead.
        if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
        double now = clock_.now();
        onlooker_message m;
        onlooker_status status = onlooker_message_decode(data, static_cast<size_t>(n), &m);
        size_t length = 0, again_length = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (status == ONLOOKER_ERROR_FORMAT) state_.bad_messages++;
            if (status != ONLOOKER_OK) continue;
            if (m.type == ONLOOKER_MESSAGE_HELLO) {
                // Control goes back to whoever said hello last.
                has_peer_ = true;
                peer_ = from;
                state_.hellos++;
                state_.headset_known = true;
                state_.headset = address_text(from);
                push_event(ONLOOKER_LINK_HELLO, m.reset != 0, state_.headset);
                // Without the phone's details there is nothing to answer
                // with; the headset asks again in half a second.
                if (has_details_) length = encode_info(now, reply, sizeof reply);
            } else if (m.type == ONLOOKER_MESSAGE_PING) {
                state_.pings++;
                if (m.has_pairing) {
                    state_.pairing_known = true;
                    state_.pairing = m.pairing;
                    state_.pairings = m.pairings;
                }
                onlooker_encode_pong(m.id, m.ts, now, reply, sizeof reply, &length);
                if (info_due_ > 0) {
                    info_due_--;
                    again_length = encode_info(now, again, sizeof again);
                }
            }
        }
        if (length > 0) sendto(control_.get(), reply, length, 0, reinterpret_cast<const sockaddr*>(&from), sizeof from);
        if (again_length > 0)
            sendto(control_.get(), again, again_length, 0, reinterpret_cast<const sockaddr*>(&from), sizeof from);
    }
}

bool PhoneLink::accept_video() {
    sockaddr_in from{};
    socklen_t size = sizeof from;
    int fd = accept(listener_.get(), reinterpret_cast<sockaddr*>(&from), &size);
    // The caller gave up meanwhile, or nobody is there: the listener is
    // well. Any other error and it is dead.
    if (fd < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == ECONNABORTED;
    prepare_stream(fd);
    // A new connection replaces the old one: the headset restarted its side.
    if (video_) close_video(false);
    video_.reset(fd);
    video_peer_ = address_text(from);
    incoming_.assign(ONLOOKER_VIDEO_HEADER_SIZE, 0);
    have_ = 0;
    std::lock_guard<std::mutex> lock(mutex_);
    video_queue_.restart();
    sound_queue_.clear();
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

        // A sound packet has the same 24 bytes with other fields.
        bool sound = incoming_[4] == ONLOOKER_SOUND_KIND;
        onlooker_video_header h{};
        onlooker_sound_header sh{};
        if ((sound ? onlooker_sound_header_read(incoming_.data(), &sh)
                   : onlooker_video_header_read(incoming_.data(), &h)) != ONLOOKER_OK) {
            // PROTOCOL.md: the phone closes the connection on a bad header.
            close_video(true);
            return;
        }
        size_t total = ONLOOKER_VIDEO_HEADER_SIZE + (sound ? sh.payload_size : h.payload_size);
        if (incoming_.size() < total) {
            incoming_.resize(total);
            continue;
        }
        if (sound) {
            std::lock_guard<std::mutex> lock(mutex_);
            state_.sound_packets++;
            if (static_cast<int>(sound_queue_.size()) >= tuning::kSoundQueued) {
                sound_queue_.pop_front();
                state_.sound_dropped++;
            }
            sound_queue_.push_back(incoming_);
        } else {
            std::lock_guard<std::mutex> lock(mutex_);
            state_.video_packets++;
            state_.video_bytes += h.payload_size;
            uint64_t before = video_queue_.dropped;
            video_queue_.push(h.kind, incoming_.data(), incoming_.size());
            state_.video_dropped += video_queue_.dropped - before;
        }
        incoming_.assign(ONLOOKER_VIDEO_HEADER_SIZE, 0);
        have_ = 0;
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
