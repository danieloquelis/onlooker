// The pairing rules on made-up sessions with a known answer.

#include <functional>

#include "aligner.hpp"
#include "test.hpp"

using namespace onlooker;

namespace {

// A phone and a headset that agree on gravity, with a known alignment
// between them, a known clock offset and a known delay of QR readings.
struct Session {
    Aligner aligner;
    Alignment truth;
    Vec3 lever{0.047, -0.021, 0.008};
    Quat rotation = normalised({-0.11, 0.07, 0.70, 0.70});   // the phone, upright, screen to the headset
    double clock_offset = 225000;                            // phone time minus headset time
    double delay = 0.16;                                     // how late QR readings are
    std::function<Vec3(double)> path = [](double) { return Vec3{0, 1.2, 0.5}; };   // phone time to lens position
    Vec3 jump;                                               // added to every reported phone position
    double now = 0;
    double next_pose = 0, next_qr = 0;
    bool show_qr = false;
    bool with_rotation = true;       // the tracker gives the code's rotation
    bool with_capture_time = false;  // the tracker says when it saw the code
    std::vector<AlignerEvent> events;

    explicit Session(const TrackerProfile& profile = quest3_profile()) : aligner(profile) {
        truth.heading = -35.8 * kRadians;
        truth.offset = {-0.2, 0.95, 0.35};
        aligner.set_lever(lever);
        aligner.add_pong(0, clock_offset + 0.0025, 0.005);
    }

    Vec3 screen(double phone_time) const { return path(phone_time) + rotation * lever; }

    // Runs the headset at 72 frames a second for `seconds`.
    void run(double seconds) {
        double end = now + seconds;
        while (now < end) {
            now += 1.0 / 72;
            while (next_pose <= now) {   // 60 poses a second, sent at once
                PhonePose p;
                p.time = next_pose + clock_offset;
                p.position = path(p.time) + jump;
                p.rotation = rotation;
                p.tracking = true;
                p.epoch = 7;
                p.key = static_cast<int>(next_pose * 60 + 0.5) % 2 == 0;
                aligner.add_pose(p);
                next_pose += 1.0 / 60;
            }
            if (show_qr && now >= next_qr) {   // two readings a second
                next_qr = now + 0.5;
                QrReading r;
                r.time = now;
                double seen = now + clock_offset - delay;
                r.centre = truth.apply(screen(seen));
                r.has_rotation = with_rotation;
                if (with_rotation) r.rotation = truth.apply(rotation) * kUprightCodeInCamera;
                r.has_capture_time = with_capture_time;
                if (with_capture_time) r.capture_time = now - delay;
                r.width = 0.0499;
                aligner.add_qr(r);
            }
            aligner.update(now);
            AlignerEvent e;
            while (aligner.next_event(e)) events.push_back(e);
        }
    }

    // Shows the QR until pairing ends, then hides it. False if it never ends.
    bool pair(double limit = 15) {
        show_qr = true;
        double end = now + limit;
        int locks = count(AlignerEvent::Kind::Lock);
        while (now < end && count(AlignerEvent::Kind::Lock) == locks) run(1.0 / 72);
        show_qr = false;
        return count(AlignerEvent::Kind::Lock) > locks;
    }

    const AlignerEvent* last(AlignerEvent::Kind kind) const {
        for (size_t i = events.size(); i-- > 0;)
            if (events[i].kind == kind) return &events[i];
        return nullptr;
    }
    int count(AlignerEvent::Kind kind) const {
        int n = 0;
        for (const auto& e : events) n += e.kind == kind;
        return n;
    }
};

}  // namespace

