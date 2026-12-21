# Onlooker: how it works

What each part does and why it is built that way. The wire format is in
[PROTOCOL.md](PROTOCOL.md); building, running and testing in
[DEVELOPING.md](DEVELOPING.md); what comes next in
[ROADMAP.md](ROADMAP.md).

Numbers on this page are the values in the code. Those that were measured
on the devices are named constants, one file per part, with how they were
measured: `core/src/tuning.hpp`, `core/src/profile.hpp`,
`plugins/unity/Runtime/Tuning.cs` and
`apps/ios/OnlookerKit/Sources/OnlookerKit/Tuning.swift`.

## In short

```
iPhone                                   Quest 3 (inside the developer's app)
------                                   -----------------------------------
shows QR (address + session key)  --->   package reads QR: connects, then
                                         matches a few QR sightings to align
camera pose, 60 Hz, timestamped   --->   extra camera placed at that pose
                                         renders colour + alpha (+ distances)
composited with the camera frame  <---   hardware-encoded video, each frame
taken nearest that moment                tagged with the moment it shows
        |
        +--> preview, recording, photos
```

The QR code does two jobs at pairing, and neither is tracking.

1. **Connection.** The headset reads the address and the key and opens an
   encrypted link to the phone. From then on the two exchange timestamped
   poses.
2. **Alignment.** The headset is the source of truth: all content lives in
   its coordinates, and the phone's poses are converted into them. Both
   devices agree on which way is down, so the conversion has four
   unknowns: the heading (a turn about the vertical) and a 3D offset. Each
   sighting of the code gives one matched point: where the code is for the
   headset, and where the phone says its screen is at that moment. The
   heading comes from the code's orientation against the phone's own,
   taken as the middle of several readings while the phone is held still
   for a few seconds; if the phone moves sideways enough, the heading from
   the points is better and is used instead.

After pairing the phone may stand on a tripod or be held around the
pairing spot (the still mode). A carried phone's own tracking drifts, so to
re-sync, the code is shown again.

## The parts

```
plugins/unity   Unity package. Runs inside the developer's app on the headset.
                Owns: the extra camera, packing, the Quest adapter (QR
                readings, room anchor). C# with a thin binding.

core            C++17 library with a C API. Runs on both devices.
                Owns: protocol, link, clock, pose history, alignment, the
                phone's stage, sound timing and mixing, the depth rule,
                video packets, encoder and decoder backends.

apps/ios        iPhone app. Owns: ARKit capture, the QR on screen,
                compositing, preview, recording. Swift with a thin binding.
```

The rule for what goes where: if a second headset or a second phone
platform would need the same code, it belongs in the core. If it touches an
engine or an OS service that only exists on one platform, it belongs in the
wrapper.

### What the core must not depend on

No engine, no UI, no platform SDK in the portable part. The alignment, the
clock, the protocol and the session logic build and run their tests on a
Mac with nothing attached. That is what makes most of the work checkable
without a headset on someone's head.

Platform code (MediaCodec, VideoToolbox) sits behind one small interface
each, in its own folder, compiled only for its OS.

## How one frame travels

1. The phone's tracking delivers a camera frame with a pose, 60 times a
   second. The phone sends every pose. A thirtieth of a second apart, a
   frame is a key frame (every second one at 60): the phone keeps a copy of
   its camera image under the frame's timestamp, with how the camera was
   turned.
2. The headset converts the pose into its own coordinates (alignment,
   below).
3. The headset draws one picture for each key image, in the one of its own
   frames that is drawn for the moment nearest that image. It places the
   extra camera at the phone's newest pose, with the phone's lens as
   projection, and renders the app's content with a transparent background.
4. A shader packs colour and alpha into one frame in the encoder's pixel
   layout. The frame is read back from the GPU without blocking.
5. A worker thread hands the frame to the hardware encoder with the frame's
   moment, in the phone's clock, as presentation time. The encoder's output
   goes out over TCP, with the time of the pose the picture was drawn from.
6. The phone decodes each frame, finds the kept camera image taken nearest
   its moment (waiting for it if it is still to come), moves the picture by
   as much as the phone turned since the pose it was drawn from,
   composites, shows the result and appends it to the recording.

**Why the headset draws this way.** The app draws its content, hands included, for
the moment its frame will be shown. A picture can only be right over a
camera image of that same moment. The headset's frames (72 a second) and
the phone's key images (30 a second) do not line up, so each key image gets
the frame nearest to it: half a frame away at most. The camera hands an
image over some tens of milliseconds after taking it, so the headset cannot
wait for a key pose and then draw: it reads the key images' rhythm from the
key poses it has and looks ahead (`onlooker_aligner_picture`).

**Why the newest pose, as it is.** The newest pose the headset has is older
than the picture's moment. Carrying it forward by its speed does not help a
phone held by hand. So the headset does not guess. It says which pose it
used, and the phone, which knows how it was turned then and at the key
image, undoes the turn in the picture (`onlooker_picture_correction`: the
picture seen through the lens from the other direction). That is exact for
far content and for a phone that only turns. What the phone moved sideways
in between is not undone.

## Core

### Clock

See PROTOCOL.md. The core keeps the last 30 pongs (`kPongsKept`) and uses
the offset of the one with the shortest round trip.

### Pose history

- Poses arrive with the phone's timestamp, an epoch and a tracking state.
- When the epoch changes, every stored pose is dropped: the older ones are
  in a different coordinate system.
- The pose at a given phone time is interpolated between the two poses
  either side of it. It is refused if either is not in normal tracking, if
  they are in different epochs, or if they are more than 0.1 s apart
  (`kMaxPoseGap`).
- The phone's speed at a time is the distance between the poses 0.05 s
  before and after it, divided by 0.1 s.
- The newest pose is the one with the latest time among the last few to
  arrive, not the last to arrive: poses come in bursts over Wi-Fi, and a
  burst can come out of order. Never assume one pose per frame.
