#include "replay.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <memory>

#include "json.hpp"

namespace onlooker::replay {

namespace {

using json::Value;

struct Input {
    enum class Kind { Message, Qr, QrSize, Tick };
    Kind kind;
    double time;
    size_t order;          // position in the log, to keep ties in log order
    std::string text;      // Message: the raw datagram
    onlooker_qr_reading qr{};
    float size_mm = 0;
};

double number(const Value& v, const char* key, double fallback = 0) {
    const Value* x = v.find(key);
    return x && x->is_number() ? x->number : fallback;
}

void floats(const Value& v, const char* key, float* out, size_t n) {
    const Value* x = v.find(key);
    for (size_t i = 0; i < n; i++)
        out[i] = x && x->is_array() && i < x->array.size() ? static_cast<float>(x->array[i].number) : 0.0f;
}

// The spike logs were written by a Unity app with MR Utility Kit, so they are
// not in the core's convention. These are the conversions a Unity wrapper
// makes at the C API (onlooker.h); the replay makes them on the way in, and
// the other way round on what the aligner produces, so the numbers printed
// are the ones the log and spikes/FINDINGS.md show.

// Unity is left-handed: z changes sign.
void position_from_unity(float v[3]) { v[2] = -v[2]; }
void rotation_from_unity(float q[4]) {
    q[0] = -q[0];
    q[1] = -q[1];
}

// MR Utility Kit gives a QR code x to the left as its reader sees it, y to
// its top, z out of its face (spike 4, run 2). After the flip, the core's
// axes for a code are those turned half a turn about the code's top:
// q * (0, 1, 0, 0).
void qr_axes_from_mruk(float q[4]) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    q[0] = -z;
    q[1] = w;
    q[2] = x;
    q[3] = -y;
}

// An event from the aligner, written the way the spike wrote its log: a
// heading has the opposite sign in a left-handed convention.
void to_log_convention(onlooker_event& e) {
    e.heading_degrees = -e.heading_degrees;
    position_from_unity(e.offset);
    position_from_unity(e.centre);
    position_from_unity(e.seen);
    position_from_unity(e.predicted);
}

// A logged fit, lock, check or repair, in the C API's event layout.
onlooker_event logged_event(const Value& v, const std::string& t) {
    onlooker_event e{};
    e.time = number(v, "ht");
    if (t == "fit" || t == "lock") {
        e.kind = t == "fit" ? ONLOOKER_EVENT_FIT : ONLOOKER_EVENT_LOCK;
        e.heading_degrees = static_cast<float>(number(v, "heading"));
        floats(v, "offset", e.offset, 3);
        e.error = static_cast<float>(number(v, "rms"));
        e.span = static_cast<float>(number(v, "span"));
        e.doubt = static_cast<float>(number(v, "doubt"));
        e.delay = static_cast<float>(number(v, "delay"));
        const Value* from = v.find("from");
        e.from = !from ? ONLOOKER_HEADING_NONE
                 : from->string == "orientation" ? ONLOOKER_HEADING_ORIENTATION
                                                 : ONLOOKER_HEADING_POSITIONS;
        const Value* only = v.find("offsetOnly");
        e.offset_only = only && only->boolean ? 1 : 0;
        if (t == "fit") {
            e.points = static_cast<int>(number(v, "n"));
            e.used = static_cast<int>(number(v, "used"));
        } else {
            e.used = static_cast<int>(number(v, "n"));   // the live lock line logs the points kept
            floats(v, "centre", e.centre, 3);
        }
    } else if (t == "check") {
        e.kind = ONLOOKER_EVENT_CHECK;
        e.check_error = static_cast<float>(number(v, "err"));
        e.distance = static_cast<float>(number(v, "dist"));
        const Value* arrival = v.find("new");
        e.arrival = arrival && arrival->boolean ? 1 : 0;
        floats(v, "c", e.seen, 3);
        floats(v, "pred", e.predicted, 3);
    } else {
        e.kind = ONLOOKER_EVENT_REPAIR;
    }
    return e;
}

const char* kind_name(int kind) {
    switch (kind) {
        case ONLOOKER_EVENT_FIT: return "fit";
        case ONLOOKER_EVENT_LOCK: return "lock";
        case ONLOOKER_EVENT_CHECK: return "check";
        default: return "repair";
    }
}

double distance(const float a[3], const float b[3]) {
    double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}

std::string format(const char* f, ...) __attribute__((format(printf, 1, 2)));
std::string format(const char* f, ...) {
    char buffer[512];
    va_list args;
    va_start(args, f);
    std::vsnprintf(buffer, sizeof buffer, f, args);
    va_end(args);
    return buffer;
}

}  // namespace

