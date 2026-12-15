// What the aligner must be told about the headset's QR tracker.
//
// These limits depend on the device that reads the QR code: how exact its
// readings are, how late they arrive, and how much head movement spoils
// them. They are not rules of the fit. A new headset gets its own profile,
// measured on that headset as the Quest 3's was.
//
// The thresholds that hold for any device are in tuning.hpp.
#pragma once

#include "tuning.hpp"

namespace onlooker {

struct TrackerProfile {
    // A reading whose measured width differs from the stated size by more
    // than this fraction is dropped.
    double max_width_error = 0;
    // A reading taken while the head moved faster than this, at any moment of
    // the last tuning::kHeadWindow, is dropped.
    double max_head_turn = 0;      // degrees a second
    double max_head_travel = 0;    // metres a second

    // How late a reading without a capture time may be. The fit tries
    // delay_first, delay_first + delay_step, ... (delay_count values) and
    // keeps the one that makes the points agree best. It starts at index
    // delay_start. Readings that carry a capture time skip this.
    double delay_first = 0;        // seconds
    double delay_step = 0;         // seconds
    int delay_count = 1;           // 1 to tuning::kMaxDelays
    int delay_start = 0;

    // The heading from the code's rotation. A reading whose code leans more
    // than max_tilt against gravity is dropped; the readings must agree
    // within max_scatter; the result is taken as unsure by orientation_doubt.
    double max_tilt = 0;           // degrees
    double max_scatter = 0;        // degrees
    double orientation_doubt = 0;  // degrees

    double delay(int index) const { return delay_first + index * delay_step; }

    bool valid() const {
        return max_width_error > 0 && max_head_turn > 0 && max_head_travel > 0 &&
               delay_count >= 1 && delay_count <= tuning::kMaxDelays &&
               delay_start >= 0 && delay_start < delay_count && delay_first >= 0 &&
               (delay_count == 1 || delay_step > 0) &&
               max_tilt > 0 && max_scatter > 0 && orientation_doubt > 0;
    }
};

// Meta Quest 3, QR codes read by its system tracker (Horizon OS v210), a
// 50 mm code on a phone screen. The only profile measured so far.
inline TrackerProfile quest3_profile() {
    TrackerProfile p;
    // Readings with the wrong width were at the wrong distance: 41% of all
    // readings in one measured run.
    p.max_width_error = 0.03;
    // A reading is up to 0.3 s old, so the head must have been slow for a while.
    p.max_head_turn = 15.0;
    p.max_head_travel = 0.05;
    // Readings carry no capture time. They were measured 100 to 260 ms late,
    // different from run to run: 0 to 0.40 s in steps of 0.04, starting
    // at 0.16.
    p.delay_first = 0;
    p.delay_step = 0.04;
    p.delay_count = 11;
    p.delay_start = 4;
    // Measured: the heading from the code's rotation was 0.1 to 1.7 degrees
    // from the heading from positions.
    p.max_tilt = 2.0;
    p.max_scatter = 2.0;
    p.orientation_doubt = 1.2;
    return p;
}

}  // namespace onlooker
