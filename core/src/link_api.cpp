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

namespace {

const char kNoCipher[] = "no cipher: this core is built without its own, and none was handed in";
const char kNoKeys[] = "the cipher made no keys";

onlooker_status headset_create(const onlooker_pair_info* pair, int video_port, double now, bool resumed,
                               const onlooker_cipher* given, onlooker_headset_link** out, char* message,
                               size_t capacity) {
    copy_text("", message, capacity);
    if (!out) return ONLOOKER_ERROR_ARGUMENT;
    *out = nullptr;
    if (!pair || !std::isfinite(now) || video_port < 0 || video_port > 65535) return ONLOOKER_ERROR_ARGUMENT;
    std::string key(pair->key, strnlen(pair->key, sizeof pair->key));
    if (key.empty()) {
        copy_text("no key in the pairing: the link needs the QR's k", message, capacity);
        return ONLOOKER_ERROR_ARGUMENT;
    }
    onlooker::link::Cipher cipher(given);
    if (!cipher.valid()) {
        copy_text(kNoCipher, message, capacity);
        return ONLOOKER_ERROR_UNSUPPORTED;
    }
    return guarded([&] {
        onlooker::link::Keys keys = onlooker::link::derive_keys(cipher, key);
        if (!keys.valid) {
            copy_text(kNoKeys, message, capacity);
            return ONLOOKER_ERROR_INTERNAL;
        }
        std::string host(pair->host, strnlen(pair->host, sizeof pair->host));
        sockaddr_in control, video;
        if (!onlooker::link::ipv4_address(host, pair->port, control) ||
            !onlooker::link::ipv4_address(host, port_or(video_port, ONLOOKER_VIDEO_PORT), video)) {
            copy_text("not an IPv4 address and port: " + host, message, capacity);
            return ONLOOKER_ERROR_NETWORK;
        }
        std::string error;
        auto link = onlooker::link::HeadsetLink::open(control, video, cipher, keys, resumed, now, error);
        if (!link) {
            copy_text(error, message, capacity);
            return ONLOOKER_ERROR_NETWORK;
        }
        *out = new onlooker_headset_link{std::move(link)};
        return ONLOOKER_OK;
    });
}

}  // namespace

const onlooker_cipher* onlooker_cipher_builtin(void) { return onlooker::link::builtin_cipher(); }

onlooker_status onlooker_headset_link_create(const onlooker_pair_info* pair, int video_port, double now,
                                             const onlooker_cipher* cipher, onlooker_headset_link** out,
                                             char* message, size_t capacity) {
    return headset_create(pair, video_port, now, false, cipher, out, message, capacity);
}

onlooker_status onlooker_headset_link_create_resumed(const onlooker_pair_info* pair, int video_port, double now,
                                                     const onlooker_cipher* cipher, onlooker_headset_link** out,
                                                     char* message, size_t capacity) {
    return headset_create(pair, video_port, now, true, cipher, out, message, capacity);
}

onlooker_status onlooker_headset_link_send_bye(onlooker_headset_link* link, int forget) {
    if (!link) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        link->link->send_bye(forget != 0);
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
        out->lost = s.lost;
        out->phone_sessions = s.phone_sessions;
        copy_text(s.world, out->world, sizeof out->world);
        out->bye = s.bye;
        out->bye_forget = s.bye_forget;
        out->unopened = s.unopened;
        out->old_version = s.old_version;
        out->takes_wearer = s.takes_wearer;
        out->wearer_sent = s.wearer_sent;
        out->wearer_dropped = s.wearer_dropped;
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_headset_link_send_wearer(onlooker_headset_link* link, const onlooker_wearer* wearer) {
    if (!link || !wearer || !std::isfinite(wearer->timestamp) || !finite(wearer->head, 3))
        return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] { return link->link->send_wearer(*wearer) ? ONLOOKER_OK : ONLOOKER_NO_RESULT; });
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

