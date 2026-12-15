// The C API over the link.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <new>
#include <string>

#include "link/link.hpp"
#include "onlooker/onlooker.h"

struct onlooker_headset_link {
    std::unique_ptr<onlooker::link::HeadsetLink> link;
};

struct onlooker_phone_link {
    std::unique_ptr<onlooker::link::PhoneLink> link;
    std::mutex video_mutex;
    std::vector<uint8_t> video;   // the packet last given out
    std::mutex sound_mutex;
    std::vector<uint8_t> sound;   // the sound packet last given out
};

namespace {

void copy_text(const std::string& text, char* out, size_t capacity) {
    if (!out || capacity == 0) return;
    size_t n = std::min(text.size(), capacity - 1);
    std::memcpy(out, text.data(), n);
    out[n] = 0;
}

template <typename F>
onlooker_status guarded(F&& f) {
    try {
        return f();
    } catch (...) {
        return ONLOOKER_ERROR_INTERNAL;
    }
}

bool finite(const float* v, int n) {
    for (int i = 0; i < n; i++)
        if (!std::isfinite(v[i])) return false;
    return true;
}

int port_or(int port, int fallback) { return port == 0 ? fallback : port; }

}  // namespace

extern "C" {

// ---------------------------------------------------------------- headset

onlooker_status onlooker_headset_link_create(const onlooker_pair_info* pair, int video_port, double now,
                                             onlooker_headset_link** out, char* message, size_t capacity) {
    copy_text("", message, capacity);
    if (!out) return ONLOOKER_ERROR_ARGUMENT;
    *out = nullptr;
    if (!pair || !std::isfinite(now) || video_port < 0 || video_port > 65535) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        std::string host(pair->host, strnlen(pair->host, sizeof pair->host));
        sockaddr_in control, video;
        if (!onlooker::link::ipv4_address(host, pair->port, control) ||
            !onlooker::link::ipv4_address(host, port_or(video_port, ONLOOKER_VIDEO_PORT), video)) {
            copy_text("not an IPv4 address and port: " + host, message, capacity);
            return ONLOOKER_ERROR_NETWORK;
        }
        std::string error;
        auto link = onlooker::link::HeadsetLink::open(control, video, now, error);
        if (!link) {
            copy_text(error, message, capacity);
            return ONLOOKER_ERROR_NETWORK;
        }
        *out = new onlooker_headset_link{std::move(link)};
        return ONLOOKER_OK;
    });
}

void onlooker_headset_link_destroy(onlooker_headset_link* link) { delete link; }

onlooker_status onlooker_headset_link_next_message(onlooker_headset_link* link, double now, onlooker_message* out,
                                                   double* arrival) {
    if (!link || !out || !arrival || !std::isfinite(now)) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] { return link->link->next_message(now, *out, *arrival) ? ONLOOKER_OK : ONLOOKER_NO_RESULT; });
}

onlooker_status onlooker_headset_link_send_video(onlooker_headset_link* link, const uint8_t* packet, size_t size) {
    if (!link || !packet || size < ONLOOKER_VIDEO_HEADER_SIZE) return ONLOOKER_ERROR_ARGUMENT;
    onlooker_video_header h;
    if (onlooker_video_header_read(packet, &h) != ONLOOKER_OK || size != ONLOOKER_VIDEO_HEADER_SIZE + h.payload_size)
        return ONLOOKER_ERROR_FORMAT;
    return guarded([&] { return link->link->send_video(h.kind, packet, size) ? ONLOOKER_OK : ONLOOKER_NO_RESULT; });
}

onlooker_status onlooker_headset_link_get_state(onlooker_headset_link* link, onlooker_headset_link_state* out) {
    if (!link || !out) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        onlooker::link::HeadsetState s = link->link->state();
        *out = onlooker_headset_link_state{};
        out->has_details = s.has_details;
        out->video_open = s.video_open;
        out->clock_known = s.clock_known;
        out->clock_offset = s.clock_offset;
        out->round_trip = s.round_trip;
        out->hellos = s.hellos;
        out->pings = s.pings;
        out->pongs = s.pongs;
        out->infos = s.infos;
        out->poses = s.poses;
        out->messages_dropped = s.messages_dropped;
        out->bad_messages = s.bad_messages;
        out->video_connections = s.video_connections;
        out->video_sent = s.video_sent;
        out->video_bytes = s.video_bytes;
        out->video_dropped = s.video_dropped;
        out->takes_sound = s.takes_sound;
        out->takes_depth = s.takes_depth;
        out->no_hands = s.no_hands;
        out->sound_sent = s.sound_sent;
        out->sound_dropped = s.sound_dropped;
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_headset_link_send_sound(onlooker_headset_link* link, double now, double sample_time, int rate,
                                                 int channels, const float* samples, size_t frames) {
    if (!link || !samples || !std::isfinite(now) || !std::isfinite(sample_time) || rate < 1 || channels < 1 ||
        frames == 0 || frames > ONLOOKER_VIDEO_MAX_PAYLOAD / 4)
        return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        return link->link->send_sound(now, sample_time, rate, channels, samples, frames) ? ONLOOKER_OK
                                                                                         : ONLOOKER_NO_RESULT;
    });
}

onlooker_status onlooker_headset_link_set_sound_delay(onlooker_headset_link* link, double seconds) {
    if (!link || !std::isfinite(seconds) || seconds < 0 || seconds > 1) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        link->link->set_sound_delay(seconds);
        return ONLOOKER_OK;
    });
}