TEST(aligner, pairs_with_the_phone_held_still) {
    Session s;
    s.run(1);
    double first = s.now;
    CHECK(s.pair());
    s.run(5);
    const AlignerEvent* lock = s.last(AlignerEvent::Kind::Lock);
    CHECK(lock != nullptr);
    if (!lock) return;
    CHECK(s.count(AlignerEvent::Kind::Lock) == 1);
    CHECK(lock->from == HeadingFrom::Orientation);
    CHECK_NEAR(lock->alignment.heading * kDegrees, -35.8, 1e-6);
    CHECK_NEAR(length(lock->alignment.offset - s.truth.offset), 0, 1e-6);
    CHECK(lock->used >= tuning::kQuickPoints);
    // 6 readings over 2.5 s, and the sixth waited 0.15 s.
    CHECK(lock->time - first >= 2.5 && lock->time - first <= 4.5);
    CHECK(s.aligner.state().locked);
    CHECK(s.aligner.state().pairings == 1);
}

TEST(aligner, a_reading_brings_its_fit_at_once) {
    // The sixth reading comes 2.5 s after the first, is matched 0.15 s later
    // and fitted in the same frame, wherever the fit's own second stands.
    // The frames of this session add up to 0.1 s at most.
    for (double lead : {1.0, 1.5}) {
        Session s;
        s.run(lead);
        double first = s.now;
        CHECK(s.pair());
        const AlignerEvent* lock = s.last(AlignerEvent::Kind::Lock);
        CHECK(lock != nullptr);
        if (!lock) return;
        double waited = lock->time - first - 2.5 - tuning::kMatchWait;
        CHECK(waited >= 0 && waited <= 0.1);
    }
}

TEST(aligner, sliding_sideways_pairs_from_positions) {
    Session s;
    // 0.06 m/s to the side: under the 0.08 m/s limit, so every reading counts.
    s.path = [](double t) { return Vec3{0.06 * (t - 225000), 1.2, 0.5}; };
    CHECK(s.pair());
    const AlignerEvent* lock = s.last(AlignerEvent::Kind::Lock);
    CHECK(lock != nullptr);
    if (!lock) return;
    CHECK(lock->from == HeadingFrom::Positions);
    CHECK(lock->doubt <= tuning::kLockDoubt);   // locked while moving: sure enough
    CHECK_NEAR(lock->alignment.heading * kDegrees, -35.8, 1e-6);
    CHECK_NEAR(length(lock->alignment.offset - s.truth.offset), 0, 1e-6);
}

TEST(aligner, finds_how_late_the_readings_are) {
    // Back and forth along 20 cm: never sure enough to lock by positions,
    // never still, so it keeps pairing and keeps choosing the delay.
    Session s;
    s.delay = 0.24;
    s.path = [](double t) {
        double u = std::fmod(0.06 * (t - 225000), 0.4);
        return Vec3{u < 0.2 ? u : 0.4 - u, 1.2, 0.5};
    };
    s.show_qr = true;
    s.run(16);
    CHECK(s.last(AlignerEvent::Kind::Lock) == nullptr);
    CHECK_NEAR(s.aligner.state().delay, 0.24, 1e-9);
    const AlignerEvent* fit = s.last(AlignerEvent::Kind::Fit);
    CHECK(fit && fit->from == HeadingFrom::Positions);
    if (fit) CHECK_NEAR(fit->alignment.heading * kDegrees, -35.8, 1e-6);
}

TEST(aligner, a_tracker_without_rotation_pairs_from_positions_only) {
    // Held still: positions say nothing about the heading, and there is
    // nothing else to go by.
    Session still;
    still.with_rotation = false;
    CHECK(!still.pair(8));
    CHECK(!still.aligner.state().aligned);
    // Slid sideways: enough.
    Session s;
    s.with_rotation = false;
    s.path = [](double t) { return Vec3{0.06 * (t - 225000), 1.2, 0.5}; };
    CHECK(s.pair());
    const AlignerEvent* lock = s.last(AlignerEvent::Kind::Lock);
    CHECK(lock != nullptr);
    if (!lock) return;
    CHECK(lock->from == HeadingFrom::Positions && lock->orientation_count == 0);
    CHECK_NEAR(lock->alignment.heading * kDegrees, -35.8, 1e-6);
    CHECK_NEAR(length(lock->alignment.offset - s.truth.offset), 0, 1e-6);
}

