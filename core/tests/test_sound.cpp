// The sound's packet header, the engine's clock and the recording's track.

#include <cmath>
#include <cstring>
#include <vector>

#include "onlooker/onlooker.h"
#include "sound.hpp"
#include "test.hpp"
#include "tuning.hpp"

using onlooker::SoundClock;
using onlooker::SoundTrack;

TEST(sound, the_header_comes_back_as_written) {
    onlooker_sound_header h{};
    h.channels = 2;
    h.rate = 24000;
    h.payload_size = 2048;
    h.timestamp = 225208.88293812503;
    uint8_t b[ONLOOKER_VIDEO_HEADER_SIZE];
    CHECK(onlooker_sound_header_write(&h, b) == ONLOOKER_OK);
    // PROTOCOL.md, "Packet".
    CHECK(std::memcmp(b, "OLV1", 4) == 0 && b[4] == 3 && b[5] == 0);
    CHECK(b[6] == 2 && b[7] == 0);
    CHECK(b[8] == 0xc0 && b[9] == 0x5d && b[10] == 0 && b[11] == 0);   // 24000
    CHECK(b[12] == 0 && b[13] == 8 && b[14] == 0 && b[15] == 0);       // 2048

    onlooker_sound_header r{};
    CHECK(onlooker_sound_header_read(b, &r) == ONLOOKER_OK);
    CHECK(r.channels == 2 && r.rate == 24000 && r.payload_size == 2048 && r.timestamp == h.timestamp);

    // A rate that two bytes could not hold.
    h.rate = 96000;
    CHECK(onlooker_sound_header_write(&h, b) == ONLOOKER_OK);
    CHECK(onlooker_sound_header_read(b, &r) == ONLOOKER_OK && r.rate == 96000);

    // It is no video packet, and a video packet is no sound.
    onlooker_video_header v{};
    CHECK(onlooker_video_header_read(b, &v) == ONLOOKER_ERROR_FORMAT);
    v.kind = ONLOOKER_VIDEO_FRAME;
    v.codec = ONLOOKER_CODEC_HEVC;
    v.width = 1440;
    v.height = 1080;
    v.payload_size = 2048;
    v.timestamp = 1;
    v.pose_time = 1;
    CHECK(onlooker_video_header_write(&v, b) == ONLOOKER_OK);
    CHECK(onlooker_sound_header_read(b, &r) == ONLOOKER_ERROR_FORMAT);
}

TEST(sound, a_header_that_makes_no_sense_is_refused) {
    onlooker_sound_header h{};
    h.channels = 2;
    h.rate = 24000;
    h.payload_size = 2048;
    h.timestamp = 1;
    uint8_t good[ONLOOKER_VIDEO_HEADER_SIZE], b[ONLOOKER_VIDEO_HEADER_SIZE];
    CHECK(onlooker_sound_header_write(&h, good) == ONLOOKER_OK);
    onlooker_sound_header r{};

    onlooker_sound_header bad = h;
    bad.channels = 3;
    CHECK(onlooker_sound_header_write(&bad, b) == ONLOOKER_ERROR_ARGUMENT);
    bad = h;
    bad.rate = 0;
    CHECK(onlooker_sound_header_write(&bad, b) == ONLOOKER_ERROR_ARGUMENT);
    bad = h;
    bad.payload_size = 2046;   // half a sample for one channel
    CHECK(onlooker_sound_header_write(&bad, b) == ONLOOKER_ERROR_ARGUMENT);
    bad = h;
    bad.timestamp = NAN;
    CHECK(onlooker_sound_header_write(&bad, b) == ONLOOKER_ERROR_ARGUMENT);

    std::memcpy(b, good, sizeof b);
    b[5] = 1;   // a format this version does not know
    CHECK(onlooker_sound_header_read(b, &r) == ONLOOKER_ERROR_FORMAT);
    std::memcpy(b, good, sizeof b);
    b[6] = 0;   // no channels
    CHECK(onlooker_sound_header_read(b, &r) == ONLOOKER_ERROR_FORMAT);
    std::memcpy(b, good, sizeof b);
    b[8] = b[9] = 0;   // no rate
    CHECK(onlooker_sound_header_read(b, &r) == ONLOOKER_ERROR_FORMAT);
    std::memcpy(b, good, sizeof b);
    b[12] = 2;   // 2050 bytes: not whole samples for two channels
    CHECK(onlooker_sound_header_read(b, &r) == ONLOOKER_ERROR_FORMAT);
    std::memcpy(b, good, sizeof b);
    b[15] = 1;   // 16 MiB and more
    CHECK(onlooker_sound_header_read(b, &r) == ONLOOKER_ERROR_FORMAT);
}