// ------------------------------------------------------------------ phone

onlooker_status onlooker_phone_link_create(int control_port, int video_port, double now, onlooker_phone_link** out,
                                           char* message, size_t capacity) {
    copy_text("", message, capacity);
    if (!out) return ONLOOKER_ERROR_ARGUMENT;
    *out = nullptr;
    if (control_port < 0 || control_port > 65535 || video_port < 0 || video_port > 65535 || !std::isfinite(now))
        return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        std::string error;
        auto link = onlooker::link::PhoneLink::open(port_or(control_port, ONLOOKER_CONTROL_PORT),
                                                    port_or(video_port, ONLOOKER_VIDEO_PORT), now, error);
        if (!link) {
            copy_text(error, message, capacity);
            return ONLOOKER_ERROR_NETWORK;
        }
        auto* handle = new onlooker_phone_link;
        handle->link = std::move(link);
        *out = handle;
        return ONLOOKER_OK;
    });
}

void onlooker_phone_link_destroy(onlooker_phone_link* link) { delete link; }

onlooker_status onlooker_phone_link_reopen(onlooker_phone_link* link) {
    if (!link) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        link->link->reopen_sockets();
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_phone_link_set_details(onlooker_phone_link* link, const onlooker_phone_details* d) {
    if (!link || !d) return ONLOOKER_ERROR_ARGUMENT;
    if (!std::isfinite(d->qr_mm) || d->qr_mm <= 0 || !finite(d->lever_mm, 3) || (d->has_intr && !finite(d->intr, 6)))
        return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        onlooker::link::PhoneDetails details;
        details.model.assign(d->model, strnlen(d->model, sizeof d->model));
        details.qr_mm = d->qr_mm;
        std::copy(d->lever_mm, d->lever_mm + 3, details.lever_mm);
        details.has_intr = d->has_intr != 0;
        if (details.has_intr) std::copy(d->intr, d->intr + 6, details.intr);
        details.takes_sound = d->takes_sound != 0;
        details.takes_depth = d->takes_depth != 0;
        details.no_hands = d->no_hands != 0;
        link->link->set_details(details);
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_phone_link_send_pose(onlooker_phone_link* link, double pt, const float position[3],
                                              const float rotation[4], int state, int epoch, int key) {
    if (!link || !position || !rotation || !std::isfinite(pt) || !finite(position, 3) || !finite(rotation, 4))
        return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        return link->link->send_pose(pt, position, rotation, state, epoch, key) ? ONLOOKER_OK : ONLOOKER_NO_RESULT;
    });
}

onlooker_status onlooker_phone_link_next_event(onlooker_phone_link* link, double now, onlooker_link_event* out) {
    if (!link || !out || !std::isfinite(now)) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        onlooker::link::LinkEvent e;
        if (!link->link->next_event(now, e)) return ONLOOKER_NO_RESULT;
        *out = onlooker_link_event{};
        out->kind = e.kind;
        out->reset = e.reset;
        copy_text(e.address, out->address, sizeof out->address);
        out->time = e.time;
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_phone_link_next_video(onlooker_phone_link* link, onlooker_video_header* header,
                                               const uint8_t** payload) {
    if (!link || !header || !payload) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        std::lock_guard<std::mutex> lock(link->video_mutex);
        if (!link->link->next_video(link->video)) return ONLOOKER_NO_RESULT;
        // Checked when it arrived.
        onlooker_video_header_read(link->video.data(), header);
        *payload = link->video.data() + ONLOOKER_VIDEO_HEADER_SIZE;
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_phone_link_next_sound(onlooker_phone_link* link, onlooker_sound_header* header,
                                               const uint8_t** payload) {
    if (!link || !header || !payload) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        std::lock_guard<std::mutex> lock(link->sound_mutex);
        if (!link->link->next_sound(link->sound)) return ONLOOKER_NO_RESULT;
        // Checked when it arrived.
        onlooker_sound_header_read(link->sound.data(), header);
        *payload = link->sound.data() + ONLOOKER_VIDEO_HEADER_SIZE;
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_headset_link_set_pairing(onlooker_headset_link* link, int pairing, int pairings) {
    if (!link || pairing < ONLOOKER_PAIRING_WAITING || pairing > ONLOOKER_PAIRING_LOCKED || pairings < 0)
        return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        link->link->set_pairing(pairing, pairings);
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_phone_link_get_state(onlooker_phone_link* link, onlooker_phone_link_state* out) {
    if (!link || !out) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        onlooker::link::PhoneState s = link->link->state();
        *out = onlooker_phone_link_state{};
        out->headset_known = s.headset_known;
        copy_text(s.headset, out->headset, sizeof out->headset);
        out->video_open = s.video_open;
        out->pairing_known = s.pairing_known;
        out->pairing = s.pairing;
        out->pairings = s.pairings;
        out->hellos = s.hellos;
        out->pings = s.pings;
        out->poses_sent = s.poses_sent;
        out->bad_messages = s.bad_messages;
        out->video_connections = s.video_connections;
        out->video_packets = s.video_packets;
        out->video_bytes = s.video_bytes;
        out->video_dropped = s.video_dropped;
        out->bad_packets = s.bad_packets;
        out->sound_packets = s.sound_packets;
        out->sound_dropped = s.sound_dropped;
        out->sockets_reopened = s.sockets_reopened;
        return ONLOOKER_OK;
    });
}

}  // extern "C"