- The key images' rhythm: from the last 8 key poses, the usual step
  between them (the middle one of the steps) and, from that, the time
  between two key images as the whole span divided by the number of steps
  in it. A skipped key image then counts as two steps and does not bend
  the figure.

### Alignment

The headset is the source of truth. Both devices know which way is down, so
converting a phone position `p` into headset coordinates is

```
headset = turn(heading) * (scale * p) + offset
rotation = turn(heading) * phone rotation
```

where `turn` is a rotation about the vertical.

#### Conventions

So that every formula on this page has one meaning:

- **The core knows no engine and no device.** It has one convention for
  every position and rotation, on the phone's side and the headset's,
  inside and at its C API: right-handed, y up, metres, a camera looking
  along -z with x to its right. That is OpenXR's and ARKit's, and what the
  wire carries (PROTOCOL.md, "Coordinates"), so phone values go in as they
  arrive.
- An engine with another convention converts in its own wrapper, at the C
  API, on the way in and on the way out. Unity and Unreal are left-handed.
  For Unity (y up, z forward):

  ```
  position (x, y, z)     <->  (x, y, -z)
  rotation (x, y, z, w)  <->  (-x, -y, z, w)
  ```

- Positions and rotations on the headset side are relative to the room
  anchor.
- A positive heading turns anticlockwise seen from above. The recorded
  sessions in `core/tests/data/` are in Unity's convention, where it is the
  other way round; the replay converts, and prints headings as the logs
  have them.
- Rotations are normalised when they enter the core. The phone sends them
  rounded to six decimals, so they are not quite of unit length, and the
  rotation formula skews slightly on such a quaternion.
- `turn(h)` takes `(x, y, z)` to `(x cos h + z sin h, y, -x sin h + z cos h)`.
  As a quaternion `(x, y, z, w)` it is `(0, sin(h/2), 0, cos(h/2))`.
- Quaternions multiply the usual way: `a * b` applies `b` first.
  `core/src/maths.hpp` has the few lines of quaternion code spelled out.

In the formula above, `scale` is 1 unless sightings more than 1 m apart say
otherwise, and is only accepted between 0.97 and 1.03.

Everything on the headset side is stored relative to a spatial anchor, not
the headset's own origin. The origin moves when the wearer recentres; the
anchor does not.

#### Inputs

One matched reading per sighting of the QR:

- from the headset adapter: the centre of the QR and its measured width,
  with the headset's time the reading reached the app. Two more things if
  the headset's tracker gives them, each with a flag saying whether it is
  there: the code's rotation, and the time the code was captured;
- from the pose history: where the phone's screen centre was at that
  moment, `pose.position + pose.rotation * lever`, and the phone's
  rotation.

A code's rotation has one meaning in the core, whatever tracker read it: x
to the code's right, y to its top, z out of its face towards the reader.
Each headset adapter turns its tracker's axes into these.

Without a rotation the heading can only come from positions, so the phone
must be moved sideways while pairing. Without a capture time the fit
searches for how late the readings are (below). The Quest 3 gives a
rotation and no capture time.

**The tracker's profile.** Some limits depend on the device that reads the
code, not on the method: how exact its readings are, how late they arrive,
how much head movement spoils them. They are a profile, handed to the
aligner when it is made (`onlooker_tracker_profile`, `core/src/profile.hpp`).
The Quest 3's is the only one so far; another headset gets its own,
measured on that headset. Everything else in this section is the method and
holds for any device (`core/src/tuning.hpp`).

| In the profile | Quest 3 |
|---|---|
| Width may differ from the stated size by | 3% |
| Head turning, at most | 15 degrees a second in the last 0.5 s |
| Head moving, at most | 0.05 m/s in the last 0.5 s |
| Delays to try | 0 to 0.4 s in steps of 0.04 s, starting at 0.16 s |
| A code may lean against gravity by | 2 degrees |
| Headings from rotation must agree within | 2 degrees |
| Doubt of a heading from rotation | 1.2 degrees |

A reading is dropped when it breaks the profile's width or head limits, and
for any device when the phone moves faster than 0.08 m/s (the moment of the
reading is only roughly known), or when it is from another epoch or older
than 20 s.

The Quest's QR readings carry no timestamp. How late they are is
estimated: the fit from positions is run for each delay of the profile, and
the delay with the smallest error wins. A reading that carries a capture
time is matched at that time and takes no part in this. Nothing changes
unless at least 12 readings have a phone pose at every delay, the fit
succeeds at every delay (so at least 12 cm of sideways spread), and the
best and worst errors differ by more than 2 mm. With the phone held still
nothing can tell delays apart, and the delay does not matter. A reading
waits 0.15 s before it is matched, so the poses either side of it have
arrived.

#### Two ways to the heading

**From positions.** Closed form over the matched points: remove both
means, then

```
heading = atan2( sum(q.x * p.z - q.z * p.x), sum(q.x * p.x + q.z * p.z) )
```

with `p` the phone points and `q` the headset points. Fit, drop points
further out than the larger of 8 mm and three times the sorted residual at
index `n / 4`, fit again, up to four times, stopping when nothing more is
dropped or fewer than 6 points would be left. Its doubt in degrees is
`max(fit error, 2 mm) / sideways spread`. It needs at least 12 cm of
sideways spread to say anything. Height differences and movement towards
the headset do not help.

**From the QR's orientation.** For each reading that has a rotation,

```
m = qr rotation * inverse(code in camera) * inverse(phone rotation)
```

should be a pure turn about the vertical, because
`turn(heading) * phone rotation * code in camera` is where the code should
be.

- `qr rotation` is in the core's axes for a code. Turning the tracker's
  axes into those is the headset adapter's job ("The Quest adapter"
  below).
