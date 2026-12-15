# Onlooker: design for the first release

Written 2026-12-06, when the spikes ended. It turns their answers into what to
build. Read [PLAN.md](PLAN.md) first for the goal and the milestones, and
[PROTOCOL.md](PROTOCOL.md) for the wire format.

Two kinds of statement appear here, and they are marked:

- **Proven**: measured in a spike. The number and the place it came from are
  given. Do not re-derive it; do not change it without measuring again.
- **Proposed**: a design choice nobody has built yet. It is the best current
  guess. If it turns out wrong, change it and say so here.

## The spikes

The spikes were throwaway, and none of their code moved into the product.
Every detail below was first read off them, on the real devices. Their code
and captures were removed on 2026-12-15, on the user's word, and taken out of
the history too; what they found, with the numbers, is in
[FINDINGS.md](FINDINGS.md). Three of their recordings stay, because the
tests read them: `core/tests/data/take1.jsonl` and `headset-stream.olv`
(spike 5) and `run3.jsonl` (spike 4). Where this page names a spike's file,
it is that history; the product's code is now the reference.

## The parts

```
plugins/unity   Unity package. Runs inside the developer's app on the headset.
                Owns: the extra camera, packing, the Quest adapter (QR
                readings, room anchor), settings. C# with a thin binding.

core            C++17 library with a C API. Runs on both devices.
                Owns: protocol, link, clock, pose history, alignment, session
                state, video packets, encoder and decoder backends.

apps/ios        iPhone app. Owns: ARKit capture, the QR on screen, compositing,
                preview, recording. Swift with a thin binding.
```

The rule for what goes where: if a second headset or a second phone platform
would need the same code, it belongs in the core. If it touches an engine or
an OS service that only exists on one platform, it belongs in the wrapper.

### What the core must not depend on

No engine, no UI, no platform SDK in the portable part. The alignment, the
clock, the protocol and the session logic must build and run their tests on a
Mac with nothing attached. That is what makes most of the work checkable
without a headset on someone's head.

Platform code (MediaCodec, VideoToolbox) sits behind one small interface each,
in its own folder, compiled only for its OS.

## How one frame travels

Steps 1, 2, 4 and 5 are spike 5's, proven there. Steps 3 and 6 were
changed after step 6's first take (2026-12-13, "Step 6's first take"
below): built, run on the desk on both devices, not yet in a take.

1. The phone's tracking delivers a camera frame with a pose, 60 times a
   second. The phone sends every pose. A thirtieth of a second apart, a frame
   is a key frame (every second one at 60): the phone keeps a copy of its
   camera image under the frame's timestamp, with how the camera was turned.
2. The headset converts the pose into its own coordinates (alignment, below).
3. The headset draws one picture for each key image, in the one of its own
   frames that is drawn for the moment nearest that image. It places the
   extra camera at the phone's newest pose, as it is, with the phone's lens
   as projection, and renders the app's content with a transparent
   background.
4. A shader packs colour and alpha into one frame in the encoder's pixel
   layout. The frame is read back from the GPU without blocking.
5. A worker thread hands the frame to the hardware encoder with the frame's
   moment, in the phone's clock, as presentation time. The encoder's output
   goes out over TCP, with the time of the pose the picture was drawn from.
6. The phone decodes each frame, finds the kept camera image taken nearest
   its moment (waiting for it if it is still to come), moves the picture by
   as much as the phone turned since the pose it was drawn from, composites,
   shows the result and appends it to the recording.

**Why step 3 is this way.** The app draws its hands where the headset
expects them a little ahead, when the frame is shown. A picture can only be
right over a camera image of that same moment. The headset's frames (72 a
second) and the phone's key images (30 a second) do not line up, so each
key image gets the frame nearest to it: half a frame away at most, 6.9 ms
at 72 a second. The camera hands an image over some 41 ms after taking it,
so the headset cannot wait for a key pose and then draw: it reads the key
images' rhythm from the key poses it has and looks ahead
(`onlooker_aligner_picture`).

**Why the newest pose as it is.** The newest pose the headset has is some
70 to 90 ms older than the picture's moment. Carrying it forward by its
speed does not help where it matters: measured on the first take's and
spike 5's poses, 100 ms ahead, a phone held by hand (4 degrees a second)
is 0.4 degrees off if the pose is held and 0.6 degrees off if it is
carried forward (median; 95% within 2.0 and 2.8 degrees). So the headset
does not guess. It says which pose it used, and the phone, which knows how
it was turned then and at the key image, undoes the turn in the picture
(`onlooker_picture_correction`: the picture seen through the lens from the
other direction). That is exact for far content and for a phone that only
turns. What the phone moved sideways in those 90 ms is not undone: 2 to
4 mm by hand (median, 10 mm at 95%), nothing on a tripod.

Measured, spike 5: 30 frames a second end to end, none lost in a three
minute take; about 60 ms from pose to frame arriving (median, to a stand-in
on a Mac).

Measured with the new steps, on the desk, 2026-12-13:

| Run | Result |
|---|---|
| The two stand-ins on the Mac, 10 s | 299 pictures, each 3.3 ms from its key image (median), 6.2 ms at most; no key image with two or with none |
| The test app on the Quest 3 against the stand-in phone, 51 s | 30.00 pictures a second, one for every key image; each 2.9 ms from its key image (median), 6.9 ms at most; a picture reaches the phone 40 ms after its moment, about when the camera would hand over that image |
| The stand-in headset against the app on the iPhone 15 Pro, 24 s | 717 pictures, 30.0 a second, every one over the image nearest its moment (3.3 ms median, 6.5 ms at most), none without an image, no image used twice; each drawn from a pose 87 ms old and turned by what the phone turned since (0.22 degrees median, 4.1 at most; the phone was being handled). Shown 44 ms after its camera image was taken (median); in the first take it was 109 ms |

Not yet seen: the turned picture on the phone's screen with real content.
The matrix is tested in the core, and the way it is applied in the
phone's compositor (which way is right, which is down); that the two agree
with ARKit's axes on the phone is worked out, not watched. A take with the
phone panned by hand shows it: content must stay on its spot.

## Core

### Clock

See PROTOCOL.md. Keep the last 30 pongs, use the offset of the one with the
shortest round trip. **Proven**: 5 ms round trip, about 2 ms a minute of drift.

### Pose history

- Poses arrive with the phone's timestamp, an epoch and a tracking state.
- When the epoch changes, drop every stored pose: the older ones are in a
  different coordinate system.
- To get the pose at a given phone time, interpolate between the two poses
  either side of it. Refuse if either is not in normal tracking, if they are
  in different epochs, or if they are more than 0.1 s apart.
- The phone's speed at a time is the distance between the poses 0.05 s before
  and after it, divided by 0.1 s.

- The newest pose is the one with the latest time among the last few to
  arrive, not the last to arrive: a burst can come out of order.
- The key images' rhythm: from the last 8 key poses, the usual step between
  them (the middle one of the steps) and, from that, the time between two
  key images as the whole span divided by the number of steps in it. A
  skipped key image then counts as two steps and does not bend the figure.

**Proven** detail: poses come in bursts over Wi-Fi when the headset is sending
little itself. Never assume one pose per frame.

**Built** (step 6): the last two, for `onlooker_aligner_picture`. An
earlier version took the shortest step as the rhythm; times that waver by
a millisecond pulled it short, and pictures drifted up to 13 ms from their
key images and doubled.

### Alignment

The headset is the source of truth. Both devices know which way is down, so
converting a phone position `p` into headset coordinates is

```
headset = turn(heading) * (scale * p) + offset
rotation = turn(heading) * phone rotation
```

where `turn` is a rotation about the vertical.

Conventions, so that every formula on this page has one meaning:

- **Decided, 2026-12-06: the core knows no engine and no device.** It has one
  convention for every position and rotation, on the phone's side and the
  headset's, inside and at its C API: right-handed, y up, metres, a camera
  looking along -z with x to its right. That is OpenXR's and ARKit's, and
  what the wire carries (PROTOCOL.md, "Coordinates"), so phone values go in
  as they arrive.
- An engine with another convention converts in its own wrapper, at the C
  API, on the way in and on the way out. Unity and Unreal are left-handed.
  For Unity (y up, z forward):

  ```
  position (x, y, z)     <->  (x, y, -z)
  rotation (x, y, z, w)  <->  (-x, -y, z, w)
  ```

  This replaces what step 1 first built, where the core worked in Unity's
  convention and flipped the phone's values when decoding them.
- Positions and rotations on the headset side are relative to the room
  anchor.
- A positive heading turns anticlockwise seen from above. **The spikes worked
  in Unity's convention, where it is the other way round: a heading in their
  logs and in `FINDINGS.md` has the opposite sign.** The -35.83
  degrees of `take1.jsonl` is +35.83 in the core. The replay tool converts,
  and prints headings as the logs have them.
- Rotations are normalised when they enter the core. The phone sends them
  rounded to six decimals and the logs keep five, so they are not quite of
  unit length, and the rotation formula skews slightly on such a
  quaternion. **Measured** in step 1: without this, the replay of
  `take1.jsonl` was up to 0.0004 degrees and 0.019 mm from the live values;
  with it, 0.00024 degrees and 0.013 mm, the same as the Python oracle.
- `turn(h)` takes `(x, y, z)` to `(x cos h + z sin h, y, -x sin h + z cos h)`.
  As a quaternion `(x, y, z, w)` it is `(0, sin(h/2), 0, cos(h/2))`.
- Quaternions multiply the usual way: `a * b` applies `b` first.
  `core/src/maths.hpp` has the few lines of quaternion code spelled out.

In the formula above, `scale` is 1 unless sightings
more than 1 m apart say otherwise (the two devices measured distance 1.2%
differently in one run), and is only accepted between 0.97 and 1.03.

Everything on the headset side is stored relative to a spatial anchor, not the
headset's own origin. The origin moves when the user recentres; the anchor
does not. **Proven** in spike 3, run 7.

#### Inputs

One matched reading per sighting of the QR:

- from the headset adapter: the centre of the QR and its measured width, with
  the headset's time the reading reached the app. Two more things if the
  headset's tracker gives them, each with a flag saying whether it is there:
  the code's rotation, and the time the code was captured;
- from the pose history: where the phone's screen centre was at that moment,
  `pose.position + pose.rotation * lever`, and the phone's rotation.

A code's rotation has one meaning in the core, whatever tracker read it: x
to the code's right, y to its top, z out of its face towards the reader. Each
headset adapter turns its tracker's axes into these.

Without a rotation the heading can only come from positions, so the phone
must be moved sideways while pairing. Without a capture time the fit searches
for how late the readings are (below). The Quest 3 gives a rotation and no
capture time.

**The tracker's profile.** Some limits depend on the device that reads the
code, not on the method: how exact its readings are, how late they arrive,
how much head movement spoils them. They are a profile, handed to the aligner
when it is made (`onlooker_tracker_profile`, `core/src/profile.hpp`). The
Quest 3's is the only one measured. Another headset gets its own, measured
the way spikes 2 to 4 measured this one. Everything else on this page is the
method and holds for any device (`core/src/tuning.hpp`).

| In the profile | Quest 3 | Why |
|---|---|---|
| Width may differ from the stated size by | 3% | Readings further off are at the wrong distance (spike 2) |
| Head turning, at most | 15 degrees a second in the last 0.5 s | A reading is up to 0.3 s old |
| Head moving, at most | 0.05 m/s in the last 0.5 s | Same |
| Delays to try | 0 to 0.4 s in steps of 0.04 s, starting at 0.16 s | Spike 3 measured 100 to 260 ms |
| A code may lean against gravity by | 2 degrees | Spike 4 |
| Headings from rotation must agree within | 2 degrees | Spike 4 |
| Doubt of a heading from rotation | 1.2 degrees | 0.1 to 1.7 against positions (spike 4) |

A reading is dropped when it breaks the profile's width or head limits, and
for any device when:

| Rule | Value | Why |
|---|---|---|
| Phone moving | over 0.08 m/s | The moment of the reading is only roughly known |
| Different epoch, or older than 20 s | | Not the same coordinate system; stale |

The Quest's QR readings carry no timestamp and arrive about twice a second.
How late they are is estimated: the fit from positions is run for each delay
of the profile (for the Quest 3, 0 to 0.4 s in steps of 0.04 s), and the
delay with the smallest error wins. A reading that carries a capture time is
matched at that time and takes no part in this.
Nothing changes unless all of this holds: at least 12 readings that have a
phone pose at every one of the eleven delays, the fit succeeds at every delay
(so at least 12 cm of sideways spread), and the best and worst errors differ
by more than 2 mm. Spike 3
measured delays between 100 and 260 ms, different from run to run. The start
value is 0.16 s. With the phone held still nothing can tell delays apart, and
the delay does not matter. A reading waits 0.15 s before it is matched, so the
poses either side of it have arrived.

#### Two ways to the heading

**From positions.** Closed form over the matched points: remove both means,
then

```
heading = atan2( sum(q.x * p.z - q.z * p.x), sum(q.x * p.x + q.z * p.z) )
```

with `p` the phone points and `q` the headset points. Fit, drop points further
out than the larger of 8 mm and three times the sorted residual at index
`n / 4`, fit again, up to four times, stopping when nothing more is dropped
or fewer than 6 points would be left. Its doubt in degrees is
`max(fit error, 2 mm) / sideways spread`. It needs at least 12 cm of sideways
spread to say anything. Height differences and movement towards the headset do
not help.

**From the QR's orientation.** For each reading that has a rotation,

```
m = qr rotation * inverse(code in camera) * inverse(phone rotation)
```

should be a pure turn about the vertical, because
`turn(heading) * phone rotation * code in camera` is where the code should
be. Two facts are kept apart here that the spikes had in one constant
(`QrToCamera`):

- `qr rotation` is in the core's axes for a code. Turning the tracker's axes
  into those is the headset adapter's job ("The Quest adapter" below).
- `code in camera` is the code's rotation in the phone camera's frame. It is
  the phone's to state, as it states `lever`: together they say where the
  code is on the phone. Protocol version 0 does not carry it, so the core
  has the value for a code drawn upright on a screen held upright:
  `(0, 0, 0.7071, 0.7071)`, a quarter turn about the camera's z, because the
  camera's frame is landscape. `onlooker_aligner_set_qr_in_camera` overrides
  it. **Proven** for the iPhone within 0.3 degrees (spike 4, run 2).

Then:

- If `m` turns the up direction more than the profile's tilt limit away from
  up (2 degrees), the reading is dropped.
- The reading's heading is `atan2(-v.z, v.x)` with `v = m * (1, 0, 0)`.
- The heading is the middle one of these. Exactly: take each angle's
  difference from the first reading's, wrapped to -180..180; sort them
  largest first; take element `n / 2` (whole-number division, so the lower of
  two middle values, never their mean); add the first reading's angle back.
- They must agree within the profile's scatter (2 degrees): sorted element
  `n / 10` minus sorted element `9n / 10`.
- The offset: compute `q - turn * (scale * p)` for every point and take the
  mean. Each point's miss is its distance from that mean. Drop the points
  whose miss is over the larger of 8 mm and three times the sorted miss at
  index `n / 4`. The offset is the mean of the rest.