TEST(sound, samples_become_16_bits) {
    uint8_t b[2];
    auto value = [&](float x) {
        onlooker::write_s16(x, b);
        return static_cast<int16_t>(static_cast<uint16_t>(b[0] | (b[1] << 8)));
    };
    CHECK(value(0) == 0);
    CHECK(value(1) == 32767 && value(-1) == -32767);
    CHECK(value(0.5f) == 16384 && value(-0.5f) == -16384);
    // Beyond full scale is held, not wrapped round.
    CHECK(value(3) == 32767 && value(-3) == -32767);
    CHECK(value(NAN) == 0);
}

namespace {

// Blocks as the Quest 3 hands them over (measured 2026-12-14): 512 samples
// at 24,000 a second, asked for in bursts of another size, so the same
// block comes up to a block's length early.
struct Engine {
    double rate = 24000, block = 512, burst = 480;
    double started = 50.0;   // the caller's clock when sample 0 is handed over at the earliest
    long blocks = 0;
    double sample_time() const { return blocks * block / rate; }
    // The burst that first needs the block is when it is mixed.
    double handed_over() const {
        double needed = std::floor(blocks * block / burst) * burst / rate;
        return started + needed;
    }
};

}  // namespace

TEST(sound, the_clock_is_steady_though_the_blocks_are_not) {
    Engine e;
    SoundClock clock;
    CHECK(!clock.known());
    double least = 1e9, most = -1e9, spread_least = 1e9, spread_most = -1e9;
    for (; e.sample_time() < 30; e.blocks++) {
        clock.add(e.handed_over(), e.sample_time());
        double d = e.handed_over() - e.sample_time();
        spread_least = std::min(spread_least, d);
        spread_most = std::max(spread_most, d);
        if (!clock.known()) continue;
        least = std::min(least, clock.offset());
        most = std::max(most, clock.offset());
    }
    // The blocks themselves come some 20 ms apart in their lateness.
    CHECK(spread_most - spread_least > 0.015);
    // The clock made from them does not move, and is the earliest of them.
    CHECK(clock.known());
    CHECK_NEAR(most, least, 1e-9);
    CHECK_NEAR(least, spread_least, 1e-9);
}

TEST(sound, the_clock_is_not_known_before_a_whole_window) {
    Engine e;
    SoundClock clock;
    for (; e.sample_time() < onlooker::tuning::kSoundClockWindow - 0.1; e.blocks++)
        clock.add(e.handed_over(), e.sample_time());
    CHECK(!clock.known());
    for (; e.sample_time() < onlooker::tuning::kSoundClockWindow + 0.1; e.blocks++)
        clock.add(e.handed_over(), e.sample_time());
    CHECK(clock.known());
}

