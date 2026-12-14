// The app's sound on its way to the recording. PROTOCOL.md, "Sound";
// DESIGN.md, "Sound".
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace onlooker {

// A sound engine's clock counts samples: steady, but not the caller's clock.
// The engine hands its blocks over at uneven moments (on the Quest 3 with
// Unity the same block comes up to 17 ms earlier or later, measured
// 2026-12-14). This keeps the least of (hand-over time minus sample time)
// over the last few seconds: the earliest the engine hands a sample over. A
// late hand-over, from a busy thread, cannot move it.
class SoundClock {
public:
    // One block: its first sample's time on the engine's clock, handed over
    // at `now` on the caller's.
    void add(double now, double sample_time);
    // False until blocks have been seen for a whole window.
    bool known() const { return windows_ > 0; }
    // Add to a sample's time for the caller's clock.
    double offset() const { return least_last_ < least_this_ ? least_last_ : least_this_; }
    void restart() { *this = SoundClock(); }

private:
    bool any_ = false;
    int windows_ = 0;         // whole windows seen
    double window_start_ = 0;
    double least_this_ = 0, least_last_ = 0;   // of this window, and the one before
};

// Where a recording's sound goes: samples counted from the track's zero.
class SoundTrack {
public:
    SoundTrack(double zero, int rate) : zero_(zero), rate_(rate) {}

    struct Place {
        int64_t position = 0;   // of the first sample written, silence included
        int silence = 0;        // samples of silence to write first
        int skip = 0;           // of the packet's first samples, to leave out
    };
    Place place(double timestamp, int samples);

private:
    double zero_;
    int rate_;
    int64_t next_ = 0;    // where the next sample goes
    bool any_ = false;    // a sample has been written
};

// Several sources of sound added together on one track: the headset's app
// and the phone's microphone. Each source is a stream without holes from
// the track's zero (a SoundTrack of its own has seen to that), all at one
// rate. A sample is finished when every source has got past it, or when the
// source furthest on is `wait` samples ahead of it: a source that has
// stopped, or never started, does not hold the others up for longer.
class SoundMix {
public:
    // `channels`: of the track, 1 or 2. `wait`: in samples.
    SoundMix(int channels, int sources, int64_t wait);

    // The next `frames` samples of a source, 16 bits, `channels` of them
    // taking turns (1 or 2; one is put on both of two, two are halved into
    // one). The number of them left out because their stretch is already
    // finished.
    int add(int source, const int16_t* samples, int frames, int channels);
    // Moves up to `capacity` finished samples (for each channel) to `out`,
    // sums held at the ends of 16 bits. `all`: every sample any source has
    // brought counts as finished (the recording ends). The number moved;
    // `position` is the first one's place on the track.
    int take(bool all, int16_t* out, int capacity, int64_t* position);

    int channels() const { return channels_; }
    int sources() const { return static_cast<int>(ends_.size()); }

private:
    int64_t finished(bool all) const;

    int channels_;
    int64_t wait_;
    int64_t base_ = 0;              // the first sample not yet taken
    std::vector<int64_t> ends_;     // for each source: where its next sample goes
    std::deque<int32_t> sums_;      // from base_ on, the channels taking turns
};

// From -1 to 1 into 16 bits, little-endian; anything beyond is held at the end.
void write_s16(float sample, uint8_t* out);

}  // namespace onlooker