- The doubt of a heading found this way is the profile's (1.2 degrees).

The indexes matter. With 6 or 12 readings a textbook median gives a different
answer, and the replay check below will fail. The spikes sorted smallest
first with headings of the opposite sign; largest first picks the same
readings.

The positions win when their doubt is no more than that of a heading from
rotation (1.2 degrees), or when there are no usable orientations.

#### When pairing ends

The fit runs once a second, not on every reading. Pairing ends at the first
run where there are at least 6 readings, spread over at least 2 s, and either
the doubt is 0.4 degrees or less, or the phone has been still (under 0.02 m/s)
for 1.5 s. Then the alignment is frozen.

**Proven**: 5 to 7.5 s from first sight of the QR to locked, with the phone
held still. The quick heading is good to about 1 degree (0.1 to 1.7 against
the position heading in seven logs; 0.94 between two pairings of one take).

What 1 degree costs: the error pivots around the pairing spot. Content sits
off by 1.7 cm for each metre between it and the pairing spot. Pair near the
wearer. The app should say so.

#### After pairing

- A QR seen again is scored, not used: how far is it from where the alignment
  puts the phone's screen? That number is the honest check of the alignment,
  and is free whenever the screen faces the headset.
- Four such sightings within a few seconds, later than 3 s after locking,
  mean the user is showing the QR on purpose: pair again.
- While pairing again, the old alignment stays in use, with one exception
  the spike has and the logs contain. If four readings in a row are more than
  25 mm from where the alignment puts them, the readings from before the
  first of the four are thrown away and the offset alone is refitted at once,
  keeping the old heading (`CheckPoint` and `OffsetOnly` in
  `PhonePoseSpike.cs`). It shows in a log as a `fit` with `offsetOnly`. The
  full fit then replaces it when pairing ends. A re-scan far from the first
  pairing spot triggers this, as in `take1.jsonl`. Keep the rule: it decides
  which readings the second pairing uses.
- A new epoch from the phone is not handled beyond dropping stored poses. The
  phone warns its user (below). The moving mode will deal with it.

#### Testing it without devices

Every spike session wrote a log: each QR reading as the headset saw it
(`qr`), each phone message with its arrival time (`pose`, `pong`, `info`, with
`hr`), and what the live fit produced (`fit`, `lock`, `check`). Replaying a
log through the new solver must give the logged `lock` and `check` values.

| Log | What it holds |
|---|---|
| `core/tests/data/take1.jsonl` (spike 5) | Pairing by orientation, a re-scan 2.05 m away (error 4.7 cm), a second pairing |
| `core/tests/data/run3.jsonl` (spike 4) | Tripod: pairing, re-scan 0.8 m away (1.4 cm), second pairing 0.13 degrees from the first |

Spike 4's `run1` and `run2` (pairing by positions, the slow old way) and
spike 3's eight runs (longer walks, drift, a 12 cm map jump and scale in
run 7) went with the spikes on 2026-12-15.

The exact match is to the live values in the same log. Older logs were made by
older versions of the rules, so replaying them gives a comparison, not an
equality.

This is known to work. Spike 5's `replay.py` did it in Python for the path
the last takes used (heading from the QR's orientation, phone held still).
On `take1.jsonl` and on spike 4's `run3.jsonl` it matched the live values to
0.0002 degrees and 0.01 mm, and gave the same re-scan errors (47.1 mm and
14.1 mm). It was the oracle for the new solver: same inputs, same outputs.
Step 1's C++ holds to it (`core/tests/test_replay.cpp`).

What the replay does not cover:

- **When to lock.** It takes the moments from the log's `lock` lines and
  works out the values at those moments. So the test for the new solver has
  two parts. First, asked for a fit at the logged lock times, it gives the
  logged values. Second, driven by a once-a-second tick, it decides to lock
  on its own; the tick's phase can be read off the log's `fit` lines, which
  are written at each run that produced a fit.
- **The fit from positions and the choice of delay.** The oracle for those
  was spike 5's `PhonePoseSpike.cs`. Test them on made-up points with a
  known answer, as spike 3's `analyse.py --selftest` did (its own fit was an
  older search, not the closed form).

Two details the replay had to get right, both about time: a reading counts
for a fit only once it has waited its 0.15 s, and the clock offset used for a
reading is the one known at that moment, not a later, better one.

**Built** (step 1): the C++ replay, `core/tests/replay.cpp`, feeds a log
through the C API and compares every `fit`, `lock`, `check` and `repair` with
the logged one. It runs both parts above: the fit at the logged moments, and
the fit once a second on its own, in the phase of the logged runs. On
`take1.jsonl` and `run3.jsonl` both agree with the live values to 0.00024
degrees and 0.013 mm (pass mark 0.01 degrees and 0.1 mm), lock at the same
moments, and give the same offset-only refit. The once-a-second result is the
same for any rhythm from 0.98 to 1.014 s. Using a textbook median instead of
element `n / 2` makes `take1.jsonl` fail by 0.06 degrees, as predicted above.

The logs are in the spikes' convention (Unity's, with MR Utility Kit's axes
for a code) and the core is not. The replay converts each reading on the way
in, exactly as a Unity wrapper must, and converts what the aligner gives
back, so the numbers it prints are the ones in the logs. The agreement above
was measured again after the core changed to its own convention and took the
Quest's limits as a profile: unchanged, 0.00024 degrees and 0.013 mm on
`take1.jsonl`, 0.00005 degrees and 0.012 mm on `run3.jsonl`. So the replay is
also the proof that the conversions below are right.
The fit from positions and the choice of delay are tested on made-up sessions
with a known answer (`core/tests/test_aligner.cpp`); no log exercises them.

### Link

**Built** (step 3): `core/src/link/`, over POSIX sockets (Android, iOS,
macOS, Linux; not Windows). One handle per side, each with one thread of
its own:

- The headset's: a hello with `reset` at once, hellos every 0.5 s until an
  `info` with `lever` and `intr` arrives, pings on the protocol's rhythm, and
  the video connection, tried with a 2 s timeout and retried every second
  (spike 5's values). It notes each message's arrival time as it lands, as
  spike 5's receive thread did, so the clock offset is not spoiled by the
  frame loop's rhythm.
- The phone's: listens on both ports, answers a hello with `info` and a ping
  with `pong` from its own thread, at once, as spike 5's network queue did.
  A pong's `pt` must be the phone's clock at the moment of answering.
  Poses go out from the caller's thread the moment they exist.
- Time: the link keeps the caller's clock. Each call that takes `now` sets
  it; between calls the link counts on with the steady clock. The core
  needs no knowledge of which clock a device uses.
- Video: packets wait in a queue of 15 (half a second; chosen, not
  measured). When it is full a frame is left out, and so is every frame
  after it until the next key frame, since each builds on the one before.
  The same rule holds on a new connection. The phone closes a connection
  on a bad header (PROTOCOL.md), and a new connection replaces the old.
- A link may be used from several threads at once, unlike the other
  handles: the headset's frame loop takes messages while its encoder thread
  sends video.

Checks, with pass marks written beforehand:

- Unit tests on loopback (`core/tests/test_link.cpp`): passed 20 runs in a
  row, and under the address, undefined-behaviour and thread sanitizers.
- **Proven on the Mac** (2026-12-07): the two stand-ins against each other
  for 20 s, replaying `headset-stream.olv`. 600 poses at 30.0 a second, all
  key; 600 packets handed over, written and received; 0 left out, 0 bad
  headers; all 593 frames carry the time of a pose the phone sent, and all
  593 decode (VideoToolbox, one session). Round trip 0.1 ms.
- **Phone side proven** (2026-12-08): the stand-in headset against the
  spike 5 phone app on the iPhone, 30 s, phone lying on the desk. One hello,
  50 pings and 50 pongs; `info` arrived with the lever [47, -21, 8] mm and
  the lens (1324.7, 1324.7, 957.1, 720.7 at 1920x1440); poses at 60.0 a
  second, every second one key; clock offset found, round trip 4.1 to
  4.7 ms; a frame for each of the 899 key poses, all written, 0 left out.
  A second run of 20 s with the app's console attached: 597 of 597, and the
  console shows the picture link, the hello and "video decoder started:
  HEVC 1440x2160", with no error after. (The pass mark said 1440x1080; that
  was wrong: the recorded stream is 1440x2160.) Not counted: the spike app
  does not log how many frames it decoded, so the phone's side of "every
  frame" rests on the stand-in having written them all and the decoder
  logging no error.
- **Headset side: every mark met but one** (2026-12-07): the stand-in phone
  against the spike 5 headset app on the Quest 3, 45 s, wear sensor off.
  Hello with `reset` first, 58 pings answered, 1137 poses sent; one video
  connection, 921 frames, 0 bad headers, 0 left out; all 921 carry the time
  of a pose the stand-in sent and all 921 decode; age on arrival 60 ms
  median. **Missed:** the mark of 29 frames a second or more. It ran at
  about 22 to 28, dipping to 13 to 16. That matches spike 5 against its
  Python stand-in (16 to 26 a second, 62 ms median; FINDINGS.md): poses
  arrive in bursts over Wi-Fi and the spike app renders only the newest. The
  mark did not allow for that known finding. The spike app does not log the
  frames it rendered, so a loss on the headset before sending is not ruled
  out. 30 a second is checked in step 6, the take with the real phone.

### Session

**Proposed.** One state machine, the same on both devices, so both can show
the user the same words:

```
idle -> connecting -> pairing -> live -> (pairing again | lost) -> live
```

Version 0 has no notion of a lost link. See PROTOCOL.md for what is missing.
Until version 1 (step 7), the link reports what it knows: whether the
phone's details have arrived, whether video is connected, and counts. The
wrappers show those; `lost` needs the timeouts version 1 adds.

**Coming back after a restart. Built for step 7** (2026-12-15;
PROTOCOL.md, "Version 1"; spike 6 in FINDINGS.md has the numbers). On the
devices the headset came back after a kill without a scan. The phone's
side was built twice: the first build's states were wrong
(`docs/bugs/step7-coming-back.md`), and the second, described here, is
tested on the Mac only. What is the same on every device goes in the core;
what depends on the device's tracker goes in its wrapper, as everywhere
else ("Conventions").

| Part | Where |
|---|---|
| The key, the cipher, the `sid` and counters, the timers for lost, `bye` | Core |
| What the phone shows: one stage, worked out from facts by one rule (`onlooker_phone_stage_of`; PROTOCOL.md, "What the phone shows") | Core |
| The facts: whether a headset lined up with this world (from the headset's own word, `pw`), whether the tracker is finding its place, whether pictures arrive | Each phone app |
| The pairing record: the key, the alignment, the phone's `w`, the phone's address. The core gives it as bytes and takes it back | Core |
| Keeping those bytes in a file | Each wrapper |
| A room reference that outlives the app: the Quest's saved spatial anchor (`SaveAnchorAsync`, SDK 210), the iPhone's saved ARKit map | Each wrapper |
| Waiting for ARKit to find its place before the poses say `s: 2`: tracking `normal`, ARKit's own word, no timer. The search has no limit; the person ends one that does not end ("Pair again", which gives the kept map up) | iPhone app |
| Whether the app is drawing (`dr`): not paused, and the headset on a head (`OVRPlugin.userPresent`) | Unity package |

As built: the package's `Keep.cs` writes the anchor's id and the core's
record to one file after the anchor is saved and at each lock, and reads
it at start (`onlooker_headset_link_create_resumed`,
`onlooker_aligner_restore`). The phone's `PairingStore` keeps `k`, `w` and
the map; `LiveSession` starts ARKit from the map and holds the poses at
`s: 1` until ARKit says it tracks normally.

The first build of the phone's side chose its screen from three guesses,
and each was wrong on the devices: a kept map meant a pairing (the phone
kept a map before any headset had paired); a headset that was silent, or
said "locked", meant locked for this world and drawing (its link pings
"locked" from its own thread while the app draws nothing); and `w` named
the world ARKit was in (ARKit starts a new one by itself after the
background, and when it cannot read a map). The second build takes the
guesses out:

- The headset says which world its alignment was made in (`pw`) and
  whether it is drawing (`dr`). The phone records a pairing only from
  that word, and keeps `w` only together with its map.
- The stage is one value from one rule in the core, tested row by row
  (`core/tests/test_link.cpp`). The session gives it three facts and the
  link's state. The screen shows the stage and decides nothing.
- A new world is made in one place (`LiveSession.newWorld`), for the three
  reasons PROTOCOL.md lists. The app asks ARKit to find its place after an
  interruption (`sessionShouldAttemptRelocalization`), so ARKit does not
  start a world behind the app's back.
- The tests' camera can fail as ARKit does: never find its place, be
  interrupted, fail to read a map.

A wrapper whose platform cannot keep a room reference keeps no record, and
a restart then needs a scan, as in version 0. Whether ARCore can keep
one without Google's cloud is not checked (Android is later).

The package already turns on Meta's anchor support in its build step
(`Editor/BuildSetup.cs`), for the room anchor it makes at each pairing, so
keeping the anchor asks nothing more of the developer.

Measured in spike 6, both devices still, nobody wearing the headset: the
Quest's anchor came back in 0.1 s, within 0.55 cm and 0.43 degrees, in 5 of
5 restarts, while the app's own tracking space moved 83 cm. The iPhone's
map came back in 1.9 s in 5 of 5; the pose was 3 to 4.5 cm off at first and
within 1 cm 5 s later; heading within 0.8 degrees. Not measured: a phone or
headset moved while its app was away, a reboot, another room in between.

### Video

The core owns the packet format and the two backends.

**Encoder, Android. Proven** with Java `MediaCodec` fed from memory:

- Hardware encoders `c2.qti.hevc.encoder` and `c2.qti.avc.encoder`, 1440 by
  2160 and (on the desk only, never drawn on the phone) 1920 by 2160, 30 fps, 12 Mbit/s constant, key frame every second,
  no B-frames, real-time priority, parameter sets in front of key frames,
  BT.709 video range. If the encoder refuses the extra settings, fall back to
  size, colour format, bit rate, frame rate and key interval only.
- Input by `getInputImage`. The encoder wants rows of 1536 bytes for a frame
  1440 wide. Read the row and pixel strides from the image; never assume
  them.
- A frame costs 3.2 ms to copy in and 7 to 11 ms to encode.
- If no input buffer is free, drop the frame and count it. Never wait.

**Built, and passes its check on the Quest 3** (step 2, 2026-12-06): the
NDK's `AMediaCodec` from C++, so the plugin ships one native library and no
Java (`core/src/video/android/mediacodec_encoder.cpp`). It compiles for arm64
with Unity's NDK.

- The NDK has no `getInputImage`, so the encoder's layout cannot be read
  plane by plane as the Java class did. Instead the encoder is asked for
  semi-planar input (NV12), or planar if it refuses. After configuring, it
  reports its row stride and slice height in the input format, and the frame
  is copied to match (`core/src/video/packed.*`). **Proven on the Quest 3**:
  it takes NV12 (format 21) with the full settings and reports rows of
  1536 bytes and 2176 luma rows for a frame 1440×2160. The padding is real:
  a copy that assumed 2160 rows would put the colour 16 rows off.
- The encoder is found by type (HEVC or H.264), not by name, and reports the
  name it got. The spike's Quest gave `c2.qti.*`, and another headset will
  give another name.
- Extra settings (constant bit rate, real-time priority, no B-frames,
  parameter sets before key frames, BT.709 video range) are tried first. If
  refused, the encoder runs on the plain ones and says so.
- The check on the device: `onlooker_encode_check` (DEVELOPING.md, "Core")
  encodes 90 synthetic packed frames on the headset, and
  `onlooker_video_check --pattern` decodes them on the Mac and compares each
  with its source. Pass mark, written before the run: all 90 decode, none
  dropped, and brightness at least 30 dB against the source in the worst
  frame. Result on the Quest 3 (HEVC, 1440×1080 per half, 30 fps, 12 Mbit/s
  asked): `c2.qti.hevc.encoder`; 90 submitted, 90 encoded, 0 dropped, 3 key
  frames; all 90 decode on the Mac with timestamps unchanged; brightness
  worst 51.9 dB (median 68.2), colour difference worst 51.8 dB (median
  69.4).
- Times on the Quest 3, from that run: copying a frame in, median 1.69 ms
  (the Java class took 3.2); submit to packet, median 7.9 ms.
- The run averaged 7.0 Mbit/s of the 12 asked. The synthetic picture is easy
  to compress, so this says nothing about the real stream's rate.

**Decoder, Apple. Proven** with VideoToolbox, on iPhone and on a Mac:

- Split the payload at start codes. Parameter sets (H.264 types 7 and 8; HEVC
  types 32, 33, 34) build the format description. Picture units go to the
  decoder with a four-byte length in front of each instead of the start code.
- A new decoder session whenever the parameter sets change.
- Decode every frame, in order: each builds on the one before. Drawing may be
  skipped when it falls behind; decoding may not.
- Output `420YpCbCr8BiPlanarVideoRange`.

Because VideoToolbox also runs on a Mac, the decoder is tested on the host:
`core/tests/data/headset-stream.olv` is three seconds of the real headset's
stream (91 packets, 90 frames, three key frames, HEVC, 1440 by 2160), from
spike 5. All 90 must decode.

**Built** (step 2), `core/src/video/apple/videotoolbox_decoder.cpp`.
**Measured** on the Mac against the stream:

- all 90 frames decode, none fail, one decoder session; each frame is 1440 by
  2160 and keeps its packet's timestamp exactly;
- started at the second key frame, the 60 frames from there decode;
- the frames are packed frames: the alpha half's colour difference is within
  0.001 of neutral on average, and wherever alpha is clear the colour is
  dark, as premultiplied colour must be;
- 1.1 ms a packet (median); the first, with the decoder starting, 72 ms.

Decoded frames wait in a queue of 4 (`tuning::kDecodedKept`). When it is
full the oldest is dropped and counted: drawing may fall behind, decoding may
not. The frame handed out is the platform's own image (a `CVPixelBufferRef`
on Apple), so the app draws it without a copy. Not run on the phone yet.

