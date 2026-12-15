// The headset's side of the link. PROTOCOL.md: the headset says hello to the
// address in the QR, pings, takes the phone's messages, and opens one TCP
// connection to the phone for the video.

#include <poll.h>
#include <sys/socket.h>

#include <algorithm>
#include <cerrno>

#include "link.hpp"
#include "tuning.hpp"

namespace onlooker::link {

std::unique_ptr<HeadsetLink> HeadsetLink::open(const sockaddr_in& control, const sockaddr_in& video, double now,
                                               std::string& error) {
    Fd fd = udp_connected(control, error);
    if (!fd) return nullptr;
    std::unique_ptr<HeadsetLink> link(new HeadsetLink(std::move(fd), video, now));
    if (!link->waker_.valid()) {
        error = "no pipe for the link's thread";
        return nullptr;
    }
    link->thread_ = std::thread([l = link.get()] { l->run(); });
    return link;
}

HeadsetLink::HeadsetLink(Fd control, const sockaddr_in& video, double now)
    : control_(std::move(control)), video_address_(video), video_queue_(tuning::kVideoQueued) {
    clock_.set(now);
}

HeadsetLink::~HeadsetLink() {
    running_ = false;
    waker_.wake();
    if (thread_.joinable()) thread_.join();
}

bool HeadsetLink::next_message(double now, onlooker_message& message, double& arrival) {
    clock_.set(now);
    std::lock_guard<std::mutex> lock(mutex_);
    if (inbox_.empty()) return false;
    message = inbox_.front().first;
    arrival = inbox_.front().second;
    inbox_.pop_front();
    return true;
}

bool HeadsetLink::send_video(int kind, const uint8_t* packet, size_t size) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!state_.video_open) {
            state_.video_dropped++;
            return false;
        }
        uint64_t before = video_queue_.dropped;
        bool queued = video_queue_.push(kind, packet, size);
        state_.video_dropped += video_queue_.dropped - before;
        if (!queued) return false;
    }
    waker_.wake();
    return true;
}

void HeadsetLink::set_sound_delay(double seconds) {
    std::lock_guard<std::mutex> lock(mutex_);
    sound_delay_ = seconds;
}

bool HeadsetLink::send_sound(double now, double sample_time, int rate, int channels, const float* samples,
                             size_t frames) {
    int sent = std::min(channels, 2);   // PROTOCOL.md: one or two
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (rate != sound_rate_) {
            sound_clock_.restart();
            sound_rate_ = rate;
        }
        // Every block teaches the clock, sent or not.
        sound_clock_.add(now, sample_time);
        if (!state_.takes_sound) return false;
        if (!state_.video_open || !clock_sync_.known() || !sound_clock_.known() ||
            static_cast<int>(sound_queue_.size()) >= tuning::kSoundQueued) {
            state_.sound_dropped++;
            return false;
        }
        onlooker_sound_header h{};
        h.channels = sent;
        h.rate = rate;
        h.payload_size = static_cast<uint32_t>(frames * static_cast<size_t>(sent) * 2);
        h.timestamp = sample_time + sound_clock_.offset() + sound_delay_ + clock_sync_.offset();
        std::vector<uint8_t> packet(ONLOOKER_VIDEO_HEADER_SIZE + h.payload_size);
        if (onlooker_sound_header_write(&h, packet.data()) != ONLOOKER_OK) {
            state_.sound_dropped++;
            return false;
        }
        uint8_t* out = packet.data() + ONLOOKER_VIDEO_HEADER_SIZE;
        for (size_t f = 0; f < frames; f++)
            for (int c = 0; c < sent; c++, out += 2) write_s16(samples[f * static_cast<size_t>(channels) + c], out);
        sound_queue_.push_back(std::move(packet));
    }
    waker_.wake();
    return true;
}

HeadsetState HeadsetLink::state() {
    std::lock_guard<std::mutex> lock(mutex_);
    HeadsetState s = state_;
    s.clock_known = clock_sync_.known();
    s.clock_offset = clock_sync_.offset();
    s.round_trip = clock_sync_.round_trip();
    return s;
}

void HeadsetLink::set_pairing(int pairing, int pairings) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (pairing == pairing_ && pairings == pairings_) return;
        pairing_ = pairing;
        pairings_ = pairings;
        ping_soon_ = true;
    }
    waker_.wake();
}

void HeadsetLink::send_control(const char* text, size_t size) {
    // A refused or lost datagram is the protocol's to repeat, not ours.
    send_bytes(control_.get(), text, size);
}

