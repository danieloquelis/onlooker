// The wire format of docs/PROTOCOL.md: the pairing URL, the control
// messages and the video packet header. The link seals these (link/secure).

#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>

#include "json.hpp"
#include "onlooker/onlooker.h"

namespace {

using onlooker::json::Value;

constexpr std::string_view kPairPrefix = "onlooker://pair";
constexpr float kDefaultQrMM = 50;   // PROTOCOL.md, "The pairing QR"

// Copies text and a nul into buffer. On a short buffer `written` gets the size needed.
onlooker_status deliver(const std::string& text, char* buffer, size_t capacity, size_t* written) {
    if (!buffer && capacity > 0) return ONLOOKER_ERROR_ARGUMENT;
    if (capacity < text.size() + 1) {
        if (written) *written = text.size() + 1;
        return ONLOOKER_ERROR_BUFFER;
    }
    std::memcpy(buffer, text.data(), text.size());
    buffer[text.size()] = 0;
    if (written) *written = text.size();
    return ONLOOKER_OK;
}

// The shortest text that reads back as the same float.
void append_float(std::string& out, float v) {
    if (!std::isfinite(v)) {
        out += "null";
        return;
    }
    char buffer[64];
    auto r = std::to_chars(buffer, buffer + sizeof buffer, v);
    out.append(buffer, r.ptr);
}

bool copy_text(std::string_view text, char* out, size_t capacity) {
    if (text.size() + 1 > capacity) return false;
    text.copy(out, text.size());
    out[text.size()] = 0;
    return true;
}

bool get_number(const Value& message, const char* name, double& out) {
    const Value* v = message.find(name);
    if (!v || !v->is_number()) return false;
    out = v->number;
    return true;
}

// Absent is fine (out keeps its value); present and not an integer is not.
bool get_int(const Value& message, const char* name, int& out, bool required) {
    const Value* v = message.find(name);
    if (!v) return !required;
    if (!v->is_number() || v->number != std::floor(v->number) || v->number < std::numeric_limits<int>::min() ||
        v->number > std::numeric_limits<int>::max())
        return false;
    out = static_cast<int>(v->number);
    return true;
}

bool get_floats(const Value& v, float* out, size_t n) {
    if (!v.is_array() || v.array.size() != n) return false;
    for (size_t i = 0; i < n; i++) {
        if (!v.array[i].is_number()) return false;
        out[i] = static_cast<float>(v.array[i].number);
    }
    return true;
}

template <typename F>
onlooker_status guarded(F&& f) {
    try {
        return f();
    } catch (...) {
        return ONLOOKER_ERROR_INTERNAL;
    }
}

}  // namespace

extern "C" {

const char* onlooker_version(void) { return ONLOOKER_VERSION_STRING; }

/* --------------------------------------------------------- the pairing QR */

onlooker_status onlooker_pair_url_parse(const char* url, onlooker_pair_info* out) {
    if (!url || !out) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        *out = onlooker_pair_info{};
        out->port = ONLOOKER_CONTROL_PORT;
        out->size_mm = kDefaultQrMM;
        std::string_view s(url);
        if (s.substr(0, kPairPrefix.size()) != kPairPrefix) return ONLOOKER_ERROR_FORMAT;
        s.remove_prefix(kPairPrefix.size());
        if (s.empty() || s[0] != '?') return ONLOOKER_ERROR_FORMAT;
        s.remove_prefix(1);
        bool have_host = false;
        while (!s.empty()) {
            size_t amp = s.find('&');
            std::string_view part = s.substr(0, amp);
            s = amp == std::string_view::npos ? std::string_view() : s.substr(amp + 1);
            size_t eq = part.find('=');
            if (eq == std::string_view::npos || eq == 0) continue;
            std::string_view key = part.substr(0, eq), value = part.substr(eq + 1);
            if (key == "h") {
                if (value.empty() || !copy_text(value, out->host, sizeof out->host)) return ONLOOKER_ERROR_FORMAT;
                have_host = true;
            } else if (key == "p") {
                int port = 0;
                auto r = std::from_chars(value.data(), value.data() + value.size(), port);
                if (r.ec != std::errc() || r.ptr != value.data() + value.size() || port < 1 || port > 65535)
                    return ONLOOKER_ERROR_FORMAT;
                out->port = port;
            } else if (key == "k") {
                if (!copy_text(value, out->key, sizeof out->key)) return ONLOOKER_ERROR_FORMAT;
            } else if (key == "s") {
                double size;
                if (!onlooker::json::parse_number(value, size) || !(size > 0)) return ONLOOKER_ERROR_FORMAT;
                out->size_mm = static_cast<float>(size);
            }
            // Unknown fields are ignored.
        }
        return have_host ? ONLOOKER_OK : ONLOOKER_ERROR_FORMAT;
    });
}