TEST(sound, a_late_block_does_not_move_the_clock_and_a_stop_restarts_it) {
    Engine e;
    SoundClock clock;
    for (; e.sample_time() < 5; e.blocks++) clock.add(e.handed_over(), e.sample_time());
    double before = clock.offset();

    // A busy thread: one block handed over 40 ms late.
    clock.add(e.handed_over() + 0.040, e.sample_time());
    e.blocks++;
    CHECK(clock.known());
    CHECK_NEAR(clock.offset(), before, 1e-9);

    // The engine ran dry for 30 ms: every sample from here is later by that.
    // The clock follows once the old windows have gone.
    e.started += 0.030;
    for (double until = e.sample_time() + 2 * onlooker::tuning::kSoundClockWindow + 0.1; e.sample_time() < until;
         e.blocks++)
        clock.add(e.handed_over(), e.sample_time());
    CHECK(clock.known());
    CHECK_NEAR(clock.offset(), before + 0.030, 1e-9);

    // The app was paused for a minute: nothing learned holds.
    e.started += 60;
    clock.add(e.handed_over(), e.sample_time());
    e.blocks++;
    CHECK(!clock.known());
    for (double until = e.sample_time() + onlooker::tuning::kSoundClockWindow + 0.1; e.sample_time() < until; e.blocks++)
        clock.add(e.handed_over(), e.sample_time());
    CHECK(clock.known());
    CHECK_NEAR(clock.offset(), before + 60.030, 1e-9);
}

TEST(sound, packets_follow_one_another_on_the_track) {
    // The recording's first picture is at 100 s; sound at 24,000 a second.
    SoundTrack track(100.0, 24000);
    const int n = 512;
    const double length = n / 24000.0;

    // Sound from before the first picture is left out, the packet across
    // the zero in part.
    SoundTrack::Place p = track.place(100.0 - 2 * length, n);
    CHECK(p.skip == n && p.silence == 0 && p.position == 0);
    p = track.place(100.0 - 0.25 * length, n);
    CHECK(p.skip == n / 4 && p.silence == 0 && p.position == 0);
    int64_t next = n - n / 4;

    // Stamps a millisecond or two off the count change nothing.
    double stamp = 100.0 + 0.75 * length;
    for (int i = 0; i < 100; i++, stamp += length) {
        double wobble = (i % 2 ? 0.002 : -0.002);
        p = track.place(stamp + wobble, n);
        CHECK(p.position == next && p.silence == 0 && p.skip == 0);
        next += n;
    }

    // One packet lost: silence where it was.
    stamp += length;
    p = track.place(stamp, n);
    CHECK(p.position == next && p.silence == n && p.skip == 0);
    next += 2 * n;
    stamp += length;

    // The headset's clock for the sound moved back by 15 ms: the overlap is
    // left out, and the count goes on from the new stamps.
    p = track.place(stamp - 0.015, n);
    CHECK(p.position == next && p.silence == 0 && p.skip == 360);
    next += n - 360;
    stamp += length;
    p = track.place(stamp - 0.015, n);
    CHECK(p.position == next && p.silence == 0 && p.skip == 0);
}

TEST(sound, a_track_that_starts_late_begins_with_silence) {
    SoundTrack track(100.0, 48000);
    SoundTrack::Place p = track.place(100.5, 256);
    CHECK(p.position == 0 && p.silence == 24000 && p.skip == 0);
    p = track.place(100.5 + 256 / 48000.0, 256);
    CHECK(p.position == 24256 && p.silence == 0 && p.skip == 0);
}

TEST(sound, the_track_through_the_c_api) {
    onlooker_sound_track* track = nullptr;
    CHECK(onlooker_sound_track_create(100.0, 0, &track) == ONLOOKER_ERROR_ARGUMENT && track == nullptr);
    CHECK(onlooker_sound_track_create(NAN, 24000, &track) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_sound_track_create(100.0, 24000, &track) == ONLOOKER_OK && track != nullptr);
    int64_t position = -1;
    int silence = -1, skip = -1;
    CHECK(onlooker_sound_track_place(track, 100.01, 512, &position, &silence, &skip) == ONLOOKER_OK);
    CHECK(position == 0 && silence == 240 && skip == 0);
    CHECK(onlooker_sound_track_place(track, 100.01 + 512 / 24000.0, 512, &position, &silence, &skip) == ONLOOKER_OK);
    CHECK(position == 752 && silence == 0 && skip == 0);
    CHECK(onlooker_sound_track_place(track, 100.0, -1, &position, &silence, &skip) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_sound_track_place(nullptr, 100.0, 512, &position, &silence, &skip) == ONLOOKER_ERROR_ARGUMENT);
    onlooker_sound_track_destroy(track);
    onlooker_sound_track_destroy(nullptr);
}

