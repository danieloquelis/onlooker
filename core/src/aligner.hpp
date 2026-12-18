// Pairing and alignment on the headset: QR readings matched to the phone's
// poses, the fit run once a second, the lock, checks after it, pairing again.
//
// Everything is in the core's one convention (maths.hpp): right-handed, y
// up, metres. Positions and rotations on the headset side are relative to
// the room anchor. What depends on the headset's QR tracker comes in as a
// TrackerProfile.
//
// Not thread-safe: call it from one thread.
#pragma once

#include <deque>
#include <string>
#include <vector>

#include "alignment.hpp"
#include "clock.hpp"
#include "pose_history.hpp"
#include "profile.hpp"
#include "tuning.hpp"

namespace onlooker {

enum class HeadingFrom { None = 0, Positions = 1, Orientation = 2 };

enum class QrOutcome { Queued = 0, WrongSize = 1, HeadMoving = 2, NoLever = 3 };

struct QrReading {
    double time = 0;          // headset clock, when the reading reached the app
    Vec3 centre;              // centre of the code
    double width = 0;         // metres, as measured by the tracker
    // The code's rotation, in the core's axes for a code (alignment.hpp). A
    // tracker that gives none sets has_rotation false; the heading then comes
    // from positions alone.
    bool has_rotation = true;
    Quat rotation;
    // Headset clock, when the tracker says the code was at this pose. A
    // tracker that does not say sets has_capture_time false; the fit then
    // searches for how late the readings are.
    bool has_capture_time = false;
    double capture_time = 0;
    double head_turn = 0;     // degrees a second, see HeadMotion
    double head_travel = 0;   // metres a second
};

struct AlignerEvent {
    enum class Kind { Fit = 0, Lock = 1, Check = 2, Repair = 3 };
    Kind kind = Kind::Fit;
    double time = 0;          // headset clock. For a check, the reading's time

    // Fit and Lock.
    int points = 0;           // readings the fit had
    int used = 0;             // of those, kept
    Alignment alignment;
    double error = 0;         // root mean square miss, metres
    double span = 0;          // sideways spread, metres
    double doubt = 0;         // degrees
    HeadingFrom from = HeadingFrom::None;
    double delay = 0;         // seconds
    int epoch = 0;
    bool offset_only = false; // refitted the offset alone, heading kept
    bool have_positions = false;
    double position_heading = 0, position_doubt = 0;   // degrees
    int orientation_count = 0;                          // readings with a heading
    double orientation_heading = 0, orientation_scatter = 0;   // degrees, when the count is at least kQuickPoints
    Vec3 centre;              // Lock: the mean of the headset points

    // Check.
    double check_error = 0;   // metres from where the alignment puts the screen
    double distance = 0;      // metres from the pairing centre
    bool arrival = false;     // first reading after a while without the QR
    Vec3 seen, predicted;
};

struct AlignerState {
    bool aligned = false;     // an alignment exists (maybe still pairing)
    bool locked = false;      // pairing is over
    bool provisional = false; // offset refitted after a jump, heading carried over
    int pairings = 0;
    Alignment alignment;
    double error = 0, span = 0, doubt = 99;
    int used = 0;
    HeadingFrom from = HeadingFrom::None;
    double delay = 0;         // seconds readings without a capture time are taken as late
    // Pairing progress, as of the last fit.
    int points = 0;
    double points_seconds = 0;   // from the first to the last reading
    double recent_speed = 0;     // fastest phone speed in the last kStillTime
    double last_head_reject = -10, last_speed_reject = -10, last_qr = -10;   // headset clock
    // Checks after pairing.
    int check_count = 0;
    double last_check_error = 0, arrival_error = 0, check_distance = 0;
    Vec3 pairing_centre;
};

class Aligner {
public:
    // The profile must be valid() (profile.hpp).
    explicit Aligner(const TrackerProfile& profile);

    // From the pairing QR (PROTOCOL.md `s`).
    void set_qr_size(double millimetres) { qr_mm_ = millimetres; }
    // From the phone's info: lens to QR centre in the camera's frame, metres.
    void set_lever(Vec3 lever);
    bool has_lever() const { return have_lever_; }
    // The code's rotation in the phone camera's frame. Until the phone states
    // it, kUprightCodeInCamera.
    void set_code_in_camera(Quat rotation) { code_in_camera_ = normalised(rotation); }