TEST(aligner, a_capture_time_replaces_the_delay_search) {
    // Readings 0.3 s late, sliding in a straight line. No delay can be told
    // from another on a straight line, so without capture times the offset is
    // off by the slide in 0.3 - 0.16 s: 8.4 mm.
    auto slide = [](double t) { return Vec3{0.06 * (t - 225000), 1.2, 0.5}; };
    Session blind;
    blind.delay = 0.3;
    blind.path = slide;
    CHECK(blind.pair());
    const AlignerEvent* lock = blind.last(AlignerEvent::Kind::Lock);
    CHECK(lock != nullptr);
    if (lock) CHECK_NEAR(length(lock->alignment.offset - blind.truth.offset), 0.0084, 1e-4);

    Session stamped;
    stamped.delay = 0.3;
    stamped.path = slide;
    stamped.with_capture_time = true;
    CHECK(stamped.pair());
    lock = stamped.last(AlignerEvent::Kind::Lock);
    CHECK(lock != nullptr);
    if (lock) CHECK_NEAR(length(lock->alignment.offset - stamped.truth.offset), 0, 1e-6);
    CHECK_NEAR(stamped.aligner.state().delay, 0.16, 1e-9);   // never searched
}

TEST(aligner, the_code_can_sit_another_way_round_on_the_phone) {
    Session s;
    Quat other = normalised({0.5, 0.5, 0.5, 0.5});
    s.aligner.set_code_in_camera(other);
    s.show_qr = true;
    // The readings still say "upright": every one leans far off the
    // vertical for this phone, so none gives a heading.
    s.run(6);
    CHECK(!s.aligner.state().aligned);
}

TEST(aligner, the_profile_sets_the_limits) {
    TrackerProfile loose = quest3_profile();
    loose.max_width_error = 0.05;
    loose.max_head_turn = 30;
    Aligner a{loose};
    a.set_lever({0, 0, 0});
    QrReading r;
    r.width = 0.0484;   // 3.2% small: refused on a Quest 3, fine here
    CHECK(a.add_qr(r) == QrOutcome::Queued);
    r.head_turn = 20;
    CHECK(a.add_qr(r) == QrOutcome::Queued);
    r.head_turn = 31;
    CHECK(a.add_qr(r) == QrOutcome::HeadMoving);

    // Another delay grid: 0.05 s steps from 0.1, starting at 0.2.
    TrackerProfile late = quest3_profile();
    late.delay_first = 0.1;
    late.delay_step = 0.05;
    late.delay_count = 5;
    late.delay_start = 2;
    Session s{late};
    s.delay = 0.2;
    CHECK_NEAR(s.aligner.state().delay, 0.2, 1e-12);
    CHECK(s.pair());
    const AlignerEvent* lock = s.last(AlignerEvent::Kind::Lock);
    if (lock) CHECK_NEAR(length(lock->alignment.offset - s.truth.offset), 0, 1e-6);
}

TEST(aligner, drops_bad_readings) {
    Aligner a{quest3_profile()};
    QrReading r;
    r.width = 0.05;
    CHECK(a.add_qr(r) == QrOutcome::NoLever);
    a.set_lever({0, 0, 0});
    r.width = 0.0484;   // 3.2% small
    CHECK(a.add_qr(r) == QrOutcome::WrongSize);
    r.width = 0.0486;   // 2.8%
    CHECK(a.add_qr(r) == QrOutcome::Queued);
    r.head_turn = 15.5;
    CHECK(a.add_qr(r) == QrOutcome::HeadMoving);
    r.head_turn = 0;
    r.head_travel = 0.06;
    CHECK(a.add_qr(r) == QrOutcome::HeadMoving);
    a.set_qr_size(40);
    r.head_travel = 0;
    r.width = 0.0401;
    CHECK(a.add_qr(r) == QrOutcome::Queued);
}