onlooker_status onlooker_pair_url_format(const onlooker_pair_info* info, char* buffer, size_t capacity,
                                         size_t* written) {
    if (!info || info->host[0] == 0 || info->port < 1 || info->port > 65535 || !(info->size_mm > 0))
        return ONLOOKER_ERROR_ARGUMENT;
    if (!memchr(info->host, 0, sizeof info->host) || !memchr(info->key, 0, sizeof info->key))
        return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        std::string s(kPairPrefix);
        s += "?h=";
        s += info->host;
        s += "&p=" + std::to_string(info->port);
        if (info->key[0]) {
            s += "&k=";
            s += info->key;
        }
        s += "&s=";
        append_float(s, info->size_mm);
        s += "&v=" + std::to_string(ONLOOKER_PROTOCOL_VERSION);
        return deliver(s, buffer, capacity, written);
    });
}

/* ------------------------------------------------------ control messages */

onlooker_status onlooker_message_decode(const char* data, size_t size, onlooker_message* out) {
    if (!data || !out) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        *out = onlooker_message{};
        Value m;
        if (!onlooker::json::parse(std::string_view(data, size), m) || m.type != Value::Type::Object)
            return ONLOOKER_ERROR_FORMAT;
        const Value* t = m.find("t");
        if (!t || !t->is_string()) return ONLOOKER_ERROR_FORMAT;
        const std::string& type = t->string;

        // Absent is 0; anything but a whole number is not a message.
        if (!get_int(m, "v", out->version, false)) return ONLOOKER_ERROR_FORMAT;
        if (type == "hello") {
            out->type = ONLOOKER_MESSAGE_HELLO;
            const Value* reset = m.find("reset");
            out->reset = reset && reset->type == Value::Type::Bool && reset->boolean ? 1 : 0;
            return ONLOOKER_OK;
        }
        if (type == "bye") {
            out->type = ONLOOKER_MESSAGE_BYE;
            const Value* forget = m.find("forget");
            out->forget = forget && forget->type == Value::Type::Bool && forget->boolean ? 1 : 0;
            return ONLOOKER_OK;
        }
        if (type == "ping" || type == "pong") {
            out->type = type == "ping" ? ONLOOKER_MESSAGE_PING : ONLOOKER_MESSAGE_PONG;
            if (!get_int(m, "id", out->id, true) || !get_number(m, "ts", out->ts)) return ONLOOKER_ERROR_FORMAT;
            if (type == "pong" && !get_number(m, "pt", out->pt)) return ONLOOKER_ERROR_FORMAT;
            if (type == "ping" && m.find("pa")) {
                // Optional; a value this version does not know is ignored.
                int pairing = 0, pairings = 0;
                if (get_int(m, "pa", pairing, false) && get_int(m, "pn", pairings, false) &&
                    pairing >= ONLOOKER_PAIRING_WAITING && pairing <= ONLOOKER_PAIRING_LOCKED && pairings >= 0) {
                    out->has_pairing = 1;
                    out->pairing = pairing;
                    out->pairings = pairings;
                }
            }
            if (type == "ping") {
                // Optional too: what this version cannot read is left out, not an error.
                const Value* world = m.find("pw");
                if (world && world->is_string() && world->string.size() <= ONLOOKER_ID_LENGTH)
                    copy_text(world->string, out->world, sizeof out->world);
                int drawing = 0;
                if (m.find("dr") && get_int(m, "dr", drawing, false) && (drawing == 0 || drawing == 1)) {
                    out->has_drawing = 1;
                    out->drawing = drawing;
                }
            }
            return ONLOOKER_OK;
        }
        if (type == "pose") {
            out->type = ONLOOKER_MESSAGE_POSE;
            const Value* p = m.find("p");
            const Value* q = m.find("q");
            float pv[3], qv[4];
            if (!get_number(m, "pt", out->pt) || !p || !q || !get_floats(*p, pv, 3) || !get_floats(*q, qv, 4))
                return ONLOOKER_ERROR_FORMAT;
            if (!get_int(m, "s", out->state, false) || !get_int(m, "e", out->epoch, false) ||
                !get_int(m, "k", out->key, false))
                return ONLOOKER_ERROR_FORMAT;
            // As sent: the wire's convention is the core's.
            for (int i = 0; i < 3; i++) out->position[i] = pv[i];
            for (int i = 0; i < 4; i++) out->rotation[i] = qv[i];
            return ONLOOKER_OK;
        }
        if (type == "info") {
            out->type = ONLOOKER_MESSAGE_INFO;
            get_number(m, "pt", out->pt);
            double qr;
            if (get_number(m, "qrMM", qr)) out->qr_mm = static_cast<float>(qr);
            if (const Value* model = m.find("model")) {
                if (!model->is_string()) return ONLOOKER_ERROR_FORMAT;
                // A name too long for the field is cut, not refused.
                std::string_view name = std::string_view(model->string).substr(0, sizeof out->model - 1);
                copy_text(name, out->model, sizeof out->model);
            }
            if (const Value* lever = m.find("lever")) {
                float l[3];
                if (!get_floats(*lever, l, 3)) return ONLOOKER_ERROR_FORMAT;
                // Sent in millimetres, in the phone camera's frame.
                for (int i = 0; i < 3; i++) out->lever[i] = l[i] / 1000;
                out->has_lever = 1;
            }
            if (const Value* intr = m.find("intr")) {
                if (!get_floats(*intr, out->intr, 6)) return ONLOOKER_ERROR_FORMAT;
                out->has_intr = 1;
            }
            int sound = 0;
            if (m.find("snd") && !get_int(m, "snd", sound, false)) return ONLOOKER_ERROR_FORMAT;
            out->sound = sound != 0;
            int depth = 0;
            if (m.find("dep") && !get_int(m, "dep", depth, false)) return ONLOOKER_ERROR_FORMAT;
            out->depth = depth != 0;
            int no_hands = 0;
            if (m.find("noh") && !get_int(m, "noh", no_hands, false)) return ONLOOKER_ERROR_FORMAT;
            out->no_hands = no_hands != 0;
            int wearer = 0;
            if (m.find("wr") && !get_int(m, "wr", wearer, false)) return ONLOOKER_ERROR_FORMAT;
            out->wearer = wearer != 0;
            if (const Value* world = m.find("w")) {
                if (!world->is_string() || world->string.size() > ONLOOKER_ID_LENGTH) return ONLOOKER_ERROR_FORMAT;
                copy_text(world->string, out->world, sizeof out->world);
            }
            return ONLOOKER_OK;
        }
        return ONLOOKER_NO_RESULT;   // a message this version does not know: ignore it
    });
}