- `code in camera` is the code's rotation in the phone camera's frame. It
  is the phone's to state, as it states `lever`: together they say where
  the code is on the phone. The protocol does not carry it yet, so the core
  has the value for a code drawn upright on a screen held upright:
  `(0, 0, 0.7071, 0.7071)`, a quarter turn about the camera's z, because
  the camera's frame is landscape. `onlooker_aligner_set_qr_in_camera`
  overrides it.

Then:

- If `m` turns the up direction more than the profile's tilt limit away
  from up, the reading is dropped.
- The reading's heading is `atan2(-v.z, v.x)` with `v = m * (1, 0, 0)`.
- The heading is the middle one of these. Exactly: take each angle's
  difference from the first reading's, wrapped to -180..180; sort them
  largest first; take element `n / 2` (whole-number division, so the lower
  of two middle values, never their mean); add the first reading's angle
  back.
- They must agree within the profile's scatter: sorted element `n / 10`
  minus sorted element `9n / 10`.
- The offset: compute `q - turn * (scale * p)` for every point and take
  the mean. Each point's miss is its distance from that mean. Drop the
  points whose miss is over the larger of 8 mm and three times the sorted
  miss at index `n / 4`. The offset is the mean of the rest.
- The doubt of a heading found this way is the profile's.

The indexes matter: with 6 or 12 readings a textbook median gives a
different answer, and the replay test fails.

The positions win when their doubt is no more than that of a heading from
rotation, or when there are no usable orientations.

#### When pairing ends

While pairing, the fit runs when a reading has been matched, and a second
after the last run when none came. Pairing ends at the first run where
there are at least 6 readings, spread over at least 2 s, and either the
doubt is 0.4 degrees or less, or the phone has been still (under 0.02 m/s)
for 1.5 s. Then the alignment is frozen.

A heading error pivots around the pairing spot: each degree puts content
1.7 cm off for each metre between it and the pairing spot. So pair near the
wearer.

#### After pairing

- A QR seen again is scored, not used: how far is it from where the
  alignment puts the phone's screen? That number is the honest check of the
  alignment, and is free whenever the screen faces the headset.
- Four such sightings within a few seconds, later than 3 s after locking,
  mean the person filming is showing the QR on purpose: pair again.
- While pairing again, the old alignment stays in use, with one exception.
  If four readings in a row are more than 25 mm from where the alignment
  puts them, the readings from before the first of the four are thrown
  away and the offset alone is refitted at once, keeping the old heading.
  It shows in a log as a `fit` with `offsetOnly`. The full fit replaces it
  when pairing ends. It decides which readings the second pairing uses.
- A new epoch from the phone drops the stored poses. The phone warns the
  person filming (below).

#### Testing it without devices

The headset's take log has each QR reading as the headset saw it (`qr`),
each phone message with its arrival time (`pose`, `pong`, `info`, with
`hr`), and what the live fit produced (`fit`, `lock`, `check`). Replaying
a log through the aligner must give the logged values.

`core/tests/replay.cpp` feeds a log through the C API and compares every
`fit`, `lock`, `check` and `repair` with the logged one, in two ways: the
fit at the logged lock moments, and the fit once a second on its own, in
the phase of the logged runs. `core/tests/test_replay.cpp` runs it on two
recorded sessions, both from a headset that ran the fit once a second, and
requires 0.01 degrees and 0.1 mm against the live values:

| Log | What it holds |
|---|---|
| `core/tests/data/take1.jsonl` | Pairing by orientation, a re-scan 2.05 m away (error 47.1 mm), a second pairing |
| `core/tests/data/run3.jsonl` | Tripod: pairing, a re-scan 0.8 m away, a second pairing |

The logs are in Unity's convention, with MR Utility Kit's axes for a code.
The replay converts each reading on the way in, exactly as the Unity
wrapper must, and converts what the aligner gives back. So the replay is
also the test that those conversions are right.

The fit from positions and the choice of delay are tested on made-up
sessions with a known answer (`core/tests/test_aligner.cpp`); no log
exercises them.

### Link

`core/src/link/`, over POSIX sockets (Android, iOS, macOS, Linux; not
Windows). One handle per side, each with one thread of its own:

- The headset's: a hello at once, hellos every 0.5 s until an `info` with
  `lever` and `intr` arrives, pings on the protocol's rhythm, and the video
  connection, tried with a 2 s timeout and retried every second. It notes
  each message's arrival time as it lands, so the clock offset is not
  spoiled by the frame loop's rhythm.
- The phone's: listens on both ports, answers a hello with `info` and a
  ping with `pong` from its own thread, at once. A pong's `pt` is the
  phone's clock at the moment of answering. Poses go out from the caller's
  thread the moment they exist.
- Time: the link keeps the caller's clock. Each call that takes `now` sets
  it; between calls the link counts on with the steady clock. The core
  needs no knowledge of which clock a device uses.
- Video: packets wait in a queue of 15 (half a second). When it is full a
  frame is left out, and so is every frame after it until the next key
  frame, since each builds on the one before. The same rule holds on a new
  connection. The phone closes a connection on a bad header (PROTOCOL.md),
  and a new connection replaces the old.
- A dead listening socket (iOS takes an app's sockets while it is in the
  background) is left out of the wait and made again on its port. The
  phone app also tells the link when it is in front again
  (`onlooker_phone_link_reopen`), because the video listener can stop
  taking connections without saying so.
- A link may be used from several threads at once, unlike the other
  handles: the headset's frame loop takes messages while its encoder thread
  sends video.
- The link is encrypted with keys made from the QR's `k` (PROTOCOL.md,
  "Version 2"). The keys, the nonces, the framing and the check for
  repeats are the core's, the same on every device. The cipher under them
  is two standard pieces, ChaCha20-Poly1305 and HKDF with SHA-512, behind
  three functions that a link is made with (`onlooker_cipher`). A wrapper
  that passes none gets the core's own, from Monocypher: the Unity package
  does. A wrapper whose platform wants its own encryption used hands those
  three functions in and builds the core without Monocypher: the iPhone
  app does, with CryptoKit, so it holds no encryption code of its own.
  Any library that has the two standard pieces fits, and the two sides
  need not use the same one.