    void add_pose(const PhonePose& pose) { poses_.add(pose); }
    void add_pong(double ping_time, double phone_time, double arrival) { clock_.add_pong(ping_time, phone_time, arrival); }
    QrOutcome add_qr(const QrReading& reading);

    // Matches readings that have waited kMatchWait, and runs the fit when one
    // joined those of this pairing, or kSolveInterval after the last fit.
    // Call once a frame.
    void update(double now);
    // The two halves of update, for a caller that sets the fit's rhythm itself
    // (the log replay). match says whether a reading joined those of this
    // pairing.
    bool match(double now);
    void solve(double now);

    // A made-up alignment, locked at once. For tests without a QR.
    void force(const Alignment& alignment, double now);

    // The phone's app started again: its clock and poses start afresh. The
    // alignment stays, until the phone names another world (set_world).
    void restart_phone();
    // The phone's world id, from its info. An alignment made in another
    // world is dropped, and the aligner waits for a scan. Empty: the phone
    // does not say, and nothing is dropped.
    void set_world(const std::string& world);
    // The world the alignment was made in; empty if none is known.
    const std::string& aligned_world() const { return aligned_world_; }
    // A kept alignment, locked at once, for `world` (PROTOCOL.md, "Keeping a pairing").
    void restore(const Alignment& alignment, Vec3 centre, const std::string& world, double now);

    bool next_event(AlignerEvent& event);
    const AlignerState& state() const { return state_; }
    const ClockSync& clock() const { return clock_; }
    const PoseHistory& poses() const { return poses_; }

    // Whether the frame the headset is about to draw should also be drawn
    // from the phone, and from where. `content_time` is the moment that
    // frame's content stands for (its display time), in the phone's clock;
    // `frame_period` the time from one of the headset's frames to the next.
    // The phone keeps a camera image every so often (its key images). One
    // picture is drawn for each, in the headset frame whose moment is
    // nearest: the first frame that comes within half a frame period of it.
    // `after` is the key time of the picture drawn last (0: none), and
    // `least_gap` the least time between two pictures. The pose is the
    // phone's newest, as it is: the phone knows where it really was at the
    // key image and turns the picture by the difference (DESIGN.md, "How one
    // frame travels"). False until aligned, without a rhythm of key poses,
    // or when the newest pose is not tracking or older than kMaxPoseAge.
    struct Picture {
        double key_time = 0;    // the key image it is for, phone clock
        double pose_time = 0;   // when the phone was at the pose, phone clock
        Vec3 position;          // headset coordinates
        Quat rotation;
    };
    bool picture(double content_time, double frame_period, double after, double least_gap, Picture& out) const;

private:
    struct Reading {
        double time = 0;
        int epoch = 0;
        Vec3 headset;
        bool has_qr = false;   // the reading came with the code's rotation
        Quat qr;
        // One entry per delay of the profile. A reading with a capture time
        // has the same values in all of them.
        Vec3 phone[tuning::kMaxDelays];
        Quat rotation[tuning::kMaxDelays];
        double speed[tuning::kMaxDelays] = {};
        bool ok[tuning::kMaxDelays] = {};
    };
    bool everywhere(const Reading& reading) const;

    void check(Vec3 phone, Vec3 headset, double time);
    void check_point(const Point& point, double time, double now);
    void unlock(double now);
    void lock(double now);
    void choose_delay(double now);
    void build_points(double now);
    void offset_only(double now);

    TrackerProfile profile_;
    PoseHistory poses_;
    ClockSync clock_;
    double qr_mm_ = 50;
    Vec3 lever_;
    bool have_lever_ = false;
    Quat code_in_camera_ = kUprightCodeInCamera;

    std::deque<QrReading> pending_;
    std::vector<Reading> readings_;
    std::vector<Point> points_;
    std::vector<double> turns_;
    double first_point_ = 0, last_point_ = 0;
    int delay_index_ = 0;

    double last_solve_ = 0;
    double lock_time_ = 0;
    bool pair_again_ = false;
    int repair_count_ = 0;
    double last_repair_reading_ = 0;
    double last_check_ = -1e9;
    std::deque<double> checks_;
    int miss_streak_ = 0;
    double miss_since_ = 0;

    std::string world_;           // the phone's, from its newest info
    std::string aligned_world_;   // the one the alignment was made in
    bool forced_ = false;         // the alignment is made up (force), for any world

    AlignerState state_;
    std::deque<AlignerEvent> events_;
};

}  // namespace onlooker
