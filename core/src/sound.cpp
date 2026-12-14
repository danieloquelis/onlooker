#include "sound.hpp"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cmath>
#include <new>

#include "onlooker/onlooker.h"
#include "tuning.hpp"

namespace onlooker {

void SoundClock::add(double now, double sample_time) {
    double d = now - sample_time;
    // Far later than the earliest: the engine stood still meanwhile (the
    // app was paused). What was learned no longer holds.
    if (any_ && d > offset() + tuning::kSoundClockJump) restart();
    if (!any_) {
        any_ = true;
        window_start_ = now;
        least_this_ = least_last_ = d;
        return;
    }
    if (now - window_start_ >= tuning::kSoundClockWindow) {
        least_last_ = least_this_;
        least_this_ = d;
        window_start_ = now;
        windows_++;
        return;
    }
    least_this_ = std::min(least_this_, d);
    if (windows_ == 0) least_last_ = least_this_;
}

SoundTrack::Place SoundTrack::place(double timestamp, int samples) {
    Place p;
    p.position = next_;
    if (samples <= 0) return p;
    double ideal = std::round((timestamp - zero_) * rate_);
    double off = ideal - static_cast<double>(next_);
    // PROTOCOL.md: off by more than half the packet's own length.
    if (!any_ || std::fabs(off) > samples / 2.0) {
        if (off > 0) p.silence = static_cast<int>(std::min(off, static_cast<double>(INT_MAX)));
        if (off < 0) p.skip = static_cast<int>(std::min(-off, static_cast<double>(samples)));
    }
    int kept = samples - p.skip;
    if (kept == 0) {
        // Nothing of it is written, so no silence before it either.
        p.silence = 0;
        return p;
    }
    next_ += p.silence + kept;
    any_ = true;
    return p;
}

SoundMix::SoundMix(int channels, int sources, int64_t wait)
    : channels_(channels), wait_(wait), ends_(static_cast<size_t>(sources), 0) {}

int SoundMix::add(int source, const int16_t* samples, int frames, int channels) {
    int64_t& end = ends_[static_cast<size_t>(source)];
    // What lies before the first sample not yet taken is finished already.
    int late = static_cast<int>(std::min<int64_t>(std::max<int64_t>(base_ - end, 0), frames));
    int64_t last = end + frames;
    if (last > base_) {
        size_t need = static_cast<size_t>(last - base_) * static_cast<size_t>(channels_);
        if (sums_.size() < need) sums_.resize(need, 0);
    }
    for (int i = late; i < frames; i++) {
        size_t at = static_cast<size_t>(end + i - base_) * static_cast<size_t>(channels_);
        int a = samples[i * channels], b = channels == 2 ? samples[i * channels + 1] : a;
        if (channels_ == 2) {
            sums_[at] += a;
            sums_[at + 1] += b;
        } else {
            sums_[at] += (a + b) / 2;
        }
    }
    end = last;
    return late;
}

int64_t SoundMix::finished(bool all) const {
    int64_t least = ends_.front(), most = ends_.front();
    for (int64_t e : ends_) {
        least = std::min(least, e);
        most = std::max(most, e);
    }
    return all ? most : std::max(least, most - wait_);
}

int SoundMix::take(bool all, int16_t* out, int capacity, int64_t* position) {
    *position = base_;
    int64_t ready = std::max<int64_t>(finished(all) - base_, 0);
    // A source that brought nothing for a stretch leaves it silent.
    int64_t held = static_cast<int64_t>(sums_.size()) / channels_;
    int count = static_cast<int>(std::min<int64_t>(ready, capacity));
    for (int i = 0; i < count; i++) {
        for (int c = 0; c < channels_; c++) {
            int32_t v = i < held ? sums_[static_cast<size_t>(i) * static_cast<size_t>(channels_) + static_cast<size_t>(c)] : 0;
            out[i * channels_ + c] = static_cast<int16_t>(std::clamp<int32_t>(v, INT16_MIN, INT16_MAX));
        }
    }
    size_t gone = static_cast<size_t>(std::min<int64_t>(count, held)) * static_cast<size_t>(channels_);
    sums_.erase(sums_.begin(), sums_.begin() + static_cast<std::ptrdiff_t>(gone));
    base_ += count;
    return count;
}

void write_s16(float sample, uint8_t* out) {
    float scaled = sample * 32767.0f;
    int v = scaled >= 32767.0f ? 32767 : scaled <= -32767.0f ? -32767 : static_cast<int>(std::lround(scaled));
    if (sample != sample) v = 0;   // not a number
    uint16_t bits = static_cast<uint16_t>(static_cast<int16_t>(v));
    out[0] = static_cast<uint8_t>(bits);
    out[1] = static_cast<uint8_t>(bits >> 8);
}

}  // namespace onlooker