Tested in `core/tests/test_link.cpp` on the loopback address, also under
the address, undefined-behaviour and thread sanitizers.

### Session

The protocol has a lost link and `bye` on both sides (PROTOCOL.md,
"Version 2"). What the phone shows is one stage, worked out by the core
from facts (`onlooker_phone_stage_of`; PROTOCOL.md, "What the phone
shows"); the screen shows the stage and decides nothing.

**Coming back after a restart.** Each side keeps its pairing and comes
back without a scan. What is the same on every device goes in the core;
what depends on the device's tracker goes in its wrapper.

| Part | Where |
|---|---|
| The key, the cipher, the `sid` and counters, the timers for lost, `bye` | Core |
| What the phone shows: one stage, worked out from facts by one rule | Core |
| The facts: whether a headset lined up with this world (from the headset's own word, `pw`), whether the tracker is finding its place, whether pictures arrive | Each phone app |
| The pairing record: the key, the alignment, the phone's `w`, the phone's address. The core gives it as bytes and takes it back | Core |
| Keeping those bytes in a file | Each wrapper |
| A room reference that outlives the app: the Quest's saved spatial anchor, the iPhone's saved ARKit map | Each wrapper |
| Waiting for ARKit to find its place before the poses say `s: 2`: tracking `normal`, ARKit's own word, no timer. The search has no limit; the person ends one that does not end ("Pair again", which gives the kept map up) | iPhone app |
| Whether the app is drawing (`dr`): not paused, and the headset on a head (`OVRPlugin.userPresent`) | Unity package |

The package's `Keep.cs` writes the anchor's id and the core's record to one
file after the anchor is saved and at each lock, and reads it at start
(`onlooker_headset_link_create_resumed`, `onlooker_aligner_restore`). The
phone's `PairingStore` keeps `k`, `w` and the map; `LiveSession` starts
ARKit from the map and holds the poses at `s: 1` until ARKit says it tracks
normally.

- The headset says which world its alignment was made in (`pw`) and
  whether it is drawing (`dr`). The phone records a pairing only from that
  word, and keeps `w` only together with its map.
- The stage comes from one rule in the core, tested row by row
  (`core/tests/test_link.cpp`).
- A new world is made in one place (`LiveSession.newWorld`), for the three
  reasons PROTOCOL.md lists. The app asks ARKit to find its place after an
  interruption (`sessionShouldAttemptRelocalization`), so ARKit does not
  start a world behind the app's back.
- The tests' camera can fail as ARKit does: never find its place, be
  interrupted, fail to read a map.

A wrapper whose platform cannot keep a room reference keeps no record, and
a restart then needs a scan.

The package turns on Meta's anchor support in its build step
(`Editor/BuildSetup.cs`), for the room anchor it makes at each pairing, so
keeping the anchor asks nothing more of the developer.

### Video

The core owns the packet format and the two backends.

**Encoder, Android** (`core/src/video/android/mediacodec_encoder.cpp`): the
NDK's `AMediaCodec` from C++, so the plugin ships one native library and no
Java.

- Found by type (HEVC or H.264), not by name; it reports the name it got.
- Asked for semi-planar input (NV12), or planar if it refuses. After
  configuring, it reports its row stride and slice height, and the frame
  is copied to match (`core/src/video/packed.*`). The padding is real: on
  the Quest 3 a frame 1440 by 2160 comes as rows of 1536 bytes and 2176
  luma rows. Read the strides; never assume them.
- Extra settings (constant bit rate, real-time priority, no B-frames,
  parameter sets before key frames, BT.709 video range) are tried first. If
  refused, the encoder runs on the plain ones and says so.
- A key frame every second. If no input buffer is free, the frame is
  dropped and counted; it never waits.
- `onlooker_encode_check` encodes synthetic packed frames on an Android
  device, and `onlooker_video_check --pattern` decodes them on the Mac and
  compares each with its source (DEVELOPING.md, "Core").

**Decoder, Apple** (`core/src/video/apple/videotoolbox_decoder.cpp`),
VideoToolbox, on iPhone and on a Mac:

- Split the payload at start codes. Parameter sets (H.264 types 7 and 8;
  HEVC types 32, 33, 34) build the format description. Picture units go to
  the decoder with a four-byte length in front of each instead of the start
  code.
- A new decoder session whenever the parameter sets change.
- Decode every frame, in order: each builds on the one before. Drawing may
  be skipped when it falls behind; decoding may not.
- Output `420YpCbCr8BiPlanarVideoRange`.
- Decoded frames wait in a queue of 4 (`kDecodedKept`). When it is full the
  oldest is dropped and counted. The frame handed out is the platform's own
  image (a `CVPixelBufferRef`), so the app draws it without a copy.

**Decoder, Android** (`core/src/video/android/mediacodec_decoder.cpp`): the
NDK's `AMediaCodec`, into memory.

- Found by type, not by name. The parameter sets configure it, and it
  takes the picture's size from the packet's header. A new decoder session
  whenever the parameter sets change.
- Picture units go in as they are, a start code in front of each.
- Asked to hold no frame back (low latency, real-time priority); if it
  refuses, it runs on the plain settings.
- `decode` waits for the picture's own frame, up to a quarter of a second
  (`kDecodeWait`), so every frame is decoded in order and is out before it
  returns.
- The decoder's output format says where its planes are: the colour format
  (semi-planar or planar), the row stride, the slice height and the crop.
  The frame handed out is a copy without padding, blue and red taking
  turns. It is not the platform's own image: an app that draws it uploads
  the two planes.
- Decoded frames wait in the same queue of 4.

The core's tests and `onlooker_video_check` build for Android and run on
the device from the shell (DEVELOPING.md, "Core"). On a Galaxy S24 (Android
17, `c2.exynos.hevc.decoder`) the four decoder tests pass on the recorded
headset stream, to the same marks as on the Mac. From the shell a packet
takes 18 to 19 ms to decode (median of 91, three runs), the slowest 60 to
79 ms. In the app, with frames coming at 30 a second, the median over a
second was 8 to 21 ms.

The memory of frames given back is used again. Fresh memory for each frame
(4.6 MB at this size) took 36 ms a frame, more than the decoding, and held
the app to 14 frames a second.

Because VideoToolbox also runs on a Mac, the decoder is tested on the host
against `core/tests/data/headset-stream.olv`, three seconds of a real
headset's stream (91 packets, 90 frames, three key frames, HEVC, 1440 by
2160): all 90 decode, each keeps its packet's timestamp, and decoding from
the second key frame works too.

### C API

Plain C, opaque handles, no callbacks into managed code from foreign
threads: the wrapper polls. Functions return a status; nothing throws
across the boundary. Times are doubles in seconds, positions three floats,
rotations four floats `x, y, z, w`, all in the core's one convention
("Conventions" above). The API names what a value means, never where it
came from: a QR reading is a centre, a width and optionally a rotation and
a capture time, not "what MR Utility Kit gives".

All of it is in `core/include/onlooker/onlooker.h`:

- the pairing URL, the control messages, the video and sound packet
  headers;
- the head motion tracker and the aligner (pairing, alignment, checks,
  pairing again, its record). The aligner has an `update` for the headset's
  frame loop, and its two halves, `match` and `solve`, for a caller that
  sets the fit's rhythm itself (the log replay);
- `onlooker_aligner_picture`, which tells the headset whether to draw a
  picture in the frame it is building, and from where;
  `onlooker_picture_correction`, the matrix the phone moves a picture by;
- the packed frame's layout, the encoder and the decoder. Each backend sits
  behind a C++ interface (`core/src/video/encoder.hpp`, `decoder.hpp`).
  Where there is none, create returns `ONLOOKER_ERROR_UNSUPPORTED`: the
  encoder exists on Android only, the decoder on Apple and Android;
- the link, one handle per side (`onlooker_headset_link_*`,
  `onlooker_phone_link_*`), and the phone's stage;
- sound: the clock, the track, the mix;
- the depth rule (`onlooker_real_in_front`, `onlooker_depth_rule_get`).

Ground rules for the build:

- One piece of third-party code: Monocypher (two C files, BSD or CC0), the
  core's own cipher for the link, in `core/third_party/`. A build can
  leave it out (`ONLOOKER_BUILTIN_CIPHER`). The JSON reader and the
  test runner are a few hundred lines in the tree; nothing is fetched.
- Numbers are read with `strtod_l` in the C locale and written with
  `std::to_chars`, so a decimal comma never reaches the wire.
  Floating-point `std::from_chars` is missing from both C++ libraries in
  use.
- Android: `arm64-v8a` only, minimum API level 32, built with the NDK Unity
  ships (r27c); the release workflow uses the same.
- Apple: a static library for iOS 17.0 and later, and for the Mac, where
  the tests run.

## Unity package

Installing the package is the whole integration.

### What it does each frame

As in "How one frame travels". Whether a picture is drawn in this frame is
asked of the core every frame, with the moment the frame is drawn for (the
Quest adapter, below) and the frame's length; most frames get the answer
no.

- The extra camera is a normal camera, disabled, and enabled for one frame
  at a time. Not stereo (`stereoTargetEye` none, `allowXRRendering` off).
- Clear colour `(0, 0, 0, 0)`. Post-processing off: with it on, URP throws
  the alpha away by default. HDR off on this camera: the target is 8 bits a
  channel, and with HDR on URP draws into its own buffer first, which at
  its default precision has no alpha channel.
- The app's URP renderer features run on this camera too. That is what the
  wearer sees, so it is right, as long as the effect keeps alpha.
- Target `ARGB32`, 24-bit depth, 4x MSAA.
- The result is premultiplied alpha. URP's stock opaque, transparent,
  particle and UI shaders give correct alpha with no changes.
- Projection from the phone's `intr`:

  ```
  m[0,0] = 2 fx / w      m[0,2] = 1 - 2 cx / w
  m[1,1] = 2 fy / h      m[1,2] = 2 cy / h - 1
  m[2,2] = -(f + n) / (f - n)      m[2,3] = -2 f n / (f - n)      m[3,2] = -1
  ```

- Packing: one draw into an `R8_UNorm` target `width` by `3 * height`,
  which is byte for byte the encoder's layout for a frame `width` by
  `2 * height`. The shader file documents the rows.
- The picture has the shape of the phone's camera image, the `width` and
  `height` in `intr` (4:3 on the iPhone), 1440 wide. The phone scales the
  frame by width only, so another shape would not line up.
- Readback with `AsyncGPUReadback.RequestIntoNativeArray` into a pool of
  four buffers. If none is free, the frame is dropped. No new frame is
  rendered while two readbacks are outstanding.
- The copy into the encoder happens on a worker thread, never on the main
  thread.
- The package does not claim or change the app's layers.
- Encoding: HEVC, 30 frames a second, 12 Mbit/s (`Tuning.cs`).

The bench mode (`Runtime/Bench.cs`, with `TestApp~/run_bench.sh` and
`TestApp~/bench.py`) measures what the extra view costs the app: frame
rate, GPU, CPU and late frames, with the view off, rendered only, and
encoded (DEVELOPING.md).

### The Quest adapter

Everything Meta-specific, behind one interface, so another headset can be
added. The core has none of it. What an adapter for any headset owes the
core:

- QR readings in the core's convention and the core's axes for a code, with
  a flag for each thing its tracker cannot give (rotation, capture time);
- the tracker's profile;
- the room anchor, and every pose relative to it.

For the Quest 3:

- QR readings: MR Utility Kit trackables, with
  `TrackerConfiguration.QRCodeTrackingEnabled`. Position, rotation, width
  and payload per reading. No capture time.
- The conversion of a reading, in this order (the replay test makes exactly
  these steps):

  ```
  centre    (x, y, z)     ->  (x, y, -z)             Unity to the core
  rotation  (x, y, z, w)  ->  (-x, -y, z, w)         Unity to the core
  rotation  q             ->  q * (0, 1, 0, 0)       MR Utility Kit's axes to the core's
  ```

  MR Utility Kit gives a code x to the left as its reader sees it, y to its
  top, z out of its face; the last step is the half turn about the code's
  top that makes x point right.
- The profile: `onlooker_tracker_profile_quest3`.
- The room anchor: an `OVRSpatialAnchor` made at pairing, once the head is
  tracked (`OVRPlugin.GetNodePositionTracked(Head)`), on the floor under
  the head. In the first frames the head's pose is a default, and an anchor
  made then would land somewhere else.
- Permissions: `com.oculus.permission.USE_ANCHOR_API` and
  `com.oculus.permission.USE_SCENE` (Spatial Data, required for QR
  readings). The prompt is the wearer's to answer.
- The moment a frame is drawn for (`FrameClock.cs`). The runtime states it
  twice and the two differ by about one frame: the head's render pose
  carries a time (`OVRPlugin.GetNodePoseStateRaw(Head, Render).Time`), and
  a tracked hand's state carries the time its pose was asked for
  (`HandState.RequestedTimeStamp`). The hand's time is the frame's moment,
  since the hands are what a viewer checks against the camera image. With
  no hand in view it is the head's time plus the gap last seen.

### In someone else's app

What the package does to work in an app it knows nothing about:

- **It starts with no scene object.** It starts itself after the first
  scene loads (`RuntimeInitializeOnLoadMethod`), in development builds
  only. Nothing in the app refers to the package's assembly, so Unity's
  code stripping would remove it: the assembly carries
  `[assembly: AlwaysLinkAssembly]` and the start method `[Preserve]`.
- **QR readings come from MR Utility Kit.** The core SDK's own QR route is
  obsolete in SDK 210 ("The QR Code Detection API has moved to MRUK"). MR
  Utility Kit needs `OVRCameraRig` and allows one instance; a second
  destroys itself. So `QrSource.cs` borrows the app's instance if it has
  one, switches QR tracking on for the pairing and gives the app its
  setting back after; with none, it adds one only for the pairing, with
  `LoadSceneOnStartup` off. Nothing of MR Utility Kit runs during a take.
  An app on Unity's XR Origin without Meta's rig is not supported.
- **Permissions.** Meta's build step (`OVRManifestPreprocessor`) removes a
  permission whose feature is off in its settings, so the package does not
  write Meta's permissions itself: before each Android build it turns on
  Anchor and Scene support (Supported, not Required) and Meta's step writes
  both. `INTERNET` comes from the package's own Android library manifest.
  The package asks for Spatial Data at start; the prompt is the wearer's.
- **Render pipelines.** URP and the built-in pipeline; the package logs
  which it found. It keeps post-processing and HDR off on its own camera.
  An app effect that writes alpha 1 would make the whole picture opaque on
  the phone.
- **Passthrough holes.** Content that cuts a hole for passthrough (a shader
  that writes zero, or a material that multiplies by its alpha) leaves
  alpha 0 in the picture, so the phone shows its camera image there.
  Meta's Depth API occlusion hides content as seen from the headset, not
  from the phone, and does not carry over.
- **Unity versions.** The package's minimum is Unity 6000.0 with URP
  17.0.4, the line Meta's samples use. It is developed on 6000.5.

## iPhone app

- `ARWorldTrackingConfiguration` with gravity alignment. Back wide camera
  only; the front camera is never used.
- The QR is drawn from its module grid at exactly 50 mm across, in the
  centre of the screen: `lever` is measured to the screen's centre. iOS
  does not report the display's size in millimetres or where the lens
  is, so each phone model has both in `PhoneProfile.swift`, and the app
  refuses to pair on a model it has none for. Points per millimetre are
  the screen's width in points over the display's width, which follows
  the phone's display zoom.
- Every model from the iPhone 15 Pro on is listed, from the numbers on
  Apple's dimensional drawings: the display's active area, and the main
  lens's centre. The main lens is the only one, or the one labelled rear
  camera 2, whose keepout cone (84 to 90 degrees) is the wide lens's. The
  lever is from that lens to the display's centre; its depth is the
  phone's thickness. The iPhone Duo, which folds, is not listed.
- Only the iPhone 15 Pro is checked on the phone. A fit to the headset's
  code readings, with the phone shown upright, upside down and on its
  side, gives `[37.5, -23.8]` mm along and across against the drawing's
  `[39.9, -21.1]`, the fit's leftover error 5.9 mm against 6.4 mm with the
  drawing's. The depth it leaves loose: the phone always faced the
  headset. The headset measures its code at 49.96 mm across (median of 35
  readings).
- The code carries the address the phone sends from on the local network,
  and is redrawn when the address changes.
- Key images: about 30 times a second a camera frame is scaled to the
  picture's width and kept, 24 deep, each with the camera's rotation and
  lens. The rule goes by the frames' times, not their count
  (`Tuning.keyFrameDue`): every second frame of a camera at 60 a second,
  every frame of one at 30, so a hot phone whose camera slows to 30 still
  gives 30 key images.
- A picture goes over the key image taken nearest its moment, within half
  the time between two key images. A picture whose image has not come yet
  waits for it, four at most; the image's arrival draws it.
- The camera's rotation is kept for every frame. A picture that says which
  pose it was drawn from is moved by the turn between that pose and its key
  image before compositing, colour and alpha alike, with Core Image's
  perspective filter. A turn under 0.005 degrees is left alone.
- Compositing: `colour + camera * (1 - alpha)` in linear light, with Core
  Image.
- The composite is drawn once, into a buffer that goes to the screen, to
  the recording and, when asked, to a photo (HEIC). Recording is
  fragmented, so the file plays even if the app is killed. A new file each
  time recording starts. Until the headset's pictures arrive, the plain
  camera is shown.
- The picture is landscape in memory and rotated upright for the screen
  and the file: 1080 by 1440.
- A jump in tracking during a take raises the epoch and shows a warning
  telling the person filming to pair again. While ARKit says tracking is
  limited, positions are not judged, and tracking coming back is one new
  epoch (`TrackingEpoch.swift`).
- Every camera frame's pose goes out at once, on the camera's thread. Key
  frames and pictures are rendered on threads of their own
  (`WorkThread`), and a frame is only a key frame if its thread is free. A
  pose never waits for an image. ARKit's queue only hands frames over.
- Pairing again: the phone shows the code; the headset's pings say where
  its pairing stands and how many times it has locked (PROTOCOL.md,
  `ping`). The code gives way to the picture once the headset is lined up:
  a code left in view makes the headset pair again and again.
- The look and the screens: [apps/ios/DESIGN.md](../apps/ios/DESIGN.md).
  Local network and camera permission texts are in `apps/ios/project.yml`.

## Sound

The app's own sound, from the headset, in the phone's recording, and a
setting on the phone for where a recording's sound comes from: the
headset, the phone's microphone, or both (the default).

### How the sound travels

1. **Taken** in the headset's app, where it leaves Unity. A script with
   `OnAudioFilterRead` on the object that holds the scene's `AudioListener`
   is handed every block of the listener's mix, on the audio thread. The
   package puts it there when a phone pairs and takes it off when the
   pairing ends (`SoundTap.cs`), and looks for the listener again once a
   second when a scene change has taken it away. The developer edits
   nothing.
2. **Timed** in the core (`SoundClock`, `core/src/sound.hpp`). Unity's
   audio clock counts samples: it is steady, but it is not the package's
   clock, and a block's hand-over is not steady. So the link keeps the
   least of "hand-over time minus the block's audio time" over the last 2
   to 4 s: the earliest the engine hands a sample over. A block handed over
   late, by a busy thread, cannot move it. A block more than 0.25 s later
   than that means the engine stood still (the app was paused), and the
   clock is learned again. To that moment the link adds how long the sound
   then takes to be heard, which the package tells it
   (`SoundTap.HeardAfter`): the blocks Unity holds ahead of the system, as
   its settings say, and 9 ms for the system and the speakers
   (`Tuning.SoundSystemDelay`, measured on a Quest 3). So a packet's time
   is the moment the wearer hears it, and the phone's microphone hearing
   the speakers lands within the few milliseconds the air takes.
3. **Sent** on the video connection as packets of their own kind, whole,
   between the video's (PROTOCOL.md, "Sound"): 16-bit samples, not
   compressed, each packet stamped with its first sample's time in the
   phone's clock. Only to a phone whose `info` asks for it, only once both
   clocks are known. Sound has a queue of its own, so a full one never
   makes the video wait for a key frame.
4. **Recorded** on the phone as a second track of the video file, AAC, on
   the pictures' timeline: the file's zero is its first picture's camera
   image, and a picture and a sound stamped with the same moment lie
   together. The core keeps the track without holes (`SoundTrack`):
   samples follow one another by count, and a packet whose stamp is off by
   more than half its own length gets silence before it or loses the
   samples that overlap. The phone does not play the sound: the headset's
   speakers are in the same room.

### The phone's microphone, and the two together

Settings on the phone has "Sound", with "Both" (the default), "Headset"
and "Phone".

- **The microphone** (`PhoneMicrophone.swift`) listens through the
  system's sound engine (`AVAudioEngine`), apart from ARKit, so switching
  it never touches the camera or its tracking. A block's time is the
  engine's own for its first sample, on the clock the camera's frames are
  stamped with. Of the phone's own microphones it asks for the one facing
  the way the back camera does; a microphone the person plugged in is left
  as it is. It listens while the camera screen is up and the person chose
  and allowed it, so a recording has it from its first picture.
- **The permission.** iOS asks once: on the permissions screen, or the
  first time the camera screen comes up with the phone's sound chosen.
  Refused, recordings have the headset's sound only, and Settings says so.
- **Added together** in the core (`SoundMix`, `core/src/sound.hpp`), so an
  Android phone app does the same. Each source is placed by its packets'
  times on a `SoundTrack` of its own, at its own rate; a source at another
  rate than the file's is made into the file's by the system's converter
  (`SoundResampler.swift`); then the two are summed sample by sample, a sum
  too loud held at the end of 16 bits. A stretch is written once both
  sources have got past it, or once one is half a second ahead: a source
  that stops, or never starts, does not hold the other up for longer. One
  microphone channel goes on both of the file's two.
- **The file's sound format** is the headset's, if its sound has come by
  the time the recording starts; otherwise the microphone's.
- **The headset is told.** With "Phone" chosen the phone's `info` says
  `snd: 0` and the headset stops sending; chosen again, it starts again.
  The phone sends its `info` by itself when this changes, so no new
  pairing is needed.
- **A change takes effect** at once for the headset and the microphone,
  and from the next recording for a file.

Not handled: sound an app plays through FMOD or Wwise (the tap hears
Unity's audio only); the headset's microphone; more than two channels
(only the first two are sent); loudness (the sources are added as they
come).

## Depth

The wearer and the room in front of content that is behind them. The rule:
depth decides which is in front. Off unless chosen on the phone (Settings,
"People in front", By depth); a change needs the app opened again. Settings
offers By depth only on a phone whose camera gives the scene's depth (a
LiDAR sensor); there, a choice of it kept from another phone counts as
Always.

1. The phone asks for distances in its `info` (`dep`; PROTOCOL.md,
   "Distances"), and the headset says in each packet's header that the
   frame carries them.
2. The headset writes the distance of its solid content from the phone's
   lens into the packed frame's colour difference under the alpha band,
   which carries nothing else. It adds no pixel to render, read back or
   encode. The levels are laid evenly over 5 m (`kDepthRange`): 2.2 cm a
   level.
3. Only solid content has a distance. See-through content has none of its
   own, also where it writes depth (Meta's drawn hand does); behind it the
   distance is the solid content's, or none. In the built-in pipeline the
   package reads the target's depth between the solid and the see-through
   content (`CameraEvent.BeforeForwardAlpha`). In URP its pass runs after
   the sky and before the see-through content
   (`RenderPassEvent.AfterRenderingSkybox`): URP copies the depth no later
   than the earliest pass that reads it. Unity's own depth texture is not
   used.
4. The phone asks ARKit for the person mask and the scene's depth with
   each key image: 256 by 192 each. On a phone with the LiDAR sensor,
   ARKit's distance for people is the sensor's.
5. The rule is in the core (`onlooker_real_in_front`, its numbers from
   `onlooker_depth_rule_get`): the camera image shows over content only
   where the mask says person and the phone's depth is nearer than the
   content's by more than a margin, fading in over a ramp of 4 cm. The
   core's margin is 10 cm (`kDepthMargin`); the phone's Settings offer 2,
   5 or 10 cm. The phone does the sum on every pixel with Core Image,
   tested on the Mac against the core's answers.

Where a real hand wins before a cube, the hand drawn on it is not shown:
the picture is one layer. Content that writes no depth has no distance.

### A phone with no depth sensor

Such a phone can find people in its image but not how far they are. The
headset knows where its wearer is, so a phone that asks is told (`wr` in
its `info`; PROTOCOL.md, "The wearer's place"). With each picture it
draws, the package works out where the app's main camera is in the frame
of the phone's camera, from the same pose it draws the picture from, and
hands it to the link (`ExtraView.SendWearer`), which sends it ahead of the
picture. The phone takes its people to stand that far along the lens's
look and applies the same rule. The Android app does this as a trial
(apps/android/README.md, "People in front of content"); the iPhone app
does not ask.

### The headset's drawn hands

In the picture or not by the choice of the person filming, hidden unless
they say otherwise ("Headset's hands" in the phone's Settings). The phone's
camera already shows the real hands.

The phone asks in its `info` (PROTOCOL.md, `noh`), from a choice that takes
effect while connected. The package finds Meta's hand components by name
(the Interaction SDK's `HandVisual`, the core SDK's `OVRMeshRenderer` and
`OVRSkeletonRenderer`) and keeps what they draw from drawing while the
phone's camera draws, and only then (`DrawnHands.cs`): the wearer still
sees them. The app changes nothing. Hands an app draws its own way are not
known to the package and stay in the picture.

The test app can make stand-in hands for a run with nobody in the headset
(`--es testapp_hands 8`): spheres under an object that carries
`OVRMeshRenderer` (DEVELOPING.md).

## Things to know

What has caught people out, each now handled in the code or a test:

- **The iPhone's video decoder pads its rows; the Mac's does not.** A frame
  1440 wide comes in rows of 1472 bytes on the phone. Handed to Core Image
  with the wrong row size, a block becomes an image of nothing, 0 by 0,
  with no error. Rows are copied out whole, and a test with padded rows
  runs on the Mac. Read strides; never assume them.
- **C# does not check the package's declarations against the core's
  header.** A changed argument list builds and then crashes the headset
  app. Change `Runtime/Native.cs` and `onlooker.h` together.
- **Readback order depends on the graphics API.** Whether the first row in
  memory is the top row differs; on Quest with Vulkan no flip is needed.
- **A headset lying on a desk sleeps.** For tests without a wearer the
  wear sensor is overridden, and must be restored afterwards.
- **A system dialog left open** (the spatial data prompt, the boundary)
  blocks an app from starting, with no error in the app's log.
- **The headset's system log is no record of a take**: other services
  fill its buffer within minutes. Both apps write a take log to a file;
  the phone only when started with `-takeLog YES` (DEVELOPING.md, "The take
  logs").
- **`CIAdditionCompositing` adds the alpha of both images**, giving 2. Set
  alpha to one afterwards.
- **Core Image colour-manages a decoded frame** unless told not to. The
  alpha half must be read as plain numbers; the colour half is then
  converted from sRGB by hand. Clamp video values before use: they can lie
  slightly outside black to white.
- **iOS asks for local network access on first run**, and nothing arrives
  until the person allows it.
- **A function kept in a `Mutex` goes one thunk deeper on every read**
  (`withLock { $0 }` rewraps it). Read on every camera frame, it ran
  ARKit's queue out of stack. The camera's handler is held in a class
  (`FrameHandler`), and a test checks the depth stays flat.
- **A block handed to a framework that runs it on its own queue must not
  belong to the main actor.** Swift 6 traps when it runs there. Saving to
  Photos makes its block in a `nonisolated` function, and a test saves from
  the main actor in the simulator.
- **The angle between two nearly equal rotations from `acos`** of their
  dot product is wrong for small angles. Take `asin` of the vector part of
  the rotation between them.
- **A rhythm taken as the shortest step** between times that waver comes
  out short. Take the middle step, then divide the whole span by its
  count.
- **A re-scan from the pairing spot**, the phone the same way round,
  proves only that the phone's tracking held: an error in the heading or
  in `lever` cancels there. Check from another place or with the phone
  turned.
- **A test video for the decoder must be premultiplied** in RGB, before
  the conversion to video colour.