// ---------------------------------------------------------------- the mix

using onlooker::SoundMix;

namespace {
// Everything finished, as one run of samples from `position`.
std::vector<int16_t> take_all(SoundMix& mix, bool all, int64_t* position) {
    std::vector<int16_t> out, piece(7 * static_cast<size_t>(mix.channels()));   // an odd size on purpose
    int64_t at = 0;
    bool first = true;
    for (;;) {
        int n = mix.take(all, piece.data(), 7, &at);
        if (first) *position = at;
        first = false;
        if (n == 0) break;
        out.insert(out.end(), piece.begin(), piece.begin() + n * mix.channels());
    }
    return out;
}
}  // namespace

TEST(sound, two_sources_are_added_where_both_have_got_to) {
    SoundMix mix(2, 2, 1000);
    std::vector<int16_t> a(100 * 2), b(60 * 2);
    for (int i = 0; i < 100; i++) {
        a[2 * i] = static_cast<int16_t>(i);
        a[2 * i + 1] = static_cast<int16_t>(-i);
    }
    for (int i = 0; i < 60; i++) b[2 * i] = b[2 * i + 1] = 1000;
    CHECK(mix.add(0, a.data(), 100, 2) == 0);
    int64_t position = -1;
    // The other source has brought nothing and is not a second behind: wait.
    CHECK(take_all(mix, false, &position).empty() && position == 0);
    CHECK(mix.add(1, b.data(), 60, 2) == 0);
    std::vector<int16_t> out = take_all(mix, false, &position);
    CHECK(position == 0 && out.size() == 60 * 2);
    bool right = true;
    for (int i = 0; i < 60; i++) right = right && out[2 * i] == 1000 + i && out[2 * i + 1] == 1000 - i;
    CHECK(right);
    // The rest when the recording ends, the first source alone.
    out = take_all(mix, true, &position);
    CHECK(position == 60 && out.size() == 40 * 2 && out[0] == 60 && out[1] == -60 && out[78] == 99);
    CHECK(take_all(mix, true, &position).empty() && position == 100);
}

TEST(sound, a_source_that_stops_holds_the_other_up_for_the_wait_only) {
    SoundMix mix(1, 2, 50);
    std::vector<int16_t> a(40, 7), b(10, 5);
    CHECK(mix.add(1, b.data(), 10, 1) == 0);
    CHECK(mix.add(0, a.data(), 40, 1) == 0);
    int64_t position = -1;
    CHECK(take_all(mix, false, &position).size() == 10);   // as far as both have got
    CHECK(mix.add(0, a.data(), 40, 1) == 0);               // source 0 is at 80, source 1 stays at 10
    std::vector<int16_t> out = take_all(mix, false, &position);
    CHECK(position == 10 && out.size() == 20 && out[0] == 7);   // up to 80 - 50
    // Source 1 comes back with 30 samples for 10 to 40: 20 of them are for
    // a stretch that is finished, 10 are added.
    std::vector<int16_t> back(30, 100);
    CHECK(mix.add(1, back.data(), 30, 1) == 20);
    out = take_all(mix, false, &position);
    CHECK(position == 30 && out.size() == 10 && out[0] == 107 && out[9] == 107);
    out = take_all(mix, true, &position);
    CHECK(position == 40 && out.size() == 40 && out[0] == 7);
    // Wholly late: nothing of it is kept, and the source's place moves on.
    SoundMix other(1, 2, 5);
    CHECK(other.add(0, a.data(), 40, 1) == 0);
    CHECK(take_all(other, false, &position).size() == 35);
    CHECK(other.add(1, b.data(), 10, 1) == 10);
    CHECK(other.add(1, b.data(), 10, 1) == 10);
    out = take_all(other, true, &position);
    CHECK(position == 35 && out.size() == 5 && out[0] == 7);
}