onlooker_status onlooker_encode_hello(int reset, char* buffer, size_t capacity, size_t* written) {
    return guarded([&] {
        std::string s = "{\"t\":\"hello\",\"v\":" + std::to_string(ONLOOKER_PROTOCOL_VERSION);
        if (reset) s += ",\"reset\":true";
        s += "}";
        return deliver(s, buffer, capacity, written);
    });
}

onlooker_status onlooker_encode_bye(int forget, char* buffer, size_t capacity, size_t* written) {
    return guarded([&] {
        return deliver(forget ? "{\"t\":\"bye\",\"forget\":true}" : "{\"t\":\"bye\"}", buffer, capacity, written);
    });
}

onlooker_status onlooker_encode_ping(int id, double ts, int pairing, int pairings, const char* world, int drawing,
                                     char* buffer, size_t capacity, size_t* written) {
    if (!std::isfinite(ts) || pairing > ONLOOKER_PAIRING_LOCKED || (pairing >= 0 && pairings < 0))
        return ONLOOKER_ERROR_ARGUMENT;
    if (world && std::strlen(world) > ONLOOKER_ID_LENGTH) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        std::string s = "{\"t\":\"ping\",\"id\":" + std::to_string(id) + ",\"ts\":";
        onlooker::json::append_number(s, ts, 5);
        if (pairing >= 0) s += ",\"pa\":" + std::to_string(pairing) + ",\"pn\":" + std::to_string(pairings);
        if (world && world[0]) {
            s += ",\"pw\":";
            onlooker::json::append_string(s, world);
        }
        if (drawing >= 0) s += drawing ? ",\"dr\":1" : ",\"dr\":0";
        s += "}";
        return deliver(s, buffer, capacity, written);
    });
}

