// The check that ends step 1 of the first release (docs/PLAN.md): replaying
// a real session log through the new solver gives what the headset logged.
//
// take1.jsonl (spike 5): first heading -35.83 degrees, a re-scan 2.05 m away
// with an error of 47.1 mm, second heading -36.78 degrees. The pass mark is
// 0.01 degrees and 0.1 mm against the live values, on every fit, lock and
// check in the log. run3.jsonl (spike 4) was made by the same rules and is
// held to the same mark.

#include <cstdio>

#include "replay.hpp"
#include "test.hpp"

namespace {

const char* kTake1 = ONLOOKER_SPIKES "/05-hardware-encode/Captures/take1.jsonl";
const char* kRun3 = ONLOOKER_SPIKES "/04-first-picture/Captures/run3.jsonl";

void replay_matches(const char* path, onlooker::replay::Rhythm rhythm) {
    onlooker::replay::Options options;
    options.rhythm = rhythm;
    auto result = onlooker::replay::run(path, options);
    CHECK(result.error.empty());
    auto c = onlooker::replay::compare(result);
    if (!c.pass)
        for (const auto& line : c.lines) std::printf("    %s\n", line.c_str());
    CHECK(c.pass);
    CHECK(c.worst_degrees <= 0.01);
    CHECK(c.worst_metres <= 0.0001);
}

const onlooker_event* nth(const std::vector<onlooker_event>& events, int kind, int n) {
    for (const auto& e : events)
        if (e.kind == kind && n-- == 0) return &e;
    return nullptr;
}

}  // namespace

TEST(replay, take1_at_the_logged_moments) { replay_matches(kTake1, onlooker::replay::Rhythm::Logged); }

TEST(replay, take1_once_a_second) { replay_matches(kTake1, onlooker::replay::Rhythm::Ticking); }

TEST(replay, take1_numbers_of_the_plan) {
    auto result = onlooker::replay::run(kTake1, {});
    const onlooker_event* first = nth(result.produced, ONLOOKER_EVENT_LOCK, 0);
    const onlooker_event* second = nth(result.produced, ONLOOKER_EVENT_LOCK, 1);
    const onlooker_event* rescan = nullptr;
    for (const auto& e : result.produced)
        if (e.kind == ONLOOKER_EVENT_CHECK && e.arrival && e.distance > 1) {
            rescan = &e;
            break;
        }
    CHECK(first && second && rescan);
    if (!first || !second || !rescan) return;
    CHECK_NEAR(first->heading_degrees, -35.83273, 0.01);
    CHECK_NEAR(rescan->check_error, 0.04714, 0.0001);
    CHECK_NEAR(rescan->distance, 2.05109, 0.0001);
    CHECK_NEAR(second->heading_degrees, -36.77607, 0.01);
    CHECK(first->from == ONLOOKER_HEADING_ORIENTATION && second->from == ONLOOKER_HEADING_ORIENTATION);
}

TEST(replay, run3_at_the_logged_moments) { replay_matches(kRun3, onlooker::replay::Rhythm::Logged); }

TEST(replay, run3_once_a_second) { replay_matches(kRun3, onlooker::replay::Rhythm::Ticking); }