onlooker_status onlooker_phone_link_create(int control_port, int video_port, double now,
                                           const onlooker_cipher* given, onlooker_phone_link** out, char* message,
                                           size_t capacity) {
    copy_text("", message, capacity);
    if (!out) return ONLOOKER_ERROR_ARGUMENT;
    *out = nullptr;
    if (control_port < 0 || control_port > 65535 || video_port < 0 || video_port > 65535 || !std::isfinite(now))
        return ONLOOKER_ERROR_ARGUMENT;
    onlooker::link::Cipher cipher(given);
    if (!cipher.valid()) {
        copy_text(kNoCipher, message, capacity);
        return ONLOOKER_ERROR_UNSUPPORTED;
    }
    return guarded([&] {
        std::string error;
        auto link = onlooker::link::PhoneLink::open(port_or(control_port, ONLOOKER_CONTROL_PORT),
                                                    port_or(video_port, ONLOOKER_VIDEO_PORT), cipher, now, error);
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
        details.takes_wearer = d->takes_wearer != 0;
        details.world.assign(d->world, strnlen(d->world, sizeof d->world));
        link->link->set_details(details);
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_phone_link_set_key(onlooker_phone_link* link, const char* key) {
    if (!link || !key || !key[0] || std::strlen(key) > 64) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        return link->link->set_key(key) ? ONLOOKER_OK : ONLOOKER_ERROR_INTERNAL;
    });
}

onlooker_status onlooker_phone_link_send_bye(onlooker_phone_link* link, int forget) {
    if (!link) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] { return link->link->send_bye(forget != 0) ? ONLOOKER_OK : ONLOOKER_NO_RESULT; });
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
        out->forget = e.forget;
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

onlooker_status onlooker_phone_link_next_wearer(onlooker_phone_link* link, onlooker_wearer* out) {
    if (!link || !out) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] { return link->link->next_wearer(*out) ? ONLOOKER_OK : ONLOOKER_NO_RESULT; });
}

onlooker_status onlooker_headset_link_set_pairing(onlooker_headset_link* link, int pairing, int pairings,
                                                  const char* world) {
    if (!link || pairing < ONLOOKER_PAIRING_WAITING || pairing > ONLOOKER_PAIRING_LOCKED || pairings < 0 ||
        (world && strnlen(world, ONLOOKER_ID_LENGTH + 1) > ONLOOKER_ID_LENGTH))
        return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        link->link->set_pairing(pairing, pairings, world ? world : "");
        return ONLOOKER_OK;
    });
}

onlooker_status onlooker_headset_link_set_drawing(onlooker_headset_link* link, int drawing) {
    if (!link) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        link->link->set_drawing(drawing != 0);
        return ONLOOKER_OK;
    });
}

// ------------------------------------------------- what the phone shows

int onlooker_phone_lined_up(const onlooker_phone_link_state* link, const char* world) {
    if (!link || !world || !world[0]) return 0;
    if (!link->headset_known || link->lost || !link->pairing_known) return 0;
    return std::strncmp(link->pairing_world, world, sizeof link->pairing_world) == 0 ? 1 : 0;
}

// PROTOCOL.md, "What the phone shows": the first row that fits. Facts
// only; a time is not one of them.
onlooker_phone_stage onlooker_phone_stage_of(const onlooker_phone_facts* facts,
                                             const onlooker_phone_link_state* link, const char* world) {
    if (!facts || !link || !world || !facts->paired) return ONLOOKER_PHONE_CODE;
    if (facts->finding_room) return ONLOOKER_PHONE_FINDING_ROOM;
    bool there = link->headset_known && !link->lost;
    if (there && link->pairing_known && !onlooker_phone_lined_up(link, world)) return ONLOOKER_PHONE_NOT_LINED_UP;
    // Pictures arriving are a fact; "not drawing" is only what was said.
    if (facts->pictures) return ONLOOKER_PHONE_RECEIVING;
    if (!there || link->drawing == 0) return ONLOOKER_PHONE_HEADSET_AWAY;
    return ONLOOKER_PHONE_CONNECTING;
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
        copy_text(s.pairing_world, out->pairing_world, sizeof out->pairing_world);
        out->drawing = s.drawing;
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
        out->wearer_packets = s.wearer_packets;
        out->wearer_dropped = s.wearer_dropped;
        out->sockets_reopened = s.sockets_reopened;
        out->has_key = s.has_key;
        out->lost = s.lost;
        out->headset_sessions = s.headset_sessions;
        out->unopened = s.unopened;
        out->old_version = s.old_version;
        out->old_headset = s.old_headset;
        out->video_refused = s.video_refused;
        return ONLOOKER_OK;
    });
}

}  // extern "C"