onlooker_status onlooker_encode_info(const char* model, float qr_mm, const float lever_mm[3], const float intr[6],
                                     int sound, int depth, int no_hands, int wearer, const char* world,
                                     double pt, char* buffer, size_t capacity, size_t* written) {
    if (!model || !lever_mm || !std::isfinite(pt)) return ONLOOKER_ERROR_ARGUMENT;
    if (world && std::strlen(world) > ONLOOKER_ID_LENGTH) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        std::string s = "{\"t\":\"info\",\"v\":" + std::to_string(ONLOOKER_PROTOCOL_VERSION) + ",\"model\":";
        onlooker::json::append_string(s, model);
        s += ",\"qrMM\":";
        append_float(s, qr_mm);
        s += ",\"lever\":[";
        for (int i = 0; i < 3; i++) {
            if (i) s += ',';
            append_float(s, lever_mm[i]);
        }
        s += ']';
        if (intr) {
            s += ",\"intr\":[";
            for (int i = 0; i < 6; i++) {
                if (i) s += ',';
                append_float(s, intr[i]);
            }
            s += ']';
        }
        if (sound) s += ",\"snd\":1";
        if (depth) s += ",\"dep\":1";
        if (no_hands) s += ",\"noh\":1";
        if (wearer) s += ",\"wr\":1";
        if (world && world[0]) {
            s += ",\"w\":";
            onlooker::json::append_string(s, world);
        }
        s += ",\"pt\":";
        onlooker::json::append_number(s, pt);
        s += '}';
        return deliver(s, buffer, capacity, written);
    });
}

onlooker_status onlooker_encode_pong(int id, double ts, double pt, char* buffer, size_t capacity, size_t* written) {
    if (!std::isfinite(ts) || !std::isfinite(pt)) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        std::string s = "{\"t\":\"pong\",\"id\":" + std::to_string(id) + ",\"ts\":";
        onlooker::json::append_number(s, ts);   // copied back as sent
        s += ",\"pt\":";
        onlooker::json::append_number(s, pt);
        s += '}';
        return deliver(s, buffer, capacity, written);
    });
}

onlooker_status onlooker_encode_pose(double pt, const float position[3], const float rotation[4], int state,
                                     int epoch, int key, char* buffer, size_t capacity, size_t* written) {
    if (!position || !rotation || !std::isfinite(pt)) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        // Five decimals for the time and position (10 microseconds, 10
        // micrometres), six for the rotation.
        std::string s = "{\"t\":\"pose\",\"pt\":";
        onlooker::json::append_number(s, pt, 5);
        s += ",\"p\":[";
        for (int i = 0; i < 3; i++) {
            if (i) s += ',';
            onlooker::json::append_number(s, position[i], 5);
        }
        s += "],\"q\":[";
        for (int i = 0; i < 4; i++) {
            if (i) s += ',';
            onlooker::json::append_number(s, rotation[i], 6);
        }
        s += "],\"s\":" + std::to_string(state) + ",\"e\":" + std::to_string(epoch) + ",\"k\":" + std::to_string(key) + "}";
        return deliver(s, buffer, capacity, written);
    });
}

/* ------------------------------------------------------- a kept pairing */

