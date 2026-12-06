// Replays a session log through the aligner and compares it with the live run.
//
//   onlooker_replay <session.jsonl> [--logged] [--period <seconds>]
//
// --logged runs the fit only at the moments the log shows it ran; the default
// runs it once a second on its own. Exit status 0 when every event matches.

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "replay.hpp"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <session.jsonl> [--logged] [--period <seconds>]\n", argv[0]);
        return 2;
    }
    onlooker::replay::Options options;
    for (int i = 2; i < argc; i++) {
        if (!std::strcmp(argv[i], "--logged")) options.rhythm = onlooker::replay::Rhythm::Logged;
        else if (!std::strcmp(argv[i], "--period") && i + 1 < argc) options.period = std::atof(argv[++i]);
        else {
            std::fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
    }
    auto result = onlooker::replay::run(argv[1], options);
    auto comparison = onlooker::replay::compare(result);
    std::printf("%s, fit %s (%d runs)\n", argv[1],
                options.rhythm == onlooker::replay::Rhythm::Logged ? "at the logged moments" : "once a second",
                result.ticks);
    for (const auto& line : comparison.lines) std::printf("  %s\n", line.c_str());
    std::printf("worst difference: %.5f degrees, %.4f mm\n%s\n", comparison.worst_degrees,
                comparison.worst_metres * 1000, comparison.pass ? "PASS" : "FAIL");
    return comparison.pass ? 0 : 1;
}