### C API

Plain C, opaque handles, no callbacks into managed code from foreign threads:
the wrapper polls. Functions return a status; nothing throws across the
boundary. Times are doubles in seconds, positions three floats, rotations
four floats `x, y, z, w`, all in the core's one convention ("Conventions"
above). The API names what a value means, never where it came from: a QR
reading is a centre, a width and optionally a rotation and a capture time,
not "what MR Utility Kit gives".
Design it from the two wrappers' needs, not in the abstract; what each
wrapper does is in the next two sections.

**Built** (step 1), in `core/include/onlooker/onlooker.h`: the pairing URL,
the control messages, the video packet header, the head motion tracker and
the aligner (pairing, alignment, checks, pairing again). The aligner has an
`update` for the headset's frame loop, and its two halves, `match` and
`solve`, for a caller that sets the fit's rhythm itself (the log replay).

**Built** (step 2): the packed frame's layout, the encoder and the decoder.
Each backend sits behind a C++ interface (`core/src/video/encoder.hpp`,
`decoder.hpp`), with one implementation per OS. Where there is none, create
returns `ONLOOKER_ERROR_UNSUPPORTED`: the encoder exists on Android only, the
decoder on Apple only. Both are polled, like the aligner. The encoder's
`submit` never waits, and `next_packet` gives a packet with its header,
ready to send.

**Built** (step 3): the link, one handle per side
(`onlooker_headset_link_*`, `onlooker_phone_link_*`), polled like the rest.
The headset feeds `onlooker_headset_link_next_message` straight into
`onlooker_aligner_add_message`, and the encoder's packets into
`onlooker_headset_link_send_video`. The phone sets its details, sends each
camera frame's pose, and feeds `onlooker_phone_link_next_video` into the
decoder. A port in use or an unusable address gives
`ONLOOKER_ERROR_NETWORK`.

**Built** (step 6): `onlooker_aligner_picture`, which tells the headset
whether to draw a picture in the frame it is building, and from where
("How one frame travels"); `onlooker_picture_correction`, the matrix the
phone moves a picture by; and a `pose_time` next to the timestamp in the
video header and in the encoder's `submit`. These replace
`onlooker_aligner_key_pose`.

Ground rules for the build. **Built** (step 1) unless marked:

- No third-party code, not even in the tests. The JSON reader and the test
  runner are a few hundred lines in the tree; nothing is fetched.