onlooker_status onlooker_pairing_record_write(const onlooker_pairing_record* r, char* buffer, size_t capacity,
                                              size_t* written) {
    if (!r || !memchr(r->pair.host, 0, sizeof r->pair.host) || !memchr(r->pair.key, 0, sizeof r->pair.key) ||
        !memchr(r->world, 0, sizeof r->world))
        return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        // Full precision: this is read back, not shown.
        std::string s = "{\"record\":\"onlooker pairing\",\"v\":1,\"h\":";
        onlooker::json::append_string(s, r->pair.host);
        s += ",\"p\":" + std::to_string(r->pair.port) + ",\"k\":";
        onlooker::json::append_string(s, r->pair.key);
        s += ",\"s\":";
        append_float(s, r->pair.size_mm);
        s += ",\"w\":";
        onlooker::json::append_string(s, r->world);
        s += ",\"heading\":";
        append_float(s, r->heading_degrees);
        s += ",\"scale\":";
        append_float(s, r->scale);
        s += ",\"offset\":[";
        for (int i = 0; i < 3; i++) {
            if (i) s += ',';
            append_float(s, r->offset[i]);
        }
        s += "],\"centre\":[";
        for (int i = 0; i < 3; i++) {
            if (i) s += ',';
            append_float(s, r->centre[i]);
        }
        s += "]}";
        return deliver(s, buffer, capacity, written);
    });
}

onlooker_status onlooker_pairing_record_read(const char* text, size_t size, onlooker_pairing_record* out) {
    if (!text || !out) return ONLOOKER_ERROR_ARGUMENT;
    return guarded([&] {
        *out = onlooker_pairing_record{};
        Value m;
        if (!onlooker::json::parse(std::string_view(text, size), m) || m.type != Value::Type::Object)
            return ONLOOKER_ERROR_FORMAT;
        const Value* kind = m.find("record");
        int version = 0;
        if (!kind || !kind->is_string() || kind->string != "onlooker pairing" || !get_int(m, "v", version, true) ||
            version != 1)
            return ONLOOKER_ERROR_FORMAT;
        const Value* host = m.find("h");
        const Value* key = m.find("k");
        const Value* world = m.find("w");
        const Value* offset = m.find("offset");
        const Value* centre = m.find("centre");
        double size_mm = 0, heading = 0, scale = 0;
        if (!host || !host->is_string() || !key || !key->is_string() || !world || !world->is_string() ||
            !offset || !centre || !get_int(m, "p", out->pair.port, true) || !get_number(m, "s", size_mm) ||
            !get_number(m, "heading", heading) || !get_number(m, "scale", scale) ||
            !get_floats(*offset, out->offset, 3) || !get_floats(*centre, out->centre, 3) ||
            !copy_text(host->string, out->pair.host, sizeof out->pair.host) ||
            !copy_text(key->string, out->pair.key, sizeof out->pair.key) ||
            !copy_text(world->string, out->world, sizeof out->world))
            return ONLOOKER_ERROR_FORMAT;
        if (host->string.empty() || key->string.empty() || world->string.empty() || out->pair.port < 1 ||
            out->pair.port > 65535 || !(size_mm > 0) || !(scale > 0))
            return ONLOOKER_ERROR_FORMAT;
        out->pair.size_mm = static_cast<float>(size_mm);
        out->heading_degrees = static_cast<float>(heading);
        out->scale = static_cast<float>(scale);
        return ONLOOKER_OK;
    });
}

/* ----------------------------------------------------------- video packets */

static void put16(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}
// The unit of a header's pose age. Protocol.
static constexpr double kPoseAgeUnit = 0.0001;   // seconds

static void put32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
static uint32_t get16(const uint8_t* p) { return p[0] | (static_cast<uint32_t>(p[1]) << 8); }
static uint32_t get32(const uint8_t* p) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v |= static_cast<uint32_t>(p[i]) << (8 * i);
    return v;
}

// The top bit of the codec's byte: the frame carries distances.
constexpr int kDistancesBit = 0x80;