TEST(sound, a_sum_too_loud_is_held_and_channels_are_made_to_fit) {
    SoundMix stereo(2, 2, 100);
    std::vector<int16_t> loud(4, 30000), mono = {-30000, 100, -30000, -30000};
    CHECK(stereo.add(0, loud.data(), 4, 1) == 0);    // one channel, put on both
    CHECK(stereo.add(1, loud.data(), 2, 2) == 0);
    int64_t position = -1;
    std::vector<int16_t> out = take_all(stereo, true, &position);
    CHECK(out.size() == 8 && out[0] == 32767 && out[1] == 32767 && out[3] == 32767 && out[4] == 30000 && out[7] == 30000);

    SoundMix one(1, 2, 100);
    std::vector<int16_t> pair = {1000, 3000, -20000, -30000};
    CHECK(one.add(0, pair.data(), 2, 2) == 0);       // two channels, halved into one
    CHECK(one.add(1, mono.data(), 2, 1) == 0);
    out = take_all(one, true, &position);
    CHECK(out.size() == 2 && out[0] == 2000 - 30000 && out[1] == -25000 + 100);
    std::vector<int16_t> low(2, -30000);
    SoundMix under(1, 2, 100);
    CHECK(under.add(0, low.data(), 2, 1) == 0 && under.add(1, low.data(), 2, 1) == 0);
    out = take_all(under, true, &position);
    CHECK(out.size() == 2 && out[0] == -32768);

    // One source alone is finished at once.
    SoundMix alone(2, 1, 100);
    CHECK(alone.add(0, loud.data(), 2, 2) == 0);
    CHECK(take_all(alone, false, &position).size() == 4);
}

TEST(sound, the_mix_through_the_c_api) {
    onlooker_sound_mix* mix = nullptr;
    CHECK(onlooker_sound_mix_create(0, 2, 2, &mix) == ONLOOKER_ERROR_ARGUMENT && mix == nullptr);
    CHECK(onlooker_sound_mix_create(24000, 3, 2, &mix) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_sound_mix_create(24000, 2, 0, &mix) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_sound_mix_create(24000, 2, ONLOOKER_SOUND_MIX_SOURCES + 1, &mix) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_sound_mix_create(24000, 2, 2, &mix) == ONLOOKER_OK && mix != nullptr);

    // A second of one source and a little of the other: the wait is half a
    // second (tuning.hpp), so half of the first is finished.
    std::vector<int16_t> second(24000 * 2, 100), little(240, 50), out(24000 * 2);
    int late = -1, frames = -1;
    int64_t position = -1;
    CHECK(onlooker_sound_mix_add(mix, 0, second.data(), 24000, 2, &late) == ONLOOKER_OK && late == 0);
    CHECK(onlooker_sound_mix_add(mix, 1, little.data(), 240, 1, &late) == ONLOOKER_OK && late == 0);
    CHECK(onlooker_sound_mix_take(mix, 0, out.data(), 24000, &position, &frames) == ONLOOKER_OK);
    CHECK(position == 0 && frames == static_cast<int>(24000 - onlooker::tuning::kSoundMixWait * 24000));
    CHECK(out[0] == 150 && out[1] == 150 && out[2 * 239] == 150 && out[2 * 240] == 100);
    CHECK(onlooker_sound_mix_take(mix, 0, out.data(), 24000, &position, &frames) == ONLOOKER_NO_RESULT && frames == 0);
    CHECK(onlooker_sound_mix_take(mix, 1, out.data(), 24000, &position, &frames) == ONLOOKER_OK);
    CHECK(position == 12000 && frames == 12000);

    CHECK(onlooker_sound_mix_add(mix, 2, little.data(), 240, 1, &late) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_sound_mix_add(mix, 0, little.data(), 0, 1, &late) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_sound_mix_add(mix, 0, little.data(), 80, 3, &late) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_sound_mix_add(mix, 0, nullptr, 240, 1, &late) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_sound_mix_take(mix, 0, out.data(), 0, &position, &frames) == ONLOOKER_ERROR_ARGUMENT);
    CHECK(onlooker_sound_mix_take(nullptr, 0, out.data(), 10, &position, &frames) == ONLOOKER_ERROR_ARGUMENT);
    onlooker_sound_mix_destroy(mix);
    onlooker_sound_mix_destroy(nullptr);
}