struct onlooker_sound_track {
    onlooker::SoundTrack track;
};

struct onlooker_sound_mix {
    onlooker::SoundMix mix;
};

extern "C" {

onlooker_status onlooker_sound_track_create(double zero, int rate, onlooker_sound_track** out) {
    if (!out) return ONLOOKER_ERROR_ARGUMENT;
    *out = nullptr;
    if (!std::isfinite(zero) || rate < 1) return ONLOOKER_ERROR_ARGUMENT;
    auto* handle = new (std::nothrow) onlooker_sound_track{onlooker::SoundTrack(zero, rate)};
    if (!handle) return ONLOOKER_ERROR_INTERNAL;
    *out = handle;
    return ONLOOKER_OK;
}

void onlooker_sound_track_destroy(onlooker_sound_track* track) { delete track; }

onlooker_status onlooker_sound_track_place(onlooker_sound_track* track, double timestamp, int samples, int64_t* position,
                                           int* silence, int* skip) {
    if (!track || !position || !silence || !skip || !std::isfinite(timestamp) || samples < 0)
        return ONLOOKER_ERROR_ARGUMENT;
    onlooker::SoundTrack::Place p = track->track.place(timestamp, samples);
    *position = p.position;
    *silence = p.silence;
    *skip = p.skip;
    return ONLOOKER_OK;
}

onlooker_status onlooker_sound_mix_create(int rate, int channels, int sources, onlooker_sound_mix** out) {
    if (!out) return ONLOOKER_ERROR_ARGUMENT;
    *out = nullptr;
    if (rate < 1 || channels < 1 || channels > 2 || sources < 1 || sources > ONLOOKER_SOUND_MIX_SOURCES)
        return ONLOOKER_ERROR_ARGUMENT;
    auto wait = static_cast<int64_t>(std::llround(onlooker::tuning::kSoundMixWait * rate));
    auto* handle = new (std::nothrow) onlooker_sound_mix{onlooker::SoundMix(channels, sources, wait)};
    if (!handle) return ONLOOKER_ERROR_INTERNAL;
    *out = handle;
    return ONLOOKER_OK;
}

void onlooker_sound_mix_destroy(onlooker_sound_mix* mix) { delete mix; }

onlooker_status onlooker_sound_mix_add(onlooker_sound_mix* mix, int source, const int16_t* samples, int frames,
                                       int channels, int* late) {
    if (!mix || !samples || !late || frames < 1 || channels < 1 || channels > 2 || source < 0 ||
        source >= mix->mix.sources())
        return ONLOOKER_ERROR_ARGUMENT;
    try {
        *late = mix->mix.add(source, samples, frames, channels);
    } catch (...) {
        return ONLOOKER_ERROR_INTERNAL;   // no memory for a source far ahead of the others
    }
    return ONLOOKER_OK;
}

onlooker_status onlooker_sound_mix_take(onlooker_sound_mix* mix, int all, int16_t* out, int capacity,
                                        int64_t* position, int* frames) {
    if (!mix || !out || !position || !frames || capacity < 1) return ONLOOKER_ERROR_ARGUMENT;
    *frames = mix->mix.take(all != 0, out, capacity, position);
    return *frames > 0 ? ONLOOKER_OK : ONLOOKER_NO_RESULT;
}

}  // extern "C"