onlooker_status onlooker_video_header_write(const onlooker_video_header* h, uint8_t out[ONLOOKER_VIDEO_HEADER_SIZE]) {
    if (!h || !out) return ONLOOKER_ERROR_ARGUMENT;
    if (h->kind < ONLOOKER_VIDEO_SETTINGS || h->kind > ONLOOKER_VIDEO_FRAME || h->codec < ONLOOKER_CODEC_H264 ||
        h->codec > ONLOOKER_CODEC_HEVC || h->width < 0 || h->width > 65535 || h->height < 0 || h->height > 65535 ||
        h->payload_size > ONLOOKER_VIDEO_MAX_PAYLOAD || !std::isfinite(h->timestamp))
        return ONLOOKER_ERROR_ARGUMENT;
    std::memcpy(out, "OLV1", 4);
    out[4] = static_cast<uint8_t>(h->kind);
    out[5] = static_cast<uint8_t>(h->codec | (h->distances ? kDistancesBit : 0));
    // How long before the timestamp the pose was taken, in tenths of a
    // millisecond; zero says nothing (PROTOCOL.md, "Packet").
    double age = (h->timestamp - h->pose_time) / kPoseAgeUnit;
    uint32_t units = std::isfinite(age) && age >= 0.5 && age < 65535.5 ? static_cast<uint32_t>(std::llround(age)) : 0;
    put16(out + 6, units);
    put16(out + 8, static_cast<uint32_t>(h->width));
    put16(out + 10, static_cast<uint32_t>(h->height));
    put32(out + 12, h->payload_size);
    uint64_t bits;
    std::memcpy(&bits, &h->timestamp, 8);
    put32(out + 16, static_cast<uint32_t>(bits));
    put32(out + 20, static_cast<uint32_t>(bits >> 32));
    return ONLOOKER_OK;
}

onlooker_status onlooker_video_header_read(const uint8_t in[ONLOOKER_VIDEO_HEADER_SIZE], onlooker_video_header* out) {
    if (!in || !out) return ONLOOKER_ERROR_ARGUMENT;
    *out = onlooker_video_header{};
    if (std::memcmp(in, "OLV1", 4) != 0 || in[4] > ONLOOKER_VIDEO_FRAME ||
        (in[5] & ~kDistancesBit) > ONLOOKER_CODEC_HEVC)
        return ONLOOKER_ERROR_FORMAT;
    uint32_t size = get32(in + 12);
    if (size > ONLOOKER_VIDEO_MAX_PAYLOAD) return ONLOOKER_ERROR_FORMAT;
    uint64_t bits = get32(in + 16) | (static_cast<uint64_t>(get32(in + 20)) << 32);
    double timestamp;
    std::memcpy(&timestamp, &bits, 8);
    if (!std::isfinite(timestamp)) return ONLOOKER_ERROR_FORMAT;
    out->kind = in[4];
    out->codec = in[5] & ~kDistancesBit;
    out->distances = (in[5] & kDistancesBit) != 0;
    out->width = static_cast<int>(get16(in + 8));
    out->height = static_cast<int>(get16(in + 10));
    out->payload_size = size;
    out->timestamp = timestamp;
    out->pose_time = timestamp - get16(in + 6) * kPoseAgeUnit;
    return ONLOOKER_OK;
}

onlooker_status onlooker_sound_header_write(const onlooker_sound_header* h, uint8_t out[ONLOOKER_VIDEO_HEADER_SIZE]) {
    if (!h || !out) return ONLOOKER_ERROR_ARGUMENT;
    if (h->channels < 1 || h->channels > 2 || h->rate < 1 || h->payload_size > ONLOOKER_VIDEO_MAX_PAYLOAD ||
        h->payload_size % (2u * static_cast<uint32_t>(h->channels)) != 0 || !std::isfinite(h->timestamp))
        return ONLOOKER_ERROR_ARGUMENT;
    std::memcpy(out, "OLV1", 4);
    out[4] = ONLOOKER_SOUND_KIND;
    out[5] = 0;   // the format: 16 bits with a sign, little-endian
    put16(out + 6, static_cast<uint32_t>(h->channels));
    put32(out + 8, static_cast<uint32_t>(h->rate));
    put32(out + 12, h->payload_size);
    uint64_t bits;
    std::memcpy(&bits, &h->timestamp, 8);
    put32(out + 16, static_cast<uint32_t>(bits));
    put32(out + 20, static_cast<uint32_t>(bits >> 32));
    return ONLOOKER_OK;
}