void HeadsetLink::run() {
    char text[256];
    size_t n = 0;
    while (running_) {
        double steady = steady_seconds();

        bool has_details, ping_now;
        int pairing, pairings;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            has_details = state_.has_details;
            ping_now = ping_soon_;
            ping_soon_ = false;
            pairing = pairing_;
            pairings = pairings_;
        }
        if (!has_details && steady >= next_hello_) {
            bool first = next_hello_ == 0;
            onlooker_encode_hello(first ? 1 : 0, text, sizeof text, &n);
            send_control(text, n);
            next_hello_ = steady + tuning::kHelloInterval;
            std::lock_guard<std::mutex> lock(mutex_);
            state_.hellos++;
        }
        if (ping_now || steady >= next_ping_) {
            onlooker_encode_ping(ping_id_, clock_.at(steady), pairing, pairings, text, sizeof text, &n);
            send_control(text, n);
            next_ping_ = steady + (ping_id_ < tuning::kPingFastCount ? tuning::kPingFastInterval : tuning::kPingInterval);
            ping_id_++;
            std::lock_guard<std::mutex> lock(mutex_);
            state_.pings++;
        }
        if (!video_ && steady >= next_connect_) {
            video_ = tcp_connect_start(video_address_);
            connecting_ = static_cast<bool>(video_);
            connect_deadline_ = steady + tuning::kVideoConnectTimeout;
            if (!video_) next_connect_ = steady + tuning::kVideoRetry;
        }
        if (connecting_ && steady >= connect_deadline_) close_video(steady);

        bool want_write;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            want_write = connecting_ ||
                         (video_ && (!current_.empty() || !video_queue_.empty() || !sound_queue_.empty()));
        }
        pollfd fds[3] = {{control_.get(), POLLIN, 0}, {waker_.fd(), POLLIN, 0}, {video_.get(), 0, 0}};
        nfds_t count = 2;
        if (video_) {
            fds[2].events = static_cast<short>(POLLIN | (want_write ? POLLOUT : 0));
            count = 3;
        }
        double wake = std::min({has_details ? steady + tuning::kLinkIdle : next_hello_, next_ping_,
                                video_ ? (connecting_ ? connect_deadline_ : steady + tuning::kLinkIdle) : next_connect_});
        int timeout = static_cast<int>(std::clamp((wake - steady) * 1000.0 + 1.0, 0.0, tuning::kLinkIdle * 1000.0));
        if (poll(fds, count, timeout) < 0 && errno != EINTR) break;

        if (fds[1].revents) waker_.drain();
        if (fds[0].revents & POLLIN) receive_control();
        if (count == 3 && fds[2].revents) video_step(fds[2].revents, steady_seconds());
    }
}

void HeadsetLink::receive_control() {
    char data[tuning::kMaxDatagram];
    for (;;) {
        ssize_t n = recv(control_.get(), data, sizeof data, 0);
        if (n < 0) return;   // nothing more, or the phone is not there yet (refused)
        double arrival = clock_.now();
        onlooker_message m;
        onlooker_status status = onlooker_message_decode(data, static_cast<size_t>(n), &m);
        std::lock_guard<std::mutex> lock(mutex_);
        if (status == ONLOOKER_ERROR_FORMAT) state_.bad_messages++;
        if (status != ONLOOKER_OK) continue;
        if (m.type == ONLOOKER_MESSAGE_INFO) {
            state_.infos++;
            if (m.has_lever && m.has_intr) state_.has_details = true;
            state_.takes_sound = m.sound != 0;
            state_.takes_depth = m.depth != 0;
            state_.no_hands = m.no_hands != 0;
        } else if (m.type == ONLOOKER_MESSAGE_PONG) {
            state_.pongs++;
            clock_sync_.add_pong(m.ts, m.pt, arrival);
        } else if (m.type == ONLOOKER_MESSAGE_POSE) {
            state_.poses++;
        } else {
            continue;   // a headset's message: not for us
        }
        if (static_cast<int>(inbox_.size()) >= tuning::kMessagesKept) {
            inbox_.pop_front();
            state_.messages_dropped++;
        }
        inbox_.emplace_back(m, arrival);
    }
}

void HeadsetLink::video_step(short events, double steady) {
    if (connecting_) {
        if (!(events & (POLLOUT | POLLERR | POLLHUP))) return;
        if (!connect_result(video_.get())) {
            close_video(steady);
            return;
        }
        connecting_ = false;
        written_ = 0;
        current_.clear();
        std::lock_guard<std::mutex> lock(mutex_);
        video_queue_.restart();
        sound_queue_.clear();
        state_.video_open = true;
        state_.video_connections++;
        return;
    }
    if (events & (POLLERR | POLLHUP)) {
        close_video(steady);
        return;
    }
    if (events & POLLIN) {
        // The phone writes nothing on this connection; readable means closed.
        char ignored[256];
        ssize_t n = recv(video_.get(), ignored, sizeof ignored, 0);
        if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
            close_video(steady);
            return;
        }
    }
    if (!(events & POLLOUT)) return;
    // Write until the socket is full. A packet is taken off its queue under
    // the lock and written outside it, whole, before the next is taken.
    // Sound goes first: its packets are small, and a key frame would hold
    // them back for long.
    for (;;) {
        if (current_.empty()) {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!sound_queue_.empty()) {
                current_ = std::move(sound_queue_.front());
                sound_queue_.pop_front();
                current_sound_ = true;
            } else if (video_queue_.pop(current_)) {
                current_sound_ = false;
            } else {
                return;
            }
            written_ = 0;
        }
        long n = send_bytes(video_.get(), current_.data() + written_, current_.size() - written_);
        if (n < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) close_video(steady);
            return;
        }
        written_ += static_cast<size_t>(n);
        if (written_ < current_.size()) return;
        size_t size = current_.size();
        current_.clear();
        written_ = 0;
        std::lock_guard<std::mutex> lock(mutex_);
        if (current_sound_) {
            state_.sound_sent++;
        } else {
            state_.video_sent++;
            state_.video_bytes += size;
        }
    }
}

void HeadsetLink::close_video(double steady) {
    video_.reset();
    connecting_ = false;
    written_ = 0;
    current_.clear();
    next_connect_ = steady + tuning::kVideoRetry;
    std::lock_guard<std::mutex> lock(mutex_);
    state_.video_open = false;
    video_queue_.restart();
    sound_queue_.clear();
}

}  // namespace onlooker::link