Result run(const std::string& path, const Options& options) {
    Result result;
    std::ifstream file(path);
    if (!file) {
        result.error = "cannot open " + path;
        return result;
    }

    std::vector<Input> inputs;
    std::vector<double> anchors;   // moments the live fit ran and did something
    double first = HUGE_VAL, last = -HUGE_VAL;
    std::string line;
    size_t order = 0;
    while (std::getline(file, line)) {
        order++;
        if (line.empty() || line[0] != '{') continue;
        Value v;
        if (!json::parse(line, v)) continue;
        const Value* tv = v.find("t");
        if (!tv || !tv->is_string()) continue;
        const std::string& t = tv->string;

        if (t == "pose" || t == "pong" || t == "info") {
            Input in{Input::Kind::Message, number(v, "hr"), order, line};
            inputs.push_back(std::move(in));
        } else if (t == "qr") {
            Input in{Input::Kind::Qr, number(v, "ht"), order, {}};
            in.qr.time = in.time;
            floats(v, "c", in.qr.centre, 3);
            position_from_unity(in.qr.centre);
            floats(v, "r", in.qr.rotation, 4);
            rotation_from_unity(in.qr.rotation);
            qr_axes_from_mruk(in.qr.rotation);
            in.qr.has_rotation = 1;
            in.qr.has_capture_time = 0;   // the Quest gave none
            in.qr.width = static_cast<float>(number(v, "w"));
            in.qr.head_turn = static_cast<float>(number(v, "hw"));
            in.qr.head_travel = static_cast<float>(number(v, "hv"));
            inputs.push_back(std::move(in));
        } else if (t == "pair") {
            Input in{Input::Kind::QrSize, number(v, "ht"), order, {}};
            in.size_mm = static_cast<float>(number(v, "s", 50));
            inputs.push_back(std::move(in));
        } else if (t == "fit" || t == "lock" || t == "check" || t == "repair") {
            onlooker_event e = logged_event(v, t);
            result.logged.push_back(e);
            if ((t == "fit" && !e.offset_only) || t == "repair") anchors.push_back(e.time);
            continue;
        } else {
            continue;
        }
        first = std::min(first, inputs.back().time);
        last = std::max(last, inputs.back().time);
    }
    if (inputs.empty()) {
        result.error = "no inputs in " + path;
        return result;
    }

    // The moments the fit runs.
    std::sort(anchors.begin(), anchors.end());
    std::vector<double> ticks;
    if (options.rhythm == Rhythm::Logged) {
        ticks = anchors;
    } else {
        double previous = first;
        for (double a : anchors) {
            for (double t = a; t > previous + 1e-6; t -= options.period) ticks.push_back(t);
            previous = a;
        }
        for (double t = previous + options.period; t <= last; t += options.period) ticks.push_back(t);
        std::sort(ticks.begin(), ticks.end());
    }
    for (double t : ticks) inputs.push_back({Input::Kind::Tick, t, SIZE_MAX, {}});
    result.ticks = static_cast<int>(ticks.size());

    // In time order; at the same time, log order, then the fit.
    std::stable_sort(inputs.begin(), inputs.end(), [](const Input& a, const Input& b) {
        return a.time != b.time ? a.time < b.time : a.order < b.order;
    });

    std::unique_ptr<onlooker_aligner, void (*)(onlooker_aligner*)> aligner(nullptr, onlooker_aligner_destroy);
    {
        onlooker_aligner* a = nullptr;
        onlooker_tracker_profile profile;
        onlooker_tracker_profile_quest3(&profile);   // both logs are from a Quest 3
        if (onlooker_aligner_create(&profile, &a) != ONLOOKER_OK) {
            result.error = "cannot create the aligner";
            return result;
        }
        aligner.reset(a);
    }
    onlooker_aligner* a = aligner.get();

    for (const Input& in : inputs) {
        // A reading is matched with the poses and pongs that had arrived
        // 0.15 s after it, as on the headset.
        onlooker_aligner_match(a, in.time);
        switch (in.kind) {
            case Input::Kind::Message: {
                onlooker_message m;
                if (onlooker_message_decode(in.text.data(), in.text.size(), &m) == ONLOOKER_OK)
                    onlooker_aligner_add_message(a, &m, in.time);
                break;
            }
            case Input::Kind::Qr: onlooker_aligner_add_qr(a, &in.qr, nullptr); break;
            case Input::Kind::QrSize: onlooker_aligner_set_qr_size(a, in.size_mm); break;
            case Input::Kind::Tick: onlooker_aligner_solve(a, in.time); break;
        }
        onlooker_event e;
        while (onlooker_aligner_next_event(a, &e) == ONLOOKER_OK) {
            to_log_convention(e);
            result.produced.push_back(e);
        }
    }
    return result;
}