TEST(aligner, checks_after_pairing_and_pairs_again_on_purpose) {
    Session s;
    CHECK(s.pair());
    // The QR stays in view for a moment after locking: scored, not a new pairing.
    s.show_qr = true;
    s.run(2.5);
    s.show_qr = false;
    s.run(5);
    CHECK(s.count(AlignerEvent::Kind::Repair) == 0);
    const AlignerEvent* check = s.last(AlignerEvent::Kind::Check);
    CHECK(check != nullptr);
    if (check) CHECK_NEAR(check->check_error, 0, 1e-6);

    // Shown again later, for a few seconds: pair again, lock again.
    s.show_qr = true;
    s.run(8);
    CHECK(s.count(AlignerEvent::Kind::Repair) == 1);
    CHECK(s.count(AlignerEvent::Kind::Lock) == 2);
    CHECK(s.aligner.state().pairings == 2);
}

TEST(aligner, a_jump_refits_the_offset_at_once) {
    // The phone's map shifts by 10 cm without a new epoch. The next re-scan
    // finds every reading off, refits the offset alone from four of them,
    // then pairs again properly (take1.jsonl does the same).
    Session s;
    CHECK(s.pair());
    s.run(6);
    s.jump = {0.1, 0, 0};
    s.run(1);   // readings look 0.16 s back: let poses from after the jump arrive first
    s.show_qr = true;
    s.run(10);
    const AlignerEvent* first_check = nullptr;
    for (const auto& e : s.events)
        if (e.kind == AlignerEvent::Kind::Check && e.time > s.now - 10) {
            first_check = &e;
            break;
        }
    CHECK(first_check && first_check->arrival && first_check->check_error > 0.09);
    bool offset_only = false;
    for (const auto& e : s.events) offset_only = offset_only || (e.kind == AlignerEvent::Kind::Fit && e.offset_only);
    CHECK(offset_only);
    const AlignerEvent* lock = s.last(AlignerEvent::Kind::Lock);
    CHECK(s.count(AlignerEvent::Kind::Lock) == 2);
    if (lock) {
        // The phone reports positions 10 cm along its x; the new offset undoes that.
        Vec3 expected = s.truth.offset - turn(s.truth.heading) * s.jump;
        CHECK_NEAR(length(lock->alignment.offset - expected), 0, 1e-6);
    }
}

// The headset's frames as the Quest draws them: 72 a second, each for a
// display time some 40 ms ahead.
struct Frames {
    double period = 1.0 / 72;
    double lead = 0.04;
    double after = 0;
    std::vector<Aligner::Picture> drawn;
    std::vector<double> content;

    // Runs the session a frame at a time and asks for a picture in each.
    void run(Session& s, double seconds, double least_gap = 1.0 / 30) {
        double end = s.now + seconds;
        while (s.now < end) {
            s.run(period);
            double at = s.now + lead + s.clock_offset;
            Aligner::Picture p;
            if (!s.aligner.picture(at, period, after, least_gap, p)) continue;
            after = p.key_time;
            drawn.push_back(p);
            content.push_back(at);
        }
    }
};

TEST(aligner, one_picture_for_each_key_image) {
    Session s;
    s.path = [](double t) { return Vec3{0.1 * t, 1.2, 0.5}; };   // the phone moves, 10 cm a second
    s.run(1);
    Frames f;
    f.run(s, 0.5);
    CHECK(f.drawn.empty());   // no alignment yet
    s.aligner.force(s.truth, s.now);
    f.run(s, 2);
    // 30 key images a second: 60 pictures in 2 s, give or take the ends.
    CHECK(f.drawn.size() >= 59 && f.drawn.size() <= 61);
    for (size_t i = 0; i < f.drawn.size(); i++) {
        const Aligner::Picture& p = f.drawn[i];
        // Each is drawn in the frame nearest its key image: within half a
        // frame. The first may be later: no earlier frame could draw it.
        CHECK_NEAR(f.content[i], p.key_time, (i > 0 ? f.period / 2 : 1.0 / 60) + 1e-9);
        // A key time is one of the phone's: a whole number of 30ths in its clock.
        double steps = (p.key_time - s.clock_offset) * 30;
        CHECK_NEAR(steps, std::round(steps), 1e-6);
        if (i > 0) CHECK_NEAR(p.key_time - f.drawn[i - 1].key_time, 1.0 / 30, 1e-9);   // none twice, none skipped
        // The pose is one the phone sent, the newest then, in headset coordinates.
        CHECK(p.pose_time < f.content[i] - f.lead + 1e-9 && p.pose_time > f.content[i] - f.lead - 1.0 / 60 - f.period);
        CHECK_NEAR(length(p.position - s.truth.apply(s.path(p.pose_time))), 0, 1e-9);
        CHECK_NEAR(angle_between(p.rotation, s.truth.apply(s.rotation)), 0, 1e-4);
    }
}

