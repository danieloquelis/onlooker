// Replays a session log from the spikes through the aligner, using only the
// C API, and compares what it produces with what the headset logged live.
//
// A log holds each QR reading as the headset saw it (`qr`), each phone
// message with the headset time it arrived (`pose`, `pong`, `info`, with
// `hr`), and what the live fit produced (`fit`, `lock`, `check`, `repair`).
// DESIGN.md, "Testing it without devices".
//
// The logs are in Unity's left-handed convention, the core is not. The
// replay converts the inputs as a Unity wrapper would, and converts what the
// aligner produces back, so every number here reads as it does in the log.
#pragma once

#include <string>
#include <vector>

#include "onlooker/onlooker.h"

namespace onlooker::replay {

// When the fit runs. The live headset ran it about once a second; the log
// shows the moments of the runs that did something (a `fit` or `repair`
// line), not the others.
enum class Rhythm {
    // Only at the logged moments: asked for a fit at the logged lock times,
    // does it give the logged values?
    Logged,
    // Once every `period` seconds through the whole log, in the phase of the
    // logged moments: does it decide to lock at the same moments on its own?
    Ticking,
};

struct Options {
    Rhythm rhythm = Rhythm::Ticking;
    double period = 1.0;
};

struct Result {
    std::string error;                    // empty when the log was read
    std::vector<onlooker_event> produced; // from the aligner, in the log's convention
    std::vector<onlooker_event> logged;   // read from the log, same layout
    int ticks = 0;
};

Result run(const std::string& path, const Options& options);

struct Tolerance {
    double degrees = 0.01;   // docs/PLAN.md, step 1
    double metres = 0.0001;
    double seconds = 0.01;   // a lock's time against the logged one
};

struct Comparison {
    bool pass = false;
    std::vector<std::string> lines;   // one per event, readable
    double worst_degrees = 0, worst_metres = 0;
};

// Event by event: the same kinds in the same order, and every value within
// the tolerance.
Comparison compare(const Result& result, const Tolerance& tolerance = {});

}  // namespace onlooker::replay
