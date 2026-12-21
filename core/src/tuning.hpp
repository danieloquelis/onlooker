// Every threshold of the core that holds for any device, in one place, with
// what it rests on. The limits that depend on the headset's QR tracker are
// not here: they are a TrackerProfile (profile.hpp), given when an aligner is
// made.
//
// "Measured" values were measured on the devices; do not change one without
// measuring again. The rules are in docs/DESIGN.md ("Alignment").
// "Protocol" values are fixed by docs/PROTOCOL.md.
#pragma once

namespace onlooker::tuning {

// ---- Clock (DESIGN.md "Clock")

// Pongs kept; the one with the shortest round trip gives the offset. Old ones
// are forgotten because the clocks drift about 2 ms a minute (measured).
constexpr int kPongsKept = 30;

// ---- Pose history (DESIGN.md "Pose history")

// Two poses further apart than this are not interpolated between. Measured.
constexpr double kMaxPoseGap = 0.1;            // seconds
// The phone's speed is measured over this far either side of a moment.
constexpr double kSpeedHalfWindow = 0.05;      // seconds
// Poses kept. 900 is 15 s at 60 a second; when full, the oldest 300 go.
// Readings are matched at most about 0.55 s back, so this is generous.
constexpr int kPosesKept = 900;
constexpr int kPosesDropped = 300;

// ---- Pictures (DESIGN.md "How one frame travels")

// The newest pose is looked for among this many of the last to arrive: over
// UDP a pose can overtake another by a place or two. Chosen, not measured.
constexpr int kNewestWindow = 8;
// The rhythm of the phone's key images is read from this many key poses.
// Chosen, not measured: a quarter of a second at 30 a second.
constexpr int kKeysWatched = 8;
// Key images closer together or further apart than this are no rhythm.
// Chosen: 240 a second is faster than any phone camera, 2 a second slower
// than any picture worth sending.
constexpr double kMinKeyPeriod = 1.0 / 240;    // seconds
constexpr double kMaxKeyPeriod = 0.5;          // seconds
// No picture is drawn from a pose older than this at the moment the
// picture stands for: the phone has stopped sending. Measured on the
// devices, the newest pose is about 50 ms old when the headset renders
// (80 ms at most), and a picture stands for a moment some 40 ms after that.
// Chosen.
constexpr double kMaxPoseAge = 0.5;            // seconds

// ---- QR readings (DESIGN.md "Inputs")

// The head's speed limits (in the tracker's profile) look this far back.
constexpr double kHeadWindow = 0.5;            // seconds
// Readings taken while the phone moves faster than this are centimetres off,
// because the moment of the reading is only roughly known. Measured.
constexpr double kMaxPhoneSpeed = 0.08;        // metres a second
// Readings older than this no longer count.
constexpr double kPairWindow = 20.0;           // seconds
// Readings kept while pairing.
constexpr int kReadingsKept = 240;
// A reading waits this long before it is matched, so the phone poses on both
// sides of it have arrived.
constexpr double kMatchWait = 0.15;            // seconds

// How late a QR reading is, is tried at several delays (the tracker's
// profile says which). The most a profile may ask for:
constexpr int kMaxDelays = 16;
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
// accepted inside these bounds (the two devices were measured 1.2% apart
// once).
constexpr double kScaleSpan = 1.0;             // metres
constexpr double kMinScale = 0.97;
constexpr double kMaxScale = 1.03;

// ---- When pairing ends (DESIGN.md "When pairing ends")

constexpr double kSolveInterval = 1.0;         // seconds to the next fit when no reading brings one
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
// person filming is showing the QR on purpose: pair again.
constexpr int kRepairReadings = 4;
// While pairing again: this many readings in a row further than kMissLimit
// from the old alignment mean the phone's coordinates moved. The offset alone
// is refitted from them.
constexpr double kMissLimit = 0.025;           // metres
constexpr int kMissStreak = 4;
constexpr int kChecksKept = 5;

// ---- Video (DESIGN.md "Video", PROTOCOL.md "Video channel")

// A key frame every this many seconds, so a decoder can start within a
// second. Protocol.
constexpr int kKeyFrameInterval = 1;           // seconds
// Decoded frames waiting to be taken. When full, the oldest is dropped: the
// phone draws the newest, and drawing may fall behind where decoding may
// not. Chosen, not measured: 4 frames is 0.13 s at 30 a second.
constexpr int kDecodedKept = 4;

// How long the Android decoder waits for a picture's frame, in seconds. A
// frame that has not come by then counts as failed. Chosen: a quarter of a
// second is 7 frames at 30 a second. On a Galaxy S24 a frame of the
// headset's stream takes 8 to 21 ms, the slowest of 91 some 80 ms.
constexpr double kDecodeWait = 0.25;

// ---- The link (DESIGN.md "Link", PROTOCOL.md "Control channel")

// Hello repeated until an info with lever and intr has arrived. Protocol.
constexpr double kHelloInterval = 0.5;         // seconds
// Pings: quickly at first, so the clock offset is known within 5 s, then
// once a second. Protocol.
constexpr double kPingFastInterval = 0.2;      // seconds
constexpr int kPingFastCount = 25;
constexpr double kPingInterval = 1.0;          // seconds
// The headset gives up a video connection attempt after this long, and
// tries again this long after a failure or a lost connection.
constexpr double kVideoConnectTimeout = 2.0;   // seconds
constexpr double kVideoRetry = 1.0;            // seconds
// Messages from the phone waiting to be taken; when full, the oldest go.
// Chosen, not measured: 10 s of poses at 60 a second.
constexpr int kMessagesKept = 600;
// Video packets waiting to be sent, or to be taken on the phone. When full,
// frames are left out until the next key frame. Chosen, not measured: half a
// second at 30 frames a second; older than that is no use live.
constexpr int kVideoQueued = 15;
// Sound packets waiting to be sent, or to be taken on the phone. When full
// the headset leaves the new one out and the phone drops its oldest. Chosen,
// not measured: 1.4 s at the 47 packets a second of the Quest 3 with Unity.
constexpr int kSoundQueued = 64;
// Wearer packets waiting to be sent, or to be taken on the phone. When full
// the headset leaves the new one out and the phone drops its oldest. Chosen:
// one goes with each picture, so as many as pictures (kVideoQueued) on the
// headset would do; the phone holds them until their pictures are decoded,
// which is later, so both hold two seconds' worth at 30 a second.
constexpr int kWearerQueued = 64;
// The sound engine's clock against the caller's is taken from the blocks of
// this long, and of as long again before (sound.hpp). Chosen: several times
// the longest the hand-overs' pattern can take to repeat, which is under a
// second for any block and burst sizes in use.
constexpr double kSoundClockWindow = 2.0;      // seconds
// A block handed over this much later than the earliest: the engine stood
// still. Chosen: more than any engine buffers ahead (85 ms on the Quest 3
// with Unity: 4 blocks of 512 at 24,000 a second, measured).
constexpr double kSoundClockJump = 0.25;       // seconds
// After the phone's details change, its info goes again after this many
// pings, besides at once. Protocol.
constexpr int kInfoRepeats = 3;
// Two sources of sound are added on one track. What one source has is
// held until the other has got as far, but no longer than this: then it
// is written without, and what the other brings for that stretch later is
// left out. Chosen, not measured: several times the 21 ms of a packet from
// the Quest 3 and the 20 to 100 ms a phone's microphone hands over at a
// time, and short against a recording.
constexpr double kSoundMixWait = 0.5;          // seconds
// The largest control datagram read. The largest message, an info, is well
// under this.
constexpr int kMaxDatagram = 4096;
// The thread wakes at least this often, with nothing to do.
constexpr double kLinkIdle = 0.1;              // seconds
// PROTOCOL.md, "Losing the link". The headset calls the phone
// lost after this long without a message from it that opens: it sends 60
// poses a second. Chosen, not measured.
constexpr double kHeadsetLostAfter = 2.0;      // seconds
// The phone calls the headset lost after this long without a ping that
// opens: they come every second. Chosen, not measured.
constexpr double kPhoneLostAfter = 3.0;        // seconds
// How many times a bye goes, at once (PROTOCOL.md, "Ending").
constexpr int kByeRepeats = 3;


// ---- Depth (DESIGN.md "Depth", PROTOCOL.md "Distances")
// The distances a packed frame can carry reach this far, in metres; farther
// is "far". Chosen: the reach of the phone's depth sensor, which is what
// they are compared with (about 5 m on the iPhone 15 Pro, by Apple's word,
// not measured). One video level is then 2.2 cm.
constexpr float kDepthRange = 5.0f;
// A level this close to the far one is read as far: the encoder moves a
// level by 1 where the scene is smooth (999 in 1000, measured on a Quest 3).
constexpr float kDepthFarSlack = 4.0f;   // levels
// A real thing hides content only if it is nearer than the content by more
// than this. It keeps the headset's drawn hands in front of the real ones
// they lie on (drawn 2 to 3 cm off) and covers one level (2.2 cm) and the
// sensor's error. Chosen, not measured; the phone's Settings can set 2 or
// 5 cm instead.
constexpr float kDepthMargin = 0.10f;    // metres
// From hidden to shown over this much more, so an edge does not flicker
// between two levels. Chosen, not measured.
constexpr float kDepthRamp = 0.04f;      // metres

}  // namespace onlooker::tuning