TEST(aligner, pictures_keep_to_the_least_gap) {
    Session s;
    s.run(1);
    s.aligner.force(s.truth, s.now);
    Frames f;
    f.run(s, 2, 1.0 / 15);   // at most 15 a second from 30 key images
    CHECK(f.drawn.size() >= 29 && f.drawn.size() <= 31);
    for (size_t i = 1; i < f.drawn.size(); i++)
        CHECK_NEAR(f.drawn[i].key_time - f.drawn[i - 1].key_time, 2.0 / 30, 1e-9);
}

TEST(aligner, a_late_frame_draws_for_the_key_image_nearest_it) {
    Session s;
    s.run(1);
    s.aligner.force(s.truth, s.now);
    Frames f;
    f.run(s, 0.5);
    size_t before = f.drawn.size();
    double last = f.after;
    s.run(0.1);          // the app stalls for a tenth of a second: three key images pass
    f.run(s, 0.5);
    CHECK(f.drawn.size() > before);
    // The first picture after the stall is for the key image nearest its
    // own moment, not for one of those that passed.
    CHECK_NEAR(f.content[before], f.drawn[before].key_time, 1.0 / 60 + 1e-9);
    CHECK(f.drawn[before].key_time - last > 3.5 / 30);
}

// The phone's app starts again while the headset's goes on. The phone's
// clock does not go back (PROTOCOL.md, `pt`), so the key images of the new
// run come after the picture drawn last, and pictures go on.
TEST(aligner, pictures_go_on_when_the_phones_app_starts_again) {
    Session s;
    s.run(1);
    s.aligner.force(s.truth, s.now);
    Frames f;
    f.run(s, 1);
    size_t before = f.drawn.size();
    CHECK(before >= 28);
    // Away for 3 s: no poses. Then a new session, its clock gone on.
    s.now += 3;
    s.next_pose = s.now;
    s.aligner.restart_phone();
    s.aligner.add_pong(s.now, s.now + s.clock_offset + 0.0025, s.now + 0.005);
    f.run(s, 1);
    // A second of the new run: 30 key images, less the first few while the
    // new poses give the rhythm.
    CHECK(f.drawn.size() - before >= 25);
    CHECK(f.drawn[before].key_time > f.drawn[before - 1].key_time + 3);
}

TEST(aligner, no_picture_from_a_silent_phone) {
    Session s;
    s.run(1);
    s.aligner.force(s.truth, s.now);
    Aligner::Picture p;
    double at = s.now + 0.04 + s.clock_offset;
    CHECK(s.aligner.picture(at, 1.0 / 72, 0, 0, p) || s.aligner.picture(at + 1.0 / 72, 1.0 / 72, 0, 0, p));
    // The same question a second later, with no pose since.
    CHECK(!s.aligner.picture(at + 1, 1.0 / 72, 0, 0, p));
    CHECK(!s.aligner.picture(at + 1 + 1.0 / 72, 1.0 / 72, 0, 0, p));
}

TEST(aligner, readings_before_the_clock_is_known_find_no_pose) {
    Aligner a{quest3_profile()};
    a.set_lever({0, 0, 0});
    PhonePose p;
    p.time = 1000;
    p.tracking = true;
    a.add_pose(p);
    p.time = 1000.02;
    a.add_pose(p);
    QrReading r;
    r.time = 10;
    r.width = 0.05;
    a.add_qr(r);
    a.update(11);
    CHECK(a.state().points == 0);
}