- Numbers are read with `strtod_l` in the C locale and written with
  `std::to_chars`, so a decimal comma never reaches the wire. Floating-point
  `std::from_chars` is missing from both C++ libraries in use (Apple's before
  macOS 26, the NDK's r27c).
- Android: `arm64-v8a` only, minimum API level 32 (the spike's). Unity's NDK
  (r27c) is at
  `/Applications/Unity/Hub/Editor/6000.5.2f1/PlaybackEngines/AndroidPlayer/NDK`.
  The library builds with it; nothing has run on the headset yet.
- Apple: a static library for iOS 17.0 and later (the spike's minimum) and
  for the Mac, where the tests run. The iOS build compiles; nothing has run
  on the phone yet.

## Unity package

The promise: installing the package is the whole integration.

### What it does each frame

As in "How one frame travels". Which frame a picture is drawn in is asked
of the core every frame, with the moment the frame is drawn for (the Quest
adapter, below) and the frame's length; most frames get the answer no.
**Built**, run on the desk (2026-12-13). The details that matter, all
**proven**:

- The extra camera is a normal camera, disabled, and enabled for one frame at
  a time. Not stereo (`stereoTargetEye` none, `allowXRRendering` off).
- Clear colour `(0, 0, 0, 0)`. Post-processing off: with it on, URP throws
  the alpha away by default. HDR off on this camera: the target is 8 bits a
  channel, and with HDR on URP draws into its own buffer first, which at its
  default precision has no alpha channel. **Proven** in a URP app with HDR on
  (2026-12-12, "Not proven" item 6).
- The app's URP renderer features run on this camera too: a full-screen pass
  of the app's own comes out in the picture. That is what the wearer sees, so
  it is right, as long as the effect keeps alpha. **Proven**, same run.
- Target `ARGB32`, 24-bit depth, 4x MSAA.
- The result is premultiplied alpha. URP's stock opaque, transparent,
  particle and UI shaders all give correct alpha with no changes (spike 1).
- Projection from the phone's `intr`:

  ```
  m[0,0] = 2 fx / w      m[0,2] = 1 - 2 cx / w
  m[1,1] = 2 fy / h      m[1,2] = 2 cy / h - 1
  m[2,2] = -(f + n) / (f - n)      m[2,3] = -2 f n / (f - n)      m[3,2] = -1
  ```

- Packing: one draw into an `R8_UNorm` target `width` by `3 * height`, which
  is byte for byte the encoder's layout for a frame `width` by `2 * height`.
  The shader file documents the rows.
- The picture has the shape of the phone's camera image, the `width` and
  `height` in `intr` (4:3 on the iPhone). Resolution is a setting; shape is
  not. The phone scales the frame by width only, so another shape would not
  line up.
- Readback with `AsyncGPUReadback.RequestIntoNativeArray` into a pool of four
  buffers. If none is free, drop the frame. Do not render a new frame while
  two readbacks are outstanding.
- The copy into the encoder happens on a worker thread, never on the main
  thread.
- Things only the wearer should see (the plugin's own status text) are kept
  out of the extra view. The spike did it with layers, in a way the package
  must not copy: it took layer 5, which is Unity's own UI layer, so an app's
  UI would vanish from the picture, and it removed layer 6 from every camera
  in the scene. The package may not claim or change the app's layers. How to
  hide its own objects from one camera without that is not worked out.

Cost, **proven** (Quest 3, 72 Hz, Vulkan, 1440 by 1080, 30 fps):

| Scene | Extra view | App fps | GPU | CPU | Late frames |
|---|---|---|---|---|---|
| Plain | Off | 72 | 26% | 14% | About 0.1 a second |
| Plain | On | 72 | 27% | 24% | None |
| 1,000 lit spheres | Off | 72 | 82% | 25% | 0.6 to 1.1 a second |
| 1,000 lit spheres | On | 72 | 88% | 40% | 2.1 to 2.6 a second |

The package is not allowed to do worse than this. Its bench mode
(`Runtime/Bench.cs`, with `TestApp~/run_bench.sh` and `TestApp~/bench.py`)
measures the same things; the load is the test app's, not the package's.

The package, **proven**, 2026-12-12 (same headset and settings; the test app
with the package added, against the stand-in phone, nobody in the headset;
10 s a stage, the first time through left out; 2 or 3 passes a row):

| Scene | Extra view | App fps | GPU | CPU | Late frames | Sent |
|---|---|---|---|---|---|---|
| Plain | Off | 72 | 21% | 15% | None | |
| Plain | Rendered, not encoded | 72 | 23% | 15% | None | |
| Plain | On | 72 | 26% | 21% | None | 30 a second, 2.1 Mbit/s |
| 1,000 lit spheres | Off | 72 | 84% | 26% | 0.1 a second | |
| 1,000 lit spheres | Rendered, not encoded | 72 | 82% | 28% | 1.0 a second | |
| 1,000 lit spheres | On | 72 | 80% | 36% | 2.2 a second | 30 a second, 10.7 Mbit/s |

No worse than spike 5 on any column: with the view on, CPU 21% and 36%
against 24% and 40%, late frames 2.2 a second in the heavy scene against
2.1 to 2.6. No frame was lost; the stand-in decoded all 1,203 it was sent.
Most of the heavy scene's late frames come from rendering the second view,
not from encoding it. The headset was installing a system update in the
background during the runs.

At 90 and 120 Hz, **proven**, 2026-12-12 (same settings and test app, its
display rate set by its own start option; plain scene 3 to 6 passes a row,
heavy 3; the plain scene at 72 Hz, same build, gave the table above to
within 2 points):

| Scene | Rate | Extra view | App fps | GPU | CPU | Late frames |
|---|---|---|---|---|---|---|
| Plain | 90 Hz | Off | 90 | 26% | 15% | 0.1 a second |
| Plain | 90 Hz | On | 90 | 30% | 22% | 0.7 a second |
| Plain | 120 Hz | Off | 120 | 34% | 20% | 0.6 a second |
| Plain | 120 Hz | On | 120 | 38% | 25% | 4.4 a second |
| 1,000 lit spheres | 90 Hz | Off | 90 | 82% | 28% | 0.8 a second |
| 1,000 lit spheres | 90 Hz | On | 90 | 84% | 39% | 7.8 a second |
| 1,000 lit spheres | 120 Hz | Off | 116 | 96% | 35% | 8.4 a second |
| 1,000 lit spheres | 120 Hz | On | 91 | 90% | 36% | 31.5 a second |

The pass marks, written before the runs: in the plain scene the app holds
the rate in every stage, has at most 1 late frame a second with the view on,
and the view adds no more than 3 points of GPU or CPU above what it adds at
72 Hz (5 and 6). 90 Hz passes. 120 Hz fails on late frames: 4.2 and 4.6 a
second in two runs, about one frame in 27. GPU (+4) and CPU (+5) are within
the mark. The heavy scene is spike 5's 72 Hz load and does not hold 120 Hz
even with the view off; it was reported, not judged.

Where the late frames come from, **measured** with a bench stage that renders,
packs and reads back but gives nothing to the encoder (plain scene, 120 Hz,
two runs): late frames 0.1 and 0.3 a second rendered only, 5.1 and 5.1 read
back, 4.9 and 5.2 encoded. So it is the pack draw and the readback, not the
encoder: they add about 0.7 ms to the 95th percentile frame (9.1 to 9.8 ms),
and at 120 Hz the budget is 8.3 ms. Not yet tried: doing the pack and the
readback inside the extra camera's own rendering instead of as a separate
submission at the end of the frame. Until then, 120 Hz apps pay about 4
late frames a second.

### The Quest adapter

Everything Meta-specific, behind one interface, so another headset can be
added. The core has none of it. What an adapter for any headset owes the
core:

- QR readings in the core's convention and the core's axes for a code, with
  a flag for each thing its tracker cannot give (rotation, capture time);
- the tracker's profile, measured;
- the room anchor, and every pose relative to it.

For the Quest 3:

- QR readings: MR Utility Kit trackables, with
  `TrackerConfiguration.QRCodeTrackingEnabled`. Position, rotation, width and
  payload per reading. About two readings a second. No capture time.
- The conversion of a reading, in this order. **Proven** by the replay of the
  two spike logs, which makes exactly these steps:

  ```
  centre    (x, y, z)     ->  (x, y, -z)             Unity to the core
  rotation  (x, y, z, w)  ->  (-x, -y, z, w)         Unity to the core
  rotation  q             ->  q * (0, 1, 0, 0)       MR Utility Kit's axes to the core's
  ```

  MR Utility Kit gives a code x to the left as its reader sees it, y to its
  top, z out of its face; the last step is the half turn about the code's top
  that makes x point right. **Checked** on the 60 readings of the two logs,
  each of which has the head's position: after the three steps the code's top
  points up (dot product with up 0.97 and 1.00, the middle value of each log)
  and its face points at the head (1.00 and 0.98).
- The profile: `onlooker_tracker_profile_quest3`.
- The room anchor: an `OVRSpatialAnchor` created at pairing, once the head
  is tracked (`OVRPlugin.GetNodePositionTracked(Head)`), on the floor
  under the head.
- Permissions: `com.oculus.permission.USE_ANCHOR_API` and
  `com.oculus.permission.USE_SCENE` (Spatial Data, required for QR readings).
  The prompt is the wearer's to answer.
- The moment a frame is drawn for (`FrameClock.cs`). The runtime states it
  twice and the two differ. The head's render pose carries a time
  (`OVRPlugin.GetNodePoseStateRaw(Head, Render).Time`), and a tracked
  hand's state carries the time its pose was asked for
  (`HandState.RequestedTimeStamp`). **Measured** on the desk (2026-12-13,
  72 frames a second, 1122 frames with a hand in view): the head's time is
  7.4 ms after the end of the frame's drawing (median), the hand's 21.0 ms
  after it (18.4 to 24.2), and the hand's is 13.88 ms after the head's:
  one frame. The hand's time is the frame's moment, since the hands are
  what a viewer checks against the camera image. With no hand in view it
  is the head's time plus the gap last seen. **Built, not yet run**: the
  desk run used the head's time alone. `SampleTimeStamp`, when the cameras
  saw the hand, came back equal to the asked time in every frame, so it
  says nothing about how far the pose is carried forward. Whether the hand
  is drawn truly for the moment it states is **not known**; a take with
  the phone waved in a hand measures it (DEVELOPING.md, "A real take").

### Not proven, and the first things to find out

The spikes ran in a project built for them. Nothing has been tried in someone
else's app. Each of these is a small experiment, to do before building much
on top:

1. **Starting without a scene object.** Works, on the headset
   (2026-12-08), with one fix. On the first build the package never
   started: nothing in the app refers to its assembly, so Unity's code
   stripping removed all of it. The assembly now carries
   `[assembly: AlwaysLinkAssembly]` and the start method `[Preserve]`.
   Desk run against the stand-in phone, 50 s, test app with no scene
   changes: the package logged the core version and no struct size
   mismatch, paired, read the stand-in's lens, set up the encoder itself
   (`c2.qti.hevc.encoder`, stride 1536), and sent 1,078 frames. All 1,078
   decoded on the Mac, each carrying the time of a pose sent there; none
   rendered and lost, none refused by the encoder. About 26 frames a second
   (spike 5 against the stand-in: about 25), 59 ms median age on arrival,
   228 ms worst. The picture showed the cubes where expected, but magenta.
   The cause was the test project, not the package: Meta's project template
   installs URP but assigns no pipeline asset anywhere, so the app renders
   with Unity's built-in pipeline, where URP's shaders draw magenta. With
   built-in unlit materials the cubes came out in their own colours (577
   frames, all decoded, 2026-12-08). So the package works in a built-in
   pipeline app; a URP app is still to be run (item 6).
   First take with the real phone (2026-12-08): the test app against the
   spike 5 phone app, the wearer answering the spatial data prompt and
   pairing by the QR code. In the log's last 30 s: 13 QR readings (3
   refused), video open, 2,680 frames rendered and sent, none lost, about
   22 a second, and the aligner locked (the state line says "paired",
   which needs a lock; no alignment was forced). The start of the take had
   left the headset's log buffer before it was read, so the lock's own line
   and its fit are not in the record. On the phone, by the wearer's eye:
   the cubes where they were in the headset, and still as the phone and
   head moved. Alignment is measured in step 6 (the re-scan 2 m away).
2. **QR readings without the MR Utility Kit object.** Settled from Meta's
   documentation and the SDK's own source (checked 2026-12-08): the Core
   SDK's route, `OVRAnchor.Tracker` with `QRCodeTrackingEnabled`, is
   obsolete in Core SDK 210. Its `OVRMarkerPayload` and
   `QRCodeTrackingSupported` carry `[Obsolete]` with "The QR Code Detection
   API has moved to MRUK ... This version of the API is no longer
   supported." So QR readings come from MR Utility Kit. What follows from
   its source (`MRUK.cs`, `MRUK.Trackers.cs`, version 209):
   - It needs `OVRCameraRig`: without one, `Awake` logs "OVRCameraRig is not
     present, but MRUK requires it", and it takes its tracking space from
     the rig.
   - There is one instance. A second destroys itself ("There should be only
     one instance of MRUK!"). If the package started one and the app's
     scene then brought its own, the app's would be the one destroyed.
   - QR tracking can be switched on and off from code:
     `MRUK.Instance.SceneSettings.TrackerConfiguration`, applied within
     half a second once the Spatial Data permission is granted.
   - By default it loads the room from the device on start
     (`LoadSceneOnStartup`, `DataSource = Device`).

   Proposed, to try on the headset: if the app has an MR Utility Kit, the
   package switches QR tracking on in it for the pairing and restores the
   app's setting after. If it has none, the package adds one only for the
   pairing, with `LoadSceneOnStartup` off (set before it wakes), and
   removes it after. QR codes are read at pairing only, so nothing of MR
   Utility Kit runs during a take. Still to check: the trackable's axes and
   centre against a pairing known to be right, since the spike's conversion
   (below) was measured on these same trackables, under MR Utility Kit 209.
3. **The permission.** Settled by the same page: the Spatial Data permission
   (`com.oculus.permission.USE_SCENE`) is required for all tracking, QR codes
   included. The package must request it and must work out what to show when
   the user refuses.
4. **Dependencies.** The spike used Meta XR Core SDK 210 and MR Utility Kit
   209; 210 of MR Utility Kit came out on 2026-12-02 (Meta's release notes).
   The package depends on both (item 2). Because MR Utility Kit needs
   `OVRCameraRig`, an app built on Unity's XR Origin without Meta's rig is
   not supported in the first release; say so in the README. Find the head
   through the main camera, not through the rig's anchor objects.
5. **Manifest.** A build step that adds the permissions. Meta's own tooling
   rewrites the manifest too; make sure the two do not fight. **Settled in
   the build** (2026-12-08): Meta's step (`OVRManifestPreprocessor`) takes
   out a permission whose feature is off in its project settings, so the
   package does not write Meta's permissions itself. Before each Android
   build it turns on Anchor support and Scene support (Supported, not
   Required) in Meta's settings and logs that it did; Meta's step then
   writes `USE_ANCHOR_API` and `USE_SCENE`. `INTERNET`, which Meta's step
   does not manage, comes from the package's own Android library manifest,
   merged by Gradle. The test app's APK has all three. Whether the QR
   readings work with Scene support at Supported rather than Required is
   for the headset to show.
6. **The app's render pipeline settings.** **Done** on the headset
   (2026-12-12), against the stand-in phone. The test app made a URP app
   (`TestAppSetup.BuildUrp`): its own pipeline asset with HDR on at the
   default precision (no alpha channel), 4x MSAA, post-processing on the
   wearer's camera with bloom and tone mapping, and a full-screen renderer
   feature that tints the picture and keeps alpha. 848 frames sent, all
   decoded, none lost. In the picture, alpha 0 round the objects and 255 on
   them, and no bloom. The centre cube came out (254, 37, 39): untinted it
   is (255, 51, 51), tinted by the app's feature (255, 36, 40). So the
   app's renderer features run on the phone's view; post-processing does
   not. The package turns HDR off on its camera; that was in before the run,
   so a run with it on was not made. The built-in pipeline also works
   (item 1, and again with this test app); the package logs which pipeline
   it found. Not tried: an effect that writes alpha 1. In a mixed reality
   app it would hide passthrough from the wearer too, so it would be the
   app's bug; in a VR app it would make the whole picture opaque on the
   phone, where the camera image should show round the content.
7. **Passthrough materials.** **Done**, same runs, in both pipelines. Two
   holes, one of each kind Meta documents: the "Passthrough Window
   Tutorial" shader (writes zero, drawn with the opaque objects) and the
   Passthrough Window building block's own material
   (`Oculus/SelectivePassthrough`, queue 5000, multiplies what is there by
   its alpha). Each covers the top half of a cube. Pass mark: 40 to 60% of
   the cube's height left in the picture. Both left 44 of 87 pixels (51%),
   in the URP app and the built-in one. Where a hole is drawn the picture
   has alpha 0, so the phone shows its camera image there: the room, as the
   wearer sees passthrough there. Not tried: occlusion by the environment's
   depth (Meta's Depth API shaders), which reads the headset's depth sensor
   and so hides content as seen from the headset, not from the phone.
8. **90 and 120 Hz, and a worn headset.** **Measured** (2026-12-12, "The
   extra view"): 90 Hz passes, 120 Hz costs about 4 late frames a second,
   from the readback. Still on a desk: the only worn figures are from the
   one real take, at 72 Hz.

### Installed, not coded (step 8, 2026-12-15)

The package as a developer gets it: from the Git URL
`https://github.com/danieloquelis/onlooker.git#upm/v0.1.0`, which the
release workflow made (DEVELOPING.md, "Releasing the Unity package"), with
the core library CI built (566,672 bytes, from the NDK Unity ships, r27c).

The project: Meta's MR Utility Kit sample (`oculus-samples/
Unity-MRUtilityKitSample`, as on GitHub that day), Meta XR SDK 210.0.0,
URP 17.0.4, OpenXR, 13 scenes. Opened in Unity 6000.0.73f1, the line
Meta's samples use (6000.0.66f2), not 6000.5: the package's minimum was
lowered to 6000.0 and its URP to 17.0.4 for this, on the user's choice.
The only change to the sample is the package's line in
`Packages/manifest.json`. A build script outside the sample's own folders
stands in for pressing Build with Development Build ticked; it is the
command line's, not the integration's. Unity moved a few of the sample's
packages up a patch on opening, as it does for any project.

**Measured:**

- The build: no errors, all 13 scenes, `libonlooker.so` in the app, and in
  its manifest the network, anchor and scene permissions the package's
  build step adds.
- On the desk, against the stand-in phone: paired, a 5 ms round trip, 30
  pictures a second, none lost, the app at 72 frames a second; the package
  found the sample's URP pipeline itself; the sample's start menu is in the
  picture with its alpha. The first picture came 10 s after the pairing,
  waiting for the room anchor; in the worn take the anchor took 39 ms.
- One worn take (19:13, 2 min 45 s recorded): the code showing to paired
  in 5.5 s (hello to paired 4.0 s), within the mark of 8 s. The headset
  drew 5,666 pictures, none lost; the phone showed 5,657, none unmatched.
  The sample's menu, its character and a ball are in the shot. The phone's
  app had a kept pairing with the test app; it showed the code after
  "Pair again".
- **Fewer than 30 a second:** the recording has 4,896 frames in 165.5 s
  (29.6 a second) with 40 gaps of one to three frames, and the phone
  showed 149 to 165 pictures in each 5.5 s against its 165 key images. The
  phone matched every picture it got; the headset did not draw one for
  every key image. The test app's takes had 30.00. Not looked into; the
  sample's scenes are heavier than the test app's.
- The first desk run did not start: a Guardian dialog on the headset held
  the launch, and when the dialog cleared the held launch never started
  the app. The second run, a minute later, started.
- Our own test app on Unity 6000.5, with the lowered minimum: it still
  takes URP 17.5.0 and compiles without errors (opened only, not built).

**Not tried:** the built-in pipeline in a sample, Unity 6000.0 in our own
test app, Meta's other samples, a release build (the package leaves
itself out of those by design).

### Settings

One page: on or off, resolution, frame rate, codec, bit rate, include in
release builds (default off). The spike's start options (`width`, `height`,
`fps`, `mbps`, `codec`) show which values were exercised.

## iPhone app

All **proven** in spike 5 unless marked.

- `ARWorldTrackingConfiguration` with gravity alignment. Back wide camera
  only; the front camera is never used.
- The QR is drawn from its module grid at exactly 50 mm across, in the centre
  of the screen: `lever` is measured to the screen's centre. iOS does not
  report how many pixels make a millimetre. The spike has the iPhone 15 Pro's
  figure written in (`App.swift`: 460 pixels per inch at 3 pixels per point).
  The app needs that figure per phone model, next to `lever`, and must refuse
  to pair on a model it has no figure for instead of guessing. It carries the
  address the phone would send from on the local network (the code that finds
  it is in `Model.swift`; listing interfaces does not show Wi-Fi on current
  iOS). It is redrawn when the address changes.
- Key images: 30 times a second a camera frame is scaled to the picture's
  width and kept, 24 deep, each with the camera's rotation and lens. The
  rule goes by the frames' times, not their count (`Tuning.keyFrameDue`):
  every second frame of a camera at 60 a second, every frame of one at 30.
- A picture goes over the key image taken nearest its moment, within half
  the time between two key images (read from the images kept). A picture
  whose image has not come yet waits for it, four at most; the image's
  arrival draws it. **Built**, 2026-12-13.
- The camera's rotation is kept for every frame, 2 s deep. A picture that
  says which pose it was drawn from is moved by the turn between that pose
  and its key image before compositing, colour and alpha alike, with Core
  Image's perspective filter. Where the moved picture no longer covers the
  image there is no content. A turn under 0.005 degrees (a tenth of a
  pixel) is left alone. **Built**, 2026-12-13; numbers under "How one frame
  travels".
- Compositing: `colour + camera * (1 - alpha)` in linear light. The spike
  does it with Core Image; the traps are in the next section. **Proposed**:
  Metal, when depth is added. Core Image is fast enough for now.
- The composite is drawn once, into a buffer that goes to the screen, to the
  recording and, when asked, to a photo. Recording is fragmented, so the file
  plays even if the app is killed. A new file each time recording starts.
  Until the headset's pictures arrive, the plain camera is shown.
- The picture is landscape in memory and rotated upright for the screen and
  the file: 1080 by 1440.
- A jump in tracking during a take raises the epoch and shows a warning
  telling the user to pair again (amber, `apps/ios/DESIGN.md`). **Proposed**,
  2026-12-13: while ARKit says tracking is limited, positions are not judged
  at all, and tracking coming back is one new epoch. Spike 5 judged every
  frame; in one launch on the iPhone 15 Pro ARKit's settling made 19 epochs,
  and each one throws away the headset's pairing readings.
- Every camera frame's pose goes out at once, on the camera's thread. Key
  frames and pictures are rendered on threads of their own, and a frame is
  only a key frame if its thread is free. A pose never waits for an image:
  when it did, the phone sent 21 poses a second instead of 60, and the
  headset stayed "aligning" with 64 readings and never locked (2026-12-13).
  The app logs its rates every 5 s.
- Pairing again: the phone shows the code; the headset's pings say where
  its pairing stands and how many times it has locked (PROTOCOL.md,
  `ping`). The pairing screen shows "Lining up", then "Lined up", and the
  code closes by itself a second later. Closing it matters: a code left in
  view makes the headset pair again and again (three pairings in 32 s of a
  take, 2026-12-13, the last one cut off unfinished). Done stays for a
  headset that does not send its pairing. **Not yet checked on the
  devices.**
- `lever`, from the lens to the QR's centre, per phone model. Only
  `iPhone16,1` is measured: `[47, -21, 8]` mm, solved from a log by spike
  3's `analyse.py`. **Proposed** for unknown models: work it out from the
  screen's size and the camera's position, and refine it from pairing data.
- Local network and camera permission texts are in `apps/ios/project.yml`.

**Built, 2026-12-12** (step 5): the app, from the spike's findings above,
with the screens and look in `apps/ios/DESIGN.md`. Tested on the Mac against
the recorded headset stream (`swift test` in `apps/ios/OnlookerKit`). Not in
the first release: output to a screen, recording the layers apart, anything
for the moving mode.

**Checked on the devices, 2026-12-13** (step 5's check): the app paired with
the Unity package's test app on the iPhone 15 Pro and the Quest 3. Over 5
minutes of one run: 60 poses and 30 pictures a second, none without its key
frame, stack flat. Pairing locked in 5 s; pairing again in 3 to 4 s, closing
the code by itself; the code seen again 2 mm from where the alignment put
it, 0.17 m from the pairing spot. A photo was taken and a video recorded and
opened in the app's library; the files were not checked apart from that.
Three restarts of the phone's app each paired again from the code alone, in
4 to 5 s. Seen once and not explained: a pairing again 11.6 degrees from the
one before it within one phone session (16:50, the phone's log not kept),
most likely ARKit relocalising.

## Step 6's first take

One take with the user on 2026-12-13, Quest 3 and iPhone 15 Pro, the test
app's mixed scene (DEVELOPING.md, "A real take", has what was asked and how
it was judged). The phone on a tripod about 1 m from the wearer, two
recordings, 79 s and 57 s. Both devices wrote take logs; `tools/take.py`
judged them, and the core's replay gave the live alignment back to
0.00006 degrees and 0.001 mm.

| Mark (PLAN.md) | Measured | |
|---|---|---|
| 30 pictures a second | 29.9 a second in both; worst whole second 28 | Pass |
| None lost | Every picture drawn reached the phone and was shown (2374 of 2374, 1710 of 1710). But the headset drew none for 6 and 5 of the phone's key poses (a 67 ms step in the picture) | Fail |
| Content stays on a fast hand | 51 ms between camera image and drawing (median); 36 and 51 frames with the hand at 1 m/s or faster, all over 2 cm; worst 25 cm at 4.1 m/s | Fail |
| Pairing within 8 s | 6.8 s from the first reading of the code to the lock, fit 0.9 mm | Pass |
| Re-scan 2 m away within 5 cm | Done 0.5 m from the pairing spot, not 2 m: 17 mm there. Pairing again took 3 s and then read 0.5 mm | Not judged |

The hand mark's number (2 cm at 1 m/s or faster) is proposed, not yet
agreed with the user. The other three are PLAN.md's.

**Why the hands are off (proven, from the logs).** The headset drew for
the phone pose's time `pt` and stamped the picture with it, and the phone
laid it over the camera image of that `pt`. The phone's own position is
right for that instant. But the wearer's hands, and anything they hold, are
drawn as the headset tracks them at render time, which is later: 51 ms
(median). The miss is the hand's speed times that delay.

Where the 51 ms go, checked against the logs after the take (an earlier
version of this page put them down to Wi-Fi and rendering): 41 ms pass
before the pose reaches the headset at all (median, 32 at least, 95%
within 50), nearly all of it the phone's camera handing the frame over;
the network's round trip is 6 ms. Then 11 ms until the next render ends
(median, 95% within 23). And the figure is too small: the headset draws
its hands not where they are at render time but where it expects them
some 21 ms later ("The Quest adapter"), so the hands were about 70 ms
ahead of the camera image, by the times the headset states.

The user also said the hands look "a bit off" when they move slowly;
whether there is a fixed offset on top was not checked, and the stills of
the take are no help (the hand is a blur at speed).

**The fix (built 2026-12-13, run on the desk, not yet in a take).** A
picture now carries the moment its content stands for, and the phone lays
it over the camera image of that moment: "How one frame travels", steps 3
and 6, and PROTOCOL.md, "The timestamp and the pose age". It differs from
what this page first proposed in one thing. The proposal had the headset
carry the phone's pose forward to the moment of drawing. Measured on the
take's own poses, that is fine on a tripod and wrong by half a degree,
often by two, for a phone held by hand, so all content would swim. The
phone undoes its own turn instead, exactly, since it knows it.

What is left for a hand, by design: half a headset frame between the
picture's moment and its camera image (6.9 ms at most, 2.9 ms median, so
2 cm is reached at 2.9 m/s and 0.6 cm at 2 m/s in the middle case); the
clock offset's error, a millisecond or two; and how well the headset
places a moving hand at the moment it states, which is Meta's and not
measured yet.

**Why poses were skipped (proven, from the logs).** The phone's poses
reach the headset in bursts: in each of the 11 cases two or three key poses
arrived within a millisecond, between two renders. The headset took the
newest key pose it had not used, so the one before it was never drawn, and
the picture stepped 67 ms. The trap was known from spike 5 ("Poses arriving
in bursts", below) but not as a loss. With the fix, a picture is drawn for
each key image from the rhythm of the key poses, not when a pose arrives,
so a burst skips nothing: on the desk, one picture for every key image
over 51 s. A key image is still skipped if the headset stalls for longer
than the time between two.

**Bugs found and fixed in the take (on the headset since 2026-12-13).** The
headset's take log wrote the aligner's lines in the core's axes while its
`qr` lines are in Unity's, so the replay read 54 degrees out; it now writes
them in Unity's. `take.py` judged both recordings as one span; it now
judges the one named.

**What was not tested.** The re-scan at 2 m. Occlusion (the wearer's body
in front of content: not in the first release, PLAN.md; the user noticed
it and wants it next, and sound with it). Photos during the take. Holding
the phone by hand while filming.

## Step 6's takes with the fix

Two more takes with the user on the evening of 2026-12-13, same devices and
scene, the phone on a tripod about 0.5 m from the hands. Three recordings:
110 s in the second take, 45 s and 38 s in the third. The test app had the
hand's time as the frame's moment ("The Quest adapter"); a check with the
headset worn, against the stand-in phone, came first: 30.00 pictures a
second over 46 s, each within 6.6 ms of its key image, and the hand's
stated time 0.01 ms from the picture's moment in 1121 frames.

| Mark (PLAN.md) | Second take | Third take, both recordings | |
|---|---|---|---|
| 30 pictures a second | 29.97 | 30.00 and 30.00 | Pass |
| None lost | No key image without a picture. 3 of 3306 pictures drawn were not shown | None lost, none skipped (1352 and 1136) | Fail, then pass |
| Content stays on a fast hand | By the times: moment to camera image 3.4 ms (median), 6.9 ms at most; 28 hand-frames at 1 m/s or faster, worst 2.2 cm at 4.1 m/s, 1 over 2 cm | 59 and 64 hand-frames, worst 1.8 cm at 2.8 and at 3.7 m/s, none over 2 cm | By the times, pass. By eye, see below |
| Pairing within 8 s | 5.6 s, fit 0.4 mm | 5.0 s from the code the lock came from, fit 0.9 mm | Pass |
| Re-scan 2 m away within 5 cm | Not done | Not done at 2 m | Not judged |

The hand mark's number is still proposed, not agreed.

**What the user saw, and the videos show.** The hands are much better and
still off. In frames where a hand is held still the drawn hand sits up and
to the left of the real one by 2 to 3 cm (judged by eye in a few frames:
30 to 45 pixels at 810 across, the hand about 0.5 m from the phone). It
is there at rest, so it is not the timing. It has the same direction and
size in both takes, which had different pairings, so it is not a pairing's
chance error either. The user had said after the first take that slow
hands look "a bit off"; this is that, now that the 5 to 25 cm of timing
no longer hides it.

**What is known about it.** In the third take the phone was paired on the
tripod's spot, turned round to film, and turned back to show the code
again: the check read 5.0 to 5.7 mm, 1 to 2 mm from the pairing spot. So
the phone's tracking held over the turn. That check cannot see more: taken
from the pairing spot and the same way round, an error in the heading or
in the distance from the lens to the code's centre (`lever`) cancels in
it. The test was badly chosen; the take's instructions should have had
the code shown from somewhere else, or with the phone on its side.

**Not known: which of three.** (1) `lever` for this phone, `[47, -21, 8]`
mm, solved from a log in spike 3 and never measured another way; an error
in it is fixed in the camera's own frame, which fits the same direction
in both takes. (2) The heading: both pairings took it from the code's
orientation, with the phone held still (spans 3.6 and 0.9 mm), the less
exact way. (3) The headset's hand tracking, which nothing here measures.
To tell them apart, with the checks the headset already logs: show the
code again from the pairing spot with the phone turned on its side (an
error in `lever` shows, doubled or nearly), and from a metre to one side
(an error in the heading shows). If both read a few millimetres, it is
the hands.

**Also seen.** The 3 pictures not shown in the second take: twice the
pictures reached the phone up to 0.25 s late and in a burst, and the
phone draws at most two that wait (`Tuning.framesWaiting`). Where the
stall was is not known. `take.py` timed the third take's pairing from an
older code (the phone's app had been started again) and said 18.9 s; it
now times from the last new code. The phone wave for the hands' own
timing and the slow pan by hand were not done in either take, so the
turned picture has still not been watched with real content: on the
tripod the turns undone were 0.012 degrees (median).

## Traps already paid for

Each of these cost time in the spikes.

**Unity and the headset**

- Readback gives the frame in the order the shader wrote it; whether the
  first row in memory is the top row depends on the graphics API. The spike
  has a `flip` option. On Quest with Vulkan no flip was needed.
- The runtime gives two times for a frame, the head pose's and the hand's,
  one frame apart ("The Quest adapter"). Log both before trusting either.
- A hand's `SampleTimeStamp` equals its `RequestedTimeStamp` in every frame
  on a Quest 3 (2026-12-13): it does not say when the cameras saw the hand.
- Poses arriving in bursts starve a render loop that waits for a new pose:
  16 to 26 frames a second instead of 30 against a stand-in. In the real take
  it reached 30. Measure with the real phone before optimising.
- A headset lying on a desk sleeps. For tests without a wearer the wear
  sensor is overridden, and must be restored afterwards.
- A system dialog left open (the spatial data prompt, the boundary) blocks an
  app from starting, with no error in the app's log.
- The first seconds after launch have hitches; the bench leaves out its
  first cycle.
- The headset's system log is no record of a take: other services fill its
  buffer and a take's start was gone within minutes (2026-12-13). Both apps
  write a take log to a file instead.
- A headset just woken may not start an app with the wear sensor overridden:
  no process, and after some 15 s the shell takes over again. Wait a few
  seconds after waking, then start it, and check `pidof`.
- In the first frames the head's pose is a default, not tracked. A room
  anchor made then lands somewhere else once tracking starts: a stand-in
  run, which pairs on the first frame, filmed from above and too far away
  in two runs of three. The package now waits for the head to be tracked.
- A Mac left alone goes to sleep during a bench, which stalls the stand-in
  and adb together and reads as the app stopping. Run benches under
  `caffeinate -i`.

**iPhone**

- `CIAdditionCompositing` adds the alpha of both images, giving 2. Set alpha
  to one afterwards or the result is wrong on screen and in the file.
- Core Image colour-manages a decoded frame unless told not to. The alpha
  half must be read as plain numbers; the colour half is then converted from
  sRGB by hand.
- Video can hold values slightly outside black to white. Clamp before use.
- iOS asks for local network access on first run, and nothing arrives until
  the user allows it.
- Once, the phone app answered `info` on its first launch and then sent no
  poses until it was restarted. The cause was not found. Watch for it.
- **A function kept in a `Mutex` goes one thunk deeper on every read.**
  `withLock { $0 }` hands the value over `inout`, and a function comes back
  rewrapped. The camera source read its frame handler that way on every
  frame: about 80 bytes more stack per call (measured on the Mac, 3000
  calls, with and without optimisation, 2026-12-13). On ARKit's queue
  (544 KB) the app crashed about 25 s after launch, five times on the
  iPhone 15 Pro, wherever the stack happened to run out: once in Core Image,
  which was first blamed, once in a clock read. A log line showed the
  stack left on that queue falling by about 21 KB a second. The handler is
  now held in a class (`FrameHandler`), and a test checks the depth stays
  flat. The session's work runs on threads of its own anyway (`WorkThread`),
  so ARKit's queue only hands frames over.
- **A block handed to a framework that runs it on its own queue must not
  belong to the main actor.** The app's code is main-actor by default, so a
  block written inline there belongs to it, and Swift 6 checks that when it
  runs. Saving to Photos trapped that way on the phone, right after the
  Photos prompt (2026-12-13): `performChanges` runs its block on Photos'
  queue. The block is now made in a `nonisolated` function, and a test
  saves a picture from the main actor in the simulator.
- The camera does not always give 60 frames a second. 11.5 minutes into a
  session (2026-12-14) the iPhone 15 Pro's went to 30 within a few seconds
  and stayed there. The app took every second frame as a key frame, so
  the pictures fell to 15 a second, in the recording too; nothing was lost
  on the way, the headset drew what it was asked for. The likely cause is
  heat: four minutes later the phone said its thermal state was "serious"
  (2 of 3), with Low Power Mode off, and the app started afresh then got
  30 camera frames a second where it gets 60 from a cool phone. The moment
  itself was not logged; both are in `counts` now. Key frames now go by time. Checked on the
  phone alone, still hot, its camera at 30: 30 key frames a second, 5
  reports of 5. (The option `-cameraFramesASecond 30` did not reach the
  app in that run, DEVELOPING.md; the hot phone gave 30 by itself. The
  option is not proven yet.) And in a take the same hour, the phone still hot and its camera
  at 30: 30.00 pictures a second over 51 s, none lost, 990 frames in the
  33 s recorded (the recording was cut short by an install, not by the
  app). What heats the phone is in the next trap, as far as it is
  known.
- iOS takes the sockets of an app that was in the background. The link's
  thread then waited on its two dead listening sockets, which does not
  wait: a dead socket is always "ready". It took a whole processor core
  (2026-12-14; a 30 s profile from the Mac: 83% of the app's processor
  time in that one thread, in `poll` and `recvfrom`; ARKit's threads about
  14%). The phone, cooled to "nominal" after 26 minutes in the background,
  said "fair" 2.5 minutes after the app came back, "serious" after 5 and
  "critical" within 13, with no headset and no recording; and the link was
  deaf, so pairing would have needed the app started again. The core now
  leaves a dead socket out of the wait and makes it again on its port,
  one try each 0.1 s (`PhoneLink::reopen`; the phone's `link` line counts
  them in `reopened`). A core test kills both sockets: the old loop used a
  core, the new one under a tenth, and the link answers again. On the
  phone (2026-12-14, locked for 10 minutes, then 3.5 minutes in front):
  one socket made again, the headset's pings answered, 0.55 of a core
  where the loop had taken 1.15. The headset's link has the same kind of
  wait; no dead socket was seen there and it is not changed.
- Of the two sockets iOS takes, only the one for control says it is dead.
  The listener for video says nothing and stops taking connections: in
  that same run a connection from the Mac to the video port was not
  taken, as to a port nobody listens on (2026-12-14). So the app tells
  the link when it is in front again after the background
  (`onlooker_phone_link_reopen`), and the link makes both again. Tested on
  the Mac; not yet run on the phone.
- Heat without that fault is left as it is, on the user's word
  (2026-12-14: the iPhone's own Camera app heats the phone too). It is
  not explained. With the fault mended, a
  cool phone on the pairing screen, camera at 60, no headset, 0.55 of a
  core, said "fair" after 3.3 minutes (2026-12-14; how it went on is not
  known, the run ended at 3.6). Before it, the same day,
  the app at 0.4 of a core (camera at 30, on the cable, pairing screen)
  kept the phone at "serious" for 20 minutes, and the first slow-down of
  the camera came 11.5 minutes into a session with takes in it, where the
  fault is not shown (the processor was not logged then). Not separated:
  the camera with ARKit at 60 a second, the screen, the graphics chip,
  charging. The app logs its processor use in `counts`; the Mac's profiler
  attaches to the running app (DEVELOPING.md).

**Measuring**

- The angle between two nearly equal rotations from `acos` of their dot
  product is wrong: with six decimals it never goes below 0.05 degrees.
  Take `asin` of the vector part of the rotation between them.
- A rhythm taken as the shortest step between times that waver comes out
  short. Take the middle step, then divide the whole span by its count.
- A re-scan from the pairing spot, the phone the same way round, proves
  only that the phone's tracking held. An error in the heading or in
  `lever` cancels there. Check from another place or with the phone
  turned.
- The start of a phone move looks like drift if a still stretch is cut too
  generously.
- A test video for the decoder must be premultiplied in RGB, before the
  conversion to video colour, or the colours come out wrong for a reason that
  is not the decoder's.
- A position error of a few centimetres is invisible on content 2 m away and
  obvious on the phone itself seen from 40 cm. Judge alignment in the
  picture, not by a box drawn on the phone in the headset.

## Sound

**Wanted** (the user, 2026-12-13): the app's own sound, from the headset,
in the phone's recording. And (the user, 2026-12-14): a setting on the
phone for where a recording's sound comes from: the headset, the phone's
microphone, or both. Both is the default.

**Built 2026-12-14.** The headset's sound is proven in one take on the
devices, and the two sources together in a second ("Checks run"). "Phone"
and "Headset" alone, and switching between them, are proven in the tests
on the Mac only.

### How the sound travels

1. **Taken** in the headset's app, where it leaves Unity. A script with
   `OnAudioFilterRead` on the object that holds the scene's
   `AudioListener` is handed every block of the listener's mix, on the
   audio thread. The package puts it there when a phone pairs and takes it
   off when the pairing ends (`SoundTap.cs`), and looks for the listener
   again once a second when a scene change has taken it away. The developer
   edits nothing. Meta's mixed reality capture takes the sound the same way
   (`OVRExternalComposition.cs`, `OVRMRAudioFilter`, Core SDK 210).
2. **Timed** in the core (`SoundClock`, `core/src/sound.hpp`). Unity's
   audio clock counts samples: it is steady, but it is not the package's
   clock. A block's hand-over is not steady (table below). So the link
   keeps the least of "hand-over time minus the block's audio time" over
   the last 2 to 4 s: the earliest the engine hands a sample over. A block
   handed over late, by a busy thread, cannot move it. A block more than
   0.25 s later than that means the engine stood still (the app was
   paused), and the clock is learned again. To that moment the link adds
   how long the sound then takes to be heard, which the package tells it
   (`SoundTap.HeardAfter`): the blocks Unity holds ahead of the system, as
   its settings say (4 of 512 at 24,000 a second on the Quest 3: 85.3 ms),
   and 9 ms for the system and the speakers, measured ("The speakers'
   delay", below). So a packet's time is the moment the wearer hears it.
3. **Sent** on the video connection as packets of their own kind, whole,
   between the video's (PROTOCOL.md, "Sound"): 16-bit samples, not
   compressed, each packet stamped with its first sample's time in the
   phone's clock. Only to a phone whose `info` asks for it, only once both
   clocks are known (the first 2 s of blocks teach the engine's). Sound has
   a queue of its own, so a full one never makes the video wait for a key
   frame.
4. **Recorded** on the phone as a second track of the video file, AAC, on
   the pictures' timeline: the file's zero is its first picture's camera
   image, and a picture and a sound stamped with the same moment lie
   together. The core keeps the track without holes (`SoundTrack`): samples
   follow one another by count, and a packet whose stamp is off by more
   than half its own length gets silence before it or loses the samples
   that overlap. The phone does not play the sound: the headset's speakers
   are in the same room.

### The phone's microphone, and the two together

Decided by the user (2026-12-14): Settings on the phone has "Sound", with
"Both" (the default), "Headset" and "Phone".

- **The microphone** (`PhoneMicrophone.swift`) listens through the system's
  sound engine (`AVAudioEngine`), apart from ARKit, so switching it never
  touches the camera or its tracking. A block's time is the engine's own for
  its first sample, on the clock the camera's frames are stamped with. Of
  the phone's own microphones it asks for the one facing the way the back
  camera does; a microphone the person plugged in is left as it is. It
  listens while the camera screen is up and the person chose and allowed
  it, not only while recording, so a recording has it from its first
  picture. iOS shows its orange dot for as long.
- **The permission.** iOS asks once: on the permissions screen for a new
  person (filming does not wait for it), or the first time the camera
  screen comes up with the phone's sound chosen. Refused, recordings have
  the headset's sound only, and Settings says so.
- **Added together** in the core (`SoundMix`, `core/src/sound.hpp`), so the
  Android phone app will do the same. Each source is placed by its packets'
  times on a `SoundTrack` of its own, at its own rate; a source at another
  rate than the file's is made into the file's by the system's converter
  (`SoundResampler.swift`); then the two are summed sample by sample, a sum
  too loud held at the end of 16 bits. A stretch is written once both
  sources have got past it, or once one is half a second ahead: a source
  that stops, or never starts, does not hold the other up for longer, and
  what it brings later for a stretch already written is left out and
  counted. One microphone channel goes on both of the file's two.
- **The file's sound format** is the headset's, if its sound has come by
  the time the recording starts (the app's sound is then written as it was
  made: 24,000 samples a second, two channels, on the Quest 3 with Unity);
  otherwise the microphone's.
- **The headset is told.** With "Phone" chosen the phone's `info` says
  `snd: 0` and the headset stops sending; chosen again, it starts again. The
  phone sends its `info` by itself when this changes (PROTOCOL.md, "Phone
  to headset"), so no new pairing is needed.
- **A change takes effect** at once for the headset and the microphone, and
  from the next recording for a file.

### Measured on the Quest 3 (2026-12-14)

A probe in the test app (`TestAppAudioProbe.cs`, start option
`onlooker_audio_probe`): a tap added while the app runs, and a tone played
once a second at a time set on the audio clock. 31 s, the app started with
the headset worn.

| What | Value |
|---|---|
| The tap, added while the app runs, is handed the sound | yes: every block, 46.9 a second |
| Unity's output | 24,000 samples a second, two channels, blocks of 512 (21.3 ms), 4 kept ahead |
| The tone at the tap | found in all 30 seconds, at a steady level (peak 0.177 for a tone of 0.25: Unity's share for one ear of a centred sound) |
| A block's audio time (`AudioSettings.dspTime` in the callback) | its first sample's: the tone began 0.08 ms (2 samples) after the time it was set for, every time |
| Time between two hand-overs | 16.8 to 40.1 ms, for blocks 21.3 ms long |
| Hand-over time against audio time | moves over 17.4 ms in a pattern; where the pattern repeats, the same to 0.05 ms over 24 s: the two clocks do not drift measurably |

### Checks run

- Core tests (9 for sound, 2 more for the link): the header, the clock
  under uneven hand-overs, a late block, a stop, the track with a lost
  packet and with stamps that jump; sound and video on one connection,
  byte for byte, and no sound to a phone that does not ask.
- The two stand-ins on the Mac, 15 and 20 s, twice: 610 and 844 packets,
  none lost; each packet's stamp 0.05 ms from the count of samples (median;
  0.47 ms at most); no breaks; the stand-in headset's beeps, made for whole
  seconds of the phone's clock, start 0.14 to 0.18 ms from them (median;
  0.24 ms at most). The pictures beside it were as without sound in two
  runs of three; in the third, two key images got two pictures and one
  none, which the stand-ins on a busy Mac have done before.
- The phone's recorder on the Mac (`swift test`): a file with pictures and
  sound has one sound track; beeps are within 3 ms of where their stamps
  say; a lost packet leaves silence and moves nothing after it.

- One take on the devices (2026-12-14, 40.1 s of recording, the mixed test
  app): the phone got 3,104 sound packets and left none out; the file has a
  sound track of 40.2 s, 24,000 samples a second, two channels, with no
  breaks (60 ms of silence put in, nothing left out) and 21 loud moments
  (knocks and drops, peaks 0.12 to 0.23 of full scale). The headset left
  out its first 94 blocks (2 s, until its sound clock is known) and none
  after. Beside it: 30.00 pictures a second, none lost, and the headset's
  reports still in its log (8) all say 72 frames a second. Not judged:
  whether the sound is in step with the picture.

- The microphone and the two together, on the Mac only (2026-12-14): the
  core's tests of the mix (4) and of the phone saying its `info` again (1);
  the recorder with the headset's sound at 24,000 samples a second, two
  channels, and a made-up microphone at 48,000, one channel, in blocks of a
  tenth of a second: one track, every beep of either within 3 ms of its
  time, none late, no breaks; the microphone alone; the session with a
  made-up microphone (the choice reaches the headset and the microphone,
  and a recording with the phone's sound alone has it).

- One take with both sources on the devices (2026-12-14, 21.6 s): the
  microphone listens beside ARKit, 48,000 samples a second, one channel,
  blocks of 4,800; its first sound came 182 ms after it was asked to
  listen. In the file: one track, 24,000 samples a second, two channels,
  21.6 s; no breaks in either source, nothing too late for the track.
  Beside it 29.99 pictures a second, none lost. The user heard both
  sources ("works"). Not judged by a number: the microphone's sound
  against the picture (a clap was in the take, but the picture moves too
  much around it to find its frame by the pixels' change), and the echo
  (no second copy of a knock stands out in the mixed track; that is not a
  measurement).

- The speakers' delay, one take with both sources and the headset's
  volume up (2026-12-14, 40 s; `tools/sound_echo.py`): every app sound
  that differed between the two channels (5 of 5) is in the track twice,
  the second copy 99.6 to 100.1 ms after the first and 0.19 to 0.61 as
  strong. The user heard it as a doubling. The first copy is the headset's
  packet, stamped then with the moment Unity was handed it; the second is
  the phone's microphone hearing the speakers. In the take before, with
  the volume low, the second copy was under 0.1 of the first and the user
  heard none.

- The fix for the speakers' delay, one take with both sources and the
  volume up (2026-12-14, 38 s): of 8 app sounds that differed between the
  channels, none has a second copy over a tenth of the first (the
  strongest 0.10, the others 0.01 to 0.07, at scattered delays, which is
  what unrelated sound gives). Mark, written beforehand: none over a
  tenth. Passed. Sound unbroken from both sources. The pictures in this
  take were 15 a second, for a reason apart from sound ("Traps already
  paid for", iPhone).

### The speakers' delay

Measured 2026-12-14 (the take above): 99.7 ms (median) from the moment
Unity is handed a sample to the phone's microphone stamping its sound.
In that are: Unity's own queue, 85.3 ms by its settings; the air, about
3 ms for a phone about a metre away (the distance was not measured); the
phone's input latency, 2.4 ms by what iOS says; and the rest, 9 ms, which
is the headset's system and speakers (`Tuning.SoundSystemDelay` in the
package, good to a few milliseconds). That the whole comes so near what
Unity's settings alone predict is the reason to think the microphone's
times are right; they have no measurement of their own yet.

**The fix (built 2026-12-14, one take, passed by the numbers):** the
headset adds the delay to every packet's time, which is what PROTOCOL.md
always asked of the timestamp. Then the two copies lie within the few
milliseconds the air takes, and are heard as one. They are still two: added
together a few milliseconds apart they colour the sound a little (some
pitches are weakened). Taking the speakers' sound out of the microphone's
is not built.

**What it does to sound against picture:** the app's sound now lies in the
recording where the wearer heard it, about 95 ms after Unity made it.
Unity's picture of the same moment is shown sooner than that, so an app
sound comes after its picture: late, which is noticed less than early
(BT.1359-1: from 125 ms late, 45 ms early). By how much is not measured.

### Not done, not known

- **In step with the picture?** Not judged yet, by ear or by a number
  (see the speakers' delay, next).
- **The fix for the speakers' delay to the ear.** By the numbers it passes
  (below); whether the user still hears a doubling is not said yet.
- **The speakers' delay with other settings.** The 9 ms is for the Quest 3.
  Unity's part is asked for, so another buffer size should follow, but only
  the default (512 by 4) was measured.
- **The mark** for sound against picture. Proposed, not agreed: no sound
  more than 45 ms before or 125 ms after its picture, by BT.1359-1.
- **What the tap costs** on the headset: 72 frames a second held in the one
  take with it; a bench with it against without it is not run.
- **The phone's microphone's times.** Whether they fit the camera's is not
  measured, nor which of the phone's microphones it gets. The system
  reports an input latency; it is logged (`microphoneFormat` in the take log) and
  not taken off. A clap in the camera's view gives the number: the frame of
  the clap against its sound, to a frame (33 ms).
- **The headset's speakers in the phone's microphone.** With both sources
  the app's sound is in the recording twice ("The speakers' delay",
  above). With the times right the copies lie together; how the sum sounds
  at different distances and volumes is not judged.
- **The headset's microphone** is not used: it needs a permission in the
  developer's app and a prompt for the wearer.
- **Loudness.** The two sources are added as they come; neither is turned
  up or down, and there is no control for it.
- **Other sound engines.** The tap hears Unity's audio only. An app that
  plays through FMOD or Wwise goes round it. Android's playback capture
  would hear those too, but asks the wearer each time. Not tried.
- **A slow drift** between the headset's audio clock and the phone's clock
  shows as stamps moving away from the count. When it reaches half a
  packet (10.7 ms on the Quest 3) the track is corrected in one step, which
  can be heard as a click. At the drift measured against the headset's own
  clock (under 2 parts in a million) that is once in an hour and a half or
  less often; against the phone's clock it is not measured.
- More than two channels: only the first two are sent.

## Depth

**Proposed, nothing built but the first experiment.** Today the content is
drawn over the camera image wherever it has any, so content behind the
wearer covers them. To put the wearer and the room in front of content
that is behind them, the phone needs two things for each pixel: how far
the content is (the headset knows, and would send it with the picture) and
how far the real thing is (the phone's part).

### The first experiment: what the phone can give, and what it costs

ARKit can add to each camera frame a mask of the people in it with an
estimate of their distance, and the distance of the whole scene from the
depth sensor. Not known for this app: what they cost on top of tracking at
60 frames a second and the picture, and what they are like at filming
distance (1.5 to 3 m).

Built (2026-12-14): the app started with `-cameraExtras people`, `scene`
or `both` asks ARKit for them and writes numbers about one frame a second
to its log (`depth` lines; DEVELOPING.md). It draws nothing with them.

The run: the phone on a desk, a person about 2 m in front of it, the app
on the pairing screen, 40 s each with nothing, `people`, `scene` and
`both`. The marks, written beforehand:

- The camera still gives 60 frames a second and the app 30 key frames,
  with each. Under 30 key frames a second and that way is out.
- The processor use (`counts`) with each, beside the run with nothing.
  No mark: it is the price, to be weighed.
- The person mask and both depths come with every frame sampled, and
  their sizes are noted.
- The two distances for the person (the estimate, and the sensor's where
  the mask says person) agree to 0.2 m. If they do not, one of them is
  wrong and the next experiment is to find which.
- The share of the scene the sensor is sure of, noted.

Not in this experiment: how true the distances are (the person's place is
not measured), how clean the mask's edge is (that needs a picture to look
at), and anything from the headset.

**Run 2026-12-14**, iPhone 15 Pro, one run of each (the plain one 168 s,
the others 42 s), the phone cool at the start and "fair" by the end. The
person sat about half a metre from the phone, not at 2 m, so nothing here
is about filming distance.

| Asked for | Camera frames a second | Key frames a second | Processor, of one core |
|---|---|---|---|
| Nothing | 60.0 | 30.0 | 0.58 (0.50 to 0.62) |
| People | 60.0 | 30.0 | 0.67 (0.64 to 0.72) |
| Scene | 60.0 | 30.0 | 0.67 (0.64 to 0.68) |
| Both | 60.0 | 30.0 | 0.71 (0.66 to 0.72) |

- The frame rate mark is met with each: no frame skipped, no key frame
  refused. The price is 0.09 of a core for either and 0.13 for both, in
  the app's own processor time (the graphics chip and the system's part
  are not in it).
- The mask and both depths are 256 by 192, against a camera image of
  1920 by 1440: one value for a square of 7.5 pixels. They came with
  every frame sampled but the first after the start.
- The two distances for the person are the same number to the centimetre
  in all 41 frames (0.41 m both). They are not two measures: on a phone
  with the depth sensor, ARKit's distance for people is the sensor's. So
  the mark of 0.2 m says nothing, and asking for people adds the mask,
  not a second depth.
- The sensor was sure of 0.34 to 0.39 of the image and half sure of
  another 0.25 to 0.28, with a person filling 0.36 to 0.45 of it at half
  a metre. Which parts it was unsure of is not known (the edges of the
  person, or the room behind).

**What it leaves open,** in the order to find out: how the mask's edge
looks on the picture, at filming distance and while the person moves (it
needs drawing, and eyes); whether the depth reaches a person at 2 to 3 m
and how much of them it is sure of; how true it is.

### The second experiment: people in front, by the mask alone

To see the mask's edge on the real picture. **Built 2026-12-14, tested on
the Mac, not yet run on the phone.** The app started with
`-peopleInFront YES` (since 2026-12-14 the Settings choice "People in
front", Always) keeps the person mask of every key image beside it,
and where the mask says person the camera image shows and the content
does not. People are then in front of all content, also of content that
is in front of them: wrong there, and known to be. The mask is stretched
from 256 by 192 to the image and nothing else is done to its edge; ARKit
has a finer matte made from the mask and the image together
(`ARMatteGenerator`), not used yet. The mask and the camera image are of
the same frame, so the edge cannot lag the person.

To judge, by eye, in a take at filming distance with content behind the
wearer: whether the edge is clean enough when still, whether it holds
while the wearer moves, what the headset itself and the hands do to it,
and whether 30 pictures a second hold (`counts`; the `picture` lines say
`people` when a mask was used). No mark is written: what is good enough
is the user's to say.

**One take, 2026-12-14** (59 s recorded, the phone cool, "fair" at the
end): the mask was used in 2,574 of 2,575 pictures; 30.0 pictures a second
all the way (the 5 s reports 29.8 to 30.2), none without its camera image,
no key frame refused, the camera at 60; the app's processor use 0.70 to
0.73 of a core while recording. The person was in 52 of the 59 frames
sampled while recording, filling 0.19 of the image (median), and the
sensor had a distance for them in all 52: 0.26 m (median, 0.19 to 0.40),
the arms over the cubes close to the phone.

How it looks (the user): "in general works". Two things are wrong, and
they are the rules for what is built next (the user, 2026-12-14):

1. **Depth decides.** An arm behind a cube must be hidden by the cube.
   The mask alone puts the arm in front of everything.
2. **The headset's hands are never hidden.** What the headset draws for
   the wearer's hands stays in front of the real hands and arms.
   Changed by the user on 2026-12-15: the drawn hands are in the picture
   or not, by a choice on the phone, and out of it unless chosen ("The
   headset's drawn hands, out of the picture", below). Where they are in
   the picture, this rule holds.

### What the two rules need (proposed, nothing built)

- The headset says how far each pixel of its content is from the phone's
  lens. Its extra view is drawn from the phone's place, so its depth
  buffer is that distance. It has to travel with the picture: PROTOCOL.md
  changes first. Where to put it (a third band in the packed frame, or
  the unused colour planes under the alpha band, which cost no pixels) and
  how well a distance survives the video encoder are not known; that is
  the next experiment.
- The phone compares it with the sensor's distance for the same pixel and
  shows the camera only where the real thing is nearer than the content
  by more than a margin. The margin does rule 2 without the headset
  having to know what a hand is: a drawn hand lies on the real one (2 to
  3 cm off, "Step 6's takes with the fix"), so within the margin, and the
  content wins. How big the margin must be is to be measured; the
  sensor's noise and the hands' offset set it.
- The mask stays useful for the edge: the sensor's depth is as coarse as
  the mask, and the finer matte ARKit makes is for people only.

### The third experiment: a distance through the video encoder

The packed frame has room that carries nothing: the colour difference of
the alpha half, a quarter of the picture's pixels in blue and as many in
red, all 128 today. A distance written there adds no pixel to render,
read back or encode. Not known: what the encoder does to it (it treats
colour difference more roughly than brightness), and what it takes from
the colour and the alpha at the same bit rate.

Built (2026-12-14): `onlooker_encode_check --depth blue` or `both` writes
a scene of distances there as video levels (a slope, a square in front of
it, the moving disc nearest, a far strip), in blue alone or the same in
blue and red; `onlooker_video_check --depth` compares what comes out. Run
on the headset's encoder, decoded on the Mac, 300 frames at 30 a second,
1440 by 1080, HEVC, 12 Mbit/s, against a run without. The marks, written
beforehand:

- No frame lost, and the encoder's time from a frame to its packet within
  1 ms of the run without (median).
- The colour and the alpha no worse than without by more than 1 dB
  (median), brightness and colour difference each.
- Where the scene is smooth, 99 distances in 100 within 3 levels of what
  was sent. With the 224 levels laid evenly over 4 m a level is 1.8 cm,
  so 3 are 5.4 cm.
- At the edges between surfaces: noted, no mark. An edge of the content
  is also an edge of its alpha, and what is drawn there is little either
  way.

**Run 2026-12-14** on the Quest 3 (`c2.qti.hevc.encoder`), each run twice;
the second of each gave the same bytes as the first.

| | Without | In blue | In blue and red |
|---|---|---|---|
| Frames encoded of 300, dropped | 300, 0 | 300, 0 | 300, 0 |
| Frame to packet, median | 8.4 ms | 8.3 ms | 8.4 ms |
| Bit rate used | 8.8 Mbit/s | 10.5 | 8.3 |
| Brightness, median (worst frame) | 70.8 dB (51.9) | 69.1 (51.8) | 66.3 (51.8) |
| The colour's colour difference, median (worst) | 81.8 dB (48.9) | 72.0 (48.9) | 64.2 (48.9) |
| Distances, smooth: off at 99 in 100, at 999 in 1000 | | 1 level, 1 | 1, 1 |
| Distances, at an edge: off at 95, 99, 999 | | 1, 4, 14 levels | 2, 4, 14 |

- Frames and time: met. The distance costs the encoder nothing.
- The distances: met, with room. Where the scene is smooth 999 in 1000
  are within one level, which is the 8 bits' own step: how the levels are
  laid over the range sets the accuracy, not the encoder. Even over 4 m a
  level is 1.8 cm. The worst single value was 22 levels off.
- The colour and the alpha: **not met as written.** In blue the median
  brightness is 1.7 dB lower and the colour's colour difference 9.8 dB
  lower. But the mark was badly chosen: this made-up scene is so easy
  that everything sits at 64 dB and more, where nothing is visible, and
  the worst frames did not move at all (51.9 to 51.8 dB, 48.9 to 48.9).
  What a real picture loses is not shown by this; it is to be looked at
  in a take, beside one without.
- Blue and red together are no more accurate than blue alone and take
  more from the picture. Blue alone it is.

**So, proposed:** the distance goes in the blue difference of the alpha
half. What was still open then:

- Whether the package can read the extra view's depth at no cost in
  frames: the fourth experiment, below.
- How the phone reads it out of a decoded frame. **Answered on the Mac:**
  the numbers above were read from decoded frames, through the core's
  decoder, which is the phone's too: the decoded frame's colour difference
  plane has them as sent. Not run on the phone.
- How the levels are laid over the range. **Proposed:** evenly over 5 m,
  the reach Apple gives for the phone's depth sensor (not measured here),
  so a level is 2.2 cm. The number is the core's (`kDepthRange`), with
  the level for a distance and back (`onlooker_depth_level`,
  `onlooker_depth_metres`): the headset's shader and the phone both take
  it from there.

**A trap this would have set, found on the Mac and closed (2026-12-14):**
the phone read the alpha half as a colour image. With nothing in its
colour difference that is grey, so alpha. With a far distance in its blue
it is a strong blue, and the camera image lost its blue wherever there
was no content (a test with a white camera image failed). The phone now
takes alpha from the brightness alone. A phone app from before this
change would show the tint, so a headset may send distances only to a
phone that asks for them: to go in PROTOCOL.md with the rest.

### The fourth experiment: the package reads the content's distance

The extra view is drawn from the phone's place through the phone's lens,
so its depth is the distance the phone needs. Not known: whether the
package can read it in an app it did not set up, and what that costs.

Built (2026-12-14), off unless the app is started with
`--es onlooker_depth on`: a shader of the package's turns the view's depth
into the core's levels at half size (the nearest of each two by two
pixels), and the pack shader puts them in the blue of the alpha half's
colour difference. Where the depth comes from differs by pipeline:

- URP: a pass of the package's, added to its own camera from code. It
  asks URP for the depth, which URP then copies once for it. The app's
  renderer and settings are not touched.
- Built-in: the target's own depth buffer, read once the view is drawn.
  It has 4 samples a pixel, so this works only if the graphics driver
  brings the depth down to one (the package logs whether it says so).
  A second way was tried beside it, Unity's own depth texture for the
  camera (the scene's depth drawn once more).

To run on the headset against the stand-in phone, the plain scene (eight
15 cm cubes in a ring of 1.2 m round a point at 1 m height, the phone 2 m
from that point looking at it, so cube faces from about 0.7 m to 3.3 m).
The marks, written beforehand:

- The distances sit on the content: of the places where content is solid
  (all alpha full), 99 in 100 carry a distance; of the places with nothing
  drawn near, no more than 3 in 100 carry one. (The scene's two
  passthrough holes are drawn with alpha 0 and a depth, so some is
  expected, and right.)
- The distances are the scene's: the nearest between 0.65 and 0.90 m, the
  farthest between 2.7 and 3.35 m.
- The cost, by the bench on spike 5's heavy scene, encoding: no more than
  1 late frame a second over the same build with distances off, and the
  picture's frame rate no lower.

**Run 2026-12-14** on the Quest 3 on the desk, charger connected, against
the stand-in phone: 40 s with the stream saved, then the bench (72 Hz,
two counted passes of each stage; the figures are the encoding stage).

| | Built-in | URP (HDR, post-processing, a renderer feature) |
|---|---|---|
| Solid content with no distance | 0 of 18.2 million | 0 of 17.8 million |
| A distance where nothing is drawn | 0.016 | 0.016 |
| Nearest, farthest (median of the frames) | 0.74 m, 2.86 m | 0.71 m, 2.86 m |
| Heavy scene, off: app frames, late, pictures a second | 72.0, 1.6, 30.1 | 43.4, 33.1, 20.8 |
| Heavy scene, on | 72.0, 0.9, 30.0 | 42.5, 34.6, 20.7 |
| Plain scene, off | | 72.0, 1.6, 30.0 |
| Plain scene, on | | 72.0, 0.3, 30.0 |

- The distances sit on the content: met in both. The 1.6 in 100 with a
  distance and nothing drawn are the two passthrough holes.
- The distances are the scene's: met in both.
- The cost: met in the built-in pipeline. In URP the heavy scene shows
  1.5 late frames a second more, over the mark of 1, but that scene is
  beyond the headset before the package does anything (51 frames a second
  with the view off, 25 late), and its two runs differ by 1.5 with the
  view off too. So the plain scene was run as well: no cost there. A URP
  scene that is heavy and still holds 72 has not been measured.
- The graphics driver does bring the 4 samples down to one
  (`SystemInfo.supportsMultisampleResolveDepth`, Quest 3, Vulkan), so the
  built-in pipeline reads the target's depth and nothing is drawn twice.
- Unity's own depth texture gave no distance at all (every value far) and
  is not in the package. Why was not looked into.
- With distances the plain scene's stream is 4.2 Mbit/s against 2.4; the
  heavy one's 11.2 against 10.9, under the same cap of 12.

### Built on the experiments (2026-12-14)

- PROTOCOL.md, "Distances": the phone asks in its `info` (`dep`); the
  headset then puts the distances in its frames and says so in every
  packet's header. Tested in the core (message, header, both ends of the
  link). **Not yet run between the devices.**
- The core has the rule (`onlooker_real_in_front`), its numbers
  (`onlooker_depth_rule_get`) and the levels. The margin (10 cm) and the
  ramp (4 cm) are chosen, not measured.
- The Unity package turns distances on when the phone asks and off when
  it stops. Run on the headset against the stand-in phone asking for them
  (2026-12-14, 40 s, the mixed-reality test scene): the package turned
  them on at the phone's word, 974 of 974 frames said they carry them,
  none failed to decode. In that scene 86 in 100 of the solid content has
  no distance: Meta's dialog panel, which writes no depth.
- The phone app, with "People in front" set to By depth in its Settings:
  asks the camera for the person mask and the scene's depth, asks the headset for distances, and shows a
  person in front of content only where its depth is nearer by the rule.
  The sum is done by Core Image on every pixel and tested on the Mac
  against the core's answers (in front, behind, the hand 3 cm off, the
  ramp, no distance, no person, no depth). **Not yet run on the phone.**
- A first take (2026-12-14, 19:29) tested nothing: the choice was then a
  launch option, the app had been started again without it, and its log
  says `depth` false on every one of 2795 pictures. The user saw content
  in front of everything, which is what that is. The choice is now kept
  in Settings.
- A second take (2026-12-14, 19:38, 77 s recorded) had the rule on:
  3394 of 3396 pictures say `depth`, 30 a second, the phone's thermal
  state 1. The user: it "still does not work", a real arm in front of a
  cube does not show. Stills, looked at on the user's word: the cubes are
  drawn over the arm and hand also where the headset draws its hand in
  front of the cube, so the hand is nearer than the cube there. The log
  says why that is likely: the take was at a desk, the scene's middle
  0.50 m from the phone (median) and the phone's depth at the person
  0.34 m (0.25 to 0.83). A hand at a cube is a few centimetres in front
  of it, and the rule asks for 10 before it shows any of it, 14 for all.
  **The margin of 10 cm is too large for a scene of that size.** Not
  measured in that take: the difference the rule saw, pixel by pixel.
- Built for the next take (2026-12-14), tested on the Mac: a `rule` line
  in the phone's log once a second (where the mask says person and the
  content has a distance: the phone's depth, the content's distance, and
  how much farther the content is, at 5, 25, 50, 75 and 95 in 100), and
  a choice of margin in Settings, 2, 5 or 10 cm, to try by eye.
- Open, and the take should show how bad it is: the two rules pull
  against each other at this size. The drawn hand is on the real hand,
  and a held cube is centimetres behind the fingers. A margin small
  enough to show the fingers in front of the cube may let the real hand
  hide the hand drawn on it, in patches. Depth alone cannot tell the two
  apart; the headset would have to say which of its content is a hand.
- A third take (2026-12-14, 20:04, 60 s recorded, margin 2 cm, the same
  desk scene) with the `rule` line. 30 pictures a second, thermal state 0
  to 1. The user: a body behind content is hidden, right; a hand in front
  of content is "not good". The numbers, at the places the mask calls a
  person and the frame gives a distance:
  - For 16 of the 60 seconds most of those places (4000 to 9000 of 5000 to
    12000) have the content at the person's own distance: the middle
    difference is between -2 and +1 cm, a quarter of the places within
    about 3 cm either way. That content is the headset's drawn hand on
    the real one. **So the headset's distance and the phone's depth agree
    to about 2 cm at 0.2 to 0.5 m**, which is what a margin has to cover.
  - In other seconds the content is 15 to 45 cm nearer than the person
    (a cube before the body), and the person is hidden: right.
  - The fault, seen in the stills: where a real hand is in front of a
    cube, the picture shows the cube through the drawn hand, and no real
    hand. Meta's drawn hand is see-through and writes depth (Interaction
    SDK's OculusHand shader: Transparent queue, a depth pass). The frame
    then carries the drawn hand's distance there, the same as the real
    hand's, the rule keeps the content, and the content is the cube.
    Nothing on the phone can mend that: the cube's distance is not in
    the frame.

### The fifth experiment: the solid content's distance

**Changed 2026-12-14** (PROTOCOL.md, "Distances"): a frame's distances are
the solid content's alone. See-through content has none of its own, also
where it writes depth; behind it the distance is the solid content's or
none. A real hand before a cube is then nearer than the distance there,
and shows. A drawn hand with nothing solid behind it has no distance, and
stays. Where a real hand wins before a cube, the hand drawn on it is not
shown: the picture is one layer, and the drawn hand is part of the cube's
pixels there. Keeping it would need the drawn hand sent apart.

How, in the built-in pipeline: the package reads the target's depth
between the camera's solid and see-through content
(`CameraEvent.BeforeForwardAlpha`), where before it read it once all was
drawn. The camera leaves its target for that and comes back, which may
cost. In URP the package's pass reads the depth URP copies for it. That
was thought to be copied before the see-through content whatever the
pass; the run below shows it is not.

The plain test scene gets a see-through sheet that writes depth
(TestAppVeil.shader), 0.4 m from the stand-in phone's view, before the
nearest cube (0.73 m). The marks, written beforehand, against the fourth
experiment's runs (no sheet; nothing drawn in 0.941 of the picture, a
distance in 0.064 of it):

- The sheet is in the picture: nothing drawn in no more than 0.91 of it.
- The sheet is not in the distances: the nearest stays between 0.65 and
  0.90 m (with the sheet's it would be 0.39), and the share of the picture
  with a distance stays within 0.01 of 0.064.
- The other marks of the fourth experiment hold: solid content with a
  distance 99 in 100, the farthest between 2.7 and 3.35 m.
- The cost, in the built-in pipeline, by the bench on the heavy scene,
  encoding: no more than 1 late frame a second over distances off, and
  the picture's frame rate no lower.

**Run 2026-12-14**, headset on the desk against the stand-in phone, 40 s
each (`build/takes/2026-12-14-solid/`, not committed). The first run
proved nothing about the sheet: the test scene had it on the far side of
the ring, 3.6 m from the view and behind a cube (the wire's z is the other
way round from Unity's). Moved, and run again:

| Mark | Built-in | URP, as it was | URP, pass moved |
|---|---|---|---|
| Frames with distances | 992 of 992 | 987 of 987 | 981 of 981 |
| Nothing drawn, no more than 0.91 of the picture | 0.653: pass | 0.652: pass | 0.652: pass |
| Nearest 0.65 to 0.90 m | 0.71 m: pass | 0.40 m: **fail** | 0.71 m: pass |
| Share with a distance within 0.01 of 0.064 | 0.064: pass | 0.352: **fail** | 0.064: pass |
| Solid content with a distance, 99 in 100 | all of 18.2 M: pass | all of 18.0 M: pass | all of 17.8 M: pass |
| Farthest 2.7 to 3.35 m | 2.86 m: pass | 2.05 m: **fail** | 2.86 m: pass |

- **Built-in: proven.** The sheet is in the picture and not in the
  distances.
- **URP: the sheet is in the distances.** URP copies the depth no later
  than the earliest pass that reads it (UniversalRenderer.cs,
  `CalculateDepthCopySchedule`), and the package's pass ran after the
  see-through content, so the copy was made after it too. The fourth
  experiment could not see this: its scene had no see-through content that
  writes depth. The pass now runs after the sky and before the see-through
  content (`RenderPassEvent.AfterRenderingSkybox`). **Run again so: every
  mark met** (the last column), and the picture looks right in a frame
  taken out of the stream.
- The cost, built-in, heavy scene, 72 Hz, two runs of each stage, headset
  on its cable (late frames a second, distances off then on): view off
  0.1, 0.1; drawing only 1.2, 2.6; with the readback 1.0, 3.0; encoding
  1.2, 1.4. The picture's frame rate is 30.0 both ways. **The mark is met
  where it was set** (encoding: 0.2 more). The two stages before it show
  1.4 and 2.0 more, which the mark did not cover: two runs of 10 s each
  cannot tell that from chance, and no product run stops at those stages.
  Not settled.
- The cost in URP, with the pass moved, same bench. The heavy scene is
  beyond the headset with the view off, as in the fourth experiment (53
  frames a second), and says nothing. The plain scene, late frames a
  second, distances off then on: view off 0.1, 0.2; drawing only 0.3,
  0.9; with the readback 1.1, 3.8; encoding 1.8, 4.4. 72 frames and 30
  pictures a second both ways. **2.6 more late frames a second when
  encoding: over the mark of 1.** The fourth experiment, with the pass
  after the see-through content, had none (1.6 off, 0.3 on). Two runs of
  each, so not proven, but it is the likely price of the copy part-way
  through the frame: the camera leaves its target with 4 samples a pixel
  and comes back. The built-in pipeline's two earlier stages may show the
  same. Open: measure it over more runs, and look for a cheaper way to
  the solid content's depth.

### The fourth take, and the fault on the phone

A take with the solid content's distances (2026-12-14, 23:56, margin
2 cm; `build/takes/2026-12-14-depthtake4/`, not committed): the picture
did not change. Its log did. Where a hand was before a cube the content
is now 5 to 30 cm behind the hand (it was the hand's own distance before),
for about 25 of the 72 seconds; and in those seconds the video still has
the cube over the hand. The phone's own numbers said in front, and its
picture said behind.

**The cause, measured on the phone (2026-12-15):** the rule's images were
made from memory as it lies. The iPhone's decoder pads each row of a frame
(1472 bytes for 1440; the Mac's does not), the block handed to Core Image
for the distances was 32 bytes short of what that row size calls for, and
Core Image made an image of nothing, 0 by 0, without a word. Every
distance then read as level 0, content at the lens, and content stayed in
front everywhere: in all four takes. "A body behind content is hidden"
was never the rule working; it is what the rule does when it does
nothing. The second and third takes' explanations (the margin, the drawn
hand's depth) were true of the data and not the reason for the picture.

How it was found, with a stand-in headset on the Mac playing the fifth
experiment's stream to the phone, nobody in the headset: the take log now
carries, once a second, what Core Image made of the rule on the device
beside the same counted on the processor (`Compositor.Seen`,
`DepthAgreement`).

| | Processor | Core Image, before | Core Image, fixed |
|---|---|---|---|
| The phone's depth, mean | 0.572 m | 0.572 m | 0.595 m of 0.595 |
| The content's level, mean | 229.7 | **0.0** | 229.3 |
| Places the rule shows in front, of 49152 | 3106 | **0** | 3252 |
| The same at a person (mask) | 300 to 2131 | | 340 to 2255 |

- First guess, wrong: that the iPhone cannot blend 32-bit float depth.
  Measured: it reads the map to four places, as 32-bit and as 16-bit
  floats alike. Nothing was built on it.
- The fix: rows are copied out whole before Core Image gets them, for
  the distances and the depth map both. A test with padded rows fails on
  the Mac without it and passes with it. The 4 in 100 more places Core
  Image shows are edges: it stretches the depth map, the count does not.
- The stand-in's video connection to the phone broke and came back 6 to
  10 times in 12 to 20 s in these runs. Not looked into; the takes with
  the headset did not show it.

**The fifth take, with both mended** (2026-12-15, 00:23, 95 s, margin
2 cm; `build/takes/2026-12-15-depthtake5/`, not committed): **a real hand
and arm before the cubes cover them, and a cube before the arm covers
it.** The first take in which the rule did anything.

- The picture does what the count says, every second: where the rule
  puts a person in front, the processor counts 1127, 1563, 3660 places
  and Core Image shows 1122, 1527, 3704. Where the content is 25 to 40 cm
  nearer than the person, 0 to 19 places show of 136 to 774.
- With a hand before the cubes the content is 6 to 12 cm behind it at
  the middle (the hand's own distance, before the headset's change).
- A drawn hand with nothing solid behind it stays on the real hand; over
  a cube the real hand shows without it, as said.
- 29.5 pictures a second while recording, 8 frames not written to the
  file, the phone warm throughout (thermal 2 of 3), processor 3.2 to 4.0
  cores.
- Seen in the stills, not measured: the edge of the hand against a cube
  is in steps (the mask and depth are 256 by 192, a distance stands for
  2 by 2 pixels); and the hand the headset draws sits well off the real
  one at 30 cm from the phone (step 6's open offset, larger this close).

- Open: the margin's value in the core (10 cm, too large; 2 cm worked in
  this take; the two depths agree to about 2 cm); the edge; the cost in
  URP; heat over a long take.

### The headset's drawn hands, out of the picture

**The user, 2026-12-15, after the fifth take:** the drawn hands are what
still looks wrong in the video; take them out of it. This changes the rule
of 2026-12-14 ("what the headset draws for the hands is never hidden"):
the drawn hands are in the picture or not by the choice of the person
filming, hidden unless they say otherwise. The phone's camera already
shows the real hands, and the drawn ones sit off them (step 6's open
offset) and go missing where a real hand wins before content.

**Built, proposed until a take:** the phone asks in its `info`
(PROTOCOL.md, `noh`), from a choice in its Settings that takes effect
while connected. The Unity package finds Meta's hand components by name
(the Interaction SDK's HandVisual, the core SDK's OVRMeshRenderer and
OVRSkeletonRenderer; Meta's page "Hand Visual", read 2026-12-15) and
keeps what they draw from drawing while the phone's camera draws, and
only then (`DrawnHands.cs`): the wearer's eyes are drawn in the same
frame with the hands in. The app changes nothing. Hands an app draws its
own way are not known to the package and stay.

A run with nobody in the headset has no hands, so the plain test scene
can make stand-ins (`--es testapp_hands 8`): 8 spheres 0.2 m across in a
ring above the cubes, under one object that carries Meta's
OVRMeshRenderer. The marks, written beforehand, against the fifth
experiment's built-in run (a distance in 0.064 of the picture):

- The stand-ins are in the picture when the phone does not ask: a
  distance in 0.085 of it or more.
- They are out when it asks (the stand-in phone's `--no-hands`): a
  distance in 0.064 of it, give or take 0.005, and the package says how
  many drawn things it found: 8, under 1 component.
- The wearer still has them: a screenshot of the headset's display taken
  during that run shows the spheres.
- Not marked: the cost. Two short loops over a handful of renderers a
  picture; not benched.

**The run (2026-12-15, built-in pipeline, 40 s each against the stand-in
phone with `--depth`, headset on the desk):**

| | Phone did not ask | Phone asked (`--no-hands`) | Mark |
|---|---|---|---|
| Frames, all with distances | 1003 | 997 | |
| A distance in this share of the picture | 0.146 | 0.064 | 0.085 or more; 0.064 give or take 0.005 |
| Farthest content | 2.90 m | 2.86 m | |
| What the package said it found | (not asked) | 8 drawn things under 1 component, 3 of 3 kinds in the app | 8 under 1 |
| The wearer's display, by a screenshot | | 4 spheres in view, with the cubes | spheres there |

All pass. No frame lost in either run (rendered 997, sent 996 in the
second).

Not tested: the core SDK's own hand prefab (the take below had the
Interaction SDK's); URP (the
package uses URP's own before and after calls there; built, never run);
a phone that changes its mind in mid take on the devices (the Mac's tests
have it); the cost.

**The take (2026-12-15, 76 s recorded, the mixed reality test scene with
the Interaction SDK's hands, hands Hidden, by depth at 2 cm): works, by
the user's word and three stills.** The headset's log has the phone's
`info` with `noh` 1. Stills at 20, 48 and 62 s into the video show the
real hand only, no drawn hand: it covers the cubes behind it and is
covered by the cube in front of it, also while it holds a cube. 29.96
pictures a second over the recording (worst second 28), 3 of 2281 lost on
the way, none dropped from the file. Not done in the take: changing the
choice while recording (the phone's log has no `hands` line), and asking
the wearer whether they saw their hands throughout. Pairing took 20.9 s
against the mark of 8 s; not looked into.

**A trap, paid for in this run.** The first two runs sent no picture:
the headset app died 14 ms after pairing. The package's take log calls
the core's `onlooker_encode_info`, the core's function had one more
argument since `noh`, and the package's declaration of it did not. C#
does not check a declaration against the C header, so nothing failed
until it ran. A take would have died the same way. Mended, and all 35
of the package's declarations compared with the header by a script, by
the count of arguments: none wrong. That check is not yet part of the
build.

## What comes after the first release

In order. None of it is designed.

1. **Depth.** In the first picture, content behind the wearer is drawn in
   front of them. The phone has depth and person segmentation; the headset
   can send the depth of its content. This is the first feature after the
   release, and the flaw viewers will notice first.
2. **Sound.** The app's own sound, from the headset, in the phone's
   recording (the user, 2026-12-13). Built on 2026-12-14; one take
   has the sound in the file, unbroken ("Sound", above). The phone's
   microphone, a setting for the source (the user, 2026-12-14) and the
   speakers' delay are built and run in takes.
3. **The moving mode.** Correcting the phone's pose while it is carried. The
   open test from spike 4 (one pairing, five minutes of walking, QR at the
   end) is the measurement that says how much it is needed.
4. **No copy on the headset.** Hand the GPU image to the encoder directly.
   Removes most of the 10 to 15 points of CPU the extra view costs.
5. A tighter quick heading: wait for a steadier set of readings.
6. **The phone's extras the mockups show.** Recording the headset's layer and
   the camera apart (for editing afterwards), and sending the picture to
   AirPlay or HDMI (`apps/ios/DESIGN.md`).
