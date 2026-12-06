// Every threshold the core uses, in one place, with where it came from.
//
// "Measured" values were found by a spike; do not change one without
// measuring again. The findings are in spikes/FINDINGS.md, the rules in
// docs/DESIGN.md ("Alignment"). "Protocol" values are fixed by
// docs/PROTOCOL.md, version 0.
#pragma once

namespace onlooker::tuning {

// ---- Clock (DESIGN.md "Clock")

// Pongs kept; the one with the shortest round trip gives the offset. Old ones
// are forgotten because the clocks drift about 2 ms a minute (spike 3).
constexpr int kPongsKept = 30;

// ---- Pose history (DESIGN.md "Pose history")

// Two poses further apart than this are not interpolated between (spike 3).
constexpr double kMaxPoseGap = 0.1;            // seconds
// The phone's speed is measured over this far either side of a moment.
constexpr double kSpeedHalfWindow = 0.05;      // seconds
// Poses kept. 900 is 15 s at 60 a second; when full, the oldest 300 go.
// Readings are matched at most about 0.55 s back, so this is generous.
constexpr int kPosesKept = 900;
constexpr int kPosesDropped = 300;

// ---- QR readings (DESIGN.md "Inputs")

// A reading whose width differs from the stated size by more than this is
// dropped: those were at the wrong distance (spike 2, 41% of all readings).
constexpr double kMaxWidthError = 0.03;        // fraction of the stated size
// Head speed limits over the last half second. A reading is up to 0.3 s old.
constexpr double kMaxHeadTurn = 15.0;          // degrees a second
constexpr double kMaxHeadTravel = 0.05;        // metres a second
constexpr double kHeadWindow = 0.5;            // seconds the head speeds look back
// Readings taken while the phone moves faster than this are centimetres off,
// because the moment of the reading is only roughly known (spike 3).
constexpr double kMaxPhoneSpeed = 0.08;        // metres a second
// Readings older than this no longer count.
constexpr double kPairWindow = 20.0;           // seconds
// Readings kept while pairing.
constexpr int kReadingsKept = 240;
// A reading waits this long before it is matched, so the phone poses on both
// sides of it have arrived.
constexpr double kMatchWait = 0.15;            // seconds

// How late a QR reading may be. The fit tries each of these and keeps the one
// that makes the points agree best. Spike 3 measured 100 to 260 ms, different
// from run to run.
constexpr int kDelayCount = 11;
constexpr double kDelays[kDelayCount] = {0, 0.04, 0.08, 0.12, 0.16, 0.20,
                                         0.24, 0.28, 0.32, 0.36, 0.40};
constexpr int kStartDelayIndex = 4;            // 0.16 s
// A new delay is chosen only from at least this many readings, and only when
// the best and worst delays differ by more than this.
constexpr int kDelayMinReadings = 12;
constexpr double kDelayMinGain = 0.002;        // metres of fit error

// ---- The fit (DESIGN.md "Two ways to the heading")

// The QR positions are never better than this.
constexpr double kErrorFloor = 0.002;          // metres
// Sideways spread below which positions say nothing about the heading.
constexpr double kMinSpread = 0.12;            // metres
// Outliers: points further out than the larger of this and three times the
// sorted residual at index n / 4 are dropped.
constexpr double kOutlierFloor = 0.008;        // metres
constexpr double kOutlierFactor = 3.0;
constexpr int kOutlierPasses = 4;
// The scale is only solved when sightings are this far apart, and only
// accepted inside these bounds (spike 3, run 7: 1.2%).
constexpr double kScaleSpan = 1.0;             // metres
constexpr double kMinScale = 0.97;
constexpr double kMaxScale = 1.03;

// The heading from the QR's orientation. A reading whose QR leans more than
// this against gravity is dropped; the readings must agree within the scatter
// (10th to 90th percentile); the result is taken as unsure by kTurnDoubt
// (spike 4: 0.1 to 1.7 degrees against the heading from positions).
constexpr double kMaxTilt = 2.0;               // degrees
constexpr double kMaxScatter = 2.0;            // degrees
constexpr double kTurnDoubt = 1.2;             // degrees

// ---- When pairing ends (DESIGN.md "When pairing ends")

constexpr double kSolveInterval = 1.0;         // seconds between fits
constexpr int kQuickPoints = 6;                // fewest readings
constexpr double kQuickSeconds = 2.0;          // spread over at least this long
constexpr double kLockDoubt = 0.4;             // degrees: this sure locks at once
constexpr double kStillSpeed = 0.02;           // metres a second: the phone is held still
constexpr double kStillTime = 1.5;             // seconds it must have been still

// ---- After pairing (DESIGN.md "After pairing")

// A sighting after this long without the QR is a new arrival.
constexpr double kArrivalGap = 3.0;            // seconds
// Readings after locking are not counted towards pairing again for this long.
constexpr double kRepairQuiet = 3.0;           // seconds
// This many sightings, each within kArrivalGap of the one before, mean the
// user is showing the QR on purpose: pair again.
constexpr int kRepairReadings = 4;
// While pairing again: this many readings in a row further than kMissLimit
// from the old alignment mean the phone's coordinates moved. The offset alone
// is refitted from them.
constexpr double kMissLimit = 0.025;           // metres
constexpr int kMissStreak = 4;
constexpr int kChecksKept = 5;

}  // namespace onlooker::tuning