Comparison compare(const Result& r, const Tolerance& tol) {
    Comparison c;
    c.pass = r.error.empty();
    if (!r.error.empty()) c.lines.push_back(r.error);
    size_t n = std::max(r.produced.size(), r.logged.size());
    for (size_t i = 0; i < n; i++) {
        if (i >= r.produced.size() || i >= r.logged.size()) {
            const onlooker_event& e = i < r.produced.size() ? r.produced[i] : r.logged[i];
            c.lines.push_back(format("FAIL %s at %.3f s %s", kind_name(e.kind), e.time,
                                     i < r.produced.size() ? "produced, not logged" : "logged, not produced"));
            c.pass = false;
            continue;
        }
        const onlooker_event& p = r.produced[i];
        const onlooker_event& g = r.logged[i];
        if (p.kind != g.kind) {
            c.lines.push_back(format("FAIL produced %s at %.3f s, logged %s at %.3f s", kind_name(p.kind), p.time,
                                     kind_name(g.kind), g.time));
            c.pass = false;
            continue;
        }
        bool ok = true;
        std::string text;
        if (p.kind == ONLOOKER_EVENT_FIT || p.kind == ONLOOKER_EVENT_LOCK) {
            double dh = std::fabs(p.heading_degrees - g.heading_degrees);
            double dof = distance(p.offset, g.offset);
            c.worst_degrees = std::max(c.worst_degrees, dh);
            c.worst_metres = std::max(c.worst_metres, dof);
            ok = dh <= tol.degrees && dof <= tol.metres && p.used == g.used && p.offset_only == g.offset_only;
            if (p.kind == ONLOOKER_EVENT_FIT) {
                ok = ok && p.points == g.points && (p.offset_only || p.from == g.from);
            } else {
                double dc = distance(p.centre, g.centre);
                c.worst_metres = std::max(c.worst_metres, dc);
                ok = ok && p.from == g.from && dc <= tol.metres && std::fabs(p.time - g.time) <= tol.seconds;
            }
            text = format("%-6s at %7.2f s (logged %7.2f): heading %9.4f, logged %9.4f, difference %+.4f degrees; "
                          "offset off by %.3f mm; %d points used, logged %d%s",
                          kind_name(p.kind), p.time, g.time, p.heading_degrees, g.heading_degrees,
                          p.heading_degrees - g.heading_degrees, dof * 1000, p.used, g.used,
                          p.offset_only ? "; offset only" : "");
        } else if (p.kind == ONLOOKER_EVENT_CHECK) {
            double de = std::fabs(p.check_error - g.check_error);
            double dd = std::fabs(p.distance - g.distance);
            c.worst_metres = std::max({c.worst_metres, de, dd});
            ok = de <= tol.metres && dd <= tol.metres && p.arrival == g.arrival && p.time == g.time;
            text = format("check  at %7.2f s: error %6.2f mm, logged %6.2f mm; %.3f m from pairing, logged %.3f m%s",
                          p.time, p.check_error * 1000, g.check_error * 1000, p.distance, g.distance,
                          p.arrival ? "; arrival" : "");
        } else {
            ok = std::fabs(p.time - g.time) <= tol.seconds;
            text = format("repair at %7.2f s (logged %7.2f)", p.time, g.time);
        }
        c.lines.push_back((ok ? "ok   " : "FAIL ") + text);
        c.pass = c.pass && ok;
    }
    return c;
}

}  // namespace onlooker::replay