onlooker_status onlooker_sound_header_read(const uint8_t in[ONLOOKER_VIDEO_HEADER_SIZE], onlooker_sound_header* out) {
    if (!in || !out) return ONLOOKER_ERROR_ARGUMENT;
    *out = onlooker_sound_header{};
    if (std::memcmp(in, "OLV1", 4) != 0 || in[4] != ONLOOKER_SOUND_KIND || in[5] != 0) return ONLOOKER_ERROR_FORMAT;
    uint32_t channels = get16(in + 6), rate = get32(in + 8), size = get32(in + 12);
    if (channels < 1 || channels > 2 || rate < 1 || rate > 0x7fffffffu || size > ONLOOKER_VIDEO_MAX_PAYLOAD ||
        size % (2 * channels) != 0)
        return ONLOOKER_ERROR_FORMAT;
    uint64_t bits = get32(in + 16) | (static_cast<uint64_t>(get32(in + 20)) << 32);
    double timestamp;
    std::memcpy(&timestamp, &bits, 8);
    if (!std::isfinite(timestamp)) return ONLOOKER_ERROR_FORMAT;
    out->channels = static_cast<int>(channels);
    out->rate = static_cast<int>(rate);
    out->payload_size = size;
    out->timestamp = timestamp;
    return ONLOOKER_OK;
}

onlooker_status onlooker_wearer_packet_write(const onlooker_wearer* w, uint8_t out[ONLOOKER_WEARER_PACKET_SIZE]) {
    if (!w || !out) return ONLOOKER_ERROR_ARGUMENT;
    if (!std::isfinite(w->timestamp) || !std::isfinite(w->head[0]) || !std::isfinite(w->head[1]) ||
        !std::isfinite(w->head[2]))
        return ONLOOKER_ERROR_ARGUMENT;
    std::memcpy(out, "OLV1", 4);
    out[4] = ONLOOKER_WEARER_KIND;
    std::memset(out + 5, 0, 7);
    put32(out + 12, ONLOOKER_WEARER_PACKET_SIZE - ONLOOKER_VIDEO_HEADER_SIZE);
    uint64_t bits;
    std::memcpy(&bits, &w->timestamp, 8);
    put32(out + 16, static_cast<uint32_t>(bits));
    put32(out + 20, static_cast<uint32_t>(bits >> 32));
    for (int i = 0; i < 3; i++) {
        uint32_t f;
        std::memcpy(&f, &w->head[i], 4);
        put32(out + ONLOOKER_VIDEO_HEADER_SIZE + 4 * i, f);
    }
    return ONLOOKER_OK;
}

onlooker_status onlooker_wearer_packet_read(const uint8_t* in, size_t size, onlooker_wearer* out) {
    if (!in || !out) return ONLOOKER_ERROR_ARGUMENT;
    *out = onlooker_wearer{};
    if (size != ONLOOKER_WEARER_PACKET_SIZE || std::memcmp(in, "OLV1", 4) != 0 || in[4] != ONLOOKER_WEARER_KIND ||
        get32(in + 12) != ONLOOKER_WEARER_PACKET_SIZE - ONLOOKER_VIDEO_HEADER_SIZE)
        return ONLOOKER_ERROR_FORMAT;
    for (int i = 5; i < 12; i++)
        if (in[i] != 0) return ONLOOKER_ERROR_FORMAT;
    uint64_t bits = get32(in + 16) | (static_cast<uint64_t>(get32(in + 20)) << 32);
    double timestamp;
    std::memcpy(&timestamp, &bits, 8);
    if (!std::isfinite(timestamp)) return ONLOOKER_ERROR_FORMAT;
    float head[3];
    for (int i = 0; i < 3; i++) {
        uint32_t f = get32(in + ONLOOKER_VIDEO_HEADER_SIZE + 4 * i);
        std::memcpy(&head[i], &f, 4);
        if (!std::isfinite(head[i])) return ONLOOKER_ERROR_FORMAT;
    }
    out->timestamp = timestamp;
    std::copy(head, head + 3, out->head);
    return ONLOOKER_OK;
}

}  // extern "C"
